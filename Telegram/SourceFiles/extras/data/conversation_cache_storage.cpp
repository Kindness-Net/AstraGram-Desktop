#include "extras/data/conversation_cache_storage.h"

#include "extras/data/conversation_cache.h"
#include "extras/data/conversation_cache_serialization.h"
#include "extras/data/media_cache_index.h"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <rpl/variable.h>
#include <xxhash.h>
#include <set>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cerrno>
#include <sys/stat.h>
#endif

namespace Extras::CacheStorage {
namespace {

using Value = Storage::Cache::Database::TaggedValue;

[[nodiscard]] Key pageKey(uint64 id) {
	return { kPageNamespace, id };
}

[[nodiscard]] Value get(Database &database, Key key) {
	auto result = Value();
	database.get(key, [&](Value &&value) { result = std::move(value); });
	return result;
}

[[nodiscard]] Error put(Database &database, Key key, Value value) {
	if (value.bytes.size() >= Storage::Cache::details::kDataSizeLimit) {
		return { Error::Type::IO };
	}
	auto result = Error();
	database.put(key, std::move(value), [&](Error error) { result = error; });
	return result;
}

[[nodiscard]] Error remove(Database &database, Key key) {
	auto result = Error();
	database.remove(key, [&](Error error) { result = error; });
	return result;
}

[[nodiscard]] History parseDirectory(const QByteArray &bytes) {
	auto stream = QDataStream(bytes);
	stream.setVersion(QDataStream::Qt_5_1);
	auto result = History();
	stream >> result.metadata;
	while (!stream.atEnd()) {
		auto till = quint64();
		auto id = quint64();
		stream >> till >> id;
		if (stream.status() != QDataStream::Ok || !id
			|| !till || (till > ServerMaxMsgId.bare && till <= kPeerPage)
			|| (!result.pages.empty() && till <= result.pages.back().till)) {
			return {};
		}
		result.pages.push_back({ till, id });
	}
	return result;
}

[[nodiscard]] History directory(Database &database, Key key) {
	auto value = get(database, key);
	if (value.tag != kDirectoryTag) {
		return { .metadata = std::move(value.bytes) };
	}
	return parseDirectory(value.bytes);
}

[[nodiscard]] std::vector<Key> pageKeys(const History &history) {
	auto result = std::vector<Key>();
	result.reserve(history.pages.size());
	for (const auto &page : history.pages) {
		result.push_back(pageKey(page.id));
	}
	return result;
}

[[nodiscard]] Error removeDirectory(
		Database &database,
		Key key,
		const History &history) {
	for (const auto &page : history.pages) {
		const auto error = remove(database, pageKey(page.id));
		if (error.type != Error::Type::None) {
			return error;
		}
	}
	return remove(database, key);
}

constexpr auto kHeaderSize = int(2 * sizeof(quint32) + sizeof(quint64));

[[nodiscard]] bool redirected(const QString &path) {
	const auto info = QFileInfo(path);
	return info.isSymLink() || info.isJunction();
}

enum class FileState {
	Present,
	Missing,
	Error,
};

[[nodiscard]] FileState fileState(const QString &path) {
	// 只有明确的路径不存在才能清掉失效页键，权限错误不能当作缺页。
#ifdef Q_OS_WIN
	const auto native = QDir::toNativeSeparators(path).toStdWString();
	const auto attributes = GetFileAttributesW(native.c_str());
	if (attributes != INVALID_FILE_ATTRIBUTES) {
		return (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
			? FileState::Error : FileState::Present;
	}
	const auto error = GetLastError();
	return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
		? FileState::Missing : FileState::Error;
#else
	struct stat info;
	const auto native = QFile::encodeName(path);
	if (lstat(native.constData(), &info) == 0) {
		return S_ISREG(info.st_mode) ? FileState::Present : FileState::Error;
	}
	return (errno == ENOENT) ? FileState::Missing : FileState::Error;
#endif
}

[[nodiscard]] History readDirectoryFile(
		const QString &path,
		const Storage::EncryptionKey &encryption,
		const Database::Entry &entry) {
	auto file = Storage::File();
	if (file.open(path, Storage::File::Mode::Read, encryption)
			!= Storage::File::Result::Success) {
		return {};
	}
	auto data = QByteArray(int(entry.size), Qt::Uninitialized);
	if (file.readWithPadding(bytes::make_detached_span(data)) != entry.size
		|| XXH32(data.constData(), data.size(), 0) != entry.checksum) {
		return {};
	}
	return parseDirectory(data);
}

struct Cleanup {
	std::vector<Key> histories;
	std::vector<Key> pages;
	std::set<uint64> expired;
	std::set<uint64> retained;
	quint32 layer = 0;
	int singles = 0;
	int missing = 0;
};

[[nodiscard]] bool checkHistory(
		Cleanup &cleanup,
		const Database::Raw &raw,
		const QString &path,
		const Storage::EncryptionKey &encryption,
		UserId user) {
	const auto &[key, entry] = raw;
	if (!entry.tag) {
		if (entry.size < kHeaderSize) {
			return true;
		}
		const auto layer = singleFileLayer(path, encryption, user);
		if (!layer) {
			return false;
		}
		if (*layer && *layer < MTP::details::kCurrentLayer) {
			cleanup.layer = *layer;
			cleanup.histories.push_back(key);
			++cleanup.singles;
		}
		return true;
	}
	if (entry.tag != kDirectoryTag) {
		return false;
	}
	const auto history = readDirectoryFile(path, encryption, entry);
	if (history.metadata.isEmpty()) {
		return false;
	}
	const auto layer = CacheSerialization::outdatedLayer(history.metadata, user);
	if (layer) {
		cleanup.layer = layer;
		cleanup.histories.push_back(key);
	}
	auto &pages = layer ? cleanup.expired : cleanup.retained;
	for (const auto &page : history.pages) {
		pages.emplace(page.id);
	}
	return true;
}

[[nodiscard]] bool planCleanup(
		Cleanup &cleanup,
		const std::vector<Database::Raw> &entries,
		const QString &folder,
		const Storage::EncryptionKey &encryption,
		UserId user) {
	// 先核对所有物理位置和目录，保护尚未发布到索引的新目录及其分页。
	const auto generation = QDir::cleanPath(folder);
	if (redirected(generation) || redirected(QFileInfo(generation).path())) {
		return false;
	}
	auto places = std::set<Storage::Cache::details::PlaceId>();
	auto checked = std::set<uint8>();
	for (const auto &raw : entries) {
		const auto &[key, entry] = raw;
		if (checked.emplace(entry.place.front()).second
			&& redirected(folder + placeName(entry.place).left(2))) {
			return false;
		}
		if (!places.emplace(entry.place).second) {
			return false;
		}
		if (!historyFile(key)) {
			continue;
		}
		const auto path = folder + placeName(entry.place);
		const auto state = fileState(path);
		if (state == FileState::Missing) {
			continue;
		}
		if (state == FileState::Error
			|| !checkHistory(cleanup, raw, path, encryption, user)) {
			return false;
		}
	}
	for (const auto &[key, entry] : entries) {
		if (entry.tag || key.high != kPageNamespace || !key.low
			|| cleanup.retained.contains(key.low)) {
			continue;
		}
		const auto state = fileState(folder + placeName(entry.place));
		if (state == FileState::Error) {
			return false;
		}
		if (cleanup.expired.contains(key.low) || state == FileState::Missing) {
			cleanup.pages.push_back(key);
			cleanup.missing += (state == FileState::Missing);
		}
	}
	return true;
}

[[nodiscard]] Error removeExpired(
		Database &database,
		const Cleanup &cleanup) {
	for (const auto &keys : { &cleanup.pages, &cleanup.histories }) {
		for (const auto key : *keys) {
			const auto error = remove(database, key);
			if (error.type != Error::Type::None) {
				return error;
			}
		}
	}
	return {};
}

} // namespace

QString cacheFolder(const QString &path) {
	using namespace Storage::Cache::details;
	const auto base = ComputeBasePath(path);
	return base + QString::number(ReadVersionValue(base).value_or(0)) + '/';
}

QString placeName(Storage::Cache::details::PlaceId place) {
	// 与存储库的 PlaceFromId 一致：每个字节的低半字节在前。
	auto name = QByteArray();
	for (const auto byte : place) {
		name.append(char((byte << 4) | (byte >> 4)));
	}
	return QString::fromLatin1(name.toHex().toUpper().insert(2, '/'));
}

std::optional<quint32> singleFileLayer(
		const QString &path,
		const Storage::EncryptionKey &encryption,
		UserId user) {
	// 独立只读文件句柄只取格式、协议层和账号，不触发缓存访问和损坏淘汰。
	auto file = Storage::File();
	if (file.open(path, Storage::File::Mode::Read, encryption)
			!= Storage::File::Result::Success) {
		return std::nullopt;
	}
	auto bytes = QByteArray(kHeaderSize, Qt::Uninitialized);
	if (file.readWithPadding(bytes::make_detached_span(bytes)) != bytes.size()) {
		return std::nullopt;
	}
	auto stream = QDataStream(bytes);
	return CacheSerialization::readLayer(stream, user);
}

bool historyFile(Key key) {
	return (key.high & (UserId::kReservedBit << 48)) != 0;
}

Storage::Cache::Database::Stats currentStats(Database &database) {
	// 首个统计值来自当前队列的实时键表，不读取历史正文。
	using Stats = Storage::Cache::Database::Stats;
	return rpl::variable<Stats>(database.stats()).current();
}

std::optional<std::vector<Database::Raw>> liveEntries(
		Database &database,
		int64 count,
		const QString &folder,
		const Storage::EncryptionKey &encryption,
		const Database::Settings &settings,
		Fn<void(const Storage::Cache::details::Store &)> visit) {
	if (!count && !visit) {
		return std::vector<Database::Raw>();
	}
	const auto index = readCacheBinlog(
		folder + Database::BinlogFilename(),
		encryption,
		settings,
		std::move(visit));
	if (index.error.type != Error::Type::None) {
		return std::nullopt;
	}
	// 删除记录可能尚未落盘，候选键必须与当前队列的实时键表求交。
	auto keys = std::vector<Key>();
	keys.reserve(index.entries.size());
	for (const auto &entry : index.entries) {
		keys.push_back(entry.key);
	}
	auto result = database.getManyRaw(keys);
	if (int64(result.size()) != count) {
		return std::nullopt;
	}
	return result;
}

HistoryCacheKey readHistoryKey(QDataStream &stream) {
	auto peer = quint64();
	auto topic = qint64();
	auto sublist = quint64();
	stream >> peer >> topic >> sublist;
	return { DeserializePeerId(peer), MsgId(topic), DeserializePeerId(sublist) };
}

Key historyKey(HistoryCacheKey key) {
	return {
		SerializePeerId(key.peer),
		key.sublistPeer
			? (SerializePeerId(key.sublistPeer) | (uint64(1) << 63))
			: uint64(key.topicRootId.bare),
	};
}

QByteArray read(Database &database, Key key) {
	return get(database, key).bytes;
}

Error write(Database &database, Key key, QByteArray bytes) {
	return put(database, key, Value(std::move(bytes), 0));
}

StartupIndex prepareIndex(
		Database &database,
		const QByteArray &dialogs,
		UserId user,
		const QString &path,
		const Storage::EncryptionKey &encryption,
		const Database::Settings &settings,
		bool checked) {
	auto result = StartupIndex{ .bytes = read(database, kIndex) };
	const auto listLayer = CacheSerialization::outdatedLayer(dialogs, user);
	const auto indexLayer = CacheSerialization::outdatedLayer(result.bytes, user);
	if (checked && !listLayer && !indexLayer) {
		return result;
	}
	const auto folder = cacheFolder(path);
	const auto count = currentStats(database).full.count;
	const auto entries = liveEntries(database, count, folder, encryption, settings);
	auto cleanup = Cleanup();
	if (!entries || !planCleanup(cleanup, *entries, folder, encryption, user)) {
		LOG(("Conversation cache: incomplete storage scan, retrying next startup."));
		result.retry = true;
		return result;
	}
	result.error = removeExpired(database, cleanup);
	if (result.error.type != Error::Type::None) {
		return result;
	}
	result.removedSingles = cleanup.singles;
	result.removedMissingPages = cleanup.missing;
	result.clearedLayer = cleanup.layer;
	if (listLayer) {
		result.error = remove(database, kDialogs);
		if (result.error.type != Error::Type::None) {
			return result;
		}
		result.clearedLayer = listLayer;
	}
	if (indexLayer) {
		result.error = remove(database, kIndex);
		if (result.error.type != Error::Type::None) {
			return result;
		}
		result.bytes.clear();
		result.clearedLayer = indexLayer;
	}
	// 存储库延迟写入删除日志，下一次干净启动才确认本层已完成清理。
	result.retry = result.clearedLayer || result.removedMissingPages;
	result.scanned = true;
	return result;
}

History readHistory(Database &database, Key key, UserId user) {
	auto result = directory(database, key);
	// 只有启动扫描能确认分页没有被其他目录引用。
	auto stream = QDataStream(result.metadata);
	if (!CacheSerialization::readHeader(stream, user)) {
		return {};
	}
	for (auto &page : result.pages) {
		page.bytes = read(database, pageKey(page.id));
		if (page.bytes.isEmpty()) {
			// 任一块被淘汰后，不能再把原范围当作完整历史。
			return {};
		}
	}
	return result;
}

WriteResult writeHistory(Database &database, Key key, History history) {
	const auto previous = directory(database, key);
	auto retained = base::flat_set<uint64>();
	auto added = std::vector<Key>();
	auto bytes = QByteArray();
	auto stream = QDataStream(&bytes, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_1);
	stream << history.metadata;
	auto result = WriteResult::Saved;
	for (auto &page : history.pages) {
		if (page.bytes.isEmpty()) {
			retained.emplace(page.id);
		} else {
			const auto target = pageKey(page.id);
			const auto error = write(database, target, std::move(page.bytes));
			if (error.type != Error::Type::None) {
				result = WriteResult::Failed;
				break;
			}
			added.push_back(target);
		}
		stream << quint64(page.till) << quint64(page.id);
	}
	// 在同一存储队列内发布目录，失败时旧目录及其数据仍可读取。
	if (result == WriteResult::Saved) {
		if (database.getManyRaw(pageKeys(history)).size() != history.pages.size()) {
			result = WriteResult::MissingPage;
		} else if (put(database, key, Value(std::move(bytes), kDirectoryTag)).type
				!= Error::Type::None) {
			result = WriteResult::Failed;
		}
	}
	if (result != WriteResult::Saved) {
		for (const auto page : added) {
			database.remove(page, nullptr);
		}
		return result;
	}
	for (const auto &page : previous.pages) {
		if (!retained.contains(page.id)) {
			database.remove(pageKey(page.id), nullptr);
		}
	}
	return result;
}

Error removeHistory(Database &database, Key key) {
	return removeDirectory(database, key, directory(database, key));
}

std::map<Key, int64> sizes(Database &database, const std::vector<Key> &keys) {
	auto result = std::map<Key, int64>();
	for (const auto &[key, entry] : database.getManyRaw(keys)) {
		auto &size = result[key];
		size = entry.size;
		if (entry.tag == kDirectoryTag) {
			const auto pages = pageKeys(directory(database, key));
			for (const auto &part : database.getManyRaw(pages)) {
				size += part.second.size;
			}
		}
	}
	return result;
}

} // namespace Extras::CacheStorage

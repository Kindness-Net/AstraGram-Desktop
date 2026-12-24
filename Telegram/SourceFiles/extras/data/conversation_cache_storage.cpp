#include "extras/data/conversation_cache_storage.h"

namespace Extras::CacheStorage {
namespace {

using Value = Storage::Cache::Database::TaggedValue;

// 原历史键保留为目录，未带标签的值仍按旧版单文件读取。
constexpr auto kDirectoryTag = uint8(1);

[[nodiscard]] Key pageKey(uint64 id) {
	return { 2, id };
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

[[nodiscard]] History directory(Database &database, Key key) {
	auto value = get(database, key);
	if (value.tag != kDirectoryTag) {
		return { .metadata = std::move(value.bytes) };
	}
	auto stream = QDataStream(value.bytes);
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

[[nodiscard]] std::vector<Key> pageKeys(const History &history) {
	auto result = std::vector<Key>();
	result.reserve(history.pages.size());
	for (const auto &page : history.pages) {
		result.push_back(pageKey(page.id));
	}
	return result;
}

} // namespace

QByteArray read(Database &database, Key key) {
	return get(database, key).bytes;
}

Error write(Database &database, Key key, QByteArray bytes) {
	return put(database, key, Value(std::move(bytes), 0));
}

History readHistory(Database &database, Key key) {
	auto result = directory(database, key);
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
	const auto pages = pageKeys(directory(database, key));
	for (const auto page : pages) {
		const auto error = remove(database, page);
		if (error.type != Error::Type::None) {
			return error;
		}
	}
	return remove(database, key);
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

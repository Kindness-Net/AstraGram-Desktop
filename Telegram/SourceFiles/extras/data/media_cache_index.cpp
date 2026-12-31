#include "extras/data/media_cache_index.h"

#include "storage/cache/storage_cache_binlog_reader.h"
#include "storage/storage_encrypted_file.h"
#include <QtCore/QFile>
#include <QtCore/QtEndian>

namespace Extras {
namespace {

constexpr auto kMaxIndexFileBytes = int64(64 * 1024 * 1024);

} // namespace

MediaCacheIndexResult readMediaCacheIndex(
		const QString &path,
		const Storage::EncryptionKey &key,
		const Storage::Cache::details::Settings &settings) {
	using namespace Storage::Cache::details;
	const auto base = ComputeBasePath(path);
	const auto version = ReadVersionValue(base);
	if (!version) {
		return {};
	}
	return readCacheBinlog(base + QString::number(*version) + u"/binlog"_q, key, settings);
}

MediaCacheIndexResult readCacheBinlog(
		const QString &binlogPath,
		const Storage::EncryptionKey &key,
		const Storage::Cache::details::Settings &settings,
		Fn<void(const Storage::Cache::details::Store &)> visit) {
	using namespace Storage::Cache::details;
	auto file = Storage::File();
	if (file.open(binlogPath, Storage::File::Mode::Read, key)
			!= Storage::File::Result::Success
		|| !BinlogWrapper::ReadHeader(file, settings)) {
		return { {}, { Storage::Cache::Error::Type::IO, binlogPath } };
	}
	auto entries = base::flat_map<Storage::Cache::Key, uint8>();
	auto wrapper = BinlogWrapper(file, settings);
	auto reader = BinlogReader<
		StoreWithTime,
		MultiStoreWithTime,
		MultiRemove,
		MultiAccess>(wrapper);
	const auto store = [&](const StoreWithTime &record) {
		if (visit) {
			visit(record);
		}
		entries[record.key] = record.tag;
		return true;
	};
	while (!reader.readTillEnd(store,
			[&](const MultiStoreWithTime &, const auto &next) {
				while (const auto record = next()) {
					store(*record);
				}
				return true;
			}, [&](const MultiRemove &, const auto &next) {
				while (const auto record = next()) {
					entries.remove(*record);
				}
				return true;
			}, [](const MultiAccess &, const auto &) { return true; })) {
	}
	if (wrapper.failed()) {
		return { {}, { Storage::Cache::Error::Type::IO, binlogPath } };
	}
	auto result = MediaCacheIndexResult();
	result.entries.reserve(entries.size());
	for (const auto &[entryKey, tag] : entries) {
		result.entries.push_back({ entryKey, tag });
	}
	return result;
}

std::optional<QByteArray> readMediaCacheIndexFile(
		const QString &path,
		const Storage::EncryptionKey &key) {
	auto file = Storage::File();
	if (file.open(path, Storage::File::Mode::Read, key)
		!= Storage::File::Result::Success) {
		return std::nullopt;
	}
	const auto size = file.size();
	constexpr auto kHeaderSize = int64(sizeof(quint32));
	constexpr auto kBlockSize = int64(Storage::CtrState::kBlockSize);
	if (size < kHeaderSize || size > kMaxIndexFileBytes || size % kBlockSize != 0) {
		return std::nullopt;
	}
	auto raw = QByteArray(int(size), Qt::Uninitialized);
	if (file.read(bytes::make_span(raw.data(), raw.size())) != size) {
		return std::nullopt;
	}
	const auto payloadSize = int64(qFromBigEndian<quint32>(raw.constData()));
	const auto contentSize = kHeaderSize + payloadSize;
	if (contentSize > size || size - contentSize >= kBlockSize) {
		return std::nullopt;
	}
	return raw.mid(int(kHeaderSize), int(payloadSize));
}

bool writeMediaCacheIndexFile(
		const QString &path,
		const Storage::EncryptionKey &key,
		const QByteArray &payload) {
	constexpr auto kHeaderSize = int64(sizeof(quint32));
	if (payload.size() > kMaxIndexFileBytes - kHeaderSize) {
		return false;
	}
	auto raw = QByteArray(int(kHeaderSize) + payload.size(), Qt::Uninitialized);
	qToBigEndian(quint32(payload.size()), raw.data());
	if (!payload.isEmpty()) {
		memcpy(raw.data() + kHeaderSize, payload.constData(), size_t(payload.size()));
	}
	const auto tempPath = path + u".tmp"_q;
	auto file = Storage::File();
	if (file.open(tempPath, Storage::File::Mode::Write, key)
		!= Storage::File::Result::Success) {
		return false;
	}
	const auto ok = file.writeWithPadding(bytes::make_span(raw.data(), raw.size()))
		&& file.flush();
	file.close();
	if (!ok || !Storage::File::Move(tempPath, path)) {
		QFile::remove(tempPath);
		return false;
	}
	return true;
}

} // namespace Extras

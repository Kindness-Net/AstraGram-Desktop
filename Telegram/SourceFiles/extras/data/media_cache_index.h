#pragma once

#include "storage/cache/storage_cache_types.h"
#include "storage/storage_encryption.h"

namespace Extras {

struct MediaCacheIndexEntry {
	Storage::Cache::Key key;
	uint8 tag = 0;
};

struct MediaCacheIndexResult {
	std::vector<MediaCacheIndexEntry> entries;
	Storage::Cache::Error error;
};

[[nodiscard]] MediaCacheIndexResult readCacheBinlog(
	const QString &binlogPath,
	const Storage::EncryptionKey &key,
	const Storage::Cache::details::Settings &settings,
	Fn<void(const Storage::Cache::details::Store &)> visit = nullptr);
[[nodiscard]] MediaCacheIndexResult readMediaCacheIndex(
	const QString &path,
	const Storage::EncryptionKey &key,
	const Storage::Cache::details::Settings &settings);
[[nodiscard]] std::optional<QByteArray> readMediaCacheIndexFile(
	const QString &path,
	const Storage::EncryptionKey &key);
[[nodiscard]] bool writeMediaCacheIndexFile(
	const QString &path,
	const Storage::EncryptionKey &key,
	const QByteArray &payload);

} // namespace Extras

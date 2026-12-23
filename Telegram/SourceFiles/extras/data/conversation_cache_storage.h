#pragma once

#include "storage/cache/storage_cache_database_object.h"

namespace Extras::CacheStorage {

using Database = Storage::Cache::details::DatabaseObject;
using Key = Storage::Cache::Key;
using Error = Storage::Cache::Error;

inline constexpr auto kIndex = Key{ 1, 0 };
inline constexpr auto kDialogs = Key{ 1, 1 };

// 普通上界为消息编号，最高位区分按 PeerId 排列的资料块。
inline constexpr auto kPeerPage = uint64(1) << 63;

struct Page {
	uint64 till = 0;
	uint64 id = 0;
	QByteArray bytes;
};

struct History {
	QByteArray metadata;
	std::vector<Page> pages;
};

enum class WriteResult {
	Saved,
	MissingPage,
	Failed,
};

[[nodiscard]] QByteArray read(Database &database, Key key);
[[nodiscard]] Error write(Database &database, Key key, QByteArray bytes);
[[nodiscard]] History readHistory(Database &database, Key key);
[[nodiscard]] WriteResult writeHistory(Database &database, Key key, History history);
[[nodiscard]] Error removeHistory(Database &database, Key key);
[[nodiscard]] std::map<Key, int64> sizes(
	Database &database,
	const std::vector<Key> &keys);

} // namespace Extras::CacheStorage

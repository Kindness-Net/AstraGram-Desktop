#pragma once

#include "storage/cache/storage_cache_database_object.h"
#include <QtCore/QDataStream>

namespace Extras {
struct HistoryCacheKey;
} // namespace Extras

namespace Extras::CacheStorage {

using Database = Storage::Cache::details::DatabaseObject;
using Key = Storage::Cache::Key;
using Error = Storage::Cache::Error;

// 原历史键保留为目录，未带标签的值仍按旧版单文件读取。
inline constexpr auto kDirectoryTag = uint8(1);
inline constexpr auto kPageNamespace = uint64(2);
inline constexpr auto kIndex = Key{ 1, 0 };
inline constexpr auto kDialogs = Key{ 1, 1 };

// 普通上界为消息编号，最高位区分按 PeerId 排列的资料块。
inline constexpr auto kPeerPage = uint64(1) << 63;

struct StartupIndex {
	QByteArray bytes;
	quint32 clearedLayer = 0;
	bool scanned = false;
	bool retry = false;
	int removedSingles = 0;
	int removedMissingPages = 0;
	Error error;
};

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

[[nodiscard]] QString cacheFolder(const QString &path);
[[nodiscard]] QString placeName(Storage::Cache::details::PlaceId place);
[[nodiscard]] std::optional<quint32> singleFileLayer(
	const QString &path,
	const Storage::EncryptionKey &encryption,
	UserId user);
[[nodiscard]] bool historyFile(Key key);
[[nodiscard]] Storage::Cache::Database::Stats currentStats(Database &database);
[[nodiscard]] std::optional<std::vector<Database::Raw>> liveEntries(
	Database &database,
	int64 count,
	const QString &folder,
	const Storage::EncryptionKey &encryption,
	const Database::Settings &settings,
	Fn<void(const Storage::Cache::details::Store &)> visit = nullptr);
[[nodiscard]] HistoryCacheKey readHistoryKey(QDataStream &stream);
[[nodiscard]] Key historyKey(HistoryCacheKey key);
[[nodiscard]] QByteArray read(Database &database, Key key);
[[nodiscard]] Error write(Database &database, Key key, QByteArray bytes);
[[nodiscard]] StartupIndex prepareIndex(
	Database &database,
	const QByteArray &dialogs,
	UserId user,
	const QString &path,
	const Storage::EncryptionKey &encryption,
	const Database::Settings &settings,
	bool checked);
[[nodiscard]] History readHistory(Database &database, Key key, UserId user);
[[nodiscard]] WriteResult writeHistory(Database &database, Key key, History history);
[[nodiscard]] Error removeHistory(Database &database, Key key);
[[nodiscard]] std::map<Key, int64> sizes(
	Database &database,
	const std::vector<Key> &keys);

} // namespace Extras::CacheStorage

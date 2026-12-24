#include "extras/data/conversation_cache.h"

#include "extras/data/conversation_cache_serialization.h"
#include "extras/data/conversation_cache_storage.h"
#include "core/version.h"
#include "data/data_chat_filters.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_folder.h"
#include "data/data_session.h"
#include "history/history_unread_things.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/storage_account.h"
#include "storage/storage_encryption.h"
#include "storage/serialize_peer.h"
#include "mainwindow.h"
#include "window/window_session_controller.h"

namespace Extras {
namespace {

using namespace CacheSerialization;
using CacheStorage::Database;
using CacheStorage::Error;

constexpr auto kListMetadataPref = "conversation-list-metadata";
constexpr auto kForegroundSaveDelay = crl::time(5000);
constexpr auto kBackgroundSaveDelay = crl::time(30000);
constexpr auto kForegroundDialogsSaveDelay = crl::time(30000);
constexpr auto kBackgroundDialogsSaveDelay = crl::time(180000);

void clearLegacyDialogs(not_null<Main::Session*> session) {
	session->local().clearPref(kSnapshotPref);
	session->local().clearPref(kListMetadataPref);
}

[[nodiscard]] Storage::Cache::Database::Settings cacheSettings() {
	auto result = Storage::Cache::Database::Settings();
	result.totalSizeLimit = kMaxCacheBytes;
	result.totalTimeLimit = 0;
	return result;
}

[[nodiscard]] MTPDialog makeDialog(
		not_null<History*> history,
		const MTPDdialog &data,
		MsgId topId) {
	using Flag = MTPDdialog::Flag;
	auto flags = data.vflags().v
		& ~(Flag::f_pts | Flag::f_draft | Flag::f_pinned | Flag::f_unread_mark);
	flags |= Flag::f_folder_id;
	if (history->isPinnedDialog(0)) {
		flags |= Flag::f_pinned;
	}
	if (history->unreadMark()) {
		flags |= Flag::f_unread_mark;
	}
	return MTP_dialog(
		MTP_flags(flags),
		data.vpeer(),
		MTP_int(topId),
		MTP_int(history->inboxReadTillId()),
		MTP_int(history->outboxReadTillId()),
		MTP_int(history->unreadCount()),
		MTP_int(history->unreadMentions().count(0)),
		MTP_int(history->unreadReactions().count(0)),
		MTP_int(history->unreadPollVotesCount()),
		data.vnotify_settings(),
		MTPint(),
		MTPDraftMessage(),
		MTP_int(history->folder() ? history->folder()->id() : 0),
		MTP_int(data.vttl_period().value_or(0)));
}

} // namespace

ConversationCache::ConversationCache(not_null<Main::Session*> session)
: _session(session)
, _database(
	// 媒体缓存会清理自身目录，历史缓存必须放在同级目录。
	session->local().cachePath() + u"-conversations"_q,
	cacheSettings())
, _saveTimer([=] { saveChanges(); })
, _dialogsTimer([=] { saveDialogs(); })
, _preloadTimer([=] { preloadNext(); })
, _memoryTimer([=] { pruneMemory(); })
, _preloadAfter(crl::now() + 1500) {
	const auto opened = onMain<Error>(session, [=](Error error) {
		if (error.type != Error::Type::None) {
			LOG(("Conversation cache: could not open history storage."));
			_enabled = false;
		}
	});
	_database.with([key = session->local().cacheKey(), opened](Database &db) mutable {
		db.open(std::move(key), opened);
	});
}

ConversationCache::~ConversationCache() {
	cancelPreload();
	_database.with_sync([](Database &db) { db.close(nullptr); });
}

void ConversationCache::restore() {
	_restoring = true;
	// 会话发布给窗口前需要恢复列表，历史正文仍按需异步读取。
	auto bytes = QByteArray();
	_database.with_sync([&](Database &db) {
		bytes = CacheStorage::read(db, CacheStorage::kDialogs);
	});
	const auto legacy = bytes.isEmpty();
	if (legacy) {
		bytes = _session->local().readPref<QByteArray>(kSnapshotPref);
	} else {
		clearLegacyDialogs(_session);
	}
	if (!bytes.isEmpty()) {
		QDataStream stream(bytes);
		auto peers = QByteArray();
		auto dialogsBytes = QByteArray();
		auto filtersBytes = QByteArray();
		if (readHeader(stream, _session->userId())) {
			stream >> peers >> dialogsBytes >> filtersBytes;
			auto metadata = QByteArray();
			if (legacy) {
				metadata = _session->local().readPref<QByteArray>(kListMetadataPref);
			} else {
				stream >> metadata;
			}
			const auto dialogs = decode<MTPmessages_Dialogs>(dialogsBytes);
			const auto filters = decode<MTPmessages_DialogFilters>(filtersBytes);
			if (stream.status() == QDataStream::Ok && stream.atEnd()
				&& dialogs && filters
				&& dialogs->type() == mtpc_messages_dialogs) {
				restorePeers(peers);
				const auto &data = dialogs->c_messages_dialogs();
				for (const auto &message : data.vmessages().v) {
					if (cacheable(message)) {
						_lastMessages.emplace(PeerFromMessage(message), message);
					}
				}
				for (const auto &dialog : data.vdialogs().v) {
					const auto &fields = dialog.c_dialog();
					const auto peer = peerFromMTP(fields.vpeer());
					_dialogs.emplace(peer, dialog);
					_restoredDialogs.emplace(peer, fields.vfolder_id()->v);
				}
				_session->data().chatsFilters().restoreCached(
					filters->data().vfilters().v,
					filters->data().is_tags_enabled());
				auto messages = QVector<MTPMessage>();
				for (const auto &[peer, message] : _lastMessages) {
					messages.push_back(message);
				}
				_session->data().applyDialogs(nullptr, messages, data.vdialogs().v);
				restoreListMetadata(metadata);
				_restoredCount = _restoredDialogs.size();
				_hasDialogsSnapshot = true;
			}
		}
	}
	_restoring = false;
	_ready = true;
	if (legacy && !bytes.isEmpty()) {
		scheduleDialogsSave();
	}
	const auto preload = [&](not_null<Dialogs::MainList*> list) {
		for (const auto row : list->indexed()->all()) {
			preloadUserpic(row->history());
		}
	};
	preload(_session->data().chatsList());
	if (const auto folder = _session->data().folderLoaded(Data::Folder::kId)) {
		preload(folder->chatsList());
	}
	_session->data().chatListEntryRefreshes(
	) | rpl::on_next([=](const Data::Session::ChatListEntryRefresh &event) {
		preloadUserpic(event.key.history());
		scheduleDialogsSave();
	}, _lifetime);
	_session->changes().peerUpdates(
		Data::PeerUpdate::Flag::Photo | Data::PeerUpdate::Flag::MonoforumLink
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		preloadUserpic(_session->data().historyLoaded(update.peer));
		if (const auto linked = update.peer->broadcastMonoforum()) {
			preloadUserpic(_session->data().historyLoaded(linked));
		}
		scheduleDialogsSave();
	}, _lifetime);
	using Flag = Data::HistoryUpdate::Flag;
	_session->changes().historyUpdates(
		Flag::Folder | Flag::IsPinned | Flag::UnreadView | Flag::OutboxRead
		| Flag::UnreadMentions | Flag::UnreadReactions | Flag::UnreadPollVotes
	) | rpl::on_next([=](const Data::HistoryUpdate &update) {
		if (update.flags & Flag::Folder) {
			preloadUserpic(update.history);
		}
		scheduleDialogsSave();
	}, _lifetime);
	_session->data().chatsFilters().changed(
	) | rpl::on_next([=] { scheduleDialogsSave(); }, _lifetime);

	const auto indexed = onMain<QByteArray>(_session, [=](QByteArray bytes) {
		QDataStream stream(bytes);
		if (!bytes.isEmpty() && readHeader(stream, _session->userId())) {
			auto widgetPeers = base::flat_map<uint64, base::flat_set<PeerId>>();
			auto count = qint32();
			stream >> count;
			for (auto i = 0; i < count && !stream.atEnd(); ++i) {
				auto peer = quint64();
				auto topic = qint64();
				auto sublist = quint64();
				stream >> peer >> topic >> sublist;
				_historyKeys.emplace(HistoryCacheKey{
					DeserializePeerId(peer), MsgId(topic), DeserializePeerId(sublist) });
			}
			stream >> count;
			for (auto i = 0; i < count && !stream.atEnd(); ++i) {
				auto id = qint64();
				auto peer = quint64();
				stream >> id >> peer;
				_nonChannelPeers.emplace(MsgId(id), DeserializePeerId(peer));
			}
			// 旧索引没有控件区块；已收到的新消息索引与磁盘内容合并。
			if (!stream.atEnd()) {
				stream >> count;
				for (auto i = 0; i < count && !stream.atEnd(); ++i) {
					auto widget = quint64();
					auto peer = quint64();
					stream >> widget >> peer;
					if (stream.status() == QDataStream::Ok) {
						widgetPeers[widget].emplace(DeserializePeerId(peer));
					}
				}
			}
			if (stream.status() != QDataStream::Ok || !stream.atEnd()) {
				_historyKeys.clear();
				_nonChannelPeers.clear();
			} else {
				for (const auto &[widget, peers] : widgetPeers) {
					for (const auto peer : peers) {
						_widgetPeers[widget].emplace(peer);
					}
				}
			}
		}
		_indexReady = true;
		for (const auto &[peer, message] : _lastMessages) {
			rememberWidgetPeer(message);
			if (!peerIsChannel(peer)) {
				_nonChannelPeers[IdFromMessage(message)] = peer;
			}
		}
		for (const auto key : _historyKeys) {
			if (key.topicRootId || key.sublistPeer) {
				loadHistory(key, [](HistoryEntry &) {});
			}
		}
		for (auto &done : base::take(_afterIndex)) {
			done();
		}
	});
	_database.with([indexed](Database &db) {
		indexed(CacheStorage::read(db, CacheStorage::kIndex));
	});
}

void ConversationCache::restoreListMetadata(const QByteArray &bytes) {
	auto stream = QDataStream(bytes);
	if (!readHeader(stream, _session->userId())) {
		return;
	}
	while (!stream.atEnd()) {
		auto peer = quint64();
		auto date = qint32();
		stream >> peer >> date;
		if (stream.status() != QDataStream::Ok) {
			return;
		}
		const auto id = DeserializePeerId(peer);
		if (!_dialogs.contains(id)) {
			continue;
		}
		const auto history = _session->data().history(id);
		if (!history->lastServerMessage()) {
			history->restoreCachedChatListMetadata(date);
		}
	}
}

bool ConversationCache::hasVisibleWindow() const {
	return ranges::any_of(_session->windows(), [](const auto window) {
		const auto widget = window->widget();
		return widget->isVisible() && !widget->isMinimized();
	});
}

void ConversationCache::scheduleSave() {
	if (_enabled && _ready && !_restoring && !_saveTimer.isActive()) {
		_saveTimer.callOnce(hasVisibleWindow()
			? kForegroundSaveDelay
			: kBackgroundSaveDelay);
	}
}

void ConversationCache::scheduleDialogsSave() {
	if (!_enabled || !_ready || _restoring) {
		return;
	}
	_dialogsDirty = true;
	if (!_dialogsTimer.isActive()) {
		_dialogsTimer.callOnce(hasVisibleWindow()
			? kForegroundDialogsSaveDelay
			: kBackgroundDialogsSaveDelay);
	}
}

void ConversationCache::preloadUserpic(History *history) {
	const auto links = history ? history->chatListLinks(0) : nullptr;
	if (!links) {
		return;
	}
	// 主列表行持有解码结果，各标签页共用同一份头像。
	[[maybe_unused]] const auto image = history->peer->userpicPaintingPeer()
		->userpicCloudImage(links->main->userpicView());
}

void ConversationCache::flush() {
	saveDialogs();
	saveChanges();
}

void ConversationCache::saveChanges() {
	_saveTimer.cancel();
	if (!_enabled || !_ready || _restoring || _storageClearing) {
		return;
	}
	saveHistories();
	saveIndex();
}

void ConversationCache::saveDialogs() {
	_dialogsTimer.cancel();
	const auto &filters = _session->data().chatsFilters();
	if (!_dialogsDirty || !_enabled || !_ready || _restoring
		|| _storageClearing || !filters.loaded()) {
		return;
	}
	_dialogsDirty = false;
	auto peers = base::flat_set<PeerId>();
	auto dialogs = QVector<MTPDialog>();
	auto messages = QVector<MTPMessage>();
	auto metadata = QByteArray();
	auto metadataStream = QDataStream(&metadata, QIODevice::WriteOnly);
	writeHeader(metadataStream, _session->userId());
	const auto collect = [&](not_null<Dialogs::MainList*> list) {
		for (const auto &row : list->indexed()->all()) {
			const auto history = row->history();
			if (!history || dialogs.size() >= kMaxDialogs) {
				continue;
			}
			const auto i = _dialogs.find(history->peer->id);
			if (i == end(_dialogs)) {
				continue;
			}
			const auto last = _lastMessages.find(history->peer->id);
			auto item = history->lastServerMessage();
			if (last != end(_lastMessages) && cacheable(last->second)
				&& (!item || IdFromMessage(last->second) > item->id)) {
				// 发送确认可能早于列表刷新，快照使用已确认的最新消息。
				if (const auto confirmed = _session->data().message(
						history->peer->id, IdFromMessage(last->second))) {
					item = confirmed;
				}
			}
			dialogs.push_back(makeDialog(history, i->second.c_dialog(), item ? item->id : MsgId()));
			metadataStream << SerializePeerId(history->peer->id)
				<< qint32(item ? std::max(history->chatListTimeId(), item->date())
					: history->chatListTimeId());
			peers.emplace(history->peer->id);
			if (!item) {
				continue;
			}
			const auto entry = _histories.find({ history->peer->id });
			auto message = (last != end(_lastMessages) && IdFromMessage(last->second) == item->id)
				? &last->second : nullptr;
			if (!message && entry != end(_histories)) {
				const auto cached = entry->second.messages.find(item->id);
				if (cached != end(entry->second.messages)) {
					message = &cached->second;
				}
			}
			if (message && cacheable(*message)) {
				messages.push_back(*message);
			}
			peers.emplace(item->from()->id);
			if (const auto sender = item->originalSender()) {
				peers.emplace(sender->id);
			}
		}
	};
	collect(_session->data().chatsList());
	if (const auto folder = _session->data().folderLoaded(Data::Folder::kId)) {
		collect(folder->chatsList());
	}
	auto filterList = QVector<MTPDialogFilter>();
	if (!ranges::contains(filters.list(), FilterId(0), &Data::ChatFilter::id)) {
		filterList.push_back(MTP_dialogFilterDefault());
	}
	for (const auto &filter : filters.list()) {
		filterList.push_back(filter.id() ? filter.tl() : MTP_dialogFilterDefault());
		for (const auto history : filter.always()) {
			peers.emplace(history->peer->id);
		}
		for (const auto history : filter.never()) {
			peers.emplace(history->peer->id);
		}
	}
	auto bytes = QByteArray();
	QDataStream stream(&bytes, QIODevice::WriteOnly);
	writeHeader(stream, _session->userId());
	using Flag = MTPDmessages_dialogFilters::Flag;
	stream << serializePeers(peers)
		<< encode(MTPmessages_Dialogs(MTP_messages_dialogs(
			MTP_flags(0), MTP_vector<MTPForumTopic>(),
			MTP_vector<MTPDialog>(dialogs),
			MTP_vector<MTPMessage>(messages),
			MTP_vector<MTPChat>(), MTP_vector<MTPUser>())))
		<< encode(MTPmessages_DialogFilters(MTP_messages_dialogFilters(
			MTP_flags(filters.tagsEnabled() ? Flag::f_tags_enabled : Flag()),
			MTP_vector<MTPDialogFilter>(filterList))))
		<< metadata;
	const auto saved = onMain<Error>(_session, [=](Error error) {
		if (error.type != Error::Type::None) {
			_dialogsDirty = true;
			LOG(("Conversation cache: could not save dialogs."));
			return;
		}
		clearLegacyDialogs(_session);
	});
	_database.with([bytes = std::move(bytes), saved](Database &db) mutable {
		saved(CacheStorage::write(db, CacheStorage::kDialogs, std::move(bytes)));
	});
}

void ConversationCache::dialogReceived(const MTPDdialog &dialog) {
	if (!_enabled || _restoring) {
		return;
	}
	const auto peer = peerFromMTP(dialog.vpeer());
	const auto history = _session->data().history(peer);
	const auto last = history->lastServerMessage();
	_dialogs[peer] = makeDialog(history, dialog, last ? last->id : MsgId());
	_restoredDialogs.remove(peer);
	scheduleDialogsSave();
}

void ConversationCache::dialogsDone(Data::Folder *folder) {
	const auto folderId = folder ? folder->id() : 0;
	auto stale = std::vector<PeerId>();
	for (const auto &[peer, cachedFolder] : _restoredDialogs) {
		if (cachedFolder == folderId) {
			stale.push_back(peer);
		}
	}
	for (const auto peer : stale) {
		_session->data().removeChatListEntry(_session->data().history(peer));
		_restoredDialogs.remove(peer);
		_dialogs.remove(peer);
		historyCleared(peer);
	}
	scheduleDialogsSave();
}

QByteArray ConversationCache::serializePeers(
		const base::flat_set<PeerId> &peers) const {
	auto bytes = QByteArray();
	QDataStream stream(&bytes, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_1);
	for (const auto peerId : peers) {
		if (const auto peer = _session->data().peerLoaded(peerId)) {
			Serialize::writePeer(stream, peer);
		}
	}
	return bytes;
}

base::flat_set<PeerId> ConversationCache::restorePeers(const QByteArray &bytes) {
	auto result = base::flat_set<PeerId>();
	QDataStream stream(bytes);
	stream.setVersion(QDataStream::Qt_5_1);
	while (!stream.atEnd() && stream.status() == QDataStream::Ok) {
		const auto peer = Serialize::readPeer(_session, AppVersion, stream);
		if (!peer) {
			break;
		}
		result.emplace(peer->id);
	}
	return result;
}

void ConversationCache::withIndex(Fn<void()> done) {
	if (_indexReady) {
		done();
	} else {
		_afterIndex.push_back(std::move(done));
	}
}

void ConversationCache::saveIndex() {
	if (!_indexDirty || !_indexReady) {
		return;
	}
	_indexDirty = false;
	auto bytes = QByteArray();
	QDataStream stream(&bytes, QIODevice::WriteOnly);
	writeHeader(stream, _session->userId());
	stream << qint32(_historyKeys.size());
	for (const auto &key : _historyKeys) {
		stream << SerializePeerId(key.peer) << qint64(key.topicRootId.bare)
			<< SerializePeerId(key.sublistPeer);
	}
	stream << qint32(_nonChannelPeers.size());
	for (const auto &[id, peer] : _nonChannelPeers) {
		stream << qint64(id.bare) << SerializePeerId(peer);
	}
	auto widgetPeers = qint32();
	for (const auto &[widget, peers] : _widgetPeers) {
		widgetPeers += qint32(peers.size());
	}
	stream << widgetPeers;
	for (const auto &[widget, peers] : _widgetPeers) {
		for (const auto peer : peers) {
			stream << quint64(widget) << SerializePeerId(peer);
		}
	}
	_database.with([bytes = std::move(bytes)](Database &db) mutable {
		(void)CacheStorage::write(db, CacheStorage::kIndex, std::move(bytes));
	});
}

void ConversationCache::clear() {
	_widgetPeers.clear();
	cancelPreload();
	_preloadQueries.clear();
	_preloadedHistories.clear();
	disable();
	clearLegacyDialogs(_session);
	_database.with([](Database &db) { db.clear(nullptr); });
}

void ConversationCache::storageStats(Fn<void(StorageStats)> done) {
	withIndex([=] {
		flush();
		auto keys = std::map<Storage::Cache::Key, PeerId>();
		for (const auto key : _historyKeys) {
			keys.emplace(storageKey(key), key.peer);
		}
		const auto ready = onMain<StorageStats>(_session, std::move(done));
		_database.with([keys = std::move(keys), ready](Database &db) {
			auto targets = std::vector{ CacheStorage::kIndex, CacheStorage::kDialogs };
			for (const auto &[key, peer] : keys) {
				targets.push_back(key);
			}
			auto result = StorageStats();
			for (const auto &[key, size] : CacheStorage::sizes(db, targets)) {
				result.bytes += size;
				const auto i = keys.find(key);
				if (i == end(keys)) {
					continue;
				}
				auto &usage = result.chats[i->second];
				usage.first += size;
				++usage.second;
				++result.count;
			}
			ready(std::move(result));
		});
	});
}

void ConversationCache::clearStorage(
		PeerId peer,
		Fn<void(Storage::Cache::Error)> done) {
	cancelPreload();
	_preloadQueries.clear();
	_preloadedHistories.clear();
	withIndex([=] {
		_storageClearing = true;
		_saveTimer.cancel();
		_dialogsTimer.cancel();
		for (auto i = _pendingConfirmedMessages.begin(); i != _pendingConfirmedMessages.end();) {
			i = !peer || i->peer == peer ? _pendingConfirmedMessages.erase(i) : std::next(i);
		}
		auto keys = std::vector<HistoryCacheKey>();
		auto cancelled = std::vector<HistoryEntry::Pending>();
		for (auto i = _histories.begin(); i != _histories.end();) {
			if (peer && i->first.peer != peer) {
				++i;
				continue;
			}
			for (auto &pending : i->second.pending) {
				cancelled.push_back(std::move(pending));
			}
			i = _histories.erase(i);
		}
		for (auto i = _historyKeys.begin(); i != _historyKeys.end();) {
			if (peer && i->peer != peer) {
				++i;
				continue;
			}
			keys.push_back(*i);
			i = _historyKeys.erase(i);
		}
		for (auto i = _nonChannelPeers.begin(); i != _nonChannelPeers.end();) {
			i = !peer || i->second == peer ? _nonChannelPeers.erase(i) : std::next(i);
		}
		if (peer) {
			_lastMessages.remove(peer);
			_previewMessages.remove(peer);
		} else {
			_lastMessages.clear();
			_previewMessages.clear();
		}
		// 旧读取先失效，再完成请求，避免已清理正文写回新缓存。
		for (auto &pending : cancelled) {
			if (pending.cancelled) {
				pending.cancelled();
			}
		}
		clearLegacyDialogs(_session);
		struct Cleanup {
			Error error;
			std::vector<HistoryCacheKey> failed;
		};
		const auto finish = onMain<Cleanup>(_session, [=](Cleanup result) {
			_storageClearing = false;
			for (const auto key : result.failed) {
				_historyKeys.emplace(key);
			}
			if (result.error.type == Error::Type::None) {
				forgetWidgetPeer(peer);
			}
			_indexDirty = true;
			_dialogsDirty = true;
			if (_enabled) {
				flush();
			}
			done(result.error);
		});
		if (!_enabled || !peer) {
			_database.with([finish](Database &db) {
				db.clear([=](Error error) { finish({ error }); });
			});
			return;
		}
		_database.with([keys = std::move(keys), finish](Database &db) {
			auto result = Cleanup();
			db.remove(CacheStorage::kDialogs, [&](Error error) { result.error = error; });
			for (const auto key : keys) {
				const auto error = CacheStorage::removeHistory(db, storageKey(key));
				if (error.type != Error::Type::None) {
					result.error = error;
					result.failed.push_back(key);
				}
			}
			finish(std::move(result));
		});
	});
}

void ConversationCache::disable() {
	cancelPreload();
	_preloadQueries.clear();
	_enabled = false;
	_pendingConfirmedMessages.clear();
	_saveTimer.cancel();
	_dialogsTimer.cancel();
	_lifetime.destroy();
	_memoryTimer.cancel();
	// 停用时释放删除等待；退出中的会话销毁后不再执行调用方逻辑。
	for (auto &[id, done] : base::take(_deletionCallbacks)) {
		if (done) {
			crl::on_main(_session, std::move(done));
		}
	}
}

bool ConversationCache::hasDialogsSnapshot() const {
	return _hasDialogsSnapshot;
}

ConversationCache::Stats ConversationCache::stats() const {
	auto messages = 0;
	for (const auto &[key, entry] : _histories) {
		messages += entry.messages.size();
	}
	return {
		.restoredDialogs = _restoredCount,
		.histories = int(_historyKeys.size()),
		.loadedMessages = messages,
		.hits = _hits,
		.misses = _misses,
		.messageDataHits = _messageDataHits,
		.available = _enabled && _ready && _indexReady,
	};
}

} // namespace Extras

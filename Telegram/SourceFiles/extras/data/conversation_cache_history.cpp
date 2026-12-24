#include "extras/data/conversation_cache.h"

#include "extras/data/conversation_cache_serialization.h"
#include "extras/data/conversation_cache_storage.h"
#include "apiwrap.h"
#include "core/version.h"
#include "crl/crl_async.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "data/data_channel.h"
#include "data/data_changes.h"
#include "data/data_forum.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "data/data_history_messages.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/serialize_peer.h"

namespace Extras {
namespace {

using namespace CacheSerialization;
using CacheStorage::Database;
using CacheStorage::WriteResult;

constexpr auto kPageBytes = 64 * 1024;
constexpr auto kLastPeer = PeerId(CacheStorage::kPeerPage - 1);

template <typename Id>
void invalidatePage(std::map<Id, uint64> &pages, Id id, Id last) {
	const auto i = pages.lower_bound(id);
	if (i == end(pages)) {
		pages.emplace(last, 0);
	} else {
		i->second = 0;
	}
}

[[nodiscard]] uint64 newPageId() {
	return base::RandomValue<uint64>() | uint64(1);
}

bool rememberNonChannelPeer(
		base::flat_map<MsgId, PeerId> &index,
		MsgId id,
		PeerId peer) {
	const auto [i, inserted] = index.emplace(id, peer);
	if (!inserted) {
		if (i->second == peer) {
			return false;
		}
		i->second = peer;
	}
	return true;
}

class PeerRestorer final : public std::enable_shared_from_this<PeerRestorer> {
public:
	PeerRestorer(
			not_null<Main::Session*> session,
			QByteArray bytes,
			Fn<void(base::flat_set<PeerId>)> done)
	: _session(session)
	, _bytes(std::move(bytes))
	, _stream(_bytes)
	, _done(std::move(done)) {
		_stream.setVersion(QDataStream::Qt_5_1);
	}

	void process() {
		const auto started = crl::now();
		for (auto count = 0; !_stream.atEnd()
			&& _stream.status() == QDataStream::Ok; ++count) {
			const auto peer = Serialize::readPeer(_session, AppVersion, _stream);
			if (!peer) {
				break;
			}
			_peers.emplace(peer->id);
			// 资料恢复限制每批数量和用时，批间交还界面事件循环。
			if (count == 15 || crl::now() - started >= 2) {
				crl::on_main(_session, [state = shared_from_this()] {
					state->process();
				});
				return;
			}
		}
		base::take(_done)(std::move(_peers));
	}

private:
	const not_null<Main::Session*> _session;
	QByteArray _bytes;
	QDataStream _stream;
	Fn<void(base::flat_set<PeerId>)> _done;
	base::flat_set<PeerId> _peers;
};

template <typename Range>
void mergeRange(std::vector<Range> &stored, Range range) {
	stored.push_back(range);
	ranges::sort(stored, {}, &Range::from);
	auto merged = std::vector<Range>();
	for (const auto part : stored) {
		if (!merged.empty() && part.from <= merged.back().till + 1) {
			merged.back().till = std::max(merged.back().till, part.till);
		} else {
			merged.push_back(part);
		}
	}
	stored = std::move(merged);
}

void collectForwardedPeers(
		base::flat_set<PeerId> &peers,
		const MTPDmessageFwdHeader &header) {
	for (const auto peer : {
			header.vfrom_id(),
			header.vsaved_from_peer(),
			header.vsaved_from_id() }) {
		if (peer) {
			peers.emplace(peerFromMTP(*peer));
		}
	}
}

void collectMessagePeers(
		base::flat_set<PeerId> &peers,
		const MTPMessage &message) {
	message.match([](const MTPDmessageEmpty &) {
	}, [&](const auto &data) {
		if (const auto from = data.vfrom_id()) {
			peers.emplace(peerFromMTP(*from));
		}
		if constexpr (std::is_same_v<std::decay_t<decltype(data)>, MTPDmessage>) {
			if (const auto bot = data.vvia_bot_id()) {
				peers.emplace(peerFromUser(UserId(bot->v)));
			}
			if (const auto forwarded = data.vfwd_from()) {
				collectForwardedPeers(peers, forwarded->data());
			}
		}
	});
}

[[nodiscard]] MTPmessages_Messages makeSlice(
		const QVector<MTPMessage> &messages,
		const QVector<MTPForumTopic> &topics,
		int count) {
	return MTP_messages_messagesSlice(
		MTP_flags(0), MTP_int(count), MTPint(), MTPint(), MTPSearchPostsFlood(),
		MTP_vector<MTPMessage>(messages), MTP_vector<MTPForumTopic>(topics),
		MTP_vector<MTPChat>(), MTP_vector<MTPUser>());
}

} // namespace

#ifdef _DEBUG
ConversationCache::DebugHistoryInfo ConversationCache::debugHistoryInfo(
		HistoryCacheKey key) const {
	auto result = DebugHistoryInfo{ .key = key };
	const auto found = _histories.find(key);
	if (found != end(_histories)) {
		const auto &entry = found->second;
		result.loaded = entry.loaded;
		result.dirty = entry.dirty;
		result.bottomFresh = entry.bottomFresh;
		result.total = entry.count;
		result.cachedMessages = entry.messages.size();
		if (!entry.messages.empty()) {
			result.firstId = entry.messages.begin()->first;
			result.lastId = entry.messages.rbegin()->first;
		}
		for (const auto range : entry.ranges) {
			const auto first = entry.messages.lower_bound(range.from);
			const auto last = entry.messages.upper_bound(range.till);
			result.ranges.push_back({ range.from, range.till,
				int(std::distance(first, last)) });
		}
	}
	if (const auto dialog = _dialogs.find(key.peer); dialog != end(_dialogs)) {
		result.dialogTop = MsgId(dialog->second.c_dialog().vtop_message().v);
	}
	if (const auto history = _session->data().historyLoaded(key.peer)) {
		if (const auto item = history->lastServerMessage()) {
			result.currentTop = item->id;
		}
	}
	if (const auto preview = _previewMessages.find(key.peer);
		preview != end(_previewMessages)) {
		result.previewId = preview->second;
	}
	return result;
}

void ConversationCache::setDebugHistoryPeer(PeerId peer) {
	_debugHistoryPeer = peer;
	_debugHistorySequence = 0;
	_debugHistoryEvents.clear();
}

void ConversationCache::inspectHistory(
		HistoryCacheKey key,
		Fn<void(DebugHistoryState)> done) {
	withIndex([=] {
		loadHistory(key, [=](HistoryEntry &) {
			auto events = std::vector<DebugHistoryEvent>();
			for (const auto &event : _debugHistoryEvents) {
				if (event.query.key == key) {
					events.push_back(event);
				}
			}
			done({ debugHistoryInfo(key), _debugHistoryPeer, std::move(events) });
		});
	});
}

void ConversationCache::traceHistory(
		const char *stage,
		const HistoryCacheQuery &query,
		const MTPmessages_Messages *response,
		const CachedHistorySlice *cached,
		int deleted) {
	if (!_debugHistoryPeer || query.key.peer != _debugHistoryPeer) {
		return;
	}
	auto event = DebugHistoryEvent{
		.sequence = ++_debugHistorySequence,
		.stage = stage,
		.query = query,
		.info = debugHistoryInfo(query.key),
		.deleted = deleted,
	};
	if (const auto data = cached ? &cached->messages : response) {
		data->match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			event.returnedMessages = data.vmessages().v.size();
			for (const auto &message : data.vmessages().v) {
				const auto id = IdFromMessage(message);
				if (!event.returnedFirst || id < event.returnedFirst) {
					event.returnedFirst = id;
				}
				accumulate_max(event.returnedLast, id);
			}
		});
	}
	if (cached) {
		event.atTop = cached->atTop;
		event.atBottom = cached->atBottom;
	}
	// 只保留当前账号指定会话的最近 120 条诊断，不记录正文或媒体内容。
	if (_debugHistoryEvents.size() == 120) {
		_debugHistoryEvents.erase(_debugHistoryEvents.begin());
	}
	LOG(("Conversation cache: %1 peer=%2 offset=%3 add=%4 limit=%5 returned=%6 cached=%7 deleted=%8")
		.arg(stage).arg(query.key.peer.value).arg(query.offsetId.bare)
		.arg(query.addOffset).arg(query.limit).arg(event.returnedMessages)
		.arg(event.info.cachedMessages).arg(deleted));
	_debugHistoryEvents.push_back(std::move(event));
}
#endif

Storage::Cache::Key ConversationCache::storageKey(HistoryCacheKey key) {
	return {
		SerializePeerId(key.peer),
		key.sublistPeer
			? (SerializePeerId(key.sublistPeer) | (uint64(1) << 63))
			: uint64(key.topicRootId.bare),
	};
}

bool ConversationCache::cacheable(const MTPMessage &message) {
	if (!IsServerMsgId(IdFromMessage(message))) {
		return false;
	}
	return message.match([](const MTPDmessageEmpty &) {
		return false;
	}, [&](const auto &data) {
		if (const auto ttl = data.vttl_period()) {
			if (data.vdate().v + TimeId(ttl->v) <= base::unixtime::now()) {
				return false;
			}
		}
		if constexpr (std::is_same_v<std::decay_t<decltype(data)>, MTPDmessage>) {
			if (const auto media = data.vmedia()) {
				const auto ephemeral = media->match([](const MTPDmessageMediaPhoto &data) {
					return bool(data.vttl_seconds());
				}, [](const MTPDmessageMediaDocument &data) {
					return bool(data.vttl_seconds());
				}, [](const auto &) { return false; });
				if (ephemeral) {
					return false;
				}
			}
		}
		return true;
	});
}

void ConversationCache::loadHistory(
		HistoryCacheKey key,
		Fn<void(HistoryEntry&)> done,
		Fn<void()> cancelled) {
	auto &entry = _histories[key];
	touchHistory(entry);
	if (entry.loaded) {
		done(entry);
		return;
	}
	entry.pending.push_back({ std::move(done), std::move(cancelled) });
	if (entry.pending.size() > 1) {
		return;
	}
	entry.generation = ++_historyGeneration;
	++_historyDiskLoads;
	const auto generation = entry.generation;
	struct LoadedHistory {
		HistoryEntry entry;
		QByteArray peers;
	};
	const auto userId = _session->userId();
	const auto loaded = onMain<LoadedHistory>(_session, [=](LoadedHistory result) {
		const auto found = _histories.find(key);
		if (found == _histories.end() || found->second.generation != generation) {
			return;
		}
		auto peers = std::move(result.peers);
		auto finish = [=, result = std::move(result)](
				base::flat_set<PeerId> peers) mutable {
			const auto found = _histories.find(key);
			if (found == end(_histories) || found->second.generation != generation) {
				return;
			}
			auto &entry = found->second;
			entry.messages = std::move(result.entry.messages);
			entry.pages = std::move(result.entry.pages);
			entry.peerPages = std::move(result.entry.peerPages);
			entry.ranges = std::move(result.entry.ranges);
			entry.topics = std::move(result.entry.topics);
			entry.count = result.entry.count;
			entry.peers = std::move(peers);
			entry.loaded = true;
			touchHistory(entry);
			// 先移除加载期间已删除的消息，元数据和先排队的读取不能恢复它们。
			const auto deleted = base::take(entry.pendingDeletedIds);
			deleteMessagesFromEntry(key, entry, deleted);
			restoreHistoryMetadata(key, entry);
#ifdef _DEBUG
			traceHistory("loaded", { .key = key });
#endif
			for (auto &callback : base::take(entry.pending)) {
				callback.done(entry);
				deleteMessagesFromEntry(key, entry, deleted);
			}
		};
		std::make_shared<PeerRestorer>(
			_session, std::move(peers), std::move(finish))->process();
	});
	_database.with([target = storageKey(key), userId, loaded](Database &db) {
		auto data = CacheStorage::readHistory(db, target);
		crl::async([userId, loaded, data = std::move(data)] {
			auto result = LoadedHistory();
			if (!unpackHistory(data, userId, result.entry, result.peers)) {
				result = LoadedHistory();
			}
			loaded(std::move(result));
		});
	});
}

bool ConversationCache::unpackHistory(
		const CacheStorage::History &data,
		UserId userId,
		HistoryEntry &entry,
		QByteArray &peers) {
	auto stream = QDataStream(data.metadata);
	if (!readHeader(stream, userId)) {
		return false;
	}
	auto payload = QByteArray();
	auto rangeCount = qint32();
	stream >> peers >> payload >> rangeCount;
	for (auto i = 0; i < rangeCount && !stream.atEnd(); ++i) {
		auto from = qint64();
		auto till = qint64();
		stream >> from >> till;
		entry.ranges.push_back({ MsgId(from), MsgId(till) });
	}
	if (stream.status() != QDataStream::Ok || !stream.atEnd()
		|| rangeCount != entry.ranges.size()) {
		return false;
	}
	const auto parsed = decode<MTPmessages_Messages>(payload);
	if (!parsed || parsed->type() != mtpc_messages_messagesSlice) {
		return false;
	}
	const auto &slice = parsed->c_messages_messagesSlice();
	entry.count = slice.vcount().v;
	entry.topics = slice.vtopics().v;
	const auto append = [&](const QVector<MTPMessage> &messages) {
		auto complete = true;
		for (const auto &message : messages) {
			if (cacheable(message)) {
				entry.messages.emplace(IdFromMessage(message), message);
			} else {
				complete = false;
			}
		}
		return complete;
	};
	// 旧记录内嵌消息与资料，首次修改时再分块。
	append(slice.vmessages().v);
	for (const auto &page : data.pages) {
		if (page.till & CacheStorage::kPeerPage) {
			peers += page.bytes;
			entry.peerPages.emplace(PeerId(page.till & ~CacheStorage::kPeerPage), page.id);
			continue;
		}
		const auto messages = decode<MTPvector<MTPMessage>>(page.bytes);
		if (!messages) {
			return false;
		}
		// 下次保存时丢弃读取期间已经过期的消息。
		const auto complete = append(messages->v);
		entry.pages.emplace(MsgId(page.till), complete ? page.id : 0);
	}
	return true;
}

void ConversationCache::restoreHistoryMetadata(
		HistoryCacheKey key,
		const HistoryEntry &entry) {
	auto &owner = _session->data();
	const auto peer = owner.peer(key.peer);
	if (const auto forum = peer->forum()) {
		auto missing = QVector<MTPForumTopic>();
		for (const auto &topic : entry.topics) {
			if (topic.type() != mtpc_forumTopic) {
				continue;
			}
			const auto &data = topic.c_forumTopic();
			if (forum->topicFor(data.vid().v)) {
				continue;
			}
			const auto message = entry.messages.find(data.vtop_message().v);
			if (message != end(entry.messages)) {
				owner.addNewMessage(message->second, {}, NewMessageType::Existing);
			}
			missing.push_back(topic);
		}
		peer->processTopics(MTP_vector<MTPForumTopic>(missing));
	}
	if (key.sublistPeer && !entry.messages.empty()) {
		const auto saved = peer->isSelf() ? &owner.savedMessages() : peer->monoforum();
		if (saved && !saved->sublistLoaded(owner.peer(key.sublistPeer))) {
			if (const auto item = owner.addNewMessage(
					entry.messages.rbegin()->second, {}, NewMessageType::Existing)) {
				saved->sublist(owner.peer(key.sublistPeer))->applyMaybeLast(item);
			}
		}
	}
}

void ConversationCache::getHistory(
		const HistoryCacheQuery &query,
		Fn<void(std::optional<CachedHistorySlice>)> done) {
	// 即使数据已在内存中，也等调用方保存请求编号后再回调。
	crl::on_main(_session, [=] {
		if (!_enabled || _storageClearing) {
			done(std::nullopt);
			return;
		}
		withIndex([=] {
			loadHistory(query.key, [=](HistoryEntry &entry) {
#ifdef _DEBUG
				traceHistory("read-before", query);
#endif
				auto result = slice(query, entry);
				result ? ++_hits : ++_misses;
#ifdef _DEBUG
				traceHistory(result ? "read-hit" : "read-miss", query,
					nullptr, result ? &*result : nullptr);
#endif
				done(std::move(result));
			}, [=] { done(std::nullopt); });
		});
	});
}

void ConversationCache::restoreMessage(PeerId peer, MsgId id, Fn<void(bool)> done) {
	crl::on_main(_session, [=] {
		if (!_enabled || _storageClearing) {
			done(false);
			return;
		}
		withIndex([=] {
			const auto known = _nonChannelPeers.find(id);
			const auto target = peer ? peer
				: known != end(_nonChannelPeers) ? known->second : PeerId();
			if (const auto last = _lastMessages.find(target);
				last != end(_lastMessages) && IdFromMessage(last->second) == id
				&& cacheable(last->second)) {
				const auto restored = _session->data().addNewMessage(
					last->second, {}, NewMessageType::Existing) != nullptr;
				_messageDataHits += int(restored);
				done(restored);
				return;
			}
			auto keys = std::vector<HistoryCacheKey>();
			for (const auto key : _historyKeys) {
				if (key.peer == target) {
					keys.push_back(key);
				}
			}
			restoreMessageFromHistories(std::move(keys), id, std::move(done));
		});
	});
}

void ConversationCache::restoreMessageFromHistories(
		std::vector<HistoryCacheKey> keys,
		MsgId id,
		Fn<void(bool)> done) {
	if (keys.empty()) {
		done(false);
		return;
	}
	const auto key = keys.back();
	keys.pop_back();
	loadHistory(key, [=](HistoryEntry &entry) {
		const auto i = entry.messages.find(id);
		if (i != end(entry.messages) && cacheable(i->second)) {
			const auto restored = _session->data().addNewMessage(
				i->second, {}, NewMessageType::Existing) != nullptr;
			_messageDataHits += int(restored);
			done(restored);
			return;
		}
		restoreMessageFromHistories(std::move(keys), id, std::move(done));
	}, [=] { done(false); });
}

std::optional<CachedHistorySlice> ConversationCache::latestPreview(
		const HistoryCacheQuery &query,
		const HistoryEntry &entry) {
	if (query.key.topicRootId || query.key.sublistPeer
		|| (query.offsetId && !query.allowNearest)) {
		return std::nullopt;
	}
	const auto latest = _lastMessages.find(query.key.peer);
	if (latest == end(_lastMessages) || !cacheable(latest->second)) {
		return std::nullopt;
	}
	const auto id = IdFromMessage(latest->second);
	if (!query.latest && query.offsetId && query.offsetId < id) {
		return std::nullopt;
	}
	const auto history = _session->data().historyLoaded(query.key.peer);
	const auto item = history ? history->lastServerMessage() : nullptr;
	const auto dialog = _dialogs.find(query.key.peer);
	const auto lastId = item ? item->id
		: dialog != end(_dialogs) ? MsgId(dialog->second.c_dialog().vtop_message().v)
		: MsgId();
	if (id != lastId) {
		return std::nullopt;
	}
	if (!entry.messages.contains(id)) {
		_previewMessages[query.key.peer] = id;
	}
	// 列表摘要只能证明最新一条，不能当作已缓存完整历史。
	return CachedHistorySlice{
		.messages = makeSlice({ latest->second }, {}, std::max(entry.count, 2)),
		.atTop = false,
		.atBottom = true,
	};
}

std::optional<CachedHistorySlice> ConversationCache::slice(
		const HistoryCacheQuery &query,
		HistoryEntry &entry) {
	for (auto i = begin(entry.messages); i != end(entry.messages);) {
		if (!cacheable(i->second)) {
			entry.markChanged(i->first);
			i = entry.messages.erase(i);
			scheduleSave();
		} else {
			++i;
		}
	}
	// 旧缓存的末尾范围不能证明目标消息不存在，精确定位缺少目标时等待网络。
	if (!query.latest && !query.allowNearest && query.offsetId
		&& query.addOffset < 0 && query.addOffset > -query.limit
		&& !entry.messages.contains(query.offsetId)) {
		return std::nullopt;
	}
	if (!query.key.topicRootId && !query.key.sublistPeer
		&& !entry.ranges.empty() && !entry.messages.empty()
		&& entry.ranges.back().till == ServerMaxMsgId) {
		const auto latest = _lastMessages.find(query.key.peer);
		const auto cachedLast = entry.messages.rbegin()->first;
		const auto history = _session->data().historyLoaded(query.key.peer);
		const auto item = history ? history->lastServerMessage() : nullptr;
		const auto latestId = item ? item->id
			: latest != end(_lastMessages) ? IdFromMessage(latest->second) : MsgId();
		if (latestId > cachedLast) {
			entry.ranges.back().till = cachedLast;
			entry.bottomFresh = false;
			entry.dirty = true;
			scheduleSave();
		}
	}
	const auto anchor = query.latest || !query.offsetId
		? ServerMaxMsgId
		: query.addOffset == 0 ? query.offsetId - 1 : query.offsetId;
	auto range = ranges::find_if(entry.ranges, [&](Range range) {
		return range.from <= anchor && range.till >= anchor;
	});
	if (range == end(entry.ranges)) {
		if (const auto preview = latestPreview(query, entry)) {
			return preview;
		}
		if (query.allowNearest && !entry.ranges.empty()) {
			range = end(entry.ranges) - 1;
		} else {
			return std::nullopt;
		}
	}
	auto available = QVector<MTPMessage>();
	for (const auto &[id, message] : ranges::views::reverse(entry.messages)) {
		if (id >= range->from && id <= range->till) {
			available.push_back(message);
		}
	}
	auto offset = 0;
	if (query.offsetId && !query.latest) {
		while (offset < available.size()
			&& IdFromMessage(available[offset]) >= query.offsetId) {
			++offset;
		}
	}
	auto start = query.latest ? 0
		: std::clamp(offset + query.addOffset, 0, int(available.size()));
	auto count = std::min(query.limit, int(available.size()) - start);
	if (!query.latest && query.offsetId && query.addOffset <= -query.limit) {
		count = std::min(query.limit, offset);
		start = offset - count;
		if (!count && range->till != ServerMaxMsgId) {
			return std::nullopt;
		}
	} else if (!count && range->from != 0) {
		return latestPreview(query, entry);
	}
	const auto atTop = range->from == 0 && start + count == available.size();
	const auto atBottom = range->till == ServerMaxMsgId && !start;
	if (!count && (!query.offsetId || query.allowNearest) && !(atTop && atBottom)) {
		return latestPreview(query, entry);
	}
	return CachedHistorySlice{
		.messages = makeSlice(available.mid(start, count), {},
			atTop && atBottom ? count
				: std::max(entry.count, count + int(!atTop) + int(!atBottom))),
		.atTop = atTop,
		.atBottom = atBottom,
	};
}

rpl::producer<HistoryCacheKey> ConversationCache::historyRefreshes() const {
	return _historyRefreshes.events();
}

void ConversationCache::putHistory(
		const HistoryCacheQuery &query,
		const MTPmessages_Messages &messages,
		bool refreshVisible) {
	if (!_enabled || _storageClearing
		|| messages.type() == mtpc_messages_messagesNotModified) {
		return;
	}
	messages.match([](const MTPDmessages_messagesNotModified &) {
	}, [&](const auto &data) {
		for (const auto &message : data.vmessages().v) {
			rememberWidgetPeer(message);
		}
	});
	loadHistory(query.key, [=](HistoryEntry &entry) {
#ifdef _DEBUG
		traceHistory("write-before", query, &messages);
#endif
		auto &owner = _session->data();
		const auto previousCount = entry.count;
		const auto previousRanges = entry.ranges;
		const auto previousTopics = entry.topics.isEmpty()
			? QByteArray()
			: encode(MTP_vector<MTPForumTopic>(entry.topics));
		auto entryChanged = false;
		auto response = QVector<MTPMessage>();
		messages.match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			owner.processUsers(data.vusers());
			owner.processChats(data.vchats());
			owner.peer(query.key.peer)->processTopics(data.vtopics());
			response = data.vmessages().v;
			entry.topics = data.vtopics().v;
			if constexpr (std::is_same_v<std::decay_t<decltype(data)>, MTPDmessages_messages>) {
				entry.count = response.size();
			} else {
				entry.count = data.vcount().v;
			}
			for (const auto &user : data.vusers().v) {
				user.match([&](const auto &user) {
					entryChanged |= entry.rememberPeer(peerFromUser(UserId(user.vid())));
				});
			}
			for (const auto &chat : data.vchats().v) {
				chat.match([&](const MTPDchat &chat) {
					entryChanged |= entry.rememberPeer(peerFromChat(ChatId(chat.vid())));
				}, [&](const MTPDchatForbidden &chat) {
					entryChanged |= entry.rememberPeer(peerFromChat(ChatId(chat.vid())));
				}, [&](const MTPDchatEmpty &chat) {
					entryChanged |= entry.rememberPeer(peerFromChat(ChatId(chat.vid())));
				}, [&](const auto &channel) {
					entryChanged |= entry.rememberPeer(peerFromChannel(ChannelId(channel.vid())));
				});
			}
		});
		entryChanged |= entry.rememberPeer(query.key.peer);
		if (query.key.sublistPeer) {
			entryChanged |= entry.rememberPeer(query.key.sublistPeer);
		}
		auto received = base::flat_set<MsgId>();
		auto changed = QVector<MTPMessage>();
		auto range = Range{ ServerMaxMsgId, 0 };
		for (const auto &message : response) {
			const auto id = IdFromMessage(message);
			const auto previous = entry.messages.find(id);
			if (previous == end(entry.messages)
				|| encode(previous->second) != encode(message)) {
				changed.push_back(message);
				if (cacheable(message)) {
					entry.markChanged(id);
				}
			}
			received.emplace(id);
			range.from = std::min(range.from, id);
			range.till = std::max(range.till, id);
		}
		const auto responseLast = range.till;
		if (!query.offsetId) {
			range.till = ServerMaxMsgId;
			if (response.isEmpty()) {
				range.from = 0;
			}
		} else if (!query.addOffset) {
			range.till = std::max(range.till, query.offsetId - 1);
			if (response.size() < query.limit) {
				range.from = 0;
			}
		} else if (query.addOffset <= -query.limit) {
			range.from = std::min(range.from, query.offsetId);
			if (response.size() < query.limit) {
				range.till = ServerMaxMsgId;
			}
		}
		if (response.size() == entry.count) {
			range = { 0, ServerMaxMsgId };
		}
		const auto deleteTill = std::min(range.till, query.deleteTill);
		const auto ordinary = !query.key.topicRootId && !query.key.sublistPeer;
		const auto history = owner.history(query.key.peer);
		const auto currentLast = history->lastServerMessage();
		if (ordinary && (query.latest || !query.offsetId) && currentLast
			&& currentLast->id > responseLast && currentLast->id > query.deleteTill) {
			range.till = responseLast;
			entry.count = std::max(entry.count, previousCount);
		}
		if (range.till == ServerMaxMsgId) {
			entry.bottomFresh = true;
		}
		const auto previousLast = entry.messages.empty() ? MsgId() : entry.messages.rbegin()->first;
		auto deleted = QVector<MTPint>();
		auto replacePreviewTop = false;
		for (auto i = begin(entry.messages); i != end(entry.messages);) {
			if (i->first >= range.from && i->first <= deleteTill
				&& !received.contains(i->first)) {
				deleted.push_back(MTP_int(i->first));
				entry.markChanged(i->first);
				i = entry.messages.erase(i);
			} else {
				++i;
			}
		}
		if (refreshVisible && (!changed.empty() || !deleted.empty())) {
			_historyRefreshes.fire_copy(query.key);
		}
		if (const auto preview = _previewMessages.find(query.key.peer);
			ordinary && preview != end(_previewMessages)) {
			if (received.contains(preview->second)) {
				_previewMessages.erase(preview);
			} else if (preview->second >= range.from && preview->second <= deleteTill) {
				history->messages().removeOne(preview->second);
				replacePreviewTop = currentLast && currentLast->id == preview->second;
				if (replacePreviewTop) {
					history->applyDialogTopMessage(MsgId());
				}
				if (const auto last = _lastMessages.find(query.key.peer);
					last != end(_lastMessages) && IdFromMessage(last->second) == preview->second) {
					_lastMessages.erase(last);
					scheduleDialogsSave();
				}
				_previewMessages.erase(preview);
			}
		}
		for (const auto &message : response) {
			if (cacheable(message)) {
				entry.messages[IdFromMessage(message)] = message;
			}
		}
		if (range.from <= range.till) {
			mergeRange(entry.ranges, range);
		}
		const auto topics = entry.topics.isEmpty()
			? QByteArray()
			: encode(MTP_vector<MTPForumTopic>(entry.topics));
		if (entryChanged || entry.count != previousCount
			|| entry.ranges != previousRanges || topics != previousTopics) {
			entry.dirty = true;
		}
		if (_historyKeys.emplace(query.key).second) {
			_indexDirty = true;
		}
		if (!peerIsChannel(query.key.peer)) {
			for (const auto &[id, message] : entry.messages) {
				if (rememberNonChannelPeer(_nonChannelPeers, id, query.key.peer)) {
					_indexDirty = true;
				}
			}
		}
		trimHistory(query.key, entry);
#ifdef _DEBUG
		traceHistory("write-after", query, &messages, nullptr, deleted.size());
#endif
		if (entry.dirty || _indexDirty) {
			scheduleSave();
		}
		if (replacePreviewTop) {
			owner.processMessages(response, NewMessageType::Existing);
			history->applyDialogTopMessage(responseLast);
		}
		if (!refreshVisible) {
			return;
		}
		if (!deleted.empty()) {
			owner.processMessagesDeleted(query.key.peer, deleted);
		}
		const auto previousMin = history->minMsgId();
		const auto previousMax = history->maxMsgId();
		owner.processMessages(response, NewMessageType::Existing);
		for (const auto &message : changed) {
			owner.updateEditedMessage(message);
		}
		if (!ordinary && range.from <= previousLast && range.till >= previousLast) {
			for (const auto &message : response) {
				if (const auto item = owner.message(query.key.peer, IdFromMessage(message))) {
					_session->changes().messageUpdated(item, Data::MessageUpdate::Flag::NewMaybeAdded);
				}
			}
		}
		if (ordinary && !history->isEmpty()) {
			// 重叠区间保留原视图，只把两端缺少的消息接入列表。
			auto older = QVector<MTPMessage>();
			auto newer = QVector<MTPMessage>();
			const auto prepend = range.from <= previousMin && range.till >= previousMin;
			const auto append = range.from <= previousMax && range.till >= previousMax
				&& history->loadedAtBottom();
			for (const auto &message : response) {
				const auto id = IdFromMessage(message);
				if (prepend && id < previousMin) {
					older.push_back(message);
				} else if (append && id > previousMax) {
					newer.push_back(message);
				}
			}
			if (!older.empty()) {
				history->addOlderSlice(older);
			}
			if (!newer.empty()) {
				history->addNewerSlice(newer);
			}
			history->addMiddleSlice(response);
			if (range.from > previousMax) {
				history->setNotLoadedAtBottom();
			}
			owner.sendHistoryChangeNotifications();
		}
	});
}

void ConversationCache::trimHistory(HistoryCacheKey key, HistoryEntry &entry) {
	constexpr auto kMaxMessageBytes = 8 * 1024 * 1024;
	auto bytes = int64();
	for (const auto &[id, message] : entry.messages) {
		bytes += tl::count_length(message);
	}
	if (entry.messages.size() <= kMaxHistoryMessages && bytes <= kMaxMessageBytes) {
		return;
	}
	const auto sharedIndex = ranges::any_of(_historyKeys, [&](HistoryCacheKey other) {
		return other.peer == key.peer && other != key;
	});
	while (entry.messages.size() > kMaxHistoryMessages || bytes > kMaxMessageBytes) {
		bytes -= tl::count_length(entry.messages.begin()->second);
		if (!peerIsChannel(key.peer) && !sharedIndex) {
			_nonChannelPeers.remove(entry.messages.begin()->first);
		}
		entry.markChanged(entry.messages.begin()->first);
		entry.messages.erase(entry.messages.begin());
	}
	if (entry.messages.empty()) {
		entry.ranges.clear();
		return;
	}
	const auto first = entry.messages.begin()->first;
	entry.ranges.erase(ranges::remove_if(entry.ranges, [&](Range &range) {
		range.from = std::max(range.from, first);
		return range.from > range.till;
	}), entry.ranges.end());
}

void ConversationCache::HistoryEntry::markChanged(MsgId id) {
	dirty = true;
	invalidatePage(pages, id, ServerMaxMsgId);
}

bool ConversationCache::HistoryEntry::rememberPeer(PeerId peer) {
	if (peers.emplace(peer).second) {
		invalidatePage(peerPages, peer, kLastPeer);
		return true;
	}
	return false;
}

CacheStorage::History ConversationCache::HistoryEntry::pack(UserId userId) {
	auto result = CacheStorage::History();
	auto stream = QDataStream(&result.metadata, QIODevice::WriteOnly);
	writeHeader(stream, userId);
	stream << QByteArray() << encode(makeSlice({}, topics, count))
		<< qint32(ranges.size());
	for (const auto range : ranges) {
		stream << qint64(range.from.bare) << qint64(range.till.bare);
	}

	auto senders = base::flat_set<PeerId>();
	if (pages.empty() && !messages.empty()) {
		pages.emplace(ServerMaxMsgId, 0);
	}
	// 只对脏块重新分段。裁掉头部消息时，后续块的边界保持不变。
	auto previous = MsgId();
	for (const auto &[till, id] : pages) {
		const auto from = std::exchange(previous, till);
		if (id) {
			result.pages.push_back({ uint64(till.bare), id });
			continue;
		}
		auto block = QVector<MTPMessage>();
		auto bytes = int64();
		const auto last = messages.upper_bound(till);
		for (auto i = messages.upper_bound(from); i != last; ++i) {
			collectMessagePeers(senders, i->second);
			block.push_back(i->second);
			bytes += tl::count_length(i->second);
			if (bytes < kPageBytes && std::next(i) != last) {
				continue;
			}
			// 满块用实际末条编号封口，后续追加直接开新块。
			const auto upper = (bytes >= kPageBytes) ? i->first : till;
			result.pages.push_back({ uint64(upper.bare), newPageId(),
				encode(MTP_vector<MTPMessage>(std::move(block))) });
			block.clear();
			bytes = 0;
		}
	}
	pages.clear();
	for (const auto &page : result.pages) {
		pages.emplace(MsgId(page.till), page.id);
	}
	for (const auto peer : senders) {
		rememberPeer(peer);
	}
	return result;
}

void ConversationCache::packPeers(
		HistoryEntry &entry,
		CacheStorage::History &data) const {
	if (entry.peerPages.empty() && !entry.peers.empty()) {
		entry.peerPages.emplace(kLastPeer, 0);
	}
	auto previous = PeerId();
	auto stored = std::map<PeerId, uint64>();
	for (const auto &[till, id] : entry.peerPages) {
		const auto from = std::exchange(previous, till);
		if (id) {
			data.pages.push_back({ CacheStorage::kPeerPage | till.value, id });
			stored.emplace(till, id);
			continue;
		}
		auto i = entry.peers.upper_bound(from);
		const auto last = entry.peers.upper_bound(till);
		while (i != last) {
			auto bytes = QByteArray();
			auto stream = QDataStream(&bytes, QIODevice::WriteOnly);
			stream.setVersion(QDataStream::Qt_5_1);
			do {
				const auto peer = _session->data().peerLoaded(*i++);
				if (peer) {
					Serialize::writePeer(stream, peer);
				}
			} while (i != last && bytes.size() < kPageBytes);
			if (bytes.isEmpty()) {
				continue;
			}
			const auto upper = (bytes.size() >= kPageBytes) ? *std::prev(i) : till;
			const auto token = newPageId();
			data.pages.push_back({ CacheStorage::kPeerPage | upper.value,
				token, std::move(bytes) });
			stored.emplace(upper, token);
		}
	}
	entry.peerPages = std::move(stored);
}

void ConversationCache::saveHistories() {
	for (auto &[key, entry] : _histories) {
		if (!entry.loaded || !entry.dirty) {
			continue;
		}
		entry.dirty = false;
		auto data = entry.pack(_session->userId());
		packPeers(entry, data);
		const auto generation = entry.generation;
		++entry.pendingWrites;
		const auto saved = onMain<WriteResult>(_session, [=](WriteResult result) {
			const auto i = _histories.find(key);
			if (i == end(_histories) || i->second.generation != generation) {
				return;
			}
			--i->second.pendingWrites;
			if (result != WriteResult::Saved) {
				i->second.pages.clear();
				i->second.peerPages.clear();
				i->second.dirty = true;
				if (result == WriteResult::MissingPage) {
					// 内存驻留期间旧块可能被磁盘限额淘汰，下一轮重建完整缓存。
					scheduleSave();
				}
				LOG(("Conversation cache: could not save history."));
			}
		});
		_database.with([
			target = storageKey(key),
			data = std::move(data),
			saved
		](Database &db) mutable {
			saved(CacheStorage::writeHistory(db, target, std::move(data)));
		});
	}
}

void ConversationCache::messageReceived(
		const MTPMessage &message,
		NewMessageType type) {
	if (type == NewMessageType::Unread && _preloading
		&& _preloading->key.peer == PeerFromMessage(message)) {
		cancelPreload();
		_preloadTimer.callOnce(250);
	}
	if (!_enabled || _restoring || !cacheable(message)) {
		return;
	}
	rememberWidgetPeer(message);
	const auto id = FullMsgId(PeerFromMessage(message), IdFromMessage(message));
	if (_pendingConfirmedMessages.remove(id)) {
		type = NewMessageType::Unread;
	}
	const auto peer = PeerFromMessage(message);
	if (type == NewMessageType::Last || type == NewMessageType::Unread) {
		const auto i = _lastMessages.find(peer);
		if (i == end(_lastMessages) || IdFromMessage(i->second) <= IdFromMessage(message)) {
			_lastMessages[peer] = message;
			if (!peerIsChannel(peer)) {
				withIndex([=] {
					if (rememberNonChannelPeer(_nonChannelPeers, IdFromMessage(message), peer)) {
						_indexDirty = true;
						scheduleSave();
					}
				});
			}
			scheduleDialogsSave();
		}
	}
	if (type == NewMessageType::Unread) {
		if (message.type() == mtpc_messageService) {
			serviceMessageReceived(message.c_messageService());
		}
		applyMessage(message, true);
#ifdef _DEBUG
		traceHistory("new-message", { .key = { peer } });
#endif
	}
}

void ConversationCache::cacheConfirmedMessage(FullMsgId id) {
	if (!_enabled || _restoring || !_pendingConfirmedMessages.emplace(id).second) {
		return;
	}
	// 简短发送回执缺少完整消息资料，沿官方合并请求补取已确认消息。
	_session->api().requestMessageDataFromServer(_session->data().peer(id.peer), id.msg, [=] {
		_pendingConfirmedMessages.remove(id);
	});
}

void ConversationCache::messageEdited(const MTPMessage &message) {
	if (_preloading && _preloading->key.peer == PeerFromMessage(message)) {
		cancelPreload();
		_preloadTimer.callOnce(250);
	}
	if (!_enabled || _restoring) {
		return;
	}
	rememberWidgetPeer(message);
	const auto i = _lastMessages.find(PeerFromMessage(message));
	if (i != end(_lastMessages) && IdFromMessage(i->second) == IdFromMessage(message)) {
		i->second = message;
		scheduleDialogsSave();
	}
	applyMessage(message, false);
}

void ConversationCache::applyMessage(const MTPMessage &message, bool isNew) {
	withIndex([=] {
		const auto peer = PeerFromMessage(message);
		// 首条实时消息也要建立缓存，不能依赖先请求历史记录。
		if (isNew && _historyKeys.emplace(HistoryCacheKey{ peer }).second) {
			_indexDirty = true;
		}
		const auto keys = _historyKeys;
		for (const auto key : keys) {
			if (key.peer != peer) {
				continue;
			}
			loadHistory(key, [=](HistoryEntry &entry) {
				const auto id = IdFromMessage(message);
				if (isNew && !entry.bottomFresh && !entry.messages.empty()
					&& !entry.ranges.empty() && entry.ranges.back().till == ServerMaxMsgId
					&& id > entry.messages.rbegin()->first) {
					entry.ranges.back().till = entry.messages.rbegin()->first;
					entry.dirty = true;
					scheduleSave();
				}
				const auto ordinaryNew = isNew && !key.topicRootId && !key.sublistPeer;
				const auto existing = entry.messages.find(id);
				if (existing == end(entry.messages) && !ordinaryNew) {
					return;
				}
				if (cacheable(message)) {
					if (ordinaryNew && ranges::none_of(entry.ranges, [=](Range range) {
						return range.from <= id && id <= range.till;
					})) {
						// 新消息单独保存，旧尾部与新消息之间的空档仍需服务器确认。
						const auto newest = entry.messages.empty() || id > entry.messages.rbegin()->first;
						mergeRange(entry.ranges, Range{ id, newest ? ServerMaxMsgId : id });
						if (newest) {
							entry.bottomFresh = true;
						}
					} else if (existing != end(entry.messages)
						&& encode(existing->second) == encode(message)) {
						return;
					}
					entry.count += int(existing == end(entry.messages));
					entry.messages[id] = message;
					if (!peerIsChannel(peer)
						&& rememberNonChannelPeer(_nonChannelPeers, id, peer)) {
						_indexDirty = true;
					}
				} else if (!entry.messages.remove(id)) {
					return;
				}
				entry.markChanged(id);
				trimHistory(key, entry);
				scheduleSave();
			});
		}
	});
}

void ConversationCache::messagesDeleted(
		PeerId peer,
		const QVector<MTPint> &ids,
		Fn<void()> done) {
	if (ids.empty() || !_enabled || _restoring) {
		if (done) {
			done();
		}
		return;
	}
	if (_preloading && (!peer || _preloading->key.peer == peer)) {
		cancelPreload();
		_preloadTimer.callOnce(250);
	}
	const auto requestId = ++_deletionRequestId;
	_deletionCallbacks.emplace(requestId, std::move(done));
	const auto complete = [=] {
		if (auto callback = _deletionCallbacks.take(requestId); callback && *callback) {
			(*callback)();
		}
	};
	withIndex([=] {
		if (!_enabled || _restoring) {
			complete();
			return;
		}
		auto byPeer = base::flat_map<PeerId, QVector<MTPint>>();
		for (const auto id : ids) {
			const auto i = _nonChannelPeers.find(id.v);
			const auto target = peer ? peer : (i != end(_nonChannelPeers) ? i->second : PeerId());
			if (target) {
				byPeer[target].push_back(id);
			}
		}
		auto keys = _historyKeys;
		for (const auto &[key, entry] : _histories) {
			if (byPeer.contains(key.peer)) {
				keys.emplace(key);
			}
		}
		const auto clearPreviews = [=] {
			for (const auto &[target, messages] : byPeer) {
				if (const auto preview = _previewMessages.find(target);
					preview != end(_previewMessages)
					&& ranges::contains(messages, preview->second.bare, &MTPint::v)) {
					_previewMessages.erase(preview);
				}
				const auto last = _lastMessages.find(target);
				if (last != end(_lastMessages)
					&& ranges::contains(messages, IdFromMessage(last->second).bare, &MTPint::v)) {
					_lastMessages.erase(last);
					scheduleDialogsSave();
				}
			}
		};
		clearPreviews();
		const auto pending = std::make_shared<int>(1);
		const auto oneDone = [=] {
			if (!--*pending) {
				clearPreviews();
				complete();
			}
		};
		for (const auto &[target, messages] : byPeer) {
			for (const auto key : keys) {
				if (key.peer == target) {
					++*pending;
					deleteMessages(key, messages, oneDone);
				}
			}
		}
		oneDone();
	});
}

void ConversationCache::deleteMessages(
		HistoryCacheKey key,
		const QVector<MTPint> &ids,
		Fn<void()> done) {
	auto removed = base::flat_set<MsgId>();
	auto &entry = _histories[key];
	for (const auto id : ids) {
		removed.emplace(id.v);
		if (!entry.loaded) {
			entry.pendingDeletedIds.emplace(id.v);
		}
	}
	loadHistory(key, [=](HistoryEntry &entry) {
		deleteMessagesFromEntry(key, entry, removed);
		// 等本轮加载回调执行完，再由调用方清理可能重建的内存消息。
		crl::on_main(_session, done);
	}, done);
}

void ConversationCache::deleteMessagesFromEntry(
		HistoryCacheKey key,
		HistoryEntry &entry,
		const base::flat_set<MsgId> &ids) {
	if (ids.empty()) {
		return;
	}
	auto indexChanged = false;
	for (const auto id : ids) {
		if (entry.messages.remove(id)) {
			entry.count = std::max(0, entry.count - 1);
			entry.markChanged(id);
		}
		if (!peerIsChannel(key.peer) && _nonChannelPeers.remove(id)) {
			indexChanged = true;
		}
	}
	if (indexChanged) {
		_indexDirty = true;
	}
	if (entry.dirty || indexChanged) {
		scheduleSave();
	}
}

void ConversationCache::historyCleared(PeerId peer) {
	if (_preloading && _preloading->key.peer == peer) {
		cancelPreload();
		_preloadTimer.callOnce(250);
	}
	_previewMessages.remove(peer);
	if (!_enabled || _restoring) {
		return;
	}
	_lastMessages.remove(peer);
	scheduleDialogsSave();
	withIndex([=] {
		forgetWidgetPeer(peer);
		const auto keys = _historyKeys;
		for (const auto key : keys) {
			if (key.peer != peer) {
				continue;
			}
			// 保留正在等待的读取回调，清空其数据后再恢复正常请求流程。
			loadHistory(key, [=](HistoryEntry &entry) {
				entry.messages.clear();
				entry.pages.clear();
				entry.peers.clear();
				entry.peerPages.clear();
				entry.ranges.clear();
				entry.topics.clear();
				entry.count = 0;
				entry.dirty = false;
				entry.bottomFresh = false;
				_historyKeys.remove(key);
				_database.with([target = storageKey(key)](Database &db) {
					(void)CacheStorage::removeHistory(db, target);
				});
			});
		}
		for (auto i = begin(_nonChannelPeers); i != end(_nonChannelPeers);) {
			i = i->second == peer ? _nonChannelPeers.erase(i) : std::next(i);
		}
		_indexDirty = true;
		scheduleSave();
	});
}

} // namespace Extras

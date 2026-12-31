/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "api/api_read_metrics.h"
#include "base/timer.h"
#include "data/data_messages.h"
#include "mtproto/sender.h"

class ApiWrap;
class History;
class PeerData;

namespace Data {
struct SponsoredForNews;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Api {

inline constexpr auto kNewsFeedPerPage = 30;
inline constexpr auto kNewsFeedPerPageMax = 200;

enum class NewsFeedType : uchar {
	ForYou,
	Added,
};

struct NewsFeedPage {
	MessageIdsList ids;
	std::vector<int> ranks;
	std::optional<uint64> recommendationId;
	int interests = -1;
	int units = 0;
	bool advanced = false;
	bool refresh = false;
};

[[nodiscard]] bool NewsAvailable(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<bool> NewsAvailableValue(
	not_null<Main::Session*> session);
[[nodiscard]] bool UsesNewsSubscription(not_null<PeerData*> peer);
bool CloseNewsOnError(
	not_null<Main::Session*> session,
	const MTP::Error &error);

[[nodiscard]] bool NewsFeedBefore(
	const Data::MessagePosition &a,
	const Data::MessagePosition &b);

class NewsFeed final {
public:
	NewsFeed(
		not_null<Main::Session*> session,
		NewsFeedType type,
		const QString &query);

	void requestNext(int limit = kNewsFeedPerPage, bool refresh = false);
	void resumeAfterPrepend();
	void requestAds(Fn<void(Data::SponsoredForNews&&)> done);

	[[nodiscard]] bool newDue() const;
	[[nodiscard]] bool loading() const;
	[[nodiscard]] bool adsLoading() const;
	[[nodiscard]] bool full() const;
	[[nodiscard]] rpl::producer<NewsFeedPage> pages() const;

#ifdef _DEBUG
	[[nodiscard]] mtpRequestId adsRequestIdForDebug() const;
	void simulateAdsReplyForDebug(
		mtpRequestId id,
		const MTPmessages_SponsoredMessages &result,
		const Fn<void(Data::SponsoredForNews&&)> &done);
#endif // _DEBUG

private:
	void requestForYou(int limit, bool refresh);
	void applyAdsReply(
		mtpRequestId id,
		const MTPmessages_SponsoredMessages &result,
		const Fn<void(Data::SponsoredForNews&&)> &done);
	void applyAdded(const MTPfeed_FeedMessages &result, int revision);
	void applyPage(const MTPDfeed_feedMessages &data);
	void applyForYou(const MTPDfeed_forYouFeed &data, bool refresh);

	const not_null<Main::Session*> _session;
	const NewsFeedType _type;
	const QString _query;
	MTP::Sender _api;
	Data::MessagePosition _offset;
	base::flat_set<FullMsgId> _delivered;
	int64 _requestedAt = 0;
	mtpRequestId _requestId = 0;
	mtpRequestId _adsRequestId = 0;
	bool _full = false;
#ifdef _DEBUG
	int _debugPage = 0;
#endif // _DEBUG
	rpl::event_stream<NewsFeedPage> _pages;
	rpl::lifetime _lifetime;

};

class NewsReadMark final {
public:
	explicit NewsReadMark(not_null<ApiWrap*> api);

	[[nodiscard]] Data::MessagePosition issuedTill() const;
	[[nodiscard]] Data::MessagePosition readTill() const;
	[[nodiscard]] rpl::producer<Data::MessagePosition> readTillChanges() const;
	[[nodiscard]] rpl::producer<HistoryItemsList> existingPostsLoaded() const;

	void applyServerMark(const MTPFeedPosition &position);
	void apply(const MTPDupdateReadFeed &data);
	void read(
		Data::MessagePosition till,
		const base::flat_set<PeerId> &channels);
	void dropPending();
	void revokePending();
	void notifyExistingPostsLoaded(HistoryItemsList items);

#ifdef _DEBUG
	struct DebugState {
		bool pending = false;
		bool sending = false;
		bool retry = false;
		Data::MessagePosition readTill;
		Data::MessagePosition issuedTill;
	};
	[[nodiscard]] DebugState debugState() const;
#endif // _DEBUG

private:
	struct Read {
		Data::MessagePosition till;
		base::flat_set<PeerId> channels;
	};
	struct Unread {
		MsgId inboxTill = 0;
		std::optional<int> count;
		bool mark = false;

		friend inline bool operator==(const Unread&, const Unread&) = default;
	};
	using SentUnread = base::flat_map<PeerId, Unread>;

	[[nodiscard]] static Unread CurrentUnread(not_null<History*> history);
	[[nodiscard]] bool isReadGenerationCurrent(uint64 generation) const;

	void applyMark(Data::MessagePosition mark);
	void send();
	void sendDone(const MTPUpdates &result, uint64 generation);
	void requestConfirmation(Data::MessagePosition till, uint64 generation);
	void finishSent(Data::MessagePosition till, uint64 generation);
	void sendFail(uint64 generation, const MTP::Error *error = nullptr);
	void requestRefresh(
		const base::flat_set<PeerId> &channels,
		uint64 generation);
	void refreshDone(
		const SentUnread &sent,
		const MTPmessages_PeerDialogs &result,
		uint64 generation);
	void finishRefresh(mtpRequestId requestId, uint64 generation);

	const not_null<Main::Session*> _session;
	MTP::Sender _api;
	Data::MessagePosition _mark;
	Read _pending;
	Read _sent;
	uint64 _readGeneration = 0;
	mtpRequestId _requestId = 0;
	base::flat_set<mtpRequestId> _refreshRequests;
	base::Timer _retryTimer;
	crl::time _retryDelay = 0;
	rpl::event_stream<Data::MessagePosition> _readTillChanges;
	rpl::event_stream<HistoryItemsList> _existingPostsLoaded;
	rpl::lifetime _lifetime;

};

class NewsVisit final {
public:
	NewsVisit();

	void start(
		PeerId channel,
		uint64 recommendationId,
		int rank,
		base::flat_map<FullMsgId, int> opened);
	void channelEntered(not_null<PeerData*> peer);

	[[nodiscard]] std::optional<Recommendation> lookup(FullMsgId id) const;
	[[nodiscard]] rpl::producer<> changes() const;

private:
	struct Visit {
		PeerId channel;
		uint64 recommendationId = 0;
		int rank = 0;
		base::flat_map<FullMsgId, int> opened;
	};

	std::optional<Visit> _visit;
	crl::time _backgroundSince = 0;
	rpl::event_stream<> _changes;
	rpl::lifetime _lifetime;

};

} // namespace Api

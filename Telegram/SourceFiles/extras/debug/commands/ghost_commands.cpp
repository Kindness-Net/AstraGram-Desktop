#ifdef _DEBUG
#include "extras/debug/commands/commands_internal.h"

#include "api/api_feed_events.h"
#include "api/api_news_feed.h"
#include "api/api_read_metrics.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "data/data_peer.h"
#include "extras/debug/debug_login.h"
#include "extras/extras_settings.h"
#include "main/main_session.h"
#include "settings.h"

#include <rpl/event_stream.h>

#include <limits>
#include <map>

namespace ExtrasDebug::Commands {
namespace {

using json = nlohmann::json;

[[nodiscard]] Result GhostStatus(const QStringList &) {
	const auto session = ActiveSession();
	if (!session) {
		return Result::Err(u"no active session"_q);
	}
	const auto &account = ExtrasSettings::ghost(session);
	return Result::Ok(Compact(json{
		{ "userId", session->userId().bare },
		{ "enabled", account.isGhostModeActive() },
		{ "sendWithoutSound", account.shouldSendWithoutSound() },
		{ "scheduledMessages", account.isUseScheduledMessages() },
		{ "account", json(account) },
	}));
}

enum class FeedEventCommand {
	State,
	Add,
	Timed,
	Finish,
	Hold,
	HoldRating,
	Release,
	Drop,
	Flush,
};

struct FeedEventTimer final : base::has_weak_ptr {
	explicit FeedEventTimer(not_null<Main::Session*> session)
	: session(base::make_weak(session)) {
	}

	base::weak_ptr<Main::Session> session;
	rpl::event_stream<std::optional<crl::time>> duration;
	crl::time started = 0;
	bool pending = false;
};

base::weak_ptr<FeedEventTimer> FeedTimer;

[[nodiscard]] not_null<FeedEventTimer*> feedEventTimer(
		not_null<Main::Session*> session) {
	auto timer = FeedTimer.get();
	if (timer && timer->session.get() != session) {
		timer->duration = {};
		timer->pending = false;
		timer = nullptr;
	}
	if (!timer) {
		// 事件流由会话持有，跨会话时释放旧流，只保留当前样本的弱引用。
		timer = session->lifetime().make_state<FeedEventTimer>(session);
		FeedTimer = base::make_weak(timer);
	}
	return timer;
}

[[nodiscard]] json feedEventState(
		not_null<Main::Session*> session,
		const QString &action,
		uint64 holdId = 0) {
	const auto state = session->api().feedEvents().debugState();
	const auto timer = FeedTimer.get();
	return {
		{ "action", action.toStdString() },
		{ "userId", session->userId().bare },
		{ "sendReadMessages", ExtrasSettings::ghost(session).sendReadMessages() },
		{ "pending", state.pending },
		{ "ratings", state.ratings },
		{ "held", state.held },
		{ "timed", state.timed },
		{ "savedPending", state.savedPending },
		{ "savedRatings", state.savedRatings },
		{ "savedHeld", state.savedHeld },
		{ "sending", state.sending },
		{ "holdId", holdId },
		{ "durationPending", timer
			&& timer->session.get() == session
			&& timer->pending },
	};
}

Result ghostFeedEvents(const QStringList &args) {
	static const auto commands = std::map<QString, FeedEventCommand>{
		{ u"state"_q, FeedEventCommand::State },
		{ u"add"_q, FeedEventCommand::Add },
		{ u"timed"_q, FeedEventCommand::Timed },
		{ u"finish"_q, FeedEventCommand::Finish },
		{ u"hold"_q, FeedEventCommand::Hold },
		{ u"hold-rating"_q, FeedEventCommand::HoldRating },
		{ u"release"_q, FeedEventCommand::Release },
		{ u"drop"_q, FeedEventCommand::Drop },
		{ u"flush"_q, FeedEventCommand::Flush },
	};
	const auto action = args.empty() ? u"state"_q : args.front();
	const auto i = commands.find(action);
	if (i == commands.end()) {
		return Result::Err(u"usage: ghost.feed-events [state|add|timed|finish|hold|hold-rating|release <id>|drop <id>|flush]"_q);
	}
	const auto command = i->second;
	const auto needsId = command == FeedEventCommand::Release
		|| command == FeedEventCommand::Drop;
	if ((needsId && args.size() != 2) || (!needsId && args.size() > 1)) {
		return Result::Err(u"release and drop require a hold id; other actions do not accept one"_q);
	}
	auto holdId = uint64(0);
	if (needsId) {
		auto ok = false;
		holdId = args[1].toULongLong(&ok);
		if (!ok || !holdId) {
			return Result::Err(u"hold id must be a positive unsigned 64-bit integer"_q);
		}
	}
	const auto session = ActiveSession();
	if (!session) {
		return Result::Err(u"no active session"_q);
	}
	if (command == FeedEventCommand::State) {
		return Result::Ok(Compact(feedEventState(session, action)));
	}
	if (!cDebugProfile() || !isSimulationSession(session) || !cDebugOffline()) {
		return Result::Err(u"an isolated offline simulation profile is required"_q);
	}
	const auto peer = simulationPeer(session, u"channel"_q);
	if (!peer || !peer->isChannel()) {
		return Result::Err(u"the channel simulation scene is required"_q);
	}
	const auto rating = (command == FeedEventCommand::HoldRating);
	const auto event = Api::FeedEvent{
		.peer = peer,
		.msgId = MsgId(command == FeedEventCommand::Timed ? 2 : 1),
		.action = rating ? Api::FeedAction::LikePost : Api::FeedAction::OpenMedia,
		.kind = rating ? Api::FeedEventKind::None : Api::FeedEventKind::Photo,
		.tag = { .surface = Api::EventSurface::Channel },
	};
	auto &events = session->api().feedEvents();
	const auto timer = feedEventTimer(session);
	auto durationMs = std::optional<crl::time>();
	auto quitPrevent = std::optional<bool>();
	switch (command) {
	case FeedEventCommand::Add:
		events.add(event);
		break;
	case FeedEventCommand::Timed:
		if (timer->pending) {
			return Result::Err(u"finish the previous timed event first"_q);
		}
		timer->pending = true;
		timer->started = crl::now();
		events.addTimed(event, timer->duration.events());
		break;
	case FeedEventCommand::Finish:
		if (!timer->pending) {
			return Result::Err(u"start a timed event in the current session first"_q);
		}
		durationMs = crl::now() - timer->started;
		timer->pending = false;
		timer->duration.fire_copy(durationMs);
		break;
	case FeedEventCommand::Hold:
	case FeedEventCommand::HoldRating:
		holdId = events.hold(event);
		break;
	case FeedEventCommand::Release:
		events.release(holdId);
		break;
	case FeedEventCommand::Drop:
		events.drop(holdId);
		break;
	case FeedEventCommand::Flush:
		quitPrevent = events.isQuitPrevent();
		break;
	case FeedEventCommand::State:
		Unexpected("State in ghostFeedEvents.");
	}
	auto result = feedEventState(session, action, holdId);
	if (durationMs) {
		result["durationMs"] = *durationMs;
	}
	if (quitPrevent.has_value()) {
		result["quitPrevent"] = *quitPrevent;
	}
	return Result::Ok(Compact(result));
}

[[nodiscard]] json newsReadPosition(const Data::MessagePosition &position) {
	return {
		{ "peer", position.fullId.peer.value },
		{ "msg", position.fullId.msg.bare },
		{ "date", position.date },
	};
}

[[nodiscard]] json newsReadState(
		not_null<Main::Session*> session,
		const QString &action) {
	const auto state = session->api().newsReadMark().debugState();
	return {
		{ "action", action.toStdString() },
		{ "userId", session->userId().bare },
		{ "sendReadMessages", ExtrasSettings::ghost(session).sendReadMessages() },
		{ "pending", state.pending },
		{ "sending", state.sending },
		{ "retry", state.retry },
		{ "readTill", newsReadPosition(state.readTill) },
		{ "issuedTill", newsReadPosition(state.issuedTill) },
	};
}

Result ghostNewsRead(const QStringList &args) {
	const auto action = args.empty() ? u"state"_q : args.front();
	if ((action != u"state" && action != u"read")
		|| (action == u"state" && args.size() > 1)
		|| (action == u"read" && args.size() > 3)) {
		return Result::Err(u"usage: ghost.news-read [state|read [messageId [date]]]"_q);
	}
	const auto session = ActiveSession();
	if (!session) {
		return Result::Err(u"no active session"_q);
	}
	if (action == u"state") {
		return Result::Ok(Compact(newsReadState(session, action)));
	}
	if (!cDebugProfile() || !isSimulationSession(session) || !cDebugOffline()) {
		return Result::Err(u"an isolated offline simulation profile is required"_q);
	}
	const auto peer = simulationPeer(session, u"channel"_q);
	if (!peer || !peer->isChannel()) {
		return Result::Err(u"the channel simulation scene is required"_q);
	}
	auto messageId = int32(1);
	if (args.size() >= 2) {
		auto ok = false;
		messageId = args[1].toInt(&ok);
		if (!ok || messageId <= 0) {
			return Result::Err(u"messageId must be a positive 32-bit integer"_q);
		}
	}
	auto date = base::unixtime::now();
	if (args.size() == 3) {
		auto ok = false;
		date = args[2].toInt(&ok);
		if (!ok || date <= 0) {
			return Result::Err(u"date must be a positive Unix timestamp in 32-bit seconds"_q);
		}
	}
	const auto position = Data::MessagePosition{
		.fullId = FullMsgId(peer->id, messageId),
		.date = date,
	};
	session->api().newsReadMark().read(position, { peer->id });
	auto result = newsReadState(session, action);
	result["requested"] = newsReadPosition(position);
	return Result::Ok(Compact(result));
}

[[nodiscard]] json readMetricsState(
		not_null<Main::Session*> session,
		const QString &action) {
	const auto state = session->api().readMetrics().debugState();
	return {
		{ "action", action.toStdString() },
		{ "userId", session->userId().bare },
		{ "sendReadMessages", ExtrasSettings::ghost(session).sendReadMessages() },
		{ "pending", state.pending },
		{ "inflight", state.inflight },
		{ "timer", state.timer },
		{ "ageTimer", state.ageTimer },
	};
}

Result ghostReadMetrics(const QStringList &args) {
	const auto action = args.empty() ? u"state"_q : args.front();
	if (args.size() > 1
		|| (action != u"state" && action != u"add" && action != u"flush")) {
		return Result::Err(u"usage: ghost.read-metrics [state|add|flush]"_q);
	}
	const auto session = ActiveSession();
	if (!session) {
		return Result::Err(u"no active session"_q);
	}
	if (action == u"state") {
		return Result::Ok(Compact(readMetricsState(session, action)));
	}
	if (!cDebugProfile() || !isSimulationSession(session) || !cDebugOffline()) {
		return Result::Err(u"an isolated offline simulation profile is required"_q);
	}
	const auto peer = simulationPeer(session, u"channel"_q);
	if (!peer || !peer->isChannel()) {
		return Result::Err(u"the channel simulation scene is required"_q);
	}
	auto &metrics = session->api().readMetrics();
	auto quitPrevent = std::optional<bool>();
	if (action == u"add") {
		metrics.add(peer, {
			.msgId = MsgId(1),
			.viewId = Api::NewRandomId(),
			.timeInViewMs = 1000,
			.activeTimeInViewMs = 1000,
			.heightToViewportRatioPermille = 1000,
			.seenRangeRatioPermille = 1000,
			.tag = { .surface = Api::EventSurface::Feed },
			.eventTime = base::unixtime::now(),
		});
	} else {
		quitPrevent = metrics.isQuitPrevent();
	}
	auto result = readMetricsState(session, action);
	if (quitPrevent.has_value()) {
		result["quitPrevent"] = *quitPrevent;
	}
	return Result::Ok(Compact(result));
}

Result accountSettings(const QStringList &args) {
	if (args.size() != 1 && args.size() != 3) {
		return Result::Err(u"usage: settings.account <userId> [ghost.enabled|streamer.enabled value]"_q);
	}
	auto ok = false;
	const auto id = args[0].toULongLong(&ok);
	if (!ok || !id) {
		return Result::Err(u"expected a positive account id"_q);
	}
	auto &ghost = ExtrasSettings::ghost(id);
	auto &streamer = ExtrasSettings::streamer(id);
	if (args.size() == 1) {
		return Result::Ok(Compact(json{
			{ "userId", id }, { "ghost", json(ghost) }, { "streamer", json(streamer) },
		}));
	}
	if ((args[1] != u"ghost.enabled" && args[1] != u"streamer.enabled")
		|| (args[2] != u"true" && args[2] != u"false")) {
		return Result::Err(u"expected ghost.enabled or streamer.enabled and a boolean"_q);
	}
	const auto enabled = args[2] == u"true";
	const auto job = beginJob("account-settings-save");
	ExtrasSettings::beginBatchUpdate();
	if (args[1] == u"ghost.enabled") {
		ghost.setGhostModeEnabled(enabled);
	} else {
		streamer.setEnabled(enabled);
	}
	ExtrasSettings::save();
	ExtrasSettings::endBatchUpdate([=](bool saved) {
		finishJob(job, saved, { { "saved", saved }, { "userId", id } });
	});
	return jobStarted(job);
}

} // namespace

const HandlerMap &GhostHandlers() {
	static const auto result = HandlerMap{
		{ u"ghost.status"_q, &GhostStatus },
		{ u"ghost.feed-events"_q, &ghostFeedEvents },
		{ u"ghost.news-read"_q, &ghostNewsRead },
		{ u"ghost.read-metrics"_q, &ghostReadMetrics },
		{ u"settings.account"_q, &accountSettings },
	};
	return result;
}

} // namespace ExtrasDebug::Commands
#endif // _DEBUG

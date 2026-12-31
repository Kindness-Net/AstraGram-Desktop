#ifdef _DEBUG
#include "extras/debug/simulation_news.h"

#include "api/api_news_interests.h"
#include "api/api_news_settings.h"
#include "apiwrap.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "dialogs/dialogs_news_section.h"
#include "extras/debug/commands/commands_internal.h"
#include "extras/debug/debug_login.h"
#include "extras/debug/simulation_media.h"
#include "main/main_session.h"
#include "settings.h"
#include "settings/sections/settings_news.h"
#include "window/window_separate_id.h"
#include "window/window_session_controller.h"

namespace ExtrasDebug {
namespace {

constexpr auto kPageSize = 12;
constexpr auto kPageCount = 2;
constexpr auto kPostId = 2'900'000;

base::weak_ptr<Main::Session> SampleSession;
bool EmptySample = false;

[[nodiscard]] not_null<ChannelData*> sampleChannel(
		not_null<Main::Session*> session,
		int index) {
	const auto channel = session->data().channel(ChannelId(880'751'000 + index));
	channel->setName(index
		? u"周末城市观察站 · 建筑、步行与街区故事"_q
		: u"山间通讯"_q, {});
	channel->setFlags(ChannelDataFlag::Broadcast);
	channel->setLoadedStatus(PeerData::LoadedStatus::Full);
	return channel;
}

} // namespace

bool newsSampleActive(not_null<Main::Session*> session) {
	return SampleSession.get() == session.get();
}

QVector<MTPMessage> newsSamplePosts(
		not_null<Main::Session*> session,
		int page,
		const QString &query,
		bool refresh) {
	auto result = QVector<MTPMessage>();
	if (EmptySample || page >= kPageCount) {
		return result;
	}
	if (refresh) {
		// 固定编号让重复刷新也走正式去重逻辑，不占用历史分页。
		for (auto i = 3; i > 0; --i) {
			const auto peer = sampleChannel(session, i % 2);
			result.push_back(Commands::simulationTextMessage(
				peer,
				peer->id,
				kPostId + kPageCount * kPageSize + i,
				u"离线样本 · 最新资讯 %1"_q.arg(i)));
		}
		return result;
	}
	for (auto i = 0; i != kPageSize; ++i) {
		const auto index = page * kPageSize + i;
		const auto peer = sampleChannel(session, index % 2);
		const auto id = kPostId + kPageCount * kPageSize - index;
		const auto text = (index % 2
			? u"离线样本 · 城市漫步 %1：跟着老街的路牌走，看看门廊、屋檐和散落在街角的日常。"_q
			: u"离线样本 · 山间来信 %1：雨后第一缕光穿过松林，山脊上还有薄雾。"_q).arg(index + 1);
		if (!query.isEmpty() && !text.contains(query, Qt::CaseInsensitive)) {
			continue;
		}
		result.push_back(i % 3 == 0
			? Commands::simulationMediaMessage(peer, peer->id, id, text,
				Commands::simulationMedia(session, Commands::SimulationMedia::Photo, id))
			: Commands::simulationTextMessage(peer, peer->id, id, text));
	}
	return result;
}

MTPmessages_SponsoredMessages newsSampleAds(
		not_null<Main::Session*> session,
		bool forYou) {
	if (EmptySample) {
		return MTP_messages_sponsoredMessagesEmpty();
	}
	const auto media = Commands::simulationMedia(
		session, Commands::SimulationMedia::Photo, kPostId - 1);
	using Flag = MTPDmessages_sponsoredMessages::Flag;
	const auto photo = media.c_messageMediaPhoto().vphoto();
	return MTP_messages_sponsoredMessages(
		MTP_flags(Flag::f_posts_between | Flag::f_first_after_posts),
		MTP_int(8), MTPint(), MTPint(), MTP_int(2),
		MTP_vector<MTPSponsoredMessage>({ MTP_sponsoredMessage(
			MTP_flags(photo ? MTPDsponsoredMessage::Flag::f_photo
				: MTPDsponsoredMessage::Flag()),
			MTP_bytes(forYou ? QByteArray("news-preview-for-you")
				: QByteArray("news-preview-added")),
			MTP_string("https://example.invalid/astragram-news-preview"),
			MTP_string(u"离线样本 · 自然观察周刊"_q),
			MTP_string(u"把有趣的观察记下来。这是一条用于检查头像和列表布局的模拟广告。"_q),
			MTP_vector<MTPMessageEntity>(), photo ? *photo : MTPPhoto(),
			MTPMessageMedia(), MTPPeerColor(), MTP_string("Open"),
			MTPstring(), MTPstring(), MTPint(), MTPint()) }),
		MTP_vector<MTPChat>(), MTP_vector<MTPUser>());
}

MTPFeedSettings newsSampleSettings(not_null<Main::Session*> session) {
	using Flag = MTPDfeedSettings::Flag;
	const auto &settings = session->api().newsSettings();
	auto flags = (settings.openAdded() ? Flag::f_open_added : Flag())
		| (settings.expandedView().value_or(false) ? Flag::f_expanded_view : Flag());
	auto ids = QVector<MTPint>();
	if (const auto &sources = settings.sources()) {
		if (sources->excludeArchive) {
			flags |= Flag::f_exclude_archive;
		}
		for (const auto id : sources->filterIds) {
			ids.push_back(MTP_int(id));
		}
	}
	auto to = MTPstring();
	auto skip = QVector<MTPstring>();
	if (const auto &forYou = settings.forYou()) {
		if (!forYou->translateTo.isEmpty()) {
			flags |= Flag::f_for_you_translate_to_lang;
			to = MTP_string(forYou->translateTo);
		}
		for (const auto &code : forYou->doNotTranslate) {
			skip.push_back(MTP_string(code));
		}
		if (!skip.isEmpty()) {
			flags |= Flag::f_for_you_do_not_translate_langs;
		}
	}
	return MTP_feedSettings(
		MTP_flags(flags),
		MTP_vector<MTPint>(std::move(ids)),
		std::move(to),
		MTP_vector<MTPstring>(std::move(skip)));
}

MTPfeed_InterestCategories newsSampleInterests(const base::flat_set<int> &selected) {
	const auto labels = std::array{
		u"摄影", u"城市与建筑", u"音乐", u"科技", u"设计", u"自然观察", u"旅行与户外",
	};
	const auto emojis = std::array{ u"📷", u"🏙", u"🎵", u"🔭", u"🎨", u"🌿", u"🥾" };
	auto categories = QVector<MTPfeed_InterestCategory>();
	for (auto i = 0; i != int(labels.size()); ++i) {
		categories.push_back(MTP_feed_interestCategory(
			MTP_flags(MTPDfeed_interestCategory::Flag::f_emoji),
			MTP_int(i + 1), MTP_string(QString::fromUtf16(labels[i])),
			MTP_string(QString::fromUtf16(emojis[i])), MTPlong()));
	}
	auto ids = QVector<MTPint>();
	for (const auto id : selected) {
		ids.push_back(MTP_int(id));
	}
	return MTP_feed_interestCategories(
		MTP_vector<MTPfeed_InterestCategory>(std::move(categories)),
		MTP_vector<MTPint>(std::move(ids)));
}

namespace Commands {

Result simulateNews(const QStringList &args) {
	const auto mode = args.empty() ? u"show"_q : args.front();
	if (args.size() > 1 || (mode != u"show"_q && mode != u"empty"_q
		&& mode != u"interests"_q && mode != u"refresh"_q
		&& mode != u"state"_q && mode != u"close"_q)) {
		return Result::Err(u"usage: simulation.news [show|empty|interests|refresh|state|close]"_q);
	}
	const auto session = ActiveSession();
	if (!cDebugProfile() || !cDebugOffline() || !session
		|| !isSimulationSession(session) || !session->tryResolveWindow()) {
		return Result::Err(u"an isolated offline simulation profile with a window is required"_q);
	}
	if (mode == u"close"_q || mode == u"show"_q || mode == u"empty"_q) {
		if (const auto section = Dialogs::FindNewsSection(session)) {
			const auto controller = section->controller();
			if (controller->windowId().type == Window::SeparateType::News) {
				Core::App().closeWindow(&controller->window());
			} else {
				controller->closeNews();
			}
		}
		SampleSession = (mode == u"close"_q)
			? base::weak_ptr<Main::Session>() : base::make_weak(session);
		EmptySample = (mode == u"empty"_q);
		if (EmptySample) {
			Dialogs::NewsSection::discardParkedListForDebug(session);
		}
		if (newsSampleActive(session)) {
			session->api().newsSettings().apply(newsSampleSettings(session));
			if (const auto window = session->tryResolveWindow()) {
				window->openNews();
			}
		}
	} else if (mode == u"refresh"_q) {
		const auto section = Dialogs::FindNewsSection(session);
		if (!newsSampleActive(session) || EmptySample || !section
			|| !section->refreshForDebug()) {
			return Result::Err(u"open the populated For You sample first"_q);
		}
	} else if (mode == u"interests"_q) {
		const auto section = Dialogs::FindNewsSection(session);
		if (!newsSampleActive(session) || !section) {
			return Result::Err(u"open the news sample first"_q);
		}
		section->controller()->showSettings(Settings::NewsId());
	}
	const auto &interests = session->api().newsInterests();
	return Result::Ok(Compact({
		{ "active", newsSampleActive(session) },
		{ "visible", Dialogs::FindNewsSection(session) != nullptr },
		{ "empty", EmptySample },
		{ "categories", interests.categories().size() },
		{ "selected", interests.selected().size() },
	}));
}

} // namespace Commands
} // namespace ExtrasDebug
#endif // _DEBUG

#ifdef _DEBUG
#include "extras/debug/simulation_upstream_controls.h"

#include "calls/ui/calls_device_menu.h"
#include "core/application.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "extras/debug/commands/commands_internal.h"
#include "extras/debug/debug_login.h"
#include "info/info_memento.h"
#include "info/profile/info_profile_bot_widget_page.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "settings.h"
#include "ui/controls/menu_volume_item.h"
#include "ui/widgets/popup_menu.h"
#include "webrtc/webrtc_device_common.h"
#include "window/window_session_controller.h"

namespace ExtrasDebug::Commands {
namespace {

[[nodiscard]] Main::Session *offlineSession() {
	const auto session = ActiveSession();
	return (cDebugProfile() && cDebugOffline() && session
		&& isSimulationSession(session) && session->tryResolveWindow())
		? session : nullptr;
}

constexpr auto kPreviewHtml = R"HTML(<!doctype html>
<html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<style>
body { margin:0; background:#edf1f8; color:#193052; font:16px system-ui; }
header { padding:90px 24px 26px; background:#cfddf8; }
main { padding:16px 24px; }
section { background:#fff; padding:16px; margin-bottom:12px; border-radius:14px; }
h1 { margin:0 0 8px; font-size:28px; } p { margin:4px 0; }
</style></head><body>
<header><h1>Weekend Atlas</h1><p>Offline bot profile preview</p></header>
<main><section><strong>City walks</strong><p>Explore architecture and neighborhood stories.</p></section>
<section><strong>Saved routes</strong><p>Three walks are ready to review.</p></section></main>
</body></html>)HTML";

} // namespace

Result simulateCallVolume(const QStringList &args) {
	const auto mode = args.empty() ? u"show"_q : args.front();
	if (args.size() > 1 || (mode != u"show"_q && mode != u"state"_q)) {
		return Result::Err(u"usage: simulation.call-volume [show|state]"_q);
	}
	const auto session = offlineSession();
	if (!session) {
		return Result::Err(u"an isolated offline simulation profile with a window is required"_q);
	}
	const auto parent = session->tryResolveWindow()->content();
	struct Sample { QPointer<Ui::PopupMenu> menu; float64 volume = .5; };
	static auto sample = Sample();
	if (mode == u"show"_q) {
		if (sample.menu) {
			sample.menu->hideMenu(true);
		}
		sample.volume = .5;
		const auto playback = Webrtc::DeviceType::Playback;
		auto menu = Calls::MakeDeviceSelectionMenu(
			parent,
			&Core::App().mediaDevices(),
			{ { playback, rpl::single(Webrtc::DeviceResolvedId{
				Webrtc::kDefaultDeviceId, playback, true }) } },
			[](Webrtc::DeviceType, QString) {});
		menu->addSeparator();
		Ui::AddVolumeAction(menu.get(), sample.volume, [](float64 value) {
			sample.volume = value;
		}, menu->st().menu);
		menu->setObjectName(u"simulation.callVolume"_q);
		sample.menu = menu.release();
		sample.menu->popup(parent->mapToGlobal(parent->rect().center()));
	}
	return Result::Ok(Compact({
		{ "visible", sample.menu && sample.menu->isVisible() },
		{ "volume", sample.volume },
	}));
}

Result simulateBotProfile(const QStringList &args) {
	const auto mode = args.empty() ? u"show"_q : args.front();
	if (args.size() > 1 || (mode != u"show"_q && mode != u"side"_q
		&& mode != u"warning"_q && mode != u"state"_q)) {
		return Result::Err(u"usage: simulation.bot-profile [show|side|warning|state]"_q);
	}
	const auto session = offlineSession();
	if (!session) {
		return Result::Err(u"an isolated offline simulation profile with a window is required"_q);
	}
	const auto window = session->tryResolveWindow();
	const auto parent = window->content();
	if (mode != u"state"_q) {
		const auto bot = session->data().user(UserId(880'751'020));
		bot->setName(u"Weekend Atlas"_q, {}, {}, u"preview_atlas_bot"_q);
		bot->setLoadedStatus(PeerData::LoadedStatus::Full);
		bot->setBotInfoVersion(1);
		bot->setFlags(UserDataFlag::MessageMoneyRestrictionsKnown
			| (mode == u"warning"_q ? UserDataFlag::UnofficialSecurityRisk : UserDataFlag()));
		bot->setAbout(u"Offline sample for previewing a bot profile."_q);
		bot->setBotProfileWidget(BotProfileWidget{
			.payload = qCompress(QByteArray(kPreviewHtml), 9).mid(4),
		});
		bot->fullUpdated();
		const auto params = Window::SectionShow(
			Window::SectionShow::Way::Forward, anim::type::instant);
		window->showSection(std::make_shared<Info::Memento>(bot),
			mode == u"side"_q ? params.withThirdColumn() : params);
	}
	const auto widgets = parent->window()->findChildren<QWidget*>(u"botProfileWidget"_q);
	const auto page = ranges::find_if(widgets, [](const QWidget *widget) {
		return widget->isVisible();
	});
	return Result::Ok(Compact({ { "visible", page != widgets.end() } }));
}

} // namespace ExtrasDebug::Commands
#endif // _DEBUG

/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/controls/history_view_compose_header.h"

#include "api/api_chat_participants.h"
#include "api/api_compose_with_ai.h"
#include "api/api_forward_reply.h"
#include "api/api_global_privacy.h"
#include "api/api_suggest_post.h"
#include "apiwrap.h"
#include "base/platform/base_platform_info.h"
#include "base/qt/qt_key_modifiers.h"
#include "extras/features/window_material/window_material.h"
#include "extras/ui/components/field_height_animation.h"
#include "extras/ui/components/floating_surface.h"
#include "extras/ui/controls/attach_menu.h"
#include "extras/ui/controls/attach_popup_menu.h"
#include "mainwidget.h"
#include "base/call_delayed.h"
#include "base/event_filter.h"
#include "base/options.h"
#include "base/qt_signal_producer.h"
#include "base/random.h"
#include "base/timer_rpl.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "boxes/compose_ai_box.h"
#include "boxes/edit_caption_box.h"
#include "boxes/message_video_edit.h"
#include "boxes/premium_preview_box.h"
#include "boxes/send_files_box.h"
#include "boxes/send_gif_with_caption_box.h"
#include "boxes/star_gift_box.h"
#include "calls/group/ui/calls_group_stars_coloring.h"
#include "calls/group/calls_group_stars_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "chat_helpers/emoji_pack_source.h"
#include "chat_helpers/emoji_suggestions_widget.h"
#include "chat_helpers/field_autocomplete.h"
#include "chat_helpers/message_field.h"
#include "chat_helpers/rich_paste_toast.h"
#include "chat_helpers/tabbed_panel.h"
#include "chat_helpers/tabbed_section.h"
#include "chat_helpers/tabbed_selector.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/core_settings.h"
#include "core/shortcuts.h"
#include "core/ui_integration.h"
#include "data/components/ephemeral_messages.h"
#include "data/notify/data_notify_settings.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/stickers/data_stickers.h"
#include "data/data_birthday.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_compose_stash.h"
#include "data/data_document.h"
#include "data/data_drafts.h"
#include "data/data_file_origin.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_group_call.h"
#include "data/data_message_reactions.h"
#include "data/data_peer_values.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_poll.h"
#include "data/data_premium_limits.h" // Data::PremiumLimits.
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/data_web_page.h"
#include "history/view/controls/history_view_agent_model_pill.h"
#include "history/view/controls/history_view_bot_menu_button.h"
#include "history/view/controls/history_view_bot_menu_hold.h"
#include "history/view/controls/history_view_characters_limit.h"
#include "history/view/controls/history_view_compose_ai_button.h"
#include "history/view/controls/history_view_compose_ai_rewrite.h"
#include "history/view/controls/history_view_compose_ai_tooltip.h"
#include "history/view/controls/history_view_compose_media_edit_manager.h"
#include "history/view/controls/history_view_compose_stash_hint.h"
#include "history/view/controls/history_view_draft_options.h"
#include "history/view/controls/history_view_forward_panel.h"
#include "history/view/controls/history_view_rich_draft_preview.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "history/view/controls/history_view_ttl_button.h"
#include "history/view/controls/history_view_voice_live_text.h"
#include "history/view/controls/history_view_voice_record_bar.h"
#include "history/view/controls/history_view_webpage_processor.h"
#include "history/view/history_view_reply.h"
#include "history/view/history_view_schedule_box.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "history/history_streamed_drafts.h"
#include "info/profile/info_profile_agent_connect_box.h"
#include "info/profile/info_profile_values.h"
#include "inline_bots/bot_attach_web_view.h"
#include "inline_bots/inline_bot_result.h"
#include "inline_bots/inline_results_widget.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/iv_rich_page.h"
#include "lang/lang_keys.h"
#include "main/session/send_as_peers.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwindow.h"
#include "media/audio/media_audio_capture.h"
#include "menu/menu_send.h"
#include "mtproto/mtproto_config.h"
#include "settings/sections/settings_premium.h"
#include "storage/storage_account.h"
#include "support/support_common.h"
#include "support/support_helper.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/choose_send_as.h"
#include "ui/controls/compose_ai_button_factory.h"
#include "ui/controls/emoji_button.h"
#include "ui/controls/send_as_button.h"
#include "ui/controls/send_button.h"
#include "ui/controls/silent_toggle.h"
#include "ui/effects/reaction_fly_animation.h"
#include "ui/effects/spoiler_mess.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_options.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/dropdown_menu.h"
#include "ui/click_handler.h"
#include "ui/color_int_conversion.h"
#include "ui/item_text_options.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/ui_utility.h"
#include "webrtc/webrtc_environment.h"
#include "window/window_adaptive.h"
#include "window/window_columns.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_calls.h"
#include "styles/style_chat.h"
#include "styles/style_menu_icons.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_credits.h"
#include "styles/style_iv.h"
#include "styles/style_layers.h"

// AyuGram includes
#include "data/data_ai_compose_tones.h"
#include "extras/extras_settings.h"


#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>

namespace HistoryView {
namespace {

// 自带圆角的专用样式自行决定外部布局。
[[nodiscard]] int ComposeOuterMargin(const style::ComposeControls &style) {
	return style.radius ? 0 : st::historyComposeCapsuleMargin;
}

// 胶囊布局里附件点击圆与发送圆同径同心，专用圆角样式沿用自身设置。
[[nodiscard]] const style::IconButton &AttachToggleStyle(
		not_null<Ui::RpWidget*> parent,
		const style::ComposeControls &style) {
	if (!ComposeOuterMargin(style)) {
		return style.attach;
	}
	return *parent->lifetime().make_state<style::IconButton>(
		Ui::SendCircleIconButtonStyle(style.attach, style.send));
}

[[nodiscard]] bool HasChatBackdrop(not_null<QWidget*> widget) {
	const auto surface = dynamic_cast<ExtrasUi::FloatingSurface*>(
		widget->graphicsEffect());
	return surface && surface->hasBackdrop();
}

// 有磨砂背景源时由表面绘制底色和描边，否则沿用 paintBackground 的卡片。
void ApplyComposeSurface(not_null<QWidget*> widget, int radius) {
	const auto backdrop = [=](QColor color) {
		return HasChatBackdrop(widget) ? color : QColor(Qt::transparent);
	};
	ExtrasUi::FloatingSurface::attach(widget.get(), {
		.radius = radius,
		.background = [=] {
			return backdrop(ExtrasUi::chatSurfaceBackground());
		},
		.border = [=] { return backdrop(ExtrasUi::chatSurfaceBorder()); },
		.borderWidth = st::lineWidth,
		.windowMaterial = true,
	});
}

constexpr auto kRefreshSlowmodeLabelTimeout = crl::time(200);
constexpr auto kMaxStarSendEffects = 4;
constexpr auto kMaxStarEffects = 4;
constexpr auto kStarEffectDuration = 2 * crl::time(1000);
constexpr auto kStarEffectRotationMax = 12;
constexpr auto kStarEffectScaleMin = 0.3;
constexpr auto kStarEffectScaleMax = 0.7;

constexpr auto kCommonModifiers = 0
	| Qt::ShiftModifier
	| Qt::MetaModifier
	| Qt::ControlModifier;

base::options::toggle MacCmdReplyImmediately({
	.id = Controls::kOptionMacCmdReplyImmediately,
	.name = "Mac: instant reply on Cmd + Up/Down",
	.description = "Reply to the previous or next message right away on "
		"Cmd + Up/Down, instead of first moving the text cursor to the start "
		"or end of the input field. Hold Shift to move the cursor as before.",
	.scope = base::options::macos,
});

using FileChosen = ComposeControls::FileChosen;
using PhotoChosen = ComposeControls::PhotoChosen;
using MessageToEdit = ComposeControls::MessageToEdit;
using VoiceToSend = ComposeControls::VoiceToSend;
using SendActionUpdate = ComposeControls::SendActionUpdate;
using SetHistoryArgs = ComposeControls::SetHistoryArgs;
using VoiceRecordBar = Controls::VoiceRecordBar;
using ForwardPanel = Controls::ForwardPanel;

#define SWITCH_BUTTON(button, show_v) \
	if (show_v) { \
		(button)->show(); \
	} else { \
		(button)->hide(); \
	}

} // namespace

namespace Controls {
const char kOptionMacCmdReplyImmediately[] = "mac-cmd-reply-immediately";
} // namespace Controls

const ChatHelpers::PauseReason kDefaultPanelsLevel
	= ChatHelpers::PauseReason::TabbedPanel;

struct ComposeControls::StarEffect {
	StarEffect(
		not_null<Ui::RpWidget*> canvas,
		SendStarButtonEffect effect);

	Ui::ReactionFlyAnimation around;
	Ui::PeerUserpicView userpic;
	QImage badge;
	not_null<PeerData*> from;
	crl::time start = 0;
	float64 shift = 0.;
	float64 progress = 0.;
	int stars = 0;
};

ComposeControls::StarEffect::StarEffect(
	not_null<Ui::RpWidget*> canvas,
	SendStarButtonEffect effect)
: around(
	&effect.from->owner().reactions(),
	Ui::ReactionFlyAnimationArgs{
		.id = Data::ReactionId::Paid(),
		.effectOnly = true,
	},
	[canvas] { canvas->update(); },
	st::reactionInlineImage)
, from(effect.from)
, start(crl::now())
, stars(effect.stars) {
	auto price = Ui::Text::String(
		st::whoReadDateStyle,
		Ui::Text::IconEmoji(
			&st::starIconEmojiSmall
		).append(Lang::FormatCountDecimal(stars)),
		kMarkupTextOptions);
	const auto padding = st::groupCallEffectPadding;
	const auto priceHeight = st::whoReadDateStyle.font->height;
	const auto priceTop = padding.top();
	const auto height = priceTop + priceHeight + padding.bottom();

	const auto userpicPadding = st::groupCallEffectUserpicPadding;
	const auto userpicSize = height
		- userpicPadding.top()
		- userpicPadding.bottom();

	const auto leftSkip = userpicPadding.left()
		+ userpicSize
		+ userpicPadding.right();
	const auto widthSkip = leftSkip + padding.right();

	const auto width = widthSkip + price.maxWidth();
	const auto priceLeft = leftSkip;

	const auto ratio = style::DevicePixelRatio();
	badge = QImage(
		QSize(width, height) * ratio,
		QImage::Format_ARGB32_Premultiplied);
	badge.fill(Qt::transparent);
	badge.setDevicePixelRatio(ratio);

	auto p = QPainter(&badge);
	auto hq = PainterHighQualityEnabler(p);
	const auto bg = Ui::ColorFromSerialized(StarsColoringForCount(
		from->session().appConfig().groupCallColorings(),
		stars).bgLight);
	p.setPen(Qt::NoPen);
	p.setBrush(bg);
	p.drawRoundedRect(0, 0, width, height, height / 2., height / 2.);
	from->paintUserpic(p, userpic, PaintUserpicContext{
		.position = QPoint(userpicPadding.left(), userpicPadding.top()),
		.size = userpicSize,
		.shape = Ui::PeerUserpicShape::Circle,
	});
	p.setPen(st::white);
	price.draw(p, {
		.position = QPoint(priceLeft, priceTop),
		.availableWidth = price.maxWidth(),
	});
	shift = base::RandomIndex(360) / 360.;
}

ComposeControls::ComposeControls(
	not_null<Ui::RpWidget*> parent,
	ComposeControlsDescriptor descriptor)
: _st(descriptor.stOverride
	? *descriptor.stOverride
	: st::defaultComposeControls)
, _features(descriptor.features)
, _parent(parent)
, _panelsParent(descriptor.panelsParent
	? descriptor.panelsParent
	: _parent.get())
, _show(std::move(descriptor.show))
, _session(&_show->session())
, _regularWindow(descriptor.regularWindow)
, _ownedSelector((_regularWindow && _features.commonTabbedPanel)
	? nullptr
	: std::make_unique<ChatHelpers::TabbedSelector>(
		_panelsParent,
		ChatHelpers::TabbedSelectorDescriptor{
			.show = _show,
			.st = _st.tabbed,
			.level = descriptor.panelsLevel,
			.mode = (_features.emojiOnlyPanel
				? ChatHelpers::TabbedSelector::Mode::EmojiOnly
				: ChatHelpers::TabbedSelector::Mode::Full),
			.features = _features,
		}))
, _selector((_regularWindow && _features.commonTabbedPanel)
	? _regularWindow->tabbedSelector()
	: not_null(_ownedSelector.get()))
, _mode(descriptor.mode)
, _wrap(std::make_unique<Ui::RpWidget>(_parent))
, _send(std::make_shared<Ui::SendButton>(_wrap.get(), _st.send))
, _aiButton(Ui::CreateChild<Controls::ComposeAiButton>(
	_wrap.get(),
	st::historyAiComposeButton))
, _sendAsFile(_features.attachments
	? Ui::CreateChild<Ui::IconButton>(
		_wrap.get(),
		st::historySendAsFileButton)
	: nullptr)
, _expand(Ui::CreateChild<Ui::IconButton>(
	_wrap.get(),
	st::historyExpandComposeButton))
, _discardRichDraft(Ui::CreateChild<Ui::IconButton>(
	_wrap.get(),
	st::historyDiscardRichDraftButton))
, _like(_features.likes
	? Ui::CreateChild<Ui::IconButton>(_wrap.get(), _st.like)
	: nullptr)
, _chosenStarsCount(_features.editMessageStars ? 0 : std::optional<int>())
, _attachToggle(_features.attachments
	? Ui::CreateChild<Ui::IconButton>(
		_wrap.get(),
		AttachToggleStyle(_wrap.get(), _st))
	: nullptr)
, _tabbedSelectorToggle(Ui::CreateChild<Ui::EmojiButton>(
	_wrap.get(),
	_st.emoji))
, _fieldCustomPlaceholder(std::move(descriptor.customPlaceholder))
, _field(
	Ui::CreateChild<Ui::InputField>(
		_wrap.get(),
		_st.field,
		Ui::InputField::Mode::MultiLine,
		tr::lng_message_ph()))
, _richDraftPreview(std::make_unique<Controls::RichDraftPreview>(
	_wrap.get(),
	_session,
	[=] { return _show->paused(Window::GifPauseReason::Any); },
	[=] {
		if (_regularWindow && _history && _sendActionFactory) {
			Iv::Editor::ShowComposeBox(
				_regularWindow,
				_history->peer,
				_sendActionFactory(),
				sendMenuDetails());
		}
	},
	[=] {
		updateControlsGeometry(_wrap->size());
	}))
, _aiRewrite(createAiRewrite())
, _header(std::make_unique<FieldHeader>(
	_wrap.get(),
	_show,
	[=] { return _field->isVisible() && HasSendText(_field); }))
, _voiceRecordBar(std::make_unique<VoiceRecordBar>(
	_wrap.get(),
	Controls::VoiceRecordBarDescriptor{
		.outerContainer = _parent,
		.show = _show,
		.send = _send,
		.customCancelText = descriptor.voiceCustomCancelText,
		.stOverride = &_st.record,
		.recorderHeight = _st.attach.height,
		.lockFromBottom = descriptor.voiceLockFromBottom,
	}))
, _sendMenuDetails(descriptor.sendMenuDetails)
, _currentSuggest(descriptor.currentSuggest)
, _processShortcut(std::move(descriptor.processShortcut))
, _moderateKeyActivateCallback(
	std::move(descriptor.moderateKeyActivateCallback))
, _unavailableEmojiPasted(std::move(descriptor.unavailableEmojiPasted))
, _gifCaptionRequested(std::move(descriptor.gifCaptionRequested))
, _saveDraftTimer([=] { saveDraft(); })
, _saveCloudDraftTimer([=] { saveCloudDraft(); }) {
	_field->setObjectName(u"messageInput"_q);
	_wrap->setObjectName(u"chatBar.compose"_q);
	_tabbedSelectorToggle->setObjectName(u"emojiButton"_q);
	if (_attachToggle) {
		_attachToggle->setObjectName(u"attachButton"_q);
	}
	if (ComposeOuterMargin(_st)) {
		// 磨砂底放在最下层子控件：Qt 以反色绘制光标，画进图形效果后不可见。
		_surface = Ui::CreateChild<Ui::RpWidget>(_wrap.get());
		_surface->setAttribute(Qt::WA_TransparentForMouseEvents);
		ApplyComposeSurface(_surface, MessageFieldCapsuleRadius());
		_surface->lower();
		_wrap->sizeValue() | rpl::on_next([=](QSize size) {
			_surface->setGeometry(QRect(QPoint(), size));
		}, _surface->lifetime());
	}
	rpl::combine(
		replyingToMessageValue(),
		replyingToMessageExternalValue()
	) | rpl::on_next([=] {
		updateFieldPlaceholder();
	}, _wrap->lifetime());
	if (descriptor.stickerOrEmojiChosen) {
		std::move(
			descriptor.stickerOrEmojiChosen
		) | rpl::start_to_stream(_stickerOrEmojiChosen, _wrap->lifetime());
	}
	if (descriptor.scheduledToggleValue) {
		std::move(
			descriptor.scheduledToggleValue
		) | rpl::on_next([=](bool hasScheduled) {
			if (!_scheduled && hasScheduled) {
				_scheduled = base::make_unique_q<Ui::IconButton>(
					_wrap.get(),
					st::historyScheduledToggle);
				_scheduled->show();
				_scheduled->clicks(
				) | rpl::filter(
					rpl::mappers::_1 == Qt::LeftButton
				) | rpl::to_empty | rpl::start_to_stream(
					_showScheduledRequests,
					_scheduled->lifetime());
				orderControls(); // Raise drag areas to the top.
				updateControlsVisibility();
				updateControlsGeometry(_wrap->size());
			} else if (_scheduled && !hasScheduled) {
				_scheduled = nullptr;
			}
		}, _wrap->lifetime());
	}
	if (descriptor.suggestPostToggleShown) {
		std::move(
			descriptor.suggestPostToggleShown
		) | rpl::on_next([=](bool has) {
			if (!_toggleSuggestPost && has) {
				_toggleSuggestPost = base::make_unique_q<Ui::IconButton>(
					_wrap.get(),
					st::historySuggestPostToggle);
				_toggleSuggestPost->setVisible(!_suggestPostActive);
				_toggleSuggestPost->clicks(
				) | rpl::filter(
					rpl::mappers::_1 == Qt::LeftButton
				) | rpl::to_empty | rpl::start_to_stream(
					_suggestPostToggleClicks,
					_toggleSuggestPost->lifetime());
				orderControls();
				updateControlsVisibility();
				updateControlsGeometry(_wrap->size());
			} else if (_toggleSuggestPost && !has) {
				_toggleSuggestPost = nullptr;
				updateControlsGeometry(_wrap->size());
			}
		}, _wrap->lifetime());
	}
	if (descriptor.suggestPostToggleActive) {
		std::move(
			descriptor.suggestPostToggleActive
		) | rpl::on_next([=](bool active) {
			_suggestPostActive = active;
			if (_toggleSuggestPost) {
				_toggleSuggestPost->setVisible(!_suggestPostActive);
				updateControlsGeometry(_wrap->size());
			}
		}, _wrap->lifetime());
	}
	if (descriptor.botKeyboardShownToggleShown) {
		std::move(
			descriptor.botKeyboardShownToggleShown
		) | rpl::on_next([=](bool has) {
			if (!_botKeyboardShow && has) {
				_botKeyboardShow = base::make_unique_q<Ui::IconButton>(
					_wrap.get(),
					st::historyBotKeyboardShow);
				_botKeyboardShow->setAccessibleName(
					tr::lng_bot_keyboard_show(tr::now));
				_botKeyboardShow->show();
				_botKeyboardShow->clicks(
				) | rpl::filter(
					rpl::mappers::_1 == Qt::LeftButton
				) | rpl::to_empty | rpl::start_to_stream(
					_botKeyboardToggleClicks,
					_botKeyboardShow->lifetime());
				orderControls();
				updateControlsVisibility();
				updateControlsGeometry(_wrap->size());
			} else if (_botKeyboardShow && !has) {
				_botKeyboardShow = nullptr;
				updateControlsGeometry(_wrap->size());
			}
		}, _wrap->lifetime());
	}
	if (descriptor.botKeyboardHideToggleShown) {
		std::move(
			descriptor.botKeyboardHideToggleShown
		) | rpl::on_next([=](bool has) {
			if (!_botKeyboardHide && has) {
				_botKeyboardHide = base::make_unique_q<Ui::IconButton>(
					_wrap.get(),
					st::historyBotKeyboardHide);
				_botKeyboardHide->setAccessibleName(
					tr::lng_bot_keyboard_hide(tr::now));
				_botKeyboardHide->show();
				_botKeyboardHide->clicks(
				) | rpl::filter(
					rpl::mappers::_1 == Qt::LeftButton
				) | rpl::to_empty | rpl::start_to_stream(
					_botKeyboardToggleClicks,
					_botKeyboardHide->lifetime());
				_tabbedSelectorToggle->hide();
				orderControls();
				updateControlsVisibility();
				updateControlsGeometry(_wrap->size());
			} else if (_botKeyboardHide && !has) {
				_botKeyboardHide = nullptr;
				_tabbedSelectorToggle->show();
				updateControlsGeometry(_wrap->size());
			}
		}, _wrap->lifetime());
	}
	init();

	if (descriptor.agentChat) {
		const auto connect = [=] {
			const auto bot = _history ? _history->peer->asUser() : nullptr;
			if (!bot || !_regularWindow || _agentConnectBox) {
				return;
			}
			auto box = Box(Info::Profile::AgentConnectBox, _regularWindow, bot);
			_agentConnectBox = box.data();
			_regularWindow->show(std::move(box));
		};
		std::move(
			descriptor.agentChat
		) | rpl::on_next([=](const Controls::AgentChatState &state) {
			if (Controls::ApplyAgentChatState(
					_agentPill,
					_wrap.get(),
					_field,
					_show,
					connect,
					state,
					[=](int min) { _fieldHeight->setMinHeight(min); })) {
				orderControls();
			}
			updateHeight();
			updateControlsGeometry(_wrap->size());
		}, _wrap->lifetime());
	}

	session().data().botCommandsChanges(
	) | rpl::filter([=](not_null<PeerData*> peer) {
		return _history && (_history->peer == peer);
	}) | rpl::on_next([=] {
		if (refreshBotMenuButton()) {
			updateControlsVisibility();
			updateControlsGeometry(_wrap->size());
		}
	}, _sessionLifetime);
}

rpl::producer<> ComposeControls::showScheduledRequests() const {
	return _showScheduledRequests.events();
}

rpl::producer<> ComposeControls::suggestPostToggleClicks() const {
	return _suggestPostToggleClicks.events();
}

rpl::producer<> ComposeControls::botKeyboardToggleClicks() const {
	return _botKeyboardToggleClicks.events();
}

ComposeControls::~ComposeControls() {
	const auto binding = draftBinding();
	if (_draftWriter.writes(binding)) {
		saveFieldToHistoryLocalDraft();
	}
	const auto released = _draftWriter.ownedThread(binding);
	unregisterDraftSources();
	if (released) {
		session().changes().entryUpdated(
			released,
			Data::EntryUpdate::Flag::DraftReleased);
	}
	setTabbedPanel(nullptr);
	if (const auto menu = base::take(_attachBotsMenu)) {
		menu->hideMenu(true);
	}
	session().api().request(_inlineBotResolveRequestId).cancel();
}

Main::Session &ComposeControls::session() const {
	return _show->session();
}

void ComposeControls::updateTopicRootId(MsgId topicRootId) {
	cancelAiRewriteIfMoved(topicRootId, _currentDialogsEntryState);
	const auto wrote = _draftWriter.writes(draftBinding());
	untrackThreadFieldVisibility();
	unregisterDraftSources();
	_topicRootId = topicRootId;
	_header->updateTopicRootId(_topicRootId);
	trackThreadFieldVisibility();
	registerDraftSource();
	if (wrote && _draftWriter.take(draftBinding(), true)) {
		registerDraftSource();
	}
	updateFieldVisibility();
	updateSendButtonType();
	updateFieldPlaceholder();
}

void ComposeControls::updateShortcutId(BusinessShortcutId shortcutId) {
	unregisterDraftSources();
	_shortcutId = shortcutId;
	registerDraftSource();
	updateExpandButtonVisibility();
}

void ComposeControls::setHistory(SetHistoryArgs &&args) {
	_showSlowmodeError = std::move(args.showSlowmodeError);
	_showScheduleSendError = std::move(args.showScheduleSendError);
	_sendActionFactory = std::move(args.sendActionFactory);
	_sendWithText = std::move(args.sendWithText);
	_slowmodeSecondsLeft = rpl::single(0)
		| rpl::then(std::move(args.slowmodeSecondsLeft));
	_sendDisabledBySlowmode = rpl::single(false)
		| rpl::then(std::move(args.sendDisabledBySlowmode));
	_liked = args.liked ? std::move(args.liked) : rpl::single(false);
	_writeRestriction = rpl::single(Controls::WriteRestriction())
		| rpl::then(std::move(args.writeRestriction));
	_canSendTexts = args.canSendTexts
		? std::move(args.canSendTexts)
		: rpl::single(true);
	_minStarsCount = args.minStarsCount
		? std::move(args.minStarsCount)
		: rpl::single(0);
	const auto history = *args.history;
	if (_history == history) {
		return;
	}
	const auto user = _history ? _history->peer->asUser() : nullptr;
	if (user
		&& (user->flags() & UserDataFlag::VoiceMessagesForbidden)
		&& _voiceRecordBar->isActive()) {
		_voiceRecordBar->dismiss();
	}
	_aiRewrite->setPeer(nullptr);
	untrackThreadFieldVisibility();
	unregisterDraftSources();
	_draftHeldByRecording = Data::DraftKey::None();
	_draftHeldWithoutField = Data::DraftKey::None();
	_history = history;
	if (history && history->peer->isSecretChat()) {
		_field->setMarkdownReplacesEnabled(false);
		_field->setTagMimeProcessor([](QStringView) { return QString(); });
	}
	_fieldDisabled = nullptr;
	_topicRootId = args.topicRootId;
	_monoforumPeerId = args.monoforumPeerId;
	_historyLifetime.destroy();
	_header->setHistory(args);
	trackThreadFieldVisibility();
	registerDraftSource();
	_selector->setCurrentPeer(history ? history->peer.get() : nullptr);
	initFieldAutocomplete();
	initWebpageProcess();
	initWriteRestriction();
	initForwardProcess();
	refreshBotMenuButton();
	updateLikeShown();
	updateMessagesTTLShown();
	refreshSendGiftToggle();
	updateControlsGeometry(_wrap->size());
	updateControlsVisibility();
	updateFieldPlaceholder();
	updateAttachBotsMenu();

	_sendAs = nullptr;
	_silent = nullptr;
	if (!_history) {
		return;
	}
	const auto peer = _history->peer;
	initSendAsButton(peer, args.videoStream);
	if (peer->isChat() && peer->asChat()->noParticipantInfo()) {
		session().api().requestFullPeer(peer);
	} else if (const auto channel = peer->asMegagroup()) {
		if (channel->mgInfo->botStatus == Data::BotStatus::Unknown) {
			session().api().chatParticipants().requestBots(channel);
		}
	} else if (hasSilentBroadcastToggle()) {
		_silent = std::make_unique<Ui::SilentToggle>(
			_wrap.get(),
			peer->asChannel());
	}
	if (!peer->isSecretChat()) {
		if (_currentDialogsEntryState.key) {
			session().local().readDraftsWithCursors(_history);
		}
		applyDraft();
	}
	orderControls();
	_field->setMode(args.videoStream
		? Ui::InputField::Mode::NoNewlines
		: Ui::InputField::Mode::MultiLine);
	_headerReveal.jumpTo(_header->isDisplayed() ? 1. : 0.);
	_fieldHeight->finish();
	updateHeight();
	_aiRewrite->setPeer(peer->isSecretChat() ? nullptr : peer.get());
}

void ComposeControls::initLikeButton() {
	if (_like) {
		_like->setClickedCallback([=] { _likeToggled.fire({}); });
		_liked.value(
		) | rpl::on_next([=](bool liked) {
			const auto icon = liked ? &_st.liked : nullptr;
			_like->setIconOverride(icon, icon);
		}, _like->lifetime());
	}
}

void ComposeControls::initEditStarsButton() {
	if (!editStarsButtonShown()) {
		delete base::take(_editStars);
		if (_chosenStarsCount) {
			_chosenStarsCount = std::nullopt;
			updateSendButtonType();
		}
		return;
	}
	if (_chosenStarsCount.value_or(0) < _minStarsCount.current()) {
		_chosenStarsCount = _minStarsCount.current();
		updateSendButtonType();
	}
	if (_editStars) {
		return;
	}
	_editStars = Ui::CreateChild<Ui::IconButton>(
		_wrap.get(),
		_st.editStars);
	_editStars->show();
	_editStars->setClickedCallback([=] {
		editStarsFrom();
	});
}

void ComposeControls::editStarsFrom(int selected) {
	const auto min = _minStarsCount.current();
	if (!selected) {
		selected = _chosenStarsCount.value_or(0);
	}
	_show->show(Calls::Group::MakeVideoStreamStarsBox({
		.show = _show,
		.min = min,
		.current = std::max(selected, min),
		.save = crl::guard(_editStars, [=](int count) {
			_chosenStarsCount = count;
			updateSendButtonType();
		}),
		.name = _history ? _history->peer->shortName() : QString(),
	}));
}

void ComposeControls::updateControlsParents() {
	const auto toggle = [&](auto &&control, bool inRestriction) {
		if (!control) {
			return;
		}
		const auto hidden = control->isHidden();
		if (_writeRestricted && inRestriction) {
			control->setParent(_writeRestricted.get());
		} else {
			control->setParent(_wrap.get());
		}
		if (!hidden) {
			control->show();
			updateControlsGeometry(_wrap->size());
		}
	};
	using Type = Controls::WriteRestrictionType;
	const auto &restriction = _writeRestriction.current();
	toggle(_like, restriction.type == Type::PremiumRequired);
	toggle(_commentsShown, restriction.type != Type::None);
	toggle(_starsReaction, restriction.type != Type::None);
}

void ComposeControls::updateFeatures(ChatHelpers::ComposeFeatures features) {
	auto changed = false;
	const auto was = std::exchange(_features, features);
	if (was.likes != features.likes) {
		if (!features.likes) {
			delete base::take(_like);
			_likeShown = false;
		} else {
			_like = Ui::CreateChild<Ui::IconButton>(_wrap.get(), _st.like);
			initLikeButton();
			updateControlsParents();
			if (updateLikeShown()) {
				updateControlsVisibility();
			}
		}
		changed = true;
	}
	if (was.editMessageStars != features.editMessageStars) {
		initEditStarsButton();
		changed = true;
	}
	if (was.recordMediaMessage != features.recordMediaMessage) {
		clearChosenStarsForMessage();
	}
	if (was.attachments != features.attachments) {
		if (!features.attachments) {
			delete base::take(_attachToggle);
		} else {
			_attachToggle = Ui::CreateChild<Ui::IconButton>(
				_wrap.get(),
				AttachToggleStyle(_wrap.get(), _st));
			_attachToggle->setObjectName(u"attachButton"_q);
			updateControlsVisibility();
		}
		updateAttachBotsMenu();
		changed = true;
	}
	if (was.emojiOnlyPanel != features.emojiOnlyPanel) {
		initFieldAutocomplete();
	}
	if (was.richEditor != features.richEditor) {
		untrackThreadFieldVisibility();
		unregisterDraftSources();
		trackThreadFieldVisibility();
		registerDraftSource();
		updateExpandButtonVisibility();
		changed = true;
	}
	if (changed) {
		updateControlsGeometry(_wrap->size());
	}
}

void ComposeControls::setCurrentDialogsEntryState(
		Dialogs::EntryState state) {
	cancelAiRewriteIfMoved(_topicRootId, state);
	untrackThreadFieldVisibility();
	unregisterDraftSources();
	state.currentReplyTo.topicRootId = _topicRootId;
	state.currentReplyTo.monoforumPeerId = _monoforumPeerId;
	state.currentSuggest = SuggestOptions();
	_currentDialogsEntryState = state;
	updateForwarding();
	trackThreadFieldVisibility();
	registerDraftSource();
}

PeerData *ComposeControls::sendAsPeer() const {
	return (_sendAs && _history)
		? session().sendAsPeers().resolveChosen(_history->peer).get()
		: nullptr;
}

void ComposeControls::move(int x, int y) {
	const auto margin = ComposeOuterMargin(_st);
	_wrap->move(x + margin, y + margin);
	if (_writeRestricted) {
		_writeRestricted->move(_wrap->pos());
	}
}

void ComposeControls::resizeToWidth(int width) {
	width = std::max(width - 2 * ComposeOuterMargin(_st), 0);
	_wrap->resizeToWidth(width);
	if (_writeRestricted) {
		_writeRestricted->resizeToWidth(width);
	}
	updateHeight();
}

void ComposeControls::setAutocompleteBoundingRect(QRect rect) {
	if (!_autocomplete) {
		return;
	}
	if (ComposeOuterMargin(_st)) {
		rect.setX(_wrap->x());
		rect.setWidth(_wrap->width());
	}
	_autocomplete->setBoundings(rect);
}

rpl::producer<int> ComposeControls::height() const {
	using namespace rpl::mappers;
	return rpl::conditional(
		rpl::combine(
			_writeRestriction.value(),
			_hidden.value()) | rpl::map(!_1 && !_2),
		_wrap->heightValue(),
		rpl::single(_st.attach.height)
	) | rpl::map(_1 + 2 * ComposeOuterMargin(_st));
}

int ComposeControls::heightCurrent() const {
	return ((_writeRestriction.current() || _hidden.current())
		? _st.attach.height
		: _wrap->height()) + 2 * ComposeOuterMargin(_st);
}

int ComposeControls::messageEnterShrink() const {
	const auto fieldShrink = _field->getTextWithTags().text.isEmpty()
		? std::max(0, _field->height() - MessageFieldMinHeight())
		: 0;
	const auto headerShrink = _header->isDisplayed()
		? 0
		: anim::interpolate(0, _header->height(), _headerReveal.value());
	return fieldShrink + headerShrink;
}

int ComposeControls::fieldHeightCurrent() const {
	return _field->height();
}

bool ComposeControls::fieldHeaderShownCurrent() const {
	return _header->isDisplayed();
}

void ComposeControls::setFieldMaxHeight(int height) {
	const auto oldFieldHeight = _field->height();
	_fieldHeight->setMaxHeight(height);
	if (Controls::RestoreAgentFieldMinHeight(
			_agentPill, _field, height,
			[=](int min) { _fieldHeight->setMinHeight(min); })) {
		updateHeight();
	}
	updateControlsGeometry(_wrap->size());
	if (_field->height() != oldFieldHeight) {
		updateHeight();
	}
}

const HistoryItemsList &ComposeControls::forwardItems() const {
	return _header->forwardItems();
}

void ComposeControls::setupCommentsShownNewDot() {
	if (_commentsShownNewDot) {
		return;
	}
	_commentsShownNewDot = Ui::CreateChild<Ui::RpWidget>(
		_commentsShown);
	_commentsShownNewDot->setAttribute(Qt::WA_TransparentForMouseEvents);

	const auto size = _st.commentsUnreadSize;
	const auto add = _st.commentsUnreadMargin;
	const auto full = size + 2 * add;
	_commentsShownNewDot->setGeometry(
		QRect(_st.commentsUnreadPosition, QSize(full, full)));
	_commentsShownNewDot->show();
	_commentsShownNewDot->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(_commentsShownNewDot);
		auto hq = PainterHighQualityEnabler(p);

		p.setPen(Qt::NoPen);
		p.setBrush(st::groupCallMembersBg);
		p.drawEllipse(_commentsShownNewDot->rect());
		p.setBrush(st::attentionButtonFg);
		p.drawEllipse(add, add, size, size);
	}, _commentsShownNewDot->lifetime());
}

void ComposeControls::setToggleCommentsButton(
		rpl::producer<ToggleCommentsState> state) {
	_commentsShownNewDot = nullptr;
	delete base::take(_commentsShown);
	if (state) {
		_commentsShown = Ui::CreateChild<Ui::IconButton>(
			_wrap.get(),
			_st.commentsShow);
		_commentsShown->setClickedCallback([=] {
			_commentsShownToggles.fire({});
		});
		updateControlsParents();
		_commentsShownHidden.value(
		) | rpl::on_next([=](bool hidden) {
			if (_commentsShown->isHidden() != hidden) {
				_commentsShown->setVisible(!hidden);
				updateControlsGeometry(_wrap->size());
				_commentsShown->parentWidget()->update();
			}
		}, _commentsShown->lifetime());
		std::move(
			state
		) | rpl::on_next([=](ToggleCommentsState value) {
			if (value == ToggleCommentsState::Empty) {
				_commentsShownHidden = true;
				return;
			}
			_commentsShownHidden = false;
			const auto icon = (value == ToggleCommentsState::Shown)
				? &_st.commentsShown
				: nullptr;
			_commentsShown->setIconOverride(icon, icon);
			if (value == ToggleCommentsState::WithNew) {
				setupCommentsShownNewDot();
			} else {
				delete base::take(_commentsShownNewDot);
			}
		}, _commentsShown->lifetime());
	}
	updateControlsVisibility();
	updateControlsGeometry(_wrap->size());
}

rpl::producer<> ComposeControls::commentsShownToggles() const {
	return _commentsShownToggles.events();
}

void ComposeControls::setStarsReactionCounter(
		rpl::producer<Ui::SendStarButtonState> count,
		rpl::producer<SendStarButtonEffect> effects) {
	_starSendEffects.clear();
	_starSendEffectsCanvas = nullptr;
	_starEffects.clear();
	_starEffectsCanvas = nullptr;
	delete base::take(_starsReaction);
	if (!count) {
		updateControlsGeometry(_wrap->size());
	} else {
		_starsReaction = Ui::CreateChild<Ui::SendStarButton>(
			_wrap.get(),
			_st.attach,
			_st.starsReactionCounter,
			std::move(count));
		updateControlsParents();
		updateControlsVisibility();

		_starsReaction->widthValue(
		) | rpl::on_next([=](int width) {
			updateControlsGeometry(_wrap->size());
		}, _starsReaction->lifetime());

		_starsReaction->setAcceptBoth();
		_starsReaction->clicks(
		) | rpl::on_next([=](Qt::MouseButton button) {
			if (_chosenStarsCount && button == Qt::LeftButton) {
				_starsReactionIncrements.fire({ .count = 1 });
				startStarsSendEffect();
			} else {
				_show->show(Calls::Group::MakeVideoStreamStarsBox({
					.show = _show,
					.top = _starsReactionTop.current(),
					.current = 0,
					.sending = true,
					.admin = !_chosenStarsCount,
					.save = crl::guard(_starsReaction, [=](int count) {
						_starsReactionIncrements.fire({
							.count = count,
							.fromBox = true,
						});
					}),
					.name = _history ? _history->peer->shortName() : QString(),
				}));
			}
		}, _starsReaction->lifetime());

		std::move(
			effects
		) | rpl::on_next([=](const SendStarButtonEffect &event) {
			startStarsEffect(event);
		}, _starsReaction->lifetime());
	}
}

void ComposeControls::startStarsSendEffect() {
	if (!_starSendEffectsCanvas) {
		setupStarsSendEffectsCanvas();
	}
	while (_starSendEffects.size() >= kMaxStarSendEffects) {
		_starSendEffects.erase(begin(_starSendEffects));
	}
	_starSendEffects.push_back(std::make_unique<Ui::ReactionFlyAnimation>(
		&_show->session().data().reactions(),
		Ui::ReactionFlyAnimationArgs{
			.id = Data::ReactionId::Paid(),
			.effectOnly = true,
		},
		[raw = _starSendEffectsCanvas.get()] { raw->update(); },
		st::reactionInlineImage));
}

void ComposeControls::setupStarsSendEffectsCanvas() {
	_starSendEffectsCanvas = std::make_unique<Ui::RpWidget>(_parent);

	const auto raw = _starSendEffectsCanvas.get();
	raw->show();
	raw->setAttribute(Qt::WA_TransparentForMouseEvents);

	const auto effectSize = st::reactionInlineImage * 2;

	rpl::combine(
		_wrap->geometryValue(),
		_writeRestricted->geometryValue(),
		_starsReaction->geometryValue()
	) | rpl::on_next([=](QRect wrap, QRect restriction, QRect star) {
		const auto parent = (_starsReaction->parentWidget() == _wrap.get())
			? wrap
			: restriction;
		const auto adjusted = star.translated(parent.topLeft());

		raw->setGeometry(
			adjusted.x() + (adjusted.width() - effectSize) / 2,
			adjusted.y() + (adjusted.height() - effectSize) / 2,
			effectSize,
			effectSize);
	}, raw->lifetime());

	raw->paintRequest() | rpl::on_next([=] {
		for (auto i = begin(_starSendEffects); i != end(_starSendEffects);) {
			if ((*i)->finished()) {
				i = _starSendEffects.erase(i);
			} else {
				++i;
			}
		}
		if (_starSendEffects.empty()) {
			crl::on_main(raw, [=] {
				if (_starSendEffectsCanvas.get() == raw
					&& _starSendEffects.empty()) {
					_starSendEffectsCanvas = nullptr;
				}
			});
			return;
		}
		auto p = QPainter(raw);
		const auto now = crl::now();
		const auto size = raw->width();
		const auto color = st::radialFg->c;
		const auto skip = (size - st::reactionInlineImage) / 2;
		const auto target = QRect(
			QPoint(skip, skip),
			QSize(st::reactionInlineImage, st::reactionInlineImage));
		for (const auto &animation : _starSendEffects) {
			animation->paintGetArea(p, {}, target, color, {}, now);
		}
	}, raw->lifetime());
}

void ComposeControls::startStarsEffect(SendStarButtonEffect event) {
	if (!_starEffectsCanvas) {
		setupStarsEffectsCanvas();
	}
	while (_starEffects.size() >= kMaxStarEffects) {
		_starEffects.erase(begin(_starEffects));
	}
	_starEffects.push_back(std::make_unique<StarEffect>(
		_starEffectsCanvas.get(),
		event));
}

void ComposeControls::setupStarsEffectsCanvas() {
	_starEffectsCanvas = std::make_unique<Ui::RpWidget>(_parent);

	const auto raw = _starEffectsCanvas.get();
	raw->show();
	raw->setAttribute(Qt::WA_TransparentForMouseEvents);

	raw->lifetime().make_state<Ui::Animations::Basic>([=] {
		raw->update();
	})->start();

	const auto effectSize = st::reactionInlineImage * 2;
	const auto width = effectSize * 2;
	const auto height = effectSize * 4;

	rpl::combine(
		_wrap->geometryValue(),
		_writeRestricted->geometryValue(),
		_starsReaction->geometryValue()
	) | rpl::on_next([=](QRect wrap, QRect restriction, QRect star) {
		const auto parent = (_starsReaction->parentWidget() == _wrap.get())
			? wrap
			: restriction;
		const auto adjusted = star.translated(parent.topLeft());

		raw->setGeometry(
			adjusted.x() + (adjusted.width() - width) / 2,
			adjusted.y() + adjusted.height() - height,
			width,
			height);
	}, raw->lifetime());

	raw->paintRequest() | rpl::on_next([=] {
		const auto now = crl::now();
		for (auto i = begin(_starEffects); i != end(_starEffects);) {
			const auto progress = float64(now - (*i)->start)
				/ kStarEffectDuration;
			if (progress >= 1.) {
				i = _starEffects.erase(i);
			} else {
				(*i)->progress = progress;
				++i;
			}
		}
		if (_starEffects.empty()) {
			crl::on_main(raw, [=] {
				if (_starEffectsCanvas.get() == raw
					&& _starEffects.empty()) {
					_starEffectsCanvas = nullptr;
				}
			});
			return;
		}
		auto p = QPainter(raw);
		auto hq = PainterHighQualityEnabler(p);
		const auto color = st::radialFg->c;
		const auto skip = (effectSize - st::reactionInlineImage) / 2;
		for (const auto &animation : _starEffects) {
			const auto progress = animation->progress;
			const auto left = anim::interpolate(
				0,
				width - effectSize,
				animation->shift);
			const auto top = anim::interpolate(
				height - effectSize,
				0,
				progress);
			const auto opacity = (progress < 0.125) ?
				(progress / 0.125) :
				(progress > 0.875) ?
				(1. - progress) / 0.125
				: 1.;
			const auto scale = kStarEffectScaleMin
				+ (kStarEffectScaleMax - kStarEffectScaleMin) * opacity;

			const auto rotation = std::sin(-M_PI_2
				+ M_PI * (animation->shift + animation->progress)
			) * kStarEffectRotationMax;
			const auto target = QRect(
				QPoint(left + skip, top + skip),
				QSize(st::reactionInlineImage, st::reactionInlineImage));
			const auto size = animation->badge.size()
				/ animation->badge.devicePixelRatio();
			const auto dx = (target.width() - size.width()) / 2;
			const auto dy = (target.height() - size.height()) / 2;

			p.save();
			p.translate(target.center());
			p.rotate(rotation);
			p.scale(scale, scale);
			p.translate(-target.center());
			p.setOpacity(opacity);
			p.drawImage(target.topLeft() + QPoint(dx, dy), animation->badge);
			p.restore();

			animation->around.paintGetArea(p, {}, target, color, {}, now);
		}
	}, raw->lifetime());
}

void ComposeControls::setStarsReactionTop(
		rpl::producer<std::vector<StarReactionTop>> top) {
	_starsReactionTop = std::move(top);
}

auto ComposeControls::starsReactionIncrements() const
-> rpl::producer<StarReactionIncrement> {
	return _starsReactionIncrements.events();
}

bool ComposeControls::focus() {
	if (_wrap->isHidden() || _field->isHidden()) {
		return false;
	}
	if (isRecording()) {
		_wrap->setFocus();
		return true;
	}
	_field->setFocus();
	return true;
}

bool ComposeControls::focused() const {
	return Ui::InFocusChain(_wrap.get());
}

rpl::producer<bool> ComposeControls::focusedValue() const {
	return rpl::single(focused()) | rpl::then(_field->focusedChanges());
}

rpl::producer<bool> ComposeControls::tabbedPanelShownValue() const {
	return _tabbedPanel ? _tabbedPanel->shownValue() : rpl::single(false);
}

bool ComposeControls::overlaps(const QRect &globalRect) const {
	return (_autocomplete && _autocomplete->overlaps(globalRect))
		|| (_tabbedPanel && _tabbedPanel->overlaps(globalRect))
		|| (_inlineResults && _inlineResults->overlaps(globalRect));
}

rpl::producer<> ComposeControls::cancelRequests() const {
	return _cancelRequests.events();
}

rpl::producer<> ComposeControls::replyCancelled() const {
	return _replyCancelled.events();
}

rpl::producer<> ComposeControls::replyCancelledExternal() const {
	return _replyCancelledExternally.events();
}

auto ComposeControls::scrollKeyEvents() const
-> rpl::producer<not_null<QKeyEvent*>> {
	return _scrollKeyEvents.events();
}

auto ComposeControls::editLastMessageRequests() const
-> rpl::producer<not_null<QKeyEvent*>> {
	return _editLastMessageRequests.events();
}

auto ComposeControls::replyNextRequests() const
-> rpl::producer<ReplyNextRequest> {
	return _replyNextRequests.events();
}

rpl::producer<> ComposeControls::focusRequests() const {
	return _focusRequests.events();
}

auto ComposeControls::sendContentRequests(SendRequestType requestType) const {
	auto filter = rpl::filter([=] {
		const auto sendRequestType = _voiceRecordBar->isListenState()
			? SendRequestType::Voice
			: SendRequestType::Text;
		return (sendRequestType == requestType);
	});
	auto custom = rpl::filter([=] {
		const auto sendRequestType = _voiceRecordBar->isListenState()
			? SendRequestType::Voice
			: SendRequestType::Text;
		return (sendRequestType == requestType);
	});
	auto map = rpl::map_to(Api::SendOptions());
	auto submit = rpl::map([=](Qt::KeyboardModifiers modifiers) {
		return adjustedSupportSendOptions(modifiers);
	});
	auto cancel = rpl::filter([=] {
		return (requestType != SendRequestType::Text)
			|| !_aiRewrite->cancelActive();
	});
	return rpl::merge(
		_send->clicks() | cancel | rpl::filter([=] {
			return sendButtonSends();
		}) | filter | map,
		_fieldSubmits.events() | cancel | rpl::filter([=] {
			return submitSends();
		}) | filter | submit,
		_sendCustomRequests.events() | cancel | custom);
}

Api::SendOptions ComposeControls::adjustedSupportSendOptions(
		Qt::KeyboardModifiers modifiers) const {
	auto options = Api::SendOptions();
	if (session().supportMode()) {
		options.handleSupportSwitch = Support::HandleSwitch(modifiers);
	}
	return options;
}

rpl::producer<Api::SendOptions> ComposeControls::scrollToMaxRequests() const {
	return _scrollToMaxRequests.events();
}

rpl::producer<Api::SendOptions> ComposeControls::sendRequests() const {
	return sendContentRequests(
		SendRequestType::Text
	) | rpl::filter([=] {
		if (!_chosenStarsCount) {
			return true;
		}
		using namespace Calls::Group::Ui;
		const auto count = *_chosenStarsCount;
		const auto &appConfig = _show->session().appConfig();
		const auto &colorings = appConfig.groupCallColorings();
		const auto required = StarsRequiredForMessage(
			colorings,
			getTextWithAppliedMarkdown());
		if (required <= count) {
			return true;
		}
		const_cast<ComposeControls*>(this)->editStarsFrom(required);
		return false;
	});
}

rpl::producer<> ComposeControls::replyToForwardRequests() const {
	return _replyToForwardRequests.events();
}

rpl::producer<VoiceToSend> ComposeControls::sendVoiceRequests() const {
	return _voiceRecordBar->sendVoiceRequests();
}

rpl::producer<QString> ComposeControls::sendCommandRequests() const {
	return _sendCommandRequests.events();
}

bool ComposeControls::showEphemeralScheduleError(const QString &text) const {
	if (_mode == Mode::Scheduled
		&& session().ephemeralMessages().hasEphemeralCommand(
			_history->peer,
			text)) {
		_show->showToast(tr::lng_ephemeral_cant_schedule(tr::now));
		return true;
	}
	return false;
}

rpl::producer<MessageToEdit> ComposeControls::editRequests() const {
	auto toValue = rpl::map([=] { return _header->queryToEdit(); });
	auto filter = rpl::filter([=] {
		return (_send->type() == Ui::SendButton::Type::Save)
			&& !_header->mediaEditCoverUploading();
	});
	return rpl::merge(
		_send->clicks() | filter | toValue,
		_field->submits() | filter | toValue);
}

rpl::producer<std::optional<bool>> ComposeControls::attachRequests() const {
	return _attachRequests.events() | rpl::filter([=] {
		if (isEditingMessage()) {
			_show->showBox(
				Ui::MakeInformBox(tr::lng_edit_caption_attach()));
			return false;
		}
		return true;
	});
}

void ComposeControls::setMimeDataHook(MimeDataHook hook) {
	const auto large = (_sendAsFile != nullptr);
	_field->setMimeDataHook(
		WrappedMessageFieldMimeHook(
			[=, originalHook = std::move(hook)](
					not_null<const QMimeData*> data,
					Ui::InputField::MimeAction action) {
				if (large && checkLargeTextPaste(data, action)) {
					return true;
				} else if (originalHook && originalHook(data, action)) {
					return true;
				} else if (action == Ui::InputField::MimeAction::Insert) {
					offerRichPaste(data);
				}
				return false;
			}, _field));
}

void ComposeControls::setPasteToastParent(not_null<QWidget*> parent) {
	_pasteToastParent = parent.get();
}

void ComposeControls::offerRichPaste(not_null<const QMimeData*> data) {
	const auto session = &_show->session();
	if (!_history
		|| !_pasteToastParent
		|| !canShowRichEditor()
		|| isEditingMessage()) {
		return;
	}
	const auto decision = ChatHelpers::MimeDataRichPasteOffer(
		session,
		data);
	if (!decision) {
		return;
	}
	const auto copy = ChatHelpers::CloneMimeData(data);
	const auto was = _field->getTextWithTags();
	const auto cursor = _field->textCursor();
	const auto position = cursor.position();
	const auto anchor = cursor.anchor();
	const auto from = std::min(position, anchor);
	const auto till = std::max(position, anchor);
	const auto textFrom = int(_field->getTextWithTagsPart(0, from).text.size());
	const auto textTill = int(_field->getTextWithTagsPart(0, till).text.size());
	const auto tail = cursor.document()->characterCount() - till;
	crl::on_main(_wrap.get(), [=] {
		const auto now = _field->getTextWithTags();
		const auto parent = _pasteToastParent.data();
		if ((now == was)
			|| !parent
			|| !_richPasteOfferThrottle.take()) {
			return;
		}
		ChatHelpers::ShowRichPasteToast({
			.session = session,
			.parent = parent,
			.cancel = _field->changes(),
			.offer = decision->offer,
			.action = crl::guard(_wrap.get(), [=] {
				const auto unchanged = (_field->getTextWithTags() == now);
				if (decision->offer == ChatHelpers::RichPasteOffer::Field) {
					if (!unchanged) {
						return;
					}
					_field->setTextWithTags(ChatHelpers::TextWithTagsReplaced(
						was,
						textFrom,
						textTill,
						decision->markdown));
					_field->setCursorPosition(
						_field->textCursor().document()->characterCount()
							- tail);
					return;
				}
				if (unchanged) {
					_field->setTextWithTags(was);
					auto cursor = _field->textCursor();
					cursor.setPosition(anchor);
					if (position != anchor) {
						cursor.setPosition(position, QTextCursor::KeepAnchor);
					}
					_field->setTextCursor(cursor);
				}
				showRichEditorWithPaste(copy);
			}),
		});
	});
}

void ComposeControls::showRichEditorWithPaste(
		std::shared_ptr<QMimeData> data) {
	_pendingRichPaste = std::move(data);
	showRichEditor();
	_pendingRichPaste = nullptr;
}

bool ComposeControls::confirmMediaEdit(Ui::PreparedList &list) {
	if (!isEditingMessage() || !_regularWindow) {
		return false;
	} else if (_canReplaceMedia || _canAddMedia) {
		const auto queryToEdit = _header->queryToEdit();
		EditCaptionBox::StartMediaReplace(
			_regularWindow,
			_editingId,
			std::move(list),
			_field->getTextWithTags(),
			_header->suggestOptions(),
			queryToEdit.media.spoilered,
			queryToEdit.options.invertCaption,
			crl::guard(_wrap.get(), [=] { cancelEditMessage(); }));
	} else {
		_show->showToast(tr::lng_edit_caption_attach(tr::now));
	}
	return true;
}

void ComposeControls::processChosenSticker(FileChosen &&chosen) {
	_stickerOrEmojiChosen.fire(std::move(chosen));
}

void ComposeControls::clearFieldAfterStickerSend() {
	if (_autocomplete && _autocomplete->stickersShown()) {
		setText({});
		saveCloudDraft();
	}
}

rpl::producer<FileChosen> ComposeControls::fileChosen() const {
	return _fileChosen.events();
}

rpl::producer<PhotoChosen> ComposeControls::photoChosen() const {
	return _photoChosen.events();
}

auto ComposeControls::inlineResultChosen() const
-> rpl::producer<InlineChosen> {
	return _inlineResultChosen.events();
}

void ComposeControls::showStarted() {
	if (focused()) {
		_parent->setFocus();
	}
	if (_inlineResults) {
		_inlineResults->hideFast();
	}
	if (_tabbedPanel) {
		_tabbedPanel->hideFast();
	}
	if (_attachBotsMenu) {
		_attachBotsMenu->hideMenu(true);
	}
	_voiceRecordBar->dismiss();
	_voiceRecordBar->hideFast(); // showChildren() shows an idle lock too
	if (_autocomplete) {
		_autocomplete->hideFast();
	}
	if (_aiTooltipManager) {
		_aiTooltipManager->hideFast();
	}
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->hideFast();
	}
	_wrap->hide();
	updateAiButtonVisibility();
	updateSendAsFileVisibility();
	if (_writeRestricted) {
		_writeRestricted->hide();
	}
}

void ComposeControls::showFinished() {
	if (_inlineResults) {
		_inlineResults->hideFast();
	}
	if (_tabbedPanel) {
		_tabbedPanel->hideFast();
	}
	if (_attachBotsMenu) {
		_attachBotsMenu->hideMenu(true);
	}
	_voiceRecordBar->dismiss();
	_voiceRecordBar->hideFast(); // showChildren() shows an idle lock too
	if (_autocomplete) {
		_autocomplete->hideFast();
	}
	updateWrappingVisibility();
	// 输入工具就位后按实际宽度恢复草稿高度，首帧不播放输入动画。
	_fieldHeight->finish();
	_aiButton->raise();
	if (_sendAsFile) {
		_sendAsFile->raise();
	}
	_expand->raise();
	_discardRichDraft->raise();
	_voiceRecordBar->orderControls();
}

void ComposeControls::raisePanels() {
	if (_aiTooltipManager) {
		_aiTooltipManager->showFinished();
	}
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->showFinished();
	}
	if (_autocomplete) {
		_autocomplete->raise();
	}
	if (_inlineResults) {
		_inlineResults->raise();
	}
	if (_tabbedPanel) {
		_tabbedPanel->raise();
	}
	if (_attachBotsMenu) {
		_attachBotsMenu->raise();
	}
	if (_emojiSuggestions) {
		_emojiSuggestions->raise();
	}
	if (_aiTooltipManager) {
		_aiTooltipManager->raise();
	}
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->raise();
	}
}

void ComposeControls::showForGrab() {
	showFinished();
}

bool ComposeControls::hasEmojiFromPack() const {
	return ChatHelpers::HasEmojiFromPack(_field);
}

TextWithTags ComposeControls::getTextWithAppliedMarkdown() const {
	const auto item = (_history && _editingId)
		? _history->owner().message(_editingId)
		: nullptr;
	return _field->getTextWithAppliedMarkdown(
		item ? QStringView(item->originalText().text) : QStringView());
}

void ComposeControls::clear(bool keepReply, const TextWithTags *sent) {
	if (_history && !isEditingMessage()) {
		Controls::DropSentDraft(_history, draftKeyCurrent(), _field, sent);
	}
	// Otherwise cancelReplyMessage() will save the draft.
	const auto saveTextDraft = (keepReply || !replyingToMessage())
		&& _draftWriter.writes(draftBinding());
	setFieldText(
		{},
		saveTextDraft ? TextUpdateEvent::SaveDraft : TextUpdateEvent());
	if (!keepReply) {
		cancelReplyMessage();
	}
	clearChosenStarsForMessage();
	if (_preview) {
		_preview->apply({ .removed = true });
	}
}

void ComposeControls::setText(const TextWithTags &textWithTags) {
	setFieldText(textWithTags);
}

void ComposeControls::restoreText(const TextWithTags &textWithTags) {
	const auto length = int(textWithTags.text.size());
	restoreFieldText(
		textWithTags,
		length,
		length,
		QString(),
		TextUpdateEvent::SaveDraft);
}

void ComposeControls::restoreFieldText(
		const TextWithTags &text,
		int anchor,
		int position,
		const QString &insertTextOnCancel,
		TextUpdateEvents events) {
	const auto key = draftKeyCurrent();
	const auto held = key && (key == _draftHeldWithoutField);
	const auto thread = (_history
		&& (events & TextUpdateEvent::SaveDraft)
		&& !bypassNormalDraftHandling()
		&& (key == Data::DraftKey::Local(_topicRootId, _monoforumPeerId)))
		? _history->threadFor(_topicRootId, _monoforumPeerId)
		: nullptr;
	const auto pending = thread
		&& session().changes().cloudDraftAwaitsField(thread);
	const auto stored = (held || pending) ? _history->draft(key) : nullptr;
	if (held && !stored) {
		_draftHeldWithoutField = Data::DraftKey::None();
	}
	const auto reload = (stored != nullptr);
	const auto arrived = reload
		? stored->textWithTags
		: pending
		? TextWithTags()
		: _field->getTextWithTags();
	_textUpdateEvents = events;
	const auto restored = RestoreFieldText(
		_field,
		text,
		anchor,
		position,
		insertTextOnCancel,
		arrived);
	if (pending && !reload && !restored) {
		_field->setTextWithTags({});
	}
	_textUpdateEvents = TextUpdateEvent::SaveDraft
		| TextUpdateEvent::SendTyping;
	if (restored && reload && (held || !localDraftHeld(key))) {
		if (const auto draft = _history->draft(key)) {
			draft->textWithTags = _field->getTextWithTags();
			draft->cursor = MessageCursor(_field);
		}
	}
	if (reload) {
		applyDraft(FieldHistoryAction::NewEntry);
	}
}

void ComposeControls::setFieldText(
		const TextWithTags &textWithTags,
		TextUpdateEvents events,
		FieldHistoryAction fieldHistoryAction) {
	_textUpdateEvents = events;
	_field->setTextWithTags(textWithTags, fieldHistoryAction);
	auto cursor = _field->textCursor();
	cursor.movePosition(QTextCursor::End);
	_field->setTextCursor(cursor);
	_textUpdateEvents = TextUpdateEvent::SaveDraft
		| TextUpdateEvent::SendTyping;

	checkCharsLimitation();

	if (_preview) {
		_preview->checkNow(false);
	}
}

void ComposeControls::clearFieldText(
		TextUpdateEvents events,
		FieldHistoryAction fieldHistoryAction) {
	setFieldText({}, events, fieldHistoryAction);
}

void ComposeControls::hidePanelsAnimated() {
	if (_autocomplete) {
		_autocomplete->hideAnimated();
	}
	if (_tabbedPanel) {
		_tabbedPanel->hideAnimated(
			ChatHelpers::TabbedPanel::HideOption::IgnoreShow);
	}
	if (_attachBotsMenu) {
		_attachBotsMenu->hideMenu();
	}
	if (_inlineResults) {
		_inlineResults->hideAnimated();
	}
}

void ComposeControls::hide() {
	showStarted();
	_hidden = true;
	if (_stashHintManager) {
		_stashHintManager->hide();
	}
}

void ComposeControls::show() {
	if (_hidden.current()) {
		_hidden = false;
		showFinished();
		if (_autocomplete) {
			_autocomplete->requestRefresh();
		}
	}
}

void ComposeControls::init() {
	if (session().settings().shouldShowStashHint()) {
		_stashHintManager = std::make_unique<Controls::StashHintManager>(
			Controls::StashHintDescriptor{
				.session = _session,
				.toastParent = [=]() -> QWidget* {
					return _pasteToastParent.data();
				},
				.fieldText = [=] { return _field->getTextWithTags().text; },
				.canUse = [=] { return canUseComposeStash(); },
			});
	}
	if (_attachToggle) {
		_attachToggle->setAccessibleName(tr::lng_attach(tr::now));
	}
	_tabbedSelectorToggle->setAccessibleName(tr::lng_emoji_sticker_gif(tr::now));

	initField();
	initTabbedSelector();
	initSendButton();
	initAiButton();
	initSendAsFileButton();
	initExpandButton();
	initDiscardRichDraftButton();
	initWriteRestriction();
	initVoiceRecordBar();
	initKeyHandler();
	initEditStarsButton();
	_minStarsCount.changes() | rpl::on_next([=] {
		initEditStarsButton();
		updateControlsGeometry(_wrap->size());
	}, _wrap->lifetime());

	_hidden.changes(
	) | rpl::on_next([=] {
		updateWrappingVisibility();
	}, _wrap->lifetime());

	_canSendTexts.changes(
	) | rpl::on_next([=](bool can) {
		updateFieldVisibility();
		updateSendButtonType();
		updateControlsGeometry(_wrap->size());
		const auto key = _draftHeldWithoutField;
		if (can && key && key == draftKeyCurrent()) {
			Ui::PostponeCall(_wrap.get(), [=] {
				if (key == _draftHeldWithoutField
					&& key == draftKeyCurrent()) {
					applyDraft(FieldHistoryAction::NewEntry);
				}
			});
		}
	}, _wrap->lifetime());

	initLikeButton();

	_wrap->sizeValue(
	) | rpl::on_next([=](QSize size) {
		updateControlsGeometry(size);
	}, _wrap->lifetime());

	_wrap->geometryValue(
	) | rpl::on_next([=](QRect rect) {
		updateOuterGeometry(rect);
	}, _wrap->lifetime());

	_wrap->paintRequest(
	) | rpl::on_next([=](QRect clip) {
		if (_surface && HasChatBackdrop(_surface)) {
			return;
		}
		auto p = QPainter(_wrap.get());
		paintBackground(p, _wrap->rect(), clip);
	}, _wrap->lifetime());


	_header->editMsgIdValue(
	) | rpl::on_next([=](const auto &id) {
		unregisterDraftSources();
		updateSendButtonType();
		updateAttachBotsMenu();
		if (_history && updateSendAsButton(nullptr)) {
			updateControlsVisibility();
			updateControlsGeometry(_wrap->size());
			orderControls();
		}
		registerDraftSource();
	}, _wrap->lifetime());

	_header->replyingToMessageValue(
	) | rpl::on_next([=](const FullReplyTo &) {
		updateFieldPlaceholder();
	}, _wrap->lifetime());

	_header->editMediaRequests(
	) | rpl::on_next([=] {
		const auto queryToEdit = _header->queryToEdit();
		EditCaptionBox::StartMediaEdit(
			_regularWindow,
			_photoEditMedia,
			_editingId,
			_field->getTextWithTags(),
			_header->suggestOptions(),
			queryToEdit.media.spoilered,
			queryToEdit.options.invertCaption,
			crl::guard(_wrap.get(), [=] { cancelEditMessage(); }));
	}, _wrap->lifetime());

	_header->editOptionsRequests(
	) | rpl::on_next([=] {
		const auto history = _history;
		const auto topicRootId = _topicRootId;
		const auto monoforumPeerId = _monoforumPeerId;
		const auto hasDialogsEntry = bool(_currentDialogsEntryState.key);
		const auto reply = _header->replyingToMessage();
		const auto suggest = SuggestOptions();
		const auto webpage = _preview->draft();

		const auto done = crl::guard(_wrap.get(), [=](
				FullReplyTo replyTo,
				Data::WebPageDraft webpage,
				Data::ForwardDraft forward) {
			if (replyTo) {
				replyToMessage(replyTo);
			} else {
				cancelReplyMessage();
			}
			if (hasDialogsEntry) {
				history->setForwardDraft(
					topicRootId,
					monoforumPeerId,
					std::move(forward));
			}
			_preview->apply(webpage);
			_field->setFocus();
		});
		const auto replyToId = reply.messageId;
		const auto highlight = crl::guard(_wrap.get(), [=](FullReplyTo to) {
			_jumpToItemRequests.fire_copy(to);
		});

		using namespace HistoryView::Controls;
		EditDraftOptions({
			.show = _show,
			.history = history,
			.draft = Data::Draft(_field, reply, suggest, _preview->draft()),
			.usedLink = _preview->link(),
			.forward = _header->forwardDraft(),
			.links = _preview->links(),
			.resolver = _preview->resolver(),
			.done = done,
			.highlight = highlight,
			.clearOldDraft = [=] { ClearDraftReplyTo(
				history,
				topicRootId,
				monoforumPeerId,
				replyToId); },
		});
	}, _wrap->lifetime());

	_header->previewCancelled(
	) | rpl::on_next([=] {
		if (_preview) {
			_preview->apply({ .removed = true });
		}
		saveDraftWithTextNow();
	}, _wrap->lifetime());

	_header->saveDraftRequests(
	) | rpl::on_next([=] {
		saveDraftWithTextNow();
	}, _wrap->lifetime());

	_header->editCancelled(
	) | rpl::on_next([=] {
		cancelEditMessage();
	}, _wrap->lifetime());

	_header->replyCancelled(
	) | rpl::on_next([=] {
		cancelReplyMessage();
	}, _wrap->lifetime());

	_header->replyCancelledExternal(
	) | rpl::on_next([=] {
		cancelReplyMessageExternal();
	}, _wrap->lifetime());

	_header->forwardCancelled(
	) | rpl::on_next([=] {
		cancelForward();
	}, _wrap->lifetime());

	_header->visibleChanged(
	) | rpl::on_next([=](bool shown) {
		updateHeight();
		if (shown) {
			raisePanels();
		}
	}, _wrap->lifetime());

	sendContentRequests(
		SendRequestType::Voice
	) | rpl::on_next([=](Api::SendOptions options) {
		_voiceRecordBar->requestToSendWithOptions(options);
	}, _wrap->lifetime());

	_header->editMsgIdValue(
	) | rpl::on_next([=](const auto &id) {
		_editingId = id;
	}, _wrap->lifetime());

	session().data().itemRemoved(
	) | rpl::filter([=](not_null<const HistoryItem*> item) {
		return (_editingId == item->fullId());
	}) | rpl::on_next([=] {
		cancelEditMessage();
	}, _wrap->lifetime());

	Core::App().materializeLocalDraftsRequests(
	) | rpl::on_next([=] {
		if (_draftWriter.writes(draftBinding())) {
			saveFieldToHistoryLocalDraft(false);
		}
	}, _wrap->lifetime());

	Core::App().settings().sendSubmitWayValue(
	) | rpl::on_next([=] {
		updateSubmitSettings();
	}, _wrap->lifetime());

	session().attachWebView().attachBotsUpdates(
	) | rpl::on_next([=] {
		if (_attachBotsMenu && _attachBotsMenu->deferRefresh([=] {
			updateAttachBotsMenu();
		})) {
			return;
		}
		updateAttachBotsMenu();
	}, _wrap->lifetime());
	rpl::merge(
		_voiceRecordBar->shownValue()
			| rpl::filter(!rpl::mappers::_1) | rpl::to_empty,
		_header->editMsgIdValue() | rpl::to_empty,
		ExtrasSettings::getInstance().showAttachPopupChanges() | rpl::to_empty,
		ExtrasUi::attachMenuChanges(),
		ExtrasUi::recordMenuChanges()
	) | rpl::on_next([=] {
		updateAttachBotsMenu();
	}, _wrap->lifetime());

	rpl::merge(
		ExtrasSettings::getInstance().showAttachButtonInMessageFieldChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().showSendAsButtonInMessageFieldChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().showEmojiButtonInMessageFieldChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().showAutoDeleteButtonInMessageFieldChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().showAiEditorButtonInMessageFieldChanges() | rpl::to_empty,
		base::options::lookup<bool>(Ui::kOptionHideAiButton).changes(),
		session().data().aiComposeTones().updated(),
		ExtrasSettings::getInstance().showAttachPopupChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().showEmojiPopupChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().channelBottomButtonChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().removeMessageTailChanges() | rpl::to_empty
	) | rpl::on_next([=] {
		updateSendButtonType();
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
		orderControls();
	}, _wrap->lifetime());

	ExtrasSettings::getInstance().translationProviderChanges(
	) | rpl::on_next([=](TranslationProvider) {
		if (_history) {
			for (const auto &block : _history->blocks) {
				for (const auto &view : block->messages) {
					const auto item = view->data();
					if (item->Has<HistoryMessageTranslation>()) {
						item->removeTranslationBit();
						_history->owner().requestItemTextRefresh(item);
					}
				}
			}
		}
	}, _wrap->lifetime());

	orderControls();
}

void ComposeControls::orderControls() {
	_voiceRecordBar->raise();
	_send->raise();
}

bool ComposeControls::showRecordButton() const {
	// 录制从加号菜单发起，发送键只在录制条出现期间显示录制状态。
	return !_voiceRecordBar->isHidden()
		&& !_voiceRecordBar->isListenState();
}

bool ComposeControls::showEditStarsButton() const {
	return editStarsButtonShown()
		&& !hasSendableContent()
		&& !readyToForward()
		&& !isEditingMessage()
		&& !shownStarsPerMessage();
}

int ComposeControls::shownStarsPerMessage() const {
	return _chosenStarsCount.value_or(
		_history ? _history->peer->starsPerMessageChecked() : 0);
}

void ComposeControls::clearListenState(
		const base::weak_ptr<Controls::ListenWrap> &preview) {
	_voiceRecordBar->clearListenState(preview);
	applyDraftHeldByRecording();
}

void ComposeControls::applyDraftHeldByRecording() {
	const auto key = draftKey(DraftType::Normal);
	if (_history && key && (key == _draftHeldByRecording)) {
		applyDraft();
	}
}

void ComposeControls::discardVoiceRecording() {
	_voiceRecordBar->discardRecognition();
	_voiceRecordBar->discardPendingResults();
	_voiceRecordBar->dismiss();
}

void ComposeControls::clearChosenStarsForMessage() {
	const auto empty = editStarsButtonShown()
		? _minStarsCount.current()
		: std::optional<int>();
	if (_chosenStarsCount != empty) {
		_chosenStarsCount = empty;
		updateSendButtonType();
	}
}

bool ComposeControls::editStarsButtonShown() const {
	return _features.editMessageStars && !_videoStreamAdmin.current();
}

int ComposeControls::chosenStarsForMessage() const {
	return _chosenStarsCount.value_or(0);
}

void ComposeControls::initKeyHandler() {
	_wrap->events(
	) | rpl::filter([=](not_null<QEvent*> event) {
		return (event->type() == QEvent::KeyPress);
	}) | rpl::on_next([=](not_null<QEvent*> e) {
		auto keyEvent = static_cast<QKeyEvent*>(e.get());
		const auto key = keyEvent->key();
		const auto isCtrl = keyEvent->modifiers() == Qt::ControlModifier;
		const auto hasModifiers = (Qt::NoModifier !=
			(keyEvent->modifiers()
				& ~(Qt::KeypadModifier | Qt::GroupSwitchModifier)));
		if (key == Qt::Key_O && isCtrl) {
			if (isEditingMessage() && _replaceMedia) {
				startMediaReplace();
			} else {
				_attachRequests.fire({});
			}
			return;
		}
		if (key == Qt::Key_Up && !hasModifiers) {
			if (!isEditingMessage()
				&& _field->empty()
				&& !replyingToMessage().replying()) {
				_editLastMessageRequests.fire(std::move(keyEvent));
				return;
			}
		}
		if (!hasModifiers
			&& ((key == Qt::Key_Up)
				|| (key == Qt::Key_Down)
				|| (key == Qt::Key_PageUp)
				|| (key == Qt::Key_PageDown))) {
			_scrollKeyEvents.fire(std::move(keyEvent));
		}
	}, _wrap->lifetime());

	base::install_event_filter(_wrap.get(), _field->rawTextEdit(), [=](
			not_null<QEvent*> e) {
		using Result = base::EventFilterResult;
		if (e->type() != QEvent::KeyPress) {
			return Result::Continue;
		}
		const auto k = static_cast<QKeyEvent*>(e.get());

		if ((k->modifiers() & kCommonModifiers) == Qt::ControlModifier) {
			const auto isUp = (k->key() == Qt::Key_Up);
			const auto isDown = (k->key() == Qt::Key_Down);
			if (isUp || isDown) {
				if (Platform::IsMac() && !MacCmdReplyImmediately.value()) {
					// Cmd + Up is used instead of Home.
					if ((isUp && (!_field->textCursor().atStart()))
						// Cmd + Down is used instead of End.
						|| (isDown && (!_field->textCursor().atEnd()))) {
						return Result::Continue;
					}
				}
				_replyNextRequests.fire({
					.replyId = replyingToMessage().messageId,
					.direction = (isDown
						? ReplyNextRequest::Direction::Next
						: ReplyNextRequest::Direction::Previous)
				});
				return Result::Cancel;
			}
		}
		return Result::Continue;
	});

	base::install_event_filter(_wrap.get(), _field->rawTextEdit(), [=](
			not_null<QEvent*> e) {
		using Result = base::EventFilterResult;
		if (e->type() != QEvent::KeyPress
			|| !_history
			|| !_regularWindow
			|| !FastButtonsMode()
			|| !session().fastButtonsBots().enabled(_history->peer)
			|| !_field->empty()) {
			return Result::Continue;
		}
		const auto k = static_cast<QKeyEvent*>(e.get());
		const auto key = k->key();
		if (key < Qt::Key_1 || key > Qt::Key_9 || k->modifiers()) {
			return Result::Continue;
		}
		const auto item = _history->lastMessage();
		const auto markup = item ? item->inlineReplyKeyboard() : nullptr;
		const auto link = markup
			? markup->getLinkByIndex(key - Qt::Key_1)
			: nullptr;
		if (!link) {
			return Result::Continue;
		}
		ActivateClickHandler(_wrap.get(), link, {
			Qt::LeftButton,
			QVariant::fromValue(ClickHandlerContext{
				.itemId = item->fullId(),
				.sessionWindow = base::make_weak(_regularWindow),
			}),
		});
		return Result::Cancel;
	});

	base::install_event_filter(_wrap.get(), _field, [=](
			not_null<QEvent*> e) {
		using Result = base::EventFilterResult;
		return (e->type() == QEvent::KeyPress
			&& static_cast<QKeyEvent*>(e.get())->key() == Qt::Key_Escape)
			? Result::Cancel
			: Result::Continue;
	});
}

void ComposeControls::initField() {
	updateSubmitSettings();
	_field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers modifiers) {
		// Classify each submit once, before anyone handles it: a send
		// clears the field, so checking emptiness later would see an
		// empty field and send once more (marking as read).
		if (_mode == Mode::Normal
			&& !isEditingMessage()
			&& !_voiceRecordBar->isListenState()
			&& getTextWithAppliedMarkdown().text.isEmpty()) {
			_scrollToMaxRequests.fire(adjustedSupportSendOptions(modifiers));
		} else {
			_fieldSubmits.fire_copy(modifiers);
		}
	}, _field->lifetime());
	_field->cancelled(
	) | rpl::on_next([=] {
		escape();
	}, _field->lifetime());
	_field->changes(
	) | rpl::on_next([=] {
		_aiRewrite->clearAppliedFromEditor();
		fieldChanged();
		updateAiButtonVisibility();
		updateSendAsFileVisibility();
		updateExpandButtonVisibility();
	}, _field->lifetime());
	Data::AmPremiumValue(&session()) | rpl::on_next([=] {
		checkCharsLimitation();
		updateAiButtonVisibility();
		updateSendAsFileVisibility();
		updateExpandButtonVisibility();
		updateSendLockBadge();
	}, _wrap->lifetime());
#ifdef Q_OS_MACOS
	// Removed an ability to insert text from the menu bar
	// when the field is hidden.
	_field->shownValue(
	) | rpl::on_next([=](bool shown) {
		_field->setEnabled(shown);
	}, _field->lifetime());
#endif // Q_OS_MACOS
	_chatStyle = InitMessageField(_show, _field, [=](not_null<DocumentData*> emoji) {
		if (_history
			&& Data::AllowEmojiWithoutPremium(_history->peer, emoji)) {
			return true;
		}
		if (_unavailableEmojiPasted) {
			_unavailableEmojiPasted(emoji);
		}
		return false;
	});
	if (ComposeOuterMargin(_st)) {
		CenterMessageFieldText(_field);
	}
	_fieldHeight = std::make_unique<ExtrasUi::FieldHeightAnimation>(
		_field,
		MessageFieldMinHeight(),
		st::historyComposeFieldMaxHeight,
		[=] {
			updateHeight();
			updateAiButtonVisibility();
			updateSendAsFileVisibility();
			updateExpandButtonVisibility();
		});
	InitMessageFieldFade(_field, _st.field.textBg);
	_field->setEditLinkCallback(
		DefaultEditLinkCallback(_show, _field, &_st.boxField));
	_field->setEditLanguageCallback(DefaultEditLanguageCallback(_show));

	const auto rawTextEdit = _field->rawTextEdit().get();
	rpl::merge(
		_field->scrollTop().changes() | rpl::to_empty,
		base::qt_signal_producer(
			rawTextEdit,
			&QTextEdit::cursorPositionChanged)
	) | rpl::on_next([=] {
		saveDraftDelayed();
	}, _field->lifetime());
}

void ComposeControls::updateSubmitSettings() {
	const auto settings = _isInlineBot
		? Ui::InputField::SubmitSettings::None
		: Core::App().settings().sendSubmitWay();
	_field->setSubmitSettings(settings);
}

void ComposeControls::initFieldAutocomplete() {
	_emojiSuggestions = nullptr;
	_autocomplete = nullptr;
	if (!_history || _features.emojiOnlyPanel) {
		return;
	}
	ChatHelpers::InitFieldAutocomplete(_autocomplete, {
		.parent = _parent,
		.show = _show,
		.field = _field.get(),
		.stOverride = &_st.tabbed,
		.peer = _history->peer,
		.features = [=] {
			auto result = _features;
			if (_inlineBot && !_inlineLookingUpBot) {
				result.autocompleteMentions = false;
				result.autocompleteHashtags = false;
				result.autocompleteCommands = false;
			}
			if (isEditingMessage()) {
				result.autocompleteCommands = false;
				result.suggestStickersByEmoji = false;
			}
			return result;
		},
		.sendMenuDetails = [=] { return sendMenuDetails(); },
		.stickerChoosing = [=] {
			_sendActionUpdates.fire({
				.type = Api::SendProgressType::ChooseSticker,
			});
		},
		.stickerChosen = [=](ChatHelpers::FileChosen &&data) {
			_fileChosen.fire(std::move(data));
		},
		.setText = [=](TextWithTags text) { setText(text); },
		.sendBotCommand = [=](QString command) {
			if (showEphemeralScheduleError(command)) {
				return false;
			}
			_sendCommandRequests.fire_copy(command);
			return true;
		},
		.processShortcut = (_processShortcut
			? Fn<void(QString)>([=](QString shortcut) {
				_processShortcut(shortcut);
			})
			: nullptr),
		.moderateKeyActivateCallback = (_moderateKeyActivateCallback
			? Fn<bool(int)>([=](int key) {
				return _moderateKeyActivateCallback(key);
			})
			: nullptr),
	});
	const auto allow = [=](not_null<DocumentData*> emoji) {
		return Data::AllowEmojiWithoutPremium(_history->peer, emoji);
	};
	_emojiSuggestions.reset(Ui::Emoji::SuggestionsController::Init(
		_panelsParent,
		_field,
		_session,
		{
			.suggestCustomEmoji = true,
			.allowCustomWithoutPremium = allow,
			.st = &_st.suggestions,
		}));
}

void ComposeControls::updateFieldPlaceholder() {
	_voiceRecordBar->setPauseInsteadSend(_history
		&& _history->peer->starsPerMessageChecked() > 0);

	if (!isEditingMessage() && _isInlineBot) {
		_field->setPlaceholder(
			rpl::single(_inlineBot->botInfo->inlinePlaceholder.mid(1)),
			_inlineBotUsername.size() + 2);
		return;
	}

	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(replyingToMessage().messageId);
	auto normal = [&]() -> rpl::producer<QString> {
		const auto peer = _history ? _history->peer.get() : nullptr;
		if (isEditingMessage()) {
			return tr::lng_edit_message_text();
		} else if (!peer) {
			return tr::lng_message_ph();
		} else if (const auto stars = ephemeralReply
			? 0
			: peer->starsPerMessageChecked()) {
			return tr::lng_message_stars_ph(
				lt_count,
				rpl::single(stars * 1.));
		} else if (const auto channel = peer->asChannel()
			; channel
			|| (_mode == Mode::Normal
				&& peer->isForum()
				&& Data::IsBotCreatesTopics(peer))) {
			const auto realReplyTo = replyingToMessage();
			const auto replyTo = realReplyTo.replying()
				? realReplyTo
				: replyingToMessageExternal();
			const auto replyToMessage = (replyTo.messageId.peer == peer->id)
				? session().data().message(replyTo.messageId)
				: nullptr;
			const auto topicRootId = replyToMessage
				? replyToMessage->topicRootId()
				: replyTo.topicRootId;
			if (!channel
				&& (!topicRootId
					|| topicRootId == Data::ForumTopic::kGeneralId)) {
				return tr::lng_bot_off_thread_ph();
			} else if (peer->isForum() && topicRootId && !_topicRootId) {
				auto topic = static_cast<Data::ForumTopic*>(nullptr);
				if (const auto forum = peer->forum()) {
					topic = forum->enforceTopicFor(topicRootId);
				}
				const auto topicTitle = [=](const Data::ForumTopic *topic) {
					return (topic && !topic->title().isEmpty())
						? topic->title()
						: (topicRootId == Data::ForumTopic::kGeneralId)
						? u"General"_q
						: u"Topic"_q;
				};
				auto title = rpl::single(topicTitle(topic))
					| rpl::then(session().changes().topicUpdates(
						Data::TopicUpdate::Flag::Title
					) | rpl::filter([=](const Data::TopicUpdate &update) {
						return (update.topic->peer() == peer)
							&& (update.topic->rootId() == topicRootId);
					}) | rpl::map([=](const Data::TopicUpdate &update) {
						return topicTitle(update.topic);
					}));
				const auto phrase = replyTo.messageId
					? tr::lng_forum_reply_in
					: tr::lng_forum_message_in;
				return phrase(
					lt_topic,
					std::move(title));
			} else if (!channel) {
				return tr::lng_message_ph();
			} else if (channel->isBroadcast()) {
				return session().data().notifySettings().silentPosts(channel)
					? tr::lng_broadcast_silent_ph()
					: tr::lng_broadcast_ph();
			} else if (channel->adminRights() & ChatAdminRight::Anonymous) {
				return tr::lng_send_anonymous_ph();
			} else {
				return tr::lng_message_ph();
			}
		} else {
			return tr::lng_message_ph();
		}
	}();
	_field->setPlaceholder(rpl::combine(
		_fieldCustomPlaceholder.value(),
		std::move(normal)
	) | rpl::map([](const QString &custom, const QString &normal) {
		return custom.isEmpty() ? normal : custom;
	}));
	updateSendButtonType();
}

void ComposeControls::updateSilentBroadcast() {
	if (!_silent || !_history) {
		return;
	}
	const auto &peer = _history->peer;
	if (!session().data().notifySettings().silentPostsUnknown(peer)) {
		_silent->setChecked(
			session().data().notifySettings().silentPosts(peer));
		updateFieldPlaceholder();
	}
}

bool ComposeControls::suppressSendAction() const {
	if (!_history) {
		return false;
	}
	const auto &ephemeral = session().ephemeralMessages();
	return ephemeral.isEphemeralBotReply(replyingToMessage().messageId)
		|| ephemeral.hasEphemeralCommand(
			_history->peer,
			_field->getLastText());
}

void ComposeControls::fieldChanged() {
	if (_stashHintManager) {
		const auto save = bool(_textUpdateEvents & TextUpdateEvent::SaveDraft);
		const auto sendTyping = bool(
			_textUpdateEvents & TextUpdateEvent::SendTyping);
		_stashHintManager->trackChange(save && sendTyping);
	}
	const auto typing = (!_inlineBot
		&& !_header->isEditingMessage()
		&& (_textUpdateEvents & TextUpdateEvent::SendTyping)
		&& !suppressSendAction());
	const auto giftToUserVisible = _giftToUser
		&& !_giftToUser->isHidden();
	const auto silentVisible = _silent && !_silent->isHidden();
	const auto scheduledVisible = _scheduled && !_scheduled->isHidden();
	const auto ttlVisible = _ttlInfo && _ttlInfo->isVisible();
	updateSendButtonType();
	_hasSendText = _field->isVisible() && HasSendText(_field);
	_fieldCharsCountManager.setCount(Ui::ComputeFieldCharacterCount(_field));
	const auto menuRefreshed = refreshBotMenuButton();
	const auto likeShown = updateLikeShown();
	// Must repeat the rule from updateControlsVisibility().
	const auto hideExtra = hideExtraButtons()
		|| isEditingMessage()
		|| textExceedsMaxSize();
	const auto refreshControls = menuRefreshed
		|| likeShown
		|| (giftToUserVisible != (_giftToUser
			&& (_mode == Mode::Normal)
			&& !hideExtra))
		|| (silentVisible != (_silent && !hideExtra))
		|| (scheduledVisible != (_scheduled && !hideExtra))
		|| (ttlVisible != (_ttlInfo && !hideExtra));
	if (refreshControls) {
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	}
	InvokeQueued(_field.get(), [=] {
		updateInlineBotQuery();
		if ((!_autocomplete || !_autocomplete->stickersEmoji())
			&& typing
			&& _hasSendText.current()) {
			_sendActionUpdates.fire({ Api::SendProgressType::Typing });
		}
	});

	checkCharsLimitation();

	_saveCloudDraftTimer.cancel();
	if (bypassNormalDraftHandling()) {
		return;
	}
	if (!(_textUpdateEvents & TextUpdateEvent::SaveDraft)) {
		return;
	}
	const auto binding = draftBinding();
	if (_draftWriter.take(binding, false)) {
		registerDraftSource();
	} else if (Controls::SavesThroughHistory(binding, _regularWindow)) {
		// A source here would hide the text saved by another window.
		saveFieldToHistoryLocalDraft(false);
	} else if (Controls::NormalDraftFree(binding, _regularWindow)) {
		using Section = Dialogs::EntryState::Section;
		const auto section = _currentDialogsEntryState.section;
		if ((section == Section::Replies)
			|| (section == Section::History && !binding.topicRootId)) {
			registerDraftSource();
		}
	}
	const auto key = draftKeyCurrent();
	if (key
		&& (key == _draftHeldByRecording)
		&& _hasSendText.current()
		&& !_voiceRecordBar->isActive()) {
		// The field can't be changed while it reports its own change.
		Ui::PostponeCall(_field.get(), [=] {
			if (key != _draftHeldByRecording || key != draftKeyCurrent()) {
				return;
			}
			_draftHeldByRecording = Data::DraftKey::None();
			if (const auto draft = Controls::TakeHeldDraft(
					_history,
					key,
					_field)) {
				setFieldText(
					draft->textWithTags,
					TextUpdateEvent::SaveDraft,
					FieldHistoryAction::NewEntry);
				if (_preview) {
					_preview->apply(draft->webpage, true);
				}
			}
		});
	}
	_saveDraftText = true;
	saveDraft(true);
}

void ComposeControls::cancelForward() {
	_history->setForwardDraft(_topicRootId, _monoforumPeerId, {});
	updateForwarding();
}

rpl::producer<SendActionUpdate> ComposeControls::sendActionUpdates() const {
	return rpl::merge(
		_sendActionUpdates.events(),
		_voiceRecordBar->sendActionUpdates()
	) | rpl::filter([=](const SendActionUpdate &update) {
		return update.cancel || !suppressSendAction();
	});
}

void ComposeControls::initTabbedSelector() {
	if (!_regularWindow
		|| !_features.commonTabbedPanel
		|| _regularWindow->hasTabbedSelectorOwnership()) {
		createTabbedPanel();
	} else {
		setTabbedPanel(nullptr);
	}

	_tabbedSelectorToggle->addClickHandler([=] {
		if (_tabbedPanel && _tabbedPanel->isHidden()) {
			_tabbedPanel->showAnimated();
		} else {
			toggleTabbedSelectorMode();
		}
	});

	const auto wrap = _wrap.get();

	base::install_event_filter(wrap, _selector, [=](not_null<QEvent*> e) {
		if (_tabbedPanel && e->type() == QEvent::ParentChange) {
			setTabbedPanel(nullptr);
		}
		return base::EventFilterResult::Continue;
	});

	_selector->emojiChosen(
	) | rpl::on_next([=](ChatHelpers::EmojiChosen data) {
		Ui::InsertEmojiAtCursor(_field->textCursor(), data.emoji);
	}, wrap->lifetime());

	rpl::merge(
		_selector->fileChosen(),
		_selector->customEmojiChosen(),
		_stickerOrEmojiChosen.events()
	) | rpl::on_next([=](ChatHelpers::FileChosen &&data) {
		if (const auto info = data.document->sticker()
			; info && info->setType == Data::StickersType::Emoji) {
			if (data.document->isPremiumEmoji()
				&& !session().premium()
				&& (!_history
					|| !Data::AllowEmojiWithoutPremium(
						_history->peer,
						data.document))) {
				if (_unavailableEmojiPasted) {
					_unavailableEmojiPasted(data.document);
				}
			} else {
				ChatHelpers::InsertEmojiFromPicker(_field, data);
			}
		} else if (data.needsCaption && _history) {
			if (_gifCaptionRequested) {
				_gifCaptionRequested();
			}
			const auto document = data.document;
			const auto from = data.messageSendingFrom;
			Ui::SendGifWithCaption(
				_show,
				_field,
				document,
				_history->peer,
				sendMenuDetails(),
				crl::guard(_field, [=](
						Api::SendOptions options,
						TextWithTags caption,
						Ui::PreparedList &&edited) {
					if (!edited.files.empty()) {
						if (_sendAsFileConfirmed) {
							_sendAsFileConfirmed(
								Ui::MakeSingleFileBundle(std::move(edited)),
								options);
						}
						return;
					}
					const auto effectiveFrom = options.scheduled
						? Ui::MessageSendingAnimationFrom()
						: from;
					_fileChosen.fire({
						.document = document,
						.options = options,
						.messageSendingFrom = effectiveFrom,
						.caption = std::move(caption),
					});
				}));
		} else {
			_fileChosen.fire(std::move(data));
		}
	}, wrap->lifetime());

	_selector->photoChosen(
	) | rpl::start_to_stream(_photoChosen, wrap->lifetime());

	_selector->inlineResultChosen(
	) | rpl::start_to_stream(_inlineResultChosen, wrap->lifetime());

	_selector->contextMenuRequested(
	) | rpl::on_next([=] {
		_selector->showMenuWithDetails(sendMenuDetails());
	}, wrap->lifetime());

	_selector->choosingStickerUpdated(
	) | rpl::on_next([=](ChatHelpers::TabbedSelector::Action action) {
		_sendActionUpdates.fire({
			.type = Api::SendProgressType::ChooseSticker,
			.cancel = (action == ChatHelpers::TabbedSelector::Action::Cancel),
		});
	}, wrap->lifetime());
}

void ComposeControls::initSendButton() {
	Iv::Editor::SetupSendLockBadge(
		_send.get(),
		st::ivComposeSendLockBadgePosition,
		_sendLockBadge.events());

	rpl::combine(
		_slowmodeSecondsLeft.value(),
		_sendDisabledBySlowmode.value()
	) | rpl::on_next([=] {
		updateSendButtonType();
	}, _send->lifetime());

	Core::App().mediaDevices().recordAvailabilityValue(
	) | rpl::on_next([=](Webrtc::RecordAvailability value) {
		_recordAvailability = value;
		updateSendButtonType();
		// 设备检测是异步的，结果到达后按新状态重建录制项。
		if (_history) {
			if (_attachBotsMenu && _attachBotsMenu->deferRefresh([=] {
				updateAttachBotsMenu();
			})) {
				return;
			}
			updateAttachBotsMenu();
		}
	}, _send->lifetime());

	session().changes().historyUpdates(
		Data::HistoryUpdate::Flag::StreamedDrafts
		| Data::HistoryUpdate::Flag::ClientSideMessages
	) | rpl::filter([=](const Data::HistoryUpdate &update) {
		return (_history == update.history.get());
	}) | rpl::on_next([=] {
		updateSendButtonType();
	}, _send->lifetime());

	_send->finishAnimating();

	_send->clicks(
	) | rpl::on_next([=] {
		if (_send->type() == Ui::SendButton::Type::Cancel) {
			cancelInlineBot();
		} else if (_send->type() == Ui::SendButton::Type::Stop) {
			stopStreamedDraft();
		}
	}, _send->lifetime());

	const auto send = crl::guard(_send.get(), [=](Api::SendOptions options) {
		_sendCustomRequests.fire(std::move(options));
	});
	setupSendMenu(_send.get(), send);

	_send->widthValue() | rpl::skip(1) | rpl::on_next([=] {
		updateControlsGeometry(_wrap->size());
	}, _send->lifetime());
}

void ComposeControls::setupSendMenu(
		not_null<Ui::RpWidget*> button,
		Fn<void(Api::SendOptions)> send) {
	using namespace SendMenu;
	const auto sendAction = [=](Action action, Details details) {
		if (action.type == ActionType::ChangePrice) {
			_chosenStarsCount = details.price.value_or(0);
			updateSendButtonType();
		} else if (action.type == ActionType::CaptionUp
			|| action.type == ActionType::CaptionDown
			|| action.type == ActionType::SpoilerOn
			|| action.type == ActionType::SpoilerOff
			|| action.type == ActionType::EditCover
			|| action.type == ActionType::RemoveCover) {
			_header->mediaEditManagerApply(action);
		} else if (action.type == ActionType::ReplyToForward) {
			_replyToForwardRequests.fire({});
		} else if (_aiRewrite->handleMenuAction(
				action,
				details,
				_parent,
				[=] { showAiComposeBox(); })
			|| ((button.get() == _send.get()) && _aiRewrite->cancelActive())) {
			return;
		} else {
			if (action.type != ActionType::Send
				&& _showScheduleSendError
				&& _showScheduleSendError()) {
				return;
			}
			SendMenu::DefaultCallback(_show, send)(action, details);
		}
	};
	SendMenu::SetupMenuAndShortcuts(
		button,
		_show,
		[=] {
			auto result = sendButtonMenuDetails();
			result.replyToForward = (button == _send.get())
				&& canReplyToForward();
			if (button != _send.get()) {
				result.aiCompose = AiComposeState::None;
			}
			return result;
		},
		sendAction,
		&_st.tabbed.menu,
		&_st.tabbed.icons);
}

void ComposeControls::initSendAsButton(
		not_null<PeerData*> peer,
		std::shared_ptr<Data::GroupCall> videoStream) {
	using namespace rpl::mappers;
	using namespace Main;

	// SendAsPeers::shouldChoose checks Data::CanSendAnything(PeerData*).
	const auto key = SendAsKey{
		peer,
		videoStream ? SendAsType::VideoStream : SendAsType::Message,
	};
	rpl::combine(
		rpl::single(key) | rpl::then(
			session().sendAsPeers().updated() | rpl::filter(_1 == key)
		),
		(videoStream
			? rpl::single(true)
			: Data::CanSendAnythingValue(key.peer, false))
	) | rpl::skip(1) | rpl::on_next([=] {
		if (updateSendAsButton(videoStream)) {
			updateControlsVisibility();
			updateControlsGeometry(_wrap->size());
			orderControls();
		}
	}, _historyLifetime);

	updateSendAsButton(videoStream);
}

void ComposeControls::cancelInlineBot() {
	const auto &textWithTags = _field->getTextWithTags();
	if (textWithTags.text.size() > _inlineBotUsername.size() + 2) {
		setFieldText(
			{ '@' + _inlineBotUsername + ' ', TextWithTags::Tags() },
			TextUpdateEvent::SaveDraft,
			Ui::InputField::HistoryAction::NewEntry);
	} else {
		clearFieldText(
			TextUpdateEvent::SaveDraft,
			Ui::InputField::HistoryAction::NewEntry);
	}
}

void ComposeControls::stopStreamedDraft() {
	if (const auto streamed = _history
			? _history->streamedDraftsIfExists()
			: nullptr) {
		streamed->requestStop(_topicRootId);
	}
	InvokeQueued(_wrap.get(), [=] {
		updateSendButtonType();
	});
}

void ComposeControls::clearInlineBot() {
	if (_inlineBot || _inlineLookingUpBot) {
		_inlineBot = nullptr;
		_inlineLookingUpBot = false;
		inlineBotChanged();
		_field->finishAnimating();
	}
	if (_inlineResults) {
		_inlineResults->clearInlineBot();
	}
	if (_autocomplete) {
		_autocomplete->requestRefresh();
	}
}

void ComposeControls::inlineBotChanged() {
	const auto isInlineBot = (_inlineBot && !_inlineLookingUpBot);
	if (_isInlineBot != isInlineBot) {
		_isInlineBot = isInlineBot;
		updateFieldPlaceholder();
		updateSubmitSettings();
		if (_autocomplete) {
			_autocomplete->requestRefresh();
		}
	}
}

void SetupRestrictionView(
		not_null<Ui::RpWidget*> widget,
		not_null<const style::ComposeControls*> st,
		std::shared_ptr<ChatHelpers::Show> show,
		not_null<PeerData*> peer,
		rpl::producer<Controls::WriteRestriction> restriction,
		Fn<void(QPainter &p, QRect clip)> paintBackground) {
	struct State {
		std::unique_ptr<Ui::FlatLabel> label;
		std::unique_ptr<Ui::AbstractButton> button;
		std::unique_ptr<Ui::RoundButton> unlock;
		std::unique_ptr<Ui::RpWidget> icon;
		Fn<void()> updateGeometries;
	};
	const auto state = widget->lifetime().make_state<State>();
	state->updateGeometries = [=] {
		if (state->button && !state->unlock) {
			state->button->setGeometry(widget->rect());
		}
		if (!state->label) {
			return;
		} else if (state->unlock) {
			const auto available = widget->width()
				- st->like.width
				- st::historySendRight
				- state->unlock->width()
				- st->premiumRequired.buttonSkip
				- st->premiumRequired.position.x();
			state->label->resizeToWidth(available);
			state->label->moveToLeft(
				st->premiumRequired.position.x(),
				st->premiumRequired.position.y(),
				widget->width());
			const auto left = st->premiumRequired.position.x()
				+ std::min(available, state->label->textMaxWidth())
				+ st->premiumRequired.buttonSkip;
			state->unlock->moveToLeft(
				left,
				st->premiumRequired.buttonTop,
				widget->width());
			state->button->setGeometry(QRect(
				QPoint(),
				QSize(left + state->unlock->width(), widget->height())));
			state->icon->moveToLeft(0, 0, widget->width());
		} else {
			const auto left = st::historySendRight;
			state->label->resizeToWidth(widget->width() - 2 * left);
			state->label->moveToLeft(
				left,
				(widget->height() - state->label->height()) / 2,
				widget->width());
		}
	};
	const auto makeLabel = [=](
			const QString &text,
			const style::FlatLabel &st) {
		auto label = std::make_unique<Ui::FlatLabel>(widget, text, st);
		label->show();
		label->setAttribute(Qt::WA_TransparentForMouseEvents);
		label->heightValue(
		) | rpl::on_next(
			state->updateGeometries,
			label->lifetime());
		return label;
	};
	const auto makeUnlock = [=](const QString &text, const QString &name) {
		using namespace Ui;
		auto unlock = std::make_unique<RoundButton>(
			widget,
			rpl::single(text),
			st->premiumRequired.button);
		unlock->show();
		unlock->setAttribute(Qt::WA_TransparentForMouseEvents);
		unlock->setFullRadius(true);
		return unlock;
	};
	const auto makeIcon = [=] {
		auto icon = std::make_unique<Ui::RpWidget>(widget);
		icon->resize(st->premiumRequired.icon.size());
		icon->show();
		icon->paintRequest() | rpl::on_next([st, raw = icon.get()] {
			auto p = QPainter(raw);
			st->premiumRequired.icon.paint(p, {}, raw->width());
		}, icon->lifetime());
		return icon;
	};
	std::move(
		restriction
	) | rpl::distinct_until_changed(
	) | rpl::on_next([=](Controls::WriteRestriction value) {
		using Type = Controls::WriteRestriction::Type;
		if (value.type == Type::Frozen) {
			state->icon = nullptr;
			state->unlock = nullptr;
			state->label = nullptr;
			state->button = FrozenWriteRestriction(
				widget,
				show,
				FrozenWriteRestrictionType::MessageField);
		} else if (const auto lifting = value.boostsToLift) {
			state->icon = nullptr;
			state->unlock = nullptr;
			state->label = nullptr;
			state->button = BoostsToLiftWriteRestriction(
				widget,
				show,
				peer,
				lifting);
		} else if (value.type == Type::Rights) {
			state->icon = nullptr;
			state->unlock = nullptr;
			state->button = nullptr;
			state->label = makeLabel(value.text, st->restrictionLabel);
		} else if (value.type == Type::PremiumRequired) {
			const auto unlock = !value.button.isEmpty();
			state->icon = unlock ? makeIcon() : nullptr;
			state->unlock = unlock
				? makeUnlock(value.button, peer->shortName())
				: nullptr;
			state->button = std::make_unique<Ui::AbstractButton>(widget);
			state->button->setClickedCallback([=] {
				::Settings::ShowPremiumPromoToast(
					show,
					tr::lng_send_non_premium_message_toast(
						tr::now,
						lt_user,
						TextWithEntities{ peer->shortName() },
						lt_link,
						tr::link(
							tr::bold(
								tr::lng_send_non_premium_message_toast_link(
									tr::now))),
						tr::rich),
					u"require_premium"_q);
			});
			state->label = makeLabel(
				value.text,
				unlock ? st->premiumRequired.label : st->restrictionLabel);
		}
		if (state->button) {
			state->button->show();
		}
		state->updateGeometries();
	}, widget->lifetime());

	widget->sizeValue(
	) | rpl::on_next(state->updateGeometries, widget->lifetime());

	widget->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(widget);
		paintBackground(p, clip);
	}, widget->lifetime());
}

void ComposeControls::initWriteRestriction() {
	const auto rescue = [&](QWidget *control) {
		// Fix a crash because of control destruction with its parent.
		if (control && control->parentWidget() == _writeRestricted.get()) {
			control->setParent(_wrap.get());
		}
	};
	rescue(_like);
	rescue(_commentsShown);
	rescue(_starsReaction);
	if (!_history) {
		const auto was = base::take(_writeRestricted);
		updateWrappingVisibility();
		return;
	}
	_writeRestricted = std::make_unique<Ui::RpWidget>(_parent);
	if (ComposeOuterMargin(_st)) {
		ApplyComposeSurface(
			_writeRestricted.get(),
			st::historyComposeCapsuleRadius);
	}
	_writeRestricted->move(_wrap->pos());
	_writeRestricted->resizeToWidth(_wrap->widthNoMargins());
	_writeRestricted->sizeValue() | rpl::on_next([=] {
		if (_like && _like->parentWidget() == _writeRestricted.get()) {
			updateControlsGeometry(_wrap->size());
		}
	}, _writeRestricted->lifetime());
	_writeRestricted->resize(
		_writeRestricted->width(),
		_st.send.inner.height);
	const auto background = [=](QPainter &p, QRect clip) {
		if (HasChatBackdrop(_writeRestricted.get())) {
			return;
		}
		paintBackground(p, _writeRestricted->rect(), clip);
	};
	SetupRestrictionView(
		_writeRestricted.get(),
		&_st,
		_show,
		_history->peer,
		_writeRestriction.value(),
		background);

	_writeRestriction.value(
	) | rpl::on_next([=] {
		refreshSendGiftToggle();
		updateWrappingVisibility();
	}, _writeRestricted->lifetime());
}

void ComposeControls::changeFocusedControl() {
	_focusRequests.fire({});
	if (_regularWindow) {
		_regularWindow->widget()->setInnerFocus();
	}
}

void ComposeControls::initVoiceRecordBar() {
	_voiceRecordBar->recordingStateChanges(
	) | rpl::on_next([=](bool active) {
		if (active) {
			_recording = true;
			changeFocusedControl();
		}
		_field->setDisabled(active);
		updateSendButtonType();
		updateFieldVisibility();
		if (!active) {
			changeFocusedControl();
			_recording = false;
			updateFieldVisibility();
		}
		updateAiButtonVisibility();
		updateSendAsFileVisibility();
		updateExpandButtonVisibility();
	}, _recordingStateLifetime);

	_voiceRecordBar->setRecordingCallbacks([=] {
		return _history ? _history->peer.get() : nullptr;
	}, [=] {
		return _sendActionFactory
			? _sendActionFactory().replyTo.messageId
			: FullMsgId();
	}, [=] {
		return _showSlowmodeError && _showSlowmodeError();
	});

	_voiceRecordBar->setTTLFilter([=] {
		if (_mode == Mode::Scheduled) {
			return false;
		}
		if (const auto peer = _history ? _history->peer.get() : nullptr) {
			if (const auto user = peer->asUser()) {
				if (!user->isSelf() && !user->isBot()) {
					return true;
				}
			}
		}
		return false;
	});

	_voiceRecordBar->recordingTipRequests(
	) | rpl::on_next([=](bool refused) {
		const auto both = Webrtc::RecordAvailability::VideoAndAudio;
		if (refused && _recordAvailability != both) {
			return;
		}
		const auto textOnly = _voiceRecordBar->recordTextOnly();
		if (!textOnly) {
			Core::App().settings().setRecordVideoMessages(
				!Core::App().settings().recordVideoMessages());
		}
		updateSendButtonType();
		if (refused) {
			return;
		}
		switch (_send->type()) {
		case Ui::SendButton::Type::Record:
			_show->showToast((_recordAvailability == both && !textOnly)
				? tr::lng_record_voice_tip(tr::now)
				: tr::lng_record_hold_tip(tr::now));
			break;
		case Ui::SendButton::Type::Round:
			_show->showToast(tr::lng_record_video_tip(tr::now));
			break;
		}
	}, _wrap->lifetime());

	_voiceRecordBar->errors(
	) | rpl::on_next([=](::Media::Capture::Error error) {
		using Error = ::Media::Capture::Error;
		switch (error) {
		case Error::AudioInit:
		case Error::AudioTimeout:
			_show->showToast(tr::lng_record_audio_problem(tr::now));
			break;
		case Error::VideoInit:
		case Error::VideoTimeout:
			_show->showToast(tr::lng_record_video_problem(tr::now));
			break;
		default:
			_show->showToast(u"Unknown error."_q);
			break;
		}
	}, _wrap->lifetime());

	_voiceRecordBar->updateSendButtonTypeRequests(
	) | rpl::on_next([=] {
		updateSendButtonType();
	}, _wrap->lifetime());

	_voiceRecordBar->cancelRequests(
	) | rpl::on_next([=] {
		if (_history && _history->draft(draftKey(DraftType::Normal))) {
			applyDraft();
		}
	}, _wrap->lifetime());

	_voiceRecordBar->sendTextRequests(
	) | rpl::filter([=] {
		const auto key = _features.richEditor
			? draftKey(DraftType::Normal)
			: Data::DraftKey::None();
		return Controls::CanSendLiveText(_show, _history, key, _field);
	}) | rpl::on_next([=](const QString &text) {
		_voiceRecordBar->dismiss();
		setText({ text });
		_sendCustomRequests.fire({});
	}, _wrap->lifetime());

	Shortcuts::Requests(
	) | rpl::filter([=] {
		return Ui::AppInFocus();
	}) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
		using Command = Shortcuts::Command;
		const auto record = recordMenuOptions();
		const auto layerShown = _regularWindow
			&& _regularWindow->isLayerShown();
		const auto coversChat = layerShown
			&& (_currentDialogsEntryState.section
				== Dialogs::EntryState::Section::ShortcutMessages);
		const auto canRecord = _history
			&& (!layerShown || coversChat)
			&& _wrap->isVisible()
			&& showRecordButton()
			&& Data::CanSendAnything(_history->peer, !_topicRootId);
		const auto handle = _wrap->window()->windowHandle();
		const auto focused = QGuiApplication::focusWindow();
		const auto inFront = handle
			&& focused
			&& ((handle == focused)
				|| handle->isAncestorOf(focused, QWindow::ExcludeTransients));
		if (inFront && (canRecord || coversChat)) {
			const auto priority = coversChat ? 2 : 1;
			const auto isVoice = record.voice && request->check(
				Command::RecordVoice,
				priority);
			const auto isRound = !isVoice
				&& record.round
				&& request->check(Command::RecordRound, priority);
			(isVoice || isRound) && request->handle([=] {
				if (canRecord && _voiceRecordBar) {
					startRecordFromMenu(isRound);
					return true;
				}
				return false;
			});
		}
		if (!inFront) {
			return;
		}
		_history
			&& _field
			&& _field->isVisible()
			&& Data::CanSendTexts(_history->peer, !_topicRootId)
			&& request->check(Command::ComposeAiApplyInPlace, 1)
			&& request->handle([=] {
				triggerAiApplyInPlace();
				return true;
			});
		canShowRichEditor()
			&& request->check(Command::ShowRichEditor, 1)
			&& request->handle([=] {
				showRichEditor();
				return true;
			});
		_preview
			&& (_previewShown
				|| _preview->draft().removed
				|| _preview->disabled())
			&& request->check(Command::ToggleWebPagePreview, 1)
			&& request->handle([=] {
				if (_previewShown) {
					_preview->apply({ .removed = true });
				} else if (_preview->disabled()) {
					_preview->setDisabled(false);
				} else {
					_preview->apply({}, true);
				}
				saveDraftWithTextNow();
				return true;
			});
	}, _voiceRecordBar->lifetime());
}

void ComposeControls::initAiButton() {
	_aiButton->hide();
	_aiButton->setAccessibleName(tr::lng_ai_compose_title(tr::now));
	_aiButton->setClickedCallback([=] {
		if (_aiTooltipManager) {
			_aiTooltipManager->hideAndRemember();
		}
		updateAiButtonVisibility();
		showAiComposeBox();
	});

	_aiTooltipManager = std::make_unique<Controls::AiTooltipManager>(
		_parent,
		_aiButton,
		tr::lng_ai_compose_tooltip(tr::rich),
		"ai_compose_tooltip_hidden"_cs);
}

void ComposeControls::initSendAsFileButton() {
	if (!_sendAsFile) {
		return;
	}
	_sendAsFile->hide();
	_sendAsFile->setClickedCallback([=] {
		if (_sendAsFileTooltipManager) {
			_sendAsFileTooltipManager->hideAndRemember();
		}
		fireSendTextAsFile(_field->getTextWithTags().text);
	});

	_sendAsFileTooltipManager = std::make_unique<Controls::AiTooltipManager>(
		_parent,
		_sendAsFile,
		tr::lng_send_as_file_tooltip(tr::rich),
		"send_as_file_tooltip_hidden"_cs);
}

void ComposeControls::initDiscardRichDraftButton() {
	_discardRichDraft->hide();
	_richDraftPreview->shownValue(
	) | rpl::on_next([=] {
		updateDiscardRichDraftVisibility();
	}, _wrap->lifetime());
	_discardRichDraft->setAccessibleName(
		tr::lng_record_lock_discard(tr::now));
	_discardRichDraft->setClickedCallback([=] {
		if (!shouldShowRichDraftPreview()) {
			return;
		} else if (base::IsCtrlPressed()) {
			clearRichDraft();
			return;
		}
		_show->show(Ui::MakeConfirmBox({
			.text = tr::lng_iv_editor_discard_draft_sure(tr::now),
			.confirmed = crl::guard(_wrap.get(), [=](Fn<void()> close) {
				clearRichDraft();
				close();
			}),
			.confirmText = tr::lng_record_lock_discard(),
			.confirmStyle = &st::attentionBoxButton,
		}));
	});
}

void ComposeControls::initExpandButton() {
	_expand->hide();
	_expand->setAccessibleName(tr::lng_article_menu_item(tr::now));
	_expand->setClickedCallback([=] {
		showRichEditor();
	});
}

void ComposeControls::showRichEditor() {
	if (!_regularWindow || !_history || !_sendActionFactory) {
		return;
	}
	_aiRewrite->cancel();
	if (isEditingMessage()) {
		const auto item = _history->owner().message(_header->editMsgId());
		if (item) {
			Iv::Editor::ShowEditFromFieldBox(
				_regularWindow,
				item,
				_sendActionFactory(),
				getTextWithAppliedMarkdown(),
				crl::guard(_wrap.get(), [=] {
					cancelEditMessage();
				}));
		}
		return;
	}
	if (_mode == Mode::Scheduled) {
		using Options = Iv::Editor::ComposeBoxOptions;
		Iv::Editor::ShowComposeBox(
			_regularWindow,
			_history->peer,
			_sendActionFactory(),
			sendMenuDetails(),
			getTextWithAppliedMarkdown(),
			crl::guard(_wrap.get(), [=] {
				migrateScheduledFieldToRichEditor();
			}),
			Options{
				.scope = Options::Scope::Detached,
				.initialPaste = _pendingRichPaste,
				.submitPolicy = Options::SubmitPolicy::Schedule,
				.returnText = crl::guard(
					_wrap.get(),
					[=](TextWithTags text) {
						if (isEditingMessage()) {
							return false;
						}
						restoreText(text);
						return true;
					}),
			});
		return;
	}
	if (_currentDialogsEntryState.section
			== Dialogs::EntryState::Section::ShortcutMessages) {
		if (!isShortcutComposeEligible()) {
			return;
		}
		const auto expectedShortcutId = _shortcutId;
		auto action = _sendActionFactory();
		if (!isShortcutComposeEligible()
			|| _shortcutId != expectedShortcutId
			|| action.options.shortcutId != expectedShortcutId) {
			return;
		}
		auto fieldText = getTextWithAppliedMarkdown();
		using Options = Iv::Editor::ComposeBoxOptions;
		Iv::Editor::ShowComposeBox(
			_regularWindow,
			_history->peer,
			std::move(action),
			sendMenuDetails(),
			std::move(fieldText),
			crl::guard(_wrap.get(), [=] {
				migrateShortcutFieldToRichEditor(expectedShortcutId);
			}),
			Options{
				.scope = Options::Scope::Detached,
				.initialPaste = _pendingRichPaste,
				.returnText = crl::guard(
					_wrap.get(),
					[=](TextWithTags text) {
						if (!isShortcutComposeEligible()
							|| _shortcutId != expectedShortcutId) {
							return false;
						}
						restoreText(text);
						return true;
					}),
			});
		return;
	}
	if (_currentDialogsEntryState.section
			== Dialogs::EntryState::Section::WelcomeMessages) {
		if (!isWelcomeComposeEligible()) {
			return;
		}
		using Options = Iv::Editor::ComposeBoxOptions;
		Iv::Editor::ShowComposeBox(
			_regularWindow,
			_history->peer,
			_sendActionFactory(),
			sendMenuDetails(),
			getTextWithAppliedMarkdown(),
			crl::guard(_wrap.get(), [=] {
				migrateWelcomeFieldToRichEditor();
			}),
			Options{
				.scope = Options::Scope::Detached,
				.initialPaste = _pendingRichPaste,
				.returnText = crl::guard(
					_wrap.get(),
					[=](TextWithTags text) {
						if (!isWelcomeComposeEligible()) {
							return false;
						}
						restoreText(text);
						return true;
					}),
				.welcomeTemplates = true,
			});
		return;
	}
	if (_mode != Mode::Normal || !hasRichDraftThreadScope()) {
		return;
	}
	Iv::Editor::ShowComposeBox(
		_regularWindow,
		_history->peer,
		_sendActionFactory(),
		sendMenuDetails(),
		getTextWithAppliedMarkdown(),
		crl::guard(_wrap.get(), [=] {
			migrateFieldToRichEditor();
		}),
		Iv::Editor::ComposeBoxOptions{
			.initialPaste = _pendingRichPaste,
		});
}

void ComposeControls::setSendAsFileConfirmed(
		Fn<void(std::shared_ptr<Ui::PreparedBundle>, Api::SendOptions)> confirmed,
		Fn<void(not_null<SendFilesBox*>, Fn<void()>)> setupBox) {
	_sendAsFileConfirmed = std::move(confirmed);
	_sendAsFileSetupBox = std::move(setupBox);
}

void ComposeControls::setSendAsFileReplyTo(
		Fn<SendFilesComposerReply()> replyTo) {
	_sendAsFileReplyTo = std::move(replyTo);
}

void ComposeControls::closeSendAsFileBox(bool restoreText) {
	if (const auto box = _sendAsFileBox.data()) {
		if (!restoreText) {
			box->setCancelledCallback(nullptr);
		}
		box->closeBox();
	}
}

void ComposeControls::fireSendTextAsFile(
		const QString &fileText,
		bool fromPaste) {
	if (!_sendAsFileConfirmed || !_history) {
		return;
	}
	const auto original = _field->getTextWithTags();
	auto list = Ui::PrepareTextAsFile(fileText);
	const auto cancelled = restoreTextCallback(QString());
	const auto peer = _history->peer;
	const auto sendType = (_mode == Mode::Scheduled)
		? (CanScheduleUntilOnline(peer)
			? Api::SendType::ScheduledToUser
			: Api::SendType::Scheduled)
		: Api::SendType::Normal;
	auto confirmed = [=, callback = _sendAsFileConfirmed](
			std::shared_ptr<Ui::PreparedBundle> bundle,
			Api::SendOptions options,
			FullReplyTo replyTo) {
		if (!replyTo.messageId
				&& replyingToMessage().messageId) {
			cancelReplyMessage();
		}
		callback(std::move(bundle), options);
	};
	auto box = Box<SendFilesBox>(SendFilesBoxDescriptor{
		.show = _show,
		.list = std::move(list),
		.caption = TextWithTags{},
		.toPeer = peer,
		.limits = DefaultLimitsForPeer(peer),
		.check = DefaultCheckForPeer(_show, peer),
		.sendType = sendType,
		.sendMenuDetails = _sendMenuDetails,
		.stOverride = &_st,
		.confirmed = std::move(confirmed),
		.cancelled = cancelled,
		.replyTo = replyingToMessage(),
	});
	box->setComposerReplyTo(_sendAsFileReplyTo);
	box->takeTextWithTagsRequests(
	) | rpl::on_next(crl::guard(_field, [=](TextWithTags &&caption) {
		restoreText(JoinDraftTexts(original, caption));
	}), box->lifetime());
	_sendAsFileBox = box.data();
	if (_sendAsFileSetupBox) {
		_sendAsFileSetupBox(box.data(), fromPaste ? cancelled : nullptr);
	}
	_show->show(std::move(box));
}

bool ComposeControls::checkLargeTextPaste(
		not_null<const QMimeData*> data,
		Ui::InputField::MimeAction action) {
	const auto result = Ui::CheckLargeTextPaste(&session(), _field, data);
	if (!result.exceeds) {
		return false;
	}
	if (action == Ui::InputField::MimeAction::Check) {
		return true;
	}
	fireSendTextAsFile(result.resultingText, true);
	return true;
}

void ComposeControls::updateWrappingVisibility() {
	const auto &restriction = _writeRestriction.current();
	const auto restricted = !restriction.empty() && _writeRestricted;
	using Type = HistoryView::Controls::WriteRestrictionType;
	const auto hidden = _hidden.current()
		|| (restriction.type == Type::Hidden);
	if (restricted) {
		_voiceRecordBar->dismiss();
	}
	if (_writeRestricted) {
		_writeRestricted->setVisible(!hidden && restricted);
	}
	_wrap->setVisible(!hidden && !restricted);
	updateControlsParents();
	updateAiButtonVisibility();
	updateSendAsFileVisibility();
	updateExpandButtonVisibility();
	updateDiscardRichDraftVisibility();
	if (!hidden && !restricted) {
		updateControlsGeometry(_wrap->size());
		_wrap->raise();
		raisePanels();
	}
}

auto ComposeControls::baseSendButtonType() const {
	using Type = Ui::SendButton::Type;
	return (_mode == Mode::Normal) ? Type::Send : Type::Schedule;
}

auto ComposeControls::computeSendButtonType() const {
	using Type = Ui::SendButton::Type;

	if (_header->isEditingMessage()) {
		return Type::Save;
	} else if (_isInlineBot) {
		return Type::Cancel;
	} else if (showRecordButton()) {
		const auto both = Webrtc::RecordAvailability::VideoAndAudio;
		const auto video = Core::App().settings().recordVideoMessages();
		return (video
			&& _recordAvailability == both
			&& !_voiceRecordBar->recordTextOnly())
			? Type::Round
			: Type::Record;
	} else if (showEditStarsButton()) {
		return Type::EditPrice;
	}
	return baseSendButtonType();
}

bool ComposeControls::sendButtonSends() const {
	return (_send->type() == baseSendButtonType());
}

bool ComposeControls::submitSends() const {
	return (computeSendButtonType() == baseSendButtonType());
}

bool ComposeControls::showStopButton() const {
	using Type = Ui::SendButton::Type;
	const auto type = computeSendButtonType();
	if (_mode != Mode::Normal
		|| (_send->isDown() && _send->type() != Type::Stop)
		|| !_voiceRecordBar->isHidden()
		|| type == Type::Save
		|| type == Type::Cancel) {
		return false;
	}
	const auto streamed = _history
		? _history->streamedDraftsIfExists()
		: nullptr;
	return streamed && streamed->stoppableFor(_topicRootId);
}

SendMenu::Details ComposeControls::sendMenuDetails() const {
	return !_history ? SendMenu::Details() : _sendMenuDetails();
}

SendMenu::Details ComposeControls::saveMenuDetails() const {
	return _header->saveMenuDetails(_field->isVisible() && HasSendText(_field));
}

SendMenu::Details ComposeControls::sendButtonMenuDetails() const {
	if (showStopButton()) {
		return {};
	}
	const auto type = computeSendButtonType();
	if (type == Ui::SendButton::Type::Save) {
		return saveMenuDetails();
	} else if (type == Ui::SendButton::Type::Schedule) {
		return {
			.barePeerId = _history ? _history->peer->id.value : 0,
			.aiCompose = _aiRewrite->menuState(),
		};
	} else if (type != Ui::SendButton::Type::Send) {
		return SendMenu::Details();
	}
	auto result = sendMenuDetails();
	if (!hasSendableContent() && !_previewShown) {
		result.effectAllowed = false;
	}
	if (result.type != SendMenu::Type::Disabled) {
		result.aiCompose = _aiRewrite->menuState();
	}
	return result;
}

bool ComposeControls::canReplyToForward() const {
	return _replyToForwardRequests.has_consumers()
		&& _history
		&& !_history->peer->isBroadcast()
		&& !shownRichMessage()
		&& !showStopButton()
		&& !_voiceRecordBar->isListenState()
		&& !_history->peer->slowmodeApplied()
		&& (computeSendButtonType() == Ui::SendButton::Type::Send)
		&& Api::CanReplyToForward(forwardItems());
}

void ComposeControls::updateSendButtonType() {
	using Type = Ui::SendButton::Type;
	const auto rewriting = _aiRewrite->active();
	const auto type = rewriting
		? baseSendButtonType()
		: showStopButton()
		? Type::Stop
		: computeSendButtonType();
	const auto forbidden = (type == Type::Record || type == Type::Round)
		&& _voiceRecordBar->recordForbidden(type == Type::Round);
	const auto delay = [&] {
		return (!rewriting
			&& type != Type::Cancel
			&& type != Type::Save
			&& type != Type::Stop)
			? _slowmodeSecondsLeft.current()
			: 0;
	}();
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(replyingToMessage().messageId);
	using namespace Calls::Group::Ui;
	const auto &appConfig = _show->session().appConfig();
	const auto starsToSend = [&] {
		if (_chosenStarsCount) {
			return *_chosenStarsCount;
		}
		const auto perMessage = _history
			? _history->peer->starsPerMessageChecked()
			: 0;
		if (!perMessage) {
			return 0;
		}
		const auto richPage = shownRichMessage();
		const auto richMessage = (richPage != nullptr);
		const auto messages = _voiceRecordBar->isListenState()
			? 1
			: ComputeSendingMessagesCount(_history, {
				.forward = &forwardItems(),
				.text = richMessage ? nullptr : &_field->getTextWithTags(),
				.richMessage = richMessage,
			});
		return perMessage * messages;
	}();
	_send->setState({
		.type = (delay > 0) ? Type::Slowmode : type,
		.fillBgOverride = (_chosenStarsCount.value_or(0)
			? Ui::ColorFromSerialized(StarsColoringForCount(
				appConfig.groupCallColorings(),
				*_chosenStarsCount).bgLight)
			: QColor()),
		.slowmodeDelay = delay,
		.starsToSend = ephemeralReply ? 0 : starsToSend,
		.forbidden = forbidden,
	});
	_send->setDisabled(!rewriting
		&& _sendDisabledBySlowmode.current()
		&& (type == Type::Send
			|| type == Type::Record
			|| type == Type::Round));
	updateSendLockBadge();
	_aiRewrite->refresh();
}

void ComposeControls::updateSendLockBadge() {
	const auto page = shownRichMessage();
	_sendLockBadge.fire(page
		&& !session().premium()
		&& Iv::RichPageUsesPremiumFormatting(*page));
}

void ComposeControls::finishAnimating() {
	_send->finishAnimating();
	_voiceRecordBar->finishAnimating();
}

void ComposeControls::updateControlsGeometry(QSize size) {
	const auto &settings = ExtrasSettings::getInstance();
	const auto showSendAs = _sendAs && settings.showSendAsButtonInMessageField();

	const auto oldComposeHeight = composeFieldHeight();
	const auto commentsShown = _commentsShown
		&& !_commentsShown->isHidden();
	const auto giftToUser = _giftToUser
		&& !_giftToUser->isHidden();
	const auto agentFieldSkip = st::historyAgentComposeFieldSkip;
	const auto leftPadding = ComposeOuterMargin(_st)
		? st::historyComposeCapsulePadding
		: (_replaceMedia || (_attachToggle && settings.showAttachButtonInMessageField()) || showSendAs)
		? _st.padding.left()
		: _st.fieldLeft;
	const auto rightPadding = ComposeOuterMargin(_st)
		? st::historyComposeCapsulePadding
		: _st.padding.right();
	const auto fieldWidth = _agentPill
		? size.width() - leftPadding - rightPadding - 2 * agentFieldSkip
		: size.width()
		- (commentsShown
			? (_commentsShown->width() + _st.commentsSkip)
			: 0)
		- leftPadding
		- (_botMenu
			? (st::historyBotMenuSkip + _botMenu->width())
			: 0)
		- (_replaceMedia
			? _replaceMedia->width()
			: (_attachToggle && settings.showAttachButtonInMessageField())
			? _attachToggle->width()
			: 0)
		- (showSendAs ? _sendAs->width() : 0)
		- rightPadding
		- _send->width()
		- (_editStars ? _editStars->width() : 0)
		- (_tabbedSelectorToggle->isHidden()
			? 0
			: _tabbedSelectorToggle->width())
		- (_expand->isHidden() ? 0 : _expand->width())
		- (_aiButton->isHidden() ? 0 : _expand->width())
		- (_likeShown ? _like->width() : 0)
		- ((_silent && !_silent->isHidden()) ? _silent->width() : 0)
		- ((_toggleSuggestPost && !_toggleSuggestPost->isHidden())
			? _toggleSuggestPost->width()
			: 0)
		- (giftToUser ? _giftToUser->width() : 0)
		- ((_scheduled && !_scheduled->isHidden())
			? _scheduled->width()
			: 0)
		- (_botKeyboardShow ? _botKeyboardShow->width() : 0)
		- (_botKeyboardHide ? _botKeyboardHide->width() : 0)
		- ((_ttlInfo
			&& _ttlInfo->isVisible()
			&& settings.showAutoDeleteButtonInMessageField())
			? _ttlInfo->width()
			: 0)
		- (_starsReaction
			? (_st.starsSkip + _starsReaction->width())
			: 0);
	{
		_field->resizeToWidth(fieldWidth);
		if (_richDraftPreview) {
			[[maybe_unused]] const auto previewHeight
				= _richDraftPreview->resizeGetHeight(
				fieldWidth,
				_st.field.heightMin,
				st::historyComposeFieldMaxHeight);
		}
		const auto newComposeHeight = composeFieldHeight();
		if (oldComposeHeight != newComposeHeight) {
			updateHeight();
			return;
		}
	}

	const auto buttonsTop = size.height() - _st.attach.height;

	auto left = 0;
	if (commentsShown) {
		_commentsShown->moveToLeft(left, buttonsTop);
		left += _commentsShown->width() + _st.commentsSkip;
	}
	left += leftPadding;
	if (_botMenu) {
		const auto skip = st::historyBotMenuSkip;
		_botMenu->moveToLeft(left + skip, buttonsTop + skip);
		left += skip + _botMenu->width();
	}
	if (_replaceMedia) {
		_replaceMedia->moveToLeft(left, buttonsTop);
		left += _replaceMedia->width();
	} else if (_attachToggle && settings.showAttachButtonInMessageField()) {
		// 附件圆与胶囊左侧圆弧同心，专用圆角样式沿用自身布局。
		const auto attachLeft = ComposeOuterMargin(_st)
			? (left + (_st.send.inner.height - _attachToggle->width()) / 2
				- leftPadding)
			: left;
		_attachToggle->moveToLeft(attachLeft, buttonsTop);
		left += _attachToggle->width();
	}
	if (showSendAs) {
		_sendAs->moveToLeft(left, buttonsTop);
		left += _sendAs->width();
	}
	const auto fieldLeft = _agentPill
		? (leftPadding + agentFieldSkip)
		: left;
	const auto fieldHeight = composeFieldHeight();
	const auto fieldTop = size.height()
		- (_agentPill ? _st.attach.height : _st.padding.bottom())
		- fieldHeight;
	_field->moveToLeft(fieldLeft, fieldTop);
	if (_richDraftPreview) {
		_richDraftPreview->moveToLeft(fieldLeft, fieldTop);
	}
	if (_fieldDisabled) {
		_fieldDisabled->resize(size.width(), st::historySendSize.height());
		_fieldDisabled->moveToLeft(fieldLeft, fieldTop);
	}

	_header->resizeToWidth(size.width());
	_header->moveToLeft(
		0,
		fieldTop - _st.padding.top() - _header->height());

	auto right = 0;
	if (_starsReaction) {
		_starsReaction->moveToRight(right, buttonsTop);
		right += _starsReaction->width() + _st.starsSkip;
	}
	// 胶囊模式下发送圆与右端同心：圆的右侧留白等于底部留白。
	const auto sendRight = ComposeOuterMargin(_st)
		? (right + (_st.send.inner.height - _st.send.inner.width) / 2)
		: (right + rightPadding);
	right += rightPadding;
	_send->moveToRight(sendRight, buttonsTop);
	right += _send->width();
	if (_editStars) {
		_editStars->moveToRight(right, buttonsTop);
		right += _editStars->width();
	}
	_tabbedSelectorToggle->moveToRight(right, buttonsTop);
	if (!_tabbedSelectorToggle->isHidden()) {
		right += _tabbedSelectorToggle->width();
	}
	if (!_agentPill) {
		_expand->moveToRight(right, buttonsTop);
		if (!_expand->isHidden()) {
			right += _expand->width();
		}
		_aiButton->moveToRight(
			right + (_expand->width() - _aiButton->width()) / 2,
			buttonsTop + (_expand->height() - _aiButton->height()) / 2);
		if (!_aiButton->isHidden()) {
			right += _expand->width();
		}
		if (_like) {
			using Type = Controls::WriteRestrictionType;
			if (_writeRestriction.current().type == Type::PremiumRequired) {
				_like->moveToRight(st::historySendRight, 0);
			} else {
				_like->moveToRight(right, buttonsTop);
			}
	if (_likeShown) {
				right += _like->width();
			}
		}
	}
	if (_silent) {
		_silent->moveToRight(right, buttonsTop);
		if (!_silent->isHidden()) {
			right += _silent->width();
		}
	}
	if (_botKeyboardShow) {
		_botKeyboardShow->moveToRight(right, buttonsTop);
		right += _botKeyboardShow->width();
	}
	if (_botKeyboardHide) {
		_botKeyboardHide->moveToRight(right, buttonsTop);
		right += _botKeyboardHide->width();
	}
	if (_toggleSuggestPost) {
		_toggleSuggestPost->moveToRight(right, buttonsTop);
		if (!_toggleSuggestPost->isHidden()) {
			right += _toggleSuggestPost->width();
		}
	}
	if (giftToUser) {
		_giftToUser->moveToRight(right, buttonsTop);
		right += _giftToUser->width();
	}
	if (_scheduled) {
		_scheduled->moveToRight(right, buttonsTop);
		if (!_scheduled->isHidden()) {
			right += _scheduled->width();
		}
	}
	if (_ttlInfo && settings.showAutoDeleteButtonInMessageField()) {
		_ttlInfo->move(size.width() - right - _ttlInfo->width(), buttonsTop);
		if (!_ttlInfo->isHidden()) {
			right += _ttlInfo->width();
		}
	}
	if (_agentPill) {
		Controls::LayoutAgentControlsRow(
			_agentPill.get(),
			{ _expand, _discardRichDraft, _sendAsFile, _aiButton },
			QSize(_st.attach.width, _st.attach.height),
			left,
			right,
			buttonsTop,
			size.width());
	} else {
		updateAiTooltipGeometry();
		updateSendAsFileGeometry();
		updateDiscardRichDraftGeometry();
	}
	if (_aiTooltipManager) {
		_aiTooltipManager->updateGeometry();
	}
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->updateGeometry();
	}

	_voiceRecordBar->resizeToWidth(size.width());
	_voiceRecordBar->moveToLeft(
		0,
		size.height() - _voiceRecordBar->height());
}

void ComposeControls::updateControlsVisibility() {
	const auto &settings = ExtrasSettings::getInstance();

	const auto hide = hideExtraButtons()
		|| isEditingMessage()
		|| textExceedsMaxSize();
	const auto showGiftToUser = (_mode == Mode::Normal) && !hide;
	if (_silent) {
		_silent->setVisible(!hide);
	}
	if (_like) {
		_like->setVisible(_likeShown);
	}
	if (_editStars) {
		_editStars->show();
	}
	if (_ttlInfo) {
		_ttlInfo->setVisible(!hide);
	}
	if (_sendAs) {
		_sendAs->setVisible(settings.showSendAsButtonInMessageField());
	}
	if (_replaceMedia) {
		_replaceMedia->show();
	}
	if (_botMenu) {
		_botMenu->show();
	}
	if (_attachToggle) {
		SWITCH_BUTTON(_attachToggle, settings.showAttachButtonInMessageField() && !_replaceMedia);
	}
	if (_scheduled) {
		_scheduled->setVisible(!hide);
	}
	if (_giftToUser) {
		_giftToUser->setVisible(showGiftToUser);
	}
	if (_toggleSuggestPost) {
		_toggleSuggestPost->setVisible(!_suggestPostActive);
	}
	if (_commentsShown) {
		_commentsShown->setVisible(!_commentsShownHidden.current());
	}
	if (_starsReaction) {
		_starsReaction->show();
	}
	SWITCH_BUTTON(_tabbedSelectorToggle, settings.showEmojiButtonInMessageField());
	if (_ttlInfo) {
		_ttlInfo->setVisible(
			!hide && settings.showAutoDeleteButtonInMessageField());
	}
	updateAiButtonVisibility();
	updateSendAsFileVisibility();
	updateExpandButtonVisibility();
	updateDiscardRichDraftVisibility();
}

void ComposeControls::updateAiButtonVisibility() {
	const auto hidden = !canShowAiComposeButton()
		|| !_wrap->isVisible()
		|| _recording.current()
		|| !_field->isVisible();
	if (_aiButton->isHidden() == hidden) {
		return;
	}
	const auto shown = !hidden;
	_aiButton->setVisible(shown);
	updateControlsGeometry(_wrap->size());
	if (_aiTooltipManager) {
		_aiTooltipManager->updateVisibility(shown);
	}
}

bool ComposeControls::canShowRichEditor() const {
	const auto item = (_history && isEditingMessage())
		? _history->owner().message(_header->editMsgId())
		: nullptr;
	const auto media = item ? item->media() : nullptr;
	const auto composeEligible = (_mode == Mode::Scheduled)
		|| ((_mode == Mode::Normal) && hasRichDraftThreadScope())
		|| isShortcutComposeEligible()
		|| isWelcomeComposeEligible();
	return _history
		&& _regularWindow
		&& _sendActionFactory
		&& _wrap->isVisible()
		&& !_recording.current()
		&& _field->isVisible()
		&& (isEditingMessage()
			|| Data::CanSendTexts(_history->peer, !_topicRootId))
		&& (composeEligible || isEditingMessage())
		&& !textExceedsMaxSize()
		&& !(media && !media->webpage())
		&& Iv::Editor::CanAuthorRichMessages(&_show->session());
}

void ComposeControls::updateExpandButtonVisibility() {
	const auto hidden = !canShowRichEditor()
		|| !Ui::HasEnoughTextForComposeTools(_field);
	if (_expand->isHidden() != hidden) {
		_expand->setVisible(!hidden);
		updateControlsGeometry(_wrap->size());
	}
}

void ComposeControls::updateDiscardRichDraftVisibility() {
	const auto top = _richDraftPreview->y()
		+ st::historyAiComposeButtonPosition.y();
	const auto hidden = !_wrap->isVisible()
		|| _recording.current()
		|| !shouldShowRichDraftPreview()
		|| (top + _discardRichDraft->height() > _send->y());
	if (_discardRichDraft->isHidden() != hidden) {
		_discardRichDraft->setVisible(!hidden);
		updateControlsGeometry(_wrap->size());
	}
	updateDiscardRichDraftGeometry();
}

void ComposeControls::updateDiscardRichDraftGeometry() {
	if (_agentPill || _discardRichDraft->isHidden()) {
		return;
	}
	const auto width = _attachToggle
		? _attachToggle->width()
		: _discardRichDraft->width();
	const auto left = _attachToggle
		? _attachToggle->x()
		: _richDraftPreview->x();
	const auto x = left + (width - _discardRichDraft->width()) / 2;
	const auto y = _richDraftPreview->y()
		+ st::historyAiComposeButtonPosition.y();
	_discardRichDraft->move(x, y);
}

void ComposeControls::updateAiTooltipGeometry() {
	if (_aiButton->isHidden()) {
		return;
	}
	if (_aiTooltipManager) {
		_aiTooltipManager->updateGeometry();
	}
}

void ComposeControls::updateSendAsFileVisibility() {
	if (!_sendAsFile) {
		return;
	}
	const auto hidden = !textExceedsMaxSize()
		|| (_history && _history->peer->isSecretChat())
		|| _wrap->isHidden()
		|| _recording.current()
		|| _field->isHidden()
		|| isEditingMessage();
	if (_sendAsFile->isHidden() == hidden) {
		return;
	}
	_sendAsFile->setVisible(!hidden);
	updateControlsGeometry(_wrap->size());
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->updateVisibility(!hidden);
	}
}

void ComposeControls::updateSendAsFileGeometry() {
	if (!_sendAsFile || _sendAsFile->isHidden()) {
		return;
	}
	const auto anchorLeft = _attachToggle ? _attachToggle->x() : _field->x();
	const auto x = anchorLeft - st::historyAiComposeButtonPosition.x();
	const auto y = _field->y() + st::historyAiComposeButtonPosition.y();
	_sendAsFile->move(x, y);
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->updateGeometry();
	}
}

bool ComposeControls::updateLikeShown() {
	auto shown = _like && !hasSendableContent();
	if (_likeShown != shown) {
		_likeShown = shown;
		return true;
	}
	return false;
}

void ComposeControls::showAiComposeBox() {
	if (_history && _history->peer->isSecretChat()) { return; }
	const auto text = prepareTextForEditMsg();
	if (text.text.isEmpty()) {
		return;
	}
	auto send = Fn<void(TextWithEntities, Api::SendOptions, Fn<void()>)>();
	auto setupMenu = Fn<void(
		not_null<Ui::RpWidget*>,
		Fn<void(Api::SendOptions)>)>();
	if (canSendAiComposeDirect() && _sendWithText) {
		send = crl::guard(_wrap.get(), [=](
				TextWithEntities result,
				Api::SendOptions options,
				Fn<void()> done) {
			_sendWithText(std::move(result), options, std::move(done));
		});
		setupMenu = crl::guard(_wrap.get(), [=](
				not_null<Ui::RpWidget*> button,
				Fn<void(Api::SendOptions)> sendCallback) {
			setupSendMenu(button, sendCallback);
		});
	}
	const auto chatStylePeer = (_history
		&& _regularWindow
		&& (((_mode == Mode::Normal)
				&& draftKey(DraftType::Normal).isLocal())
			|| ((_mode == Mode::Scheduled) && canRewriteWithAiStyle())))
		? _history->peer.get()
		: nullptr;
	Controls::ShowComposeAiBox(_show, {
		.session = _session,
		.text = text,
		.chatStyle = _chatStyle,
		.apply = crl::guard(_wrap.get(), [=](TextWithEntities result) {
			_aiRewrite->applyFromEditor(result);
		}),
		.send = std::move(send),
		.setupMenu = std::move(setupMenu),
		.chatStylePeer = chatStylePeer,
	});
}

void ComposeControls::triggerAiApplyInPlace() {
	if (!_session || (_history && _history->peer->isSecretChat())) {
		return;
	}
	const auto field = _field;
	Api::TriggerAiApplyInPlace(
		_session,
		_show,
		_wrap.get(),
		field,
		prepareTextForEditMsg(),
		crl::guard(_wrap.get(), [=](TextWithTags textWithTags, int cursor) {
			setFieldText(
				textWithTags,
				TextUpdateEvent::SaveDraft,
				Ui::InputField::HistoryAction::NewEntry);
			field->setCursorPosition(cursor);
		}));
}

bool ComposeControls::canSendAiComposeDirect() const {
	using Type = Ui::SendButton::Type;
	return _history
		&& (computeSendButtonType() == Type::Send)
		&& (_slowmodeSecondsLeft.current() == 0)
		&& !_sendDisabledBySlowmode.current()
		&& !shownStarsPerMessage();
}

bool ComposeControls::canShowAiComposeButton() const {
	return _history
		&& !_history->peer->isSecretChat()
		&& !_recording.current()
		&& Ui::CanShowAiComposeButton(&session(), _field);
}

bool ComposeControls::textExceedsMaxSize() const {
	return _history
		&& !_recording.current()
		&& (_field->getLastText().size()
			> Data::PremiumLimits(&session()).messageLengthCurrent());
}

bool ComposeControls::hasVisibleSendText() const {
	return !_field->isHidden() && HasSendText(_field);
}

bool ComposeControls::hasSendableContent() const {
	return hasVisibleSendText() || shouldShowRichDraftPreview();
}

bool ComposeControls::hideExtraButtons() const {
	return _fieldCharsCountManager.isLimitExceeded()
		|| shouldShowRichDraftPreview();
}

bool ComposeControls::refreshBotMenuButton() {
	constexpr auto kSmallMenuAfter = 10;
	const auto user = _history ? _history->peer->asUser() : nullptr;
	const auto bot = (user && user->isBot()) ? user : nullptr;
	if (!_regularWindow) {
		const auto changed = (_botMenu != nullptr);
		_botMenu = nullptr;
		return changed;
	}
	auto buttonChanged = false;
	if (!bot
		|| (_mode != Mode::Normal)
		|| (bot->botInfo->botMenuButtonUrl.isEmpty()
			&& bot->botInfo->commands.empty())) {
		buttonChanged = (_botMenu != nullptr);
		_botMenu = nullptr;
		_botMenuPeer = 0;
	} else if (!_botMenu || _botMenuPeer != bot->id) {
		buttonChanged = true;
		_botMenu = std::make_unique<BotMenuButton>(
			_wrap.get(),
			bot->botInfo->botMenuButtonText,
			fieldCharacterCount() > kSmallMenuAfter,
			[=] {
				const auto user = _history
					? _history->peer->asUser()
					: nullptr;
				const auto bot = (user && user->isBot()) ? user : nullptr;
				if (bot && !bot->botInfo->botMenuButtonUrl.isEmpty()) {
					session().attachWebView().open({
						.bot = bot,
						.context = { .controller = _regularWindow },
						.button = {
							.url = bot->botInfo->botMenuButtonUrl.toUtf8(),
						},
						.source = InlineBots::WebViewSourceBotMenu(),
					});
				} else if (_autocomplete && !_autocomplete->isHidden()) {
					_autocomplete->hideAnimated();
				} else if (_autocomplete) {
					_autocomplete->showFiltered(_history->peer, u"/"_q, true);
				}
			},
			[=] { updateControlsGeometry(_wrap->size()); },
			session().data().customEmojiManager().factory());
		_botMenu->lifetime().make_state<Controls::BotMenuHoldTracker>(
			_botMenu.get(),
			Controls::kBotMenuHoldDuration,
			[=] {
				if (!_autocomplete) {
					return;
				} else if (_autocomplete->isHidden()) {
					_autocomplete->showFiltered(
						_history->peer,
						u"/"_q,
						true);
				}
				_autocomplete->startPressDragSelect();
			});
		_botMenuPeer = bot->id;
		orderControls();
	}
	const auto textSmall = fieldCharacterCount() > kSmallMenuAfter;
	const auto textChanged = _botMenu
		&& _botMenu->refresh(
			bot->botInfo->botMenuButtonText,
			textSmall,
			_field->document());
	return buttonChanged || textChanged;
}

void ComposeControls::updateOuterGeometry(QRect rect) {
	if (_aiTooltipManager) {
		_aiTooltipManager->updateGeometry();
	}
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->updateGeometry();
	}
	if (_inlineResults) {
		_inlineResults->moveBottom(rect.y());
	}
	const auto bottom = rect.y() + rect.height() - _st.attach.height;
	if (_tabbedPanel) {
		_tabbedPanel->moveBottomRight(bottom, rect.x() + rect.width());
	}
	if (_aiTooltipManager) {
		_aiTooltipManager->updateGeometry();
	}
	if (_sendAsFileTooltipManager) {
		_sendAsFileTooltipManager->updateGeometry();
	}
}

void ComposeControls::updateMessagesTTLShown() {
	const auto peer = _history ? _history->peer.get() : nullptr;
	const auto shown = _features.ttlInfo
		&& peer
		&& (peer->messagesTTL() > 0);
	if (!shown && _ttlInfo) {
		_ttlInfo = nullptr;
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	} else if (shown && !_ttlInfo) {
		_ttlInfo = std::make_unique<Controls::TTLButton>(
			_wrap.get(),
			_show,
			peer);
		orderControls();
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	}
}

void ComposeControls::refreshSendGiftToggle() {
	using Type = Api::DisallowedGiftType;
	const auto user = _history ? _history->peer->asUser() : nullptr;
	const auto disallowed = user ? user->disallowedGiftTypes() : Type();
	const auto all = Type::Premium
		| Type::Unlimited
		| Type::Limited
		| Type::Unique;
	const auto has = _regularWindow
		&& user
		&& !_writeRestriction.current()
		&& !user->isServiceUser()
		&& !user->isSelf()
		&& !user->isBot()
		&& ((disallowed & Type::SendHide)
			|| (session().user()->disallowedGiftTypes() & Type::SendHide)
			|| Data::IsBirthdayToday(user->birthday()))
		&& ((disallowed & all) != all);
	if (!_giftToUser && has) {
		_giftToUser = base::make_unique_q<Ui::IconButton>(
			_wrap.get(),
			st::historyGiftToUser);
		_giftToUser->setAccessibleName(tr::lng_gift_send_title(tr::now));
		_giftToUser->setClickedCallback([=] {
			Ui::ShowStarGiftBox(_regularWindow, user);
		});
		orderControls();
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	} else if (_giftToUser && !has) {
		_giftToUser = nullptr;
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	}
}

bool ComposeControls::updateSendAsButton(
		std::shared_ptr<Data::GroupCall> videoStream) {
	const auto peer = _history ? _history->peer.get() : nullptr;
	const auto type = videoStream
		? Main::SendAsType::VideoStream
		: Main::SendAsType::Message;
	if (!_features.sendAs
		|| !peer
		|| isEditingMessage()
		|| !session().sendAsPeers().shouldChoose({ peer, type })) {
		if (!_sendAs) {
			return false;
		}
		_videoStreamAdmin = false;
		_sendAs = nullptr;
		return true;
	} else if (_sendAs) {
		return false;
	}
	const auto &st = _st.chooseSendAs;
	_sendAs = std::make_unique<Ui::SendAsButton>(_wrap.get(), st.button);
	_sendAs->setObjectName(u"sendAsButton"_q);
	if (videoStream) {
		Ui::SetupSendAsButton(_sendAs.get(), st, videoStream, _show);
		_videoStreamAdmin = videoStream->creator();
		initEditStarsButton();
		updateControlsGeometry(_wrap->size());
	} else {
		Ui::SetupSendAsButton(_sendAs.get(), st, rpl::single(peer), _show);
		_videoStreamAdmin = false;
	}
	return true;
}

void ComposeControls::updateAttachBotsMenu() {
	const auto previous = std::move(_attachBotsMenu);
	if (!_features.attachments || isEditingMessage()) {
		return;
	}
	if (_features.attachBotsMenu && _history && _sendActionFactory
		&& _regularWindow && (_mode == Mode::Normal)) {
		_attachBotsMenu = InlineBots::MakeAttachBotsMenu(
			_panelsParent,
			_regularWindow,
			_history->peer,
			_sendActionFactory,
			[=] { return sendMenuDetails(); },
			[=](bool compress) { _attachRequests.fire_copy(compress); },
			crl::guard(_wrap.get(), [=] {
				return getTextWithAppliedMarkdown();
			}),
			crl::guard(_wrap.get(), [=] {
				migrateFieldToRichEditor();
			}));
	} else {
		// 计划消息、快捷回复等输入区只提供照片和文件选项。
		const auto &settings = ExtrasSettings::getInstance();
		_attachBotsMenu = std::make_unique<ExtrasUi::AttachMenu>(_panelsParent);
		if (settings.showPhotoInAttachMenu()) {
			_attachBotsMenu->addAction(tr::lng_attach_photo_or_video(tr::now), [=] {
				_attachRequests.fire_copy(true);
			}, &st::menuIconPhoto);
		}
		if (settings.showFileInAttachMenu()) {
			_attachBotsMenu->addAction(tr::lng_attach_document(tr::now), [=] {
				_attachRequests.fire_copy(false);
			}, &st::menuIconFile);
		}
		if (_attachBotsMenu->empty()) {
			_attachBotsMenu = nullptr;
		}
	}
	const auto record = recordMenuOptions();
	if (!_attachBotsMenu && record.shown) {
		_attachBotsMenu = std::make_unique<ExtrasUi::AttachMenu>(_panelsParent);
	}
	if (!_attachBotsMenu) {
		return;
	}
	ExtrasUi::addRecordMenu(_attachBotsMenu.get(), record, [=](bool round) {
		startRecordFromMenu(round);
	});
	_attachBotsMenu->inheritHoverState(previous.get());
	ExtrasUi::setupAttachMenu(_attachToggle, _attachBotsMenu.get(), [=] {
		updateAttachBotsMenu();
	});
}

ExtrasUi::RecordMenuOptions ComposeControls::recordMenuOptions() const {
	if (!_history
		|| !_features.recordMediaMessage
		|| isEditingMessage()
		|| !_voiceRecordBar->isHidden()) {
		return {};
	}
	return ExtrasUi::recordMenuOptions(_history->peer, _recordAvailability);
}

void ComposeControls::startRecordFromMenu(bool round) {
	const auto options = recordMenuOptions();
	if (round ? !options.round : !options.voice) {
		return;
	}
	// 发送键在录制期间按所选类型显示。
	Core::App().settings().setRecordVideoMessages(round);
	_voiceRecordBar->startRecordingAndLock(round);
	updateSendButtonType();
}

void ComposeControls::paintBackground(QPainter &p, QRect full, QRect clip) {
	if (ComposeOuterMargin(_st)) {
		const auto halfStroke = st::lineWidth / 2.;
		const auto outline = QRectF(full).adjusted(
			halfStroke, halfStroke, -halfStroke, -halfStroke);
		const auto radius = std::min(
			qreal(MessageFieldCapsuleRadius()), outline.height() / 2.);
		auto hq = PainterHighQualityEnabler(p);
		p.setBrush(ExtrasFeatures::WindowMaterial::cardColor(
			_wrap.get(), _st.bg->c));
		p.setPen(QPen(st::windowDividerFg->c, st::lineWidth));
		p.drawRoundedRect(outline, radius, radius);
	} else if (_st.radius > 0) {
		auto hq = PainterHighQualityEnabler(p);
		p.setBrush(_st.bg);
		p.setPen(Qt::NoPen);
		const auto r = _st.radius;
		if (_commentsShown && !_commentsShown->isHidden()) {
			p.drawRoundedRect(_commentsShown->geometry(), r, r);
			full.setLeft(full.left()
				+ _commentsShown->width()
				+ _st.commentsSkip);
		}
		if (_starsReaction) {
			full.setWidth(full.width()
				- _starsReaction->width()
				- _st.starsSkip);
		}
		p.drawRoundedRect(full, _st.radius, _st.radius);
	} else {
		p.fillRect(clip, _st.bg);
	}
}

void ComposeControls::escape() {
	if (const auto voice = _voiceRecordBar.get(); voice->isActive()) {
		voice->showDiscardBox(nullptr, anim::type::normal);
	} else {
		_cancelRequests.fire({});
	}
}

bool ComposeControls::pushTabbedSelectorToThirdSection(
		not_null<Data::Thread*> thread,
		const Window::SectionShow &params) {
	if (!_tabbedPanel || !_regularWindow || !_features.commonTabbedPanel) {
		return true;
	} else if (!Data::CanSendAnyOf(
			thread,
			Data::TabbedPanelSendRestrictions())) {
		_regularWindow->columns().setTabbedReplacedWithInfo(true);
		_regularWindow->showPeerInfo(thread, params.withThirdColumn());
		return false;
	}
	_regularWindow->columns().setTabbedReplacedWithInfo(false);
	_tabbedSelectorToggle->setColorOverrides(
		&st::historyAttachEmojiActive,
		&st::historyRecordVoiceFgActive,
		&st::historyRecordVoiceRippleBgActive);
	if (_regularWindow->adaptive().isThreeColumn()) {
		_regularWindow->showSection(
			std::make_shared<ChatHelpers::TabbedMemento>(),
			params.withThirdColumn());
	} else {
		// 加宽后由布局放入第三栏，重复显示会打断入场动画。
		_regularWindow->resizeForThirdSection();
		_regularWindow->updateColumnLayout();
	}
	return true;
}

bool ComposeControls::returnTabbedSelector() {
	createTabbedPanel();
	updateOuterGeometry(_wrap->geometry());
	return true;
}

void ComposeControls::createTabbedPanel() {
	using namespace ChatHelpers;
	auto descriptor = TabbedPanelDescriptor{
		.regularWindow = _regularWindow,
		.ownedSelector = (_ownedSelector
			? object_ptr<TabbedSelector>::fromRaw(_ownedSelector.release())
			: object_ptr<TabbedSelector>(nullptr)),
		.nonOwnedSelector = _ownedSelector ? nullptr : _selector.get(),
	};
	setTabbedPanel(std::make_unique<TabbedPanel>(
		_panelsParent,
		std::move(descriptor)));
	_tabbedPanel->setDesiredHeightValues(
		st::emojiPanHeightRatio,
		_st.tabbedHeightMin,
		_st.tabbedHeightMax);
}

void ComposeControls::setTabbedPanel(
		std::unique_ptr<ChatHelpers::TabbedPanel> panel) {
	_tabbedPanel = std::move(panel);
	if (const auto raw = _tabbedPanel.get()) {
		_tabbedSelectorToggle->installEventFilter(raw);
		_tabbedSelectorToggle->setColorOverrides(nullptr, nullptr, nullptr);
	} else {
		_tabbedSelectorToggle->setColorOverrides(
			&st::historyAttachEmojiActive,
			&st::historyRecordVoiceFgActive,
			&st::historyRecordVoiceRippleBgActive);
	}
}

void ComposeControls::toggleTabbedSelectorMode() {
	if (!_history || !_regularWindow || !_features.commonTabbedPanel) {
		return;
	}
	if (_tabbedPanel) {
		if (_regularWindow->canShowThirdSection()
				&& !_regularWindow->adaptive().isOneColumn()) {
			_regularWindow->columns().setTabbedSelectorSectionEnabled(true);
			Core::App().saveSettingsDelayed();
			const auto thread = _history->threadFor(
				_topicRootId,
				_monoforumPeerId);
			pushTabbedSelectorToThirdSection(
				thread ? thread : _history,
				Window::SectionShow::Way::ClearStack);
		} else {
			_tabbedPanel->toggleAnimated();
		}
	} else if (!_regularWindow->content()->reopenThirdSection()) {
		_regularWindow->closeThirdSection();
	}
}

int ComposeControls::composeFieldHeight() const {
	return fieldDisabledShown()
		? (st::historySendSize.height() - 2 * st::historySendPadding)
		: shouldShowRichDraftPreview()
		? _richDraftPreview->height()
		: _field->height();
}

void ComposeControls::refreshHeaderShown() {
	const auto target = _header->isDisplayed() ? 1. : 0.;
	if (_headerReveal.target() == target) {
		return;
	}
	if (!_wrap->isVisible()) {
		_headerReveal.jumpTo(target);
		return;
	}
	// 回复条固定在输入框上方，外框顶边移动时逐步露出或收起。
	_headerReveal.animateTo(target, [=] { updateHeight(); });
}

void ComposeControls::updateHeight() {
	refreshHeaderShown();
	const auto headerHeight = anim::interpolate(
		0,
		_header->height(),
		_headerReveal.value());
	const auto height = headerHeight
		+ _st.padding.top()
		+ composeFieldHeight()
		+ (_agentPill ? _st.attach.height : _st.padding.bottom());
	if (height != _wrap->height()) {
		_wrap->resize(_wrap->width(), height);
	}
}

void ComposeControls::editMessage(
		FullMsgId id,
		const TextSelection &selection) {
	const auto item = session().data().message(id);
	if (!item) {
		return;
	} else if (Iv::Editor::ActivateEditWindowFor(_session, id)) {
		return;
	}
	const auto editData = PrepareEditText(item);
	editMessage(item, editData);
	if (_header->editMsgId() != id) {
		return;
	}
	if (!item->richPage()) {
		SelectTextInFieldWithMargins(
			_field,
			EditFieldSelection(editData, selection));
	}
	saveDraftWithTextNow();
	focus();
}

void ComposeControls::editMessage(
		not_null<HistoryItem*> item,
		const TextWithTags &editData) {
	Expects(_history != nullptr);

	if (draftKey(DraftType::Edit) == Data::DraftKey::None()) {
		return;
	}
	if (item->richPage()) {
		if (!_regularWindow) {
			_show->showToast(tr::lng_edit_error(tr::now));
			return;
		}
		Iv::Editor::ShowEditBox(_regularWindow, item);
		return;
	} else if (_voiceRecordBar->isActive()) {
		_show->showToast(tr::lng_edit_caption_voice(tr::now));
		return;
	} else if (const auto media = item->media()) {
		if (media->todolist()) {
			Assert(_regularWindow != nullptr);
			Window::PeerMenuEditTodoList(_regularWindow, item);
			return;
		}
	}

	_aiRewrite->cancel();
	if (!isEditingMessage() && _draftWriter.writes(draftBinding())) {
		saveFieldToHistoryLocalDraft();
	}
	const auto length = uint16(editData.text.size());
	const auto position = EditFieldSelection(editData, { length, length }).from;
	const auto cursor = MessageCursor{
		position,
		position,
		Ui::kQFixedMax
	};
	const auto key = draftKey(DraftType::Edit);
	const auto previewDraft = Data::WebPageDraft::FromItem(item);
	_history->setDraft(
		key,
		std::make_unique<Data::Draft>(
			editData,
			FullReplyTo{
				.messageId = item->fullId(),
				.topicRootId = key.topicRootId(),
				.monoforumPeerId = key.monoforumPeerId(),
			},
			SuggestOptions(),
			cursor,
			previewDraft));
	applyDraft();
	if (_preview
		&& _preview->draft().manual
		&& !previewDraft.manual
		&& !previewDraft.removed) {
		_preview->replaceManual(previewDraft);
	}
	if (updateReplaceMediaButton()) {
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	}

	if (_autocomplete) {
		InvokeQueued(_autocomplete.get(), [=] {
			_autocomplete->requestRefresh();
		});
	}
}

bool ComposeControls::updateReplaceMediaButton() {
	if ((!_canReplaceMedia && !_canAddMedia) || !_regularWindow) {
		const auto result = (_replaceMedia != nullptr);
		_replaceMedia = nullptr;
		return result;
	} else if (_replaceMedia) {
		return false;
	}
	_replaceMedia = std::make_unique<Ui::IconButton>(
		_wrap.get(),
		_canReplaceMedia ? st::historyReplaceMedia : st::historyAddMedia);
	_replaceMedia->setObjectName(u"compose.replaceMedia"_q);
	_replaceMedia->setAccessibleName(_canReplaceMedia
		? tr::lng_attach_replace(tr::now)
		: tr::lng_attach(tr::now));
	if (_canReplaceMedia) {
		_header->setupReplaceHover(_replaceMedia.get(), _panelsParent);
	}
	const auto hideDuration = st::historyReplaceMedia.ripple.hideDuration;
	_replaceMedia->setClickedCallback([=] {
		base::call_delayed(hideDuration, _wrap.get(), [=] {
			startMediaReplace();
		});
	});
	return true;
}

void ComposeControls::startMediaReplace() {
	const auto queryToEdit = _header->queryToEdit();
	EditCaptionBox::StartMediaReplace(
		_regularWindow,
		_editingId,
		_field->getTextWithTags(),
		_header->suggestOptions(),
		queryToEdit.media.spoilered,
		queryToEdit.options.invertCaption,
		crl::guard(_wrap.get(), [=] { cancelEditMessage(); }));
}

void ComposeControls::cancelEditMessage() {
	Expects(_history != nullptr);
	Expects(draftKeyCurrent() != Data::DraftKey::None());

	const auto wasEditing = isEditingMessage();
	_canReplaceMedia = _canAddMedia = false;
	_photoEditMedia = nullptr;
	updateReplaceMediaButton();
	_header->editMessage({}, {});
	if (_preview) {
		_preview->setDisabled(false);
	}
	_history->clearDraft(draftKey(DraftType::Edit));
	if (wasEditing && _preview && _preview->draft().manual) {
		const auto draft = _history->draft(draftKey(DraftType::Normal));
		if (draft && !draft->webpage.manual && !draft->webpage.removed) {
			_preview->dropManual();
		}
	}
	applyDraft();
	saveDraftWithTextNow();
	updateControlsVisibility();
	updateFieldPlaceholder();
	updateControlsGeometry(_wrap->size());
}

void ComposeControls::maybeCancelEditMessage() {
	Expects(_history != nullptr);

	const auto item = _history->owner().message(_header->editMsgId());
	if (item && EditTextChanged(item, _field->getTextWithTags())) {
		const auto guard = _field.get();
		_show->show(Ui::MakeConfirmBox({
			.text = tr::lng_cancel_edit_post_sure(),
			.confirmed = crl::guard(guard, [this](Fn<void()> &&close) {
				cancelEditMessage();
				close();
			}),
			.confirmText = tr::lng_cancel_edit_post_yes(),
			.cancelText = tr::lng_cancel_edit_post_no(),
		}));
	} else {
		cancelEditMessage();
	}
}

void ComposeControls::replyToMessage(FullReplyTo id) {
	Expects(_history != nullptr);

	if (draftKey(DraftType::Normal) == Data::DraftKey::None()) {
		return;
	}
	id.topicRootId = _topicRootId;
	id.monoforumPeerId = _monoforumPeerId;
	if (!id) {
		cancelReplyMessage();
		return;
	}
	if (isEditingMessage()) {
		const auto key = draftKey(DraftType::Normal);
		Assert(key.topicRootId() == id.topicRootId);
		Assert(key.monoforumPeerId() == id.monoforumPeerId);
		if (const auto localDraft = _history->draft(key)) {
			localDraft->reply = id;
		} else {
			_history->setDraft(
				key,
				std::make_unique<Data::Draft>(
					TextWithTags(),
					id,
					SuggestOptions(),
					MessageCursor(),
					Data::WebPageDraft()));
		}
	} else {
		_header->replyToMessage(id);
	}
	saveDraftWithTextNow();
}

void ComposeControls::replyToMessageExternal(FullReplyTo id) {
	id.topicRootId = _topicRootId;
	id.monoforumPeerId = _monoforumPeerId;
	if (!id) {
		cancelReplyMessageExternal();
		return;
	}
	_header->replyToMessageExternal(id);
}

void ComposeControls::cancelReplyMessage() {
	const auto wasReply = replyingToMessage();
	_header->replyToMessage({});
	if (_history) {
		const auto key = draftKey(DraftType::Normal);
		if (const auto localDraft = _history->draft(key)) {
			if (localDraft->reply.messageId && key != _draftHeldWithoutField) {
				if (localDraft->textWithTags.text.isEmpty()) {
					_history->clearDraft(key);
				} else {
					localDraft->reply = {};
				}
			}
		}
		if (wasReply) {
			saveDraftWithTextNow();
		}
	}
	if (wasReply) {
		_replyCancelled.fire({});
	}
}

void ComposeControls::cancelReplyMessageExternal() {
	const auto wasReply = replyingToMessageExternal();
	_header->replyToMessageExternal({});
	if (wasReply) {
		_replyCancelledExternally.fire({});
	}
}

void ComposeControls::updateForwarding() {
	const auto thread = (_history && (_topicRootId || _monoforumPeerId))
		? _history->threadFor(_topicRootId, _monoforumPeerId)
		: (Data::Thread*)_history;
	_header->updateForwarding(
		thread,
		(thread && _currentDialogsEntryState.key)
			? _history->resolveForwardDraft(_topicRootId, _monoforumPeerId)
			: Data::ResolvedForwardDraft());
	updateSendButtonType();
}

bool ComposeControls::handleCancelRequest() {
	if (_isInlineBot) {
		cancelInlineBot();
		return true;
	} else if (_attachBotsMenu && !_attachBotsMenu->isHidden()) {
		_attachBotsMenu->hideMenu();
		return true;
	} else if (_autocomplete && !_autocomplete->isHidden()) {
		_autocomplete->hideAnimated();
		return true;
	} else if (isEditingMessage()) {
		maybeCancelEditMessage();
		return true;
	} else if (replyingToMessage().replying()
		&& _field->getTextWithTags().empty()) {
		cancelReplyMessage();
		return true;
	} else if (readyToForward()) {
		cancelForward();
		return true;
	}
	return false;
}

bool ComposeControls::fieldTextEmpty() const {
	return _field->getTextWithTags().empty();
}

void ComposeControls::tryProcessKeyInput(not_null<QKeyEvent*> e) {
	if (_field->isVisible() && !e->text().isEmpty()) {
		_field->setFocusFast();
		QCoreApplication::sendEvent(_field->rawTextEdit(), e);
	}
}

void ComposeControls::initWebpageProcess() {
	if (!_history || _history->peer->isSecretChat()) {
		_preview = nullptr;
		_previewShown = false;
		_header->previewUnregister();
		return;
	}

	_preview = std::make_unique<Controls::WebpageProcessor>(
		_history,
		_field);

	_preview->parsedValue(
	) | rpl::on_next([=](Controls::WebpageParsed parsed) {
		_previewShown = !!parsed;
	}, _historyLifetime);

	_preview->repaintRequests(
	) | rpl::on_next(crl::guard(_header.get(), [=] {
		_header->update();
	}), _historyLifetime);

	session().changes().peerUpdates(
		Data::PeerUpdate::Flag::Rights
		| Data::PeerUpdate::Flag::Notifications
		| Data::PeerUpdate::Flag::MessagesTTL
		| Data::PeerUpdate::Flag::FullInfo
		| Data::PeerUpdate::Flag::StarsPerMessage
		| Data::PeerUpdate::Flag::GiftSettings
	) | rpl::filter([peer = _history->peer](const Data::PeerUpdate &update) {
		return (update.peer.get() == peer);
	}) | rpl::map([](const Data::PeerUpdate &update) {
		return update.flags;
	}) | rpl::on_next([=](Data::PeerUpdate::Flags flags) {
		if (flags & Data::PeerUpdate::Flag::Rights) {
			_preview->checkNow(false);
			updateFieldPlaceholder();
			updateSendButtonType();
		}
		if (flags & Data::PeerUpdate::Flag::Notifications) {
			updateSilentBroadcast();
		}
		if (flags & Data::PeerUpdate::Flag::MessagesTTL) {
			updateMessagesTTLShown();
		}
		if (flags & Data::PeerUpdate::Flag::StarsPerMessage) {
			updateFieldPlaceholder();
		}
		if ((flags & (Data::PeerUpdate::Flag::Rights
			| Data::PeerUpdate::Flag::StarsPerMessage))
			&& (!_attachBotsMenu || !_attachBotsMenu->deferRefresh([=] {
				updateAttachBotsMenu();
			}))) {
			updateAttachBotsMenu();
		}
		if (flags & (Data::PeerUpdate::Flag::Rights
			| Data::PeerUpdate::Flag::FullInfo
			| Data::PeerUpdate::Flag::GiftSettings)) {
			refreshSendGiftToggle();
		}
		if (flags & Data::PeerUpdate::Flag::FullInfo) {
			updateSendButtonType();
			const auto menuRefreshed = refreshBotMenuButton();
			if (menuRefreshed) {
				updateControlsVisibility();
				updateControlsGeometry(_wrap->size());
			}
		}
	}, _historyLifetime);

	session().data().botCommandsChanges(
	) | rpl::filter([peer = _history->peer](not_null<PeerData*> p) {
		return (p == peer);
	}) | rpl::on_next([=] {
		const auto menuRefreshed = refreshBotMenuButton();
		if (menuRefreshed) {
			updateControlsVisibility();
			updateControlsGeometry(_wrap->size());
		}
	}, _historyLifetime);

	session().changes().peerUpdates(
		session().user(),
		Data::PeerUpdate::Flag::GiftSettings
	) | rpl::on_next([=] {
		refreshSendGiftToggle();
	}, _historyLifetime);

	if (const auto user = _history->peer->asUser()) {
		Info::Profile::BirthdayValue(
			user
		) | rpl::map(
			Data::IsBirthdayTodayValue
		) | rpl::flatten_latest(
		) | rpl::distinct_until_changed(
		) | rpl::on_next([=] {
			refreshSendGiftToggle();
		}, _historyLifetime);
	}

	_header->previewReady(_preview->parsedValue());
}

void ComposeControls::initForwardProcess() {
	using EntryUpdateFlag = Data::EntryUpdate::Flag;
	session().changes().entryUpdates(
		EntryUpdateFlag::ForwardDraft
	) | rpl::on_next([=](const Data::EntryUpdate &update) {
		if (const auto topic = update.entry->asTopic()) {
			if (topic->history() == _history
				&& topic->rootId() == _topicRootId) {
				updateForwarding();
			}
		} else if (const auto sublist = update.entry->asSublist()) {
			if (sublist->owningHistory() == _history
				&& sublist->sublistPeer()->id == _monoforumPeerId) {
				updateForwarding();
			}
		} else if (const auto history = update.entry->asHistory()) {
			if (history == _history
				&& !_topicRootId
				&& !_monoforumPeerId) {
				updateForwarding();
			}
		}
	}, _wrap->lifetime());

	updateForwarding();
}

Data::WebPageDraft ComposeControls::webPageDraft() const {
	return _preview ? _preview->draftForSend() : Data::WebPageDraft();
}

rpl::producer<FullReplyTo> ComposeControls::jumpToItemRequests() const {
	return rpl::merge(
		_header->jumpToItemRequests(),
		_jumpToItemRequests.events());
}

bool ComposeControls::isEditingMessage() const {
	return _header->isEditingMessage();
}

FullMsgId ComposeControls::editMsgId() const {
	return _header->editMsgId();
}

rpl::producer<FullMsgId> ComposeControls::editMsgIdValue() const {
	return _header->editMsgIdValue();
}

FullReplyTo ComposeControls::replyingToMessage() const {
	auto result = _header->replyingToMessage();
	result.topicRootId = _topicRootId;
	result.monoforumPeerId = _monoforumPeerId;
	return result;
}

FullReplyTo ComposeControls::draftReplyingToMessage() const {
	auto result = replyingToMessage();
	if (!result.messageId && _history) {
		// Compose box owns the field, applyDraft() leaves header empty.
		if (const auto draft = _history->draft(draftKey(DraftType::Normal))) {
			result.messageId = draft->reply.messageId;
		}
	}
	return result;
}

rpl::producer<FullReplyTo> ComposeControls::replyingToMessageExternalValue() const {
	return _header->replyingToMessageExternalValue(
	) | rpl::map([=](FullReplyTo value) {
		value.topicRootId = _topicRootId;
		value.monoforumPeerId = _monoforumPeerId;
		return value;
	});
}

rpl::producer<FullReplyTo> ComposeControls::replyingToMessageValue() const {
	return _header->replyingToMessageValue(
	) | rpl::map([=](FullReplyTo value) {
		value.topicRootId = _topicRootId;
		value.monoforumPeerId = _monoforumPeerId;
		return value;
	});
}

FullReplyTo ComposeControls::replyingToMessageExternal() const {
	auto result = _header->replyingToMessageExternal();
	result.topicRootId = _topicRootId;
	result.monoforumPeerId = _monoforumPeerId;
	return result;
}

bool ComposeControls::readyToForward() const {
	return _header->readyToForward();
}

bool ComposeControls::isLockPresent() const {
	return _voiceRecordBar->isLockPresent();
}

bool ComposeControls::isTTLButtonShown() const {
	return _voiceRecordBar->isTTLButtonShown();
}

rpl::producer<bool> ComposeControls::lockShowStarts() const {
	return _voiceRecordBar->lockShowStarts();
}

rpl::producer<not_null<QEvent*>> ComposeControls::viewportEvents() const {
	return _voiceRecordBar->lockViewportEvents();
}

rpl::producer<> ComposeControls::likeToggled() const {
	return _likeToggled.events();
}

bool ComposeControls::isRecording() const {
	return _voiceRecordBar->isRecording();
}

bool ComposeControls::isRecordingActive() const {
	return _voiceRecordBar->isActive();
}

bool ComposeControls::isRecordingPressed() const {
	return !_voiceRecordBar->isRecordingLocked()
		&& (!_voiceRecordBar->isHidden()
			|| (_send->isDown()
				&& (_send->type() == Ui::SendButton::Type::Record
					|| _send->type() == Ui::SendButton::Type::Round)));
}

rpl::producer<bool> ComposeControls::recordingActiveValue() const {
	return _voiceRecordBar->shownValue();
}

rpl::producer<bool> ComposeControls::hasSendTextValue() const {
	return _hasSendText.value();
}

rpl::producer<bool> ComposeControls::fieldMenuShownValue() const {
	return _field->menuShownValue();
}

Ui::RpWidget *ComposeControls::likeAnimationTarget() const {
	return _like;
}

int ComposeControls::fieldCharacterCount() const {
	return _fieldCharsCountManager.count();
}

bool ComposeControls::hasPausedVoiceRecording() const {
	return _voiceRecordBar->hasPausedVoiceRecording();
}

bool ComposeControls::preventsClose(Fn<void()> &&continueCallback) const {
	if (_voiceRecordBar->isActive()) {
		_voiceRecordBar->showDiscardBox(std::move(continueCallback));
		return true;
	}
	return false;
}

bool ComposeControls::hasSilentBroadcastToggle() const {
	if (!_features.silentBroadcastToggle || !_history) {
		return false;
	}
	const auto &peer = _history->peer;
	return peer
		&& peer->isBroadcast()
		&& Data::CanSendAnything(peer)
		&& !session().data().notifySettings().silentPostsUnknown(peer);
}

InlineBotQuery ComposeControls::parseInlineBotQuery() const {
	return isEditingMessage()
		? InlineBotQuery()
		: ParseInlineBotQuery(&session(), _field);
}

void ComposeControls::updateInlineBotQuery() {
	if (!_features.inlineBots) {
		if (_inlineBotResolveRequestId) {
			session().api().request(_inlineBotResolveRequestId).cancel();
			_inlineBotResolveRequestId = 0;
		}
		_inlineBotUsername.clear();
		clearInlineBot();
		return;
	}
	if (!_history || !_regularWindow) {
		return;
	}
	const auto query = parseInlineBotQuery();
	if (_inlineBotUsername != query.username) {
		_inlineBotUsername = query.username;
		auto &api = session().api();
		if (_inlineBotResolveRequestId) {
			api.request(_inlineBotResolveRequestId).cancel();
			_inlineBotResolveRequestId = 0;
		}
		if (query.lookingUpBot) {
			_inlineBot = nullptr;
			_inlineLookingUpBot = true;
			const auto username = _inlineBotUsername;
			_inlineBotResolveRequestId = api.request(
				MTPcontacts_ResolveUsername(
					MTP_flags(0),
					MTP_string(username),
					MTP_string())
			).done([=](const MTPcontacts_ResolvedPeer &result) {
				Expects(result.type() == mtpc_contacts_resolvedPeer);

				const auto &data = result.c_contacts_resolvedPeer();
				const auto resolvedBot = [&]() -> UserData* {
					if (const auto user = session().data().processUsers(
							data.vusers())) {
						if (user->isBot()
							&& !user->botInfo->inlinePlaceholder.isEmpty()) {
							return user;
						}
					}
					return nullptr;
				}();
				session().data().processChats(data.vchats());

				_inlineBotResolveRequestId = 0;
				const auto query = parseInlineBotQuery();
				if (_inlineBotUsername == query.username) {
					applyInlineBotQuery(
						query.lookingUpBot ? resolvedBot : query.bot,
						query.query);
				} else {
					clearInlineBot();
				}

			}).fail([=] {
				_inlineBotResolveRequestId = 0;
				if (username == _inlineBotUsername) {
					clearInlineBot();
				}
			}).send();
		} else {
			applyInlineBotQuery(query.bot, query.query);
		}
	} else if (query.lookingUpBot) {
		if (!_inlineLookingUpBot) {
			applyInlineBotQuery(_inlineBot, query.query);
		}
	} else {
		applyInlineBotQuery(query.bot, query.query);
	}
}

void ComposeControls::applyInlineBotQuery(
		UserData *bot,
		const QString &query) {
	Expects(_regularWindow != nullptr);

	if (_history && bot) {
		if (_inlineBot != bot) {
			_inlineBot = bot;
			_inlineLookingUpBot = false;
			inlineBotChanged();
		}
		if (!_inlineResults) {
			_inlineResults = std::make_unique<InlineBots::Layout::Widget>(
				_panelsParent,
				_regularWindow);
			_inlineResults->setResultSelectedCallback([=](
					InlineBots::ResultSelected result) {
				if (result.open) {
					const auto request = result.result->openRequest();
					if (const auto photo = request.photo()) {
						_regularWindow->openPhoto(photo, {});
					} else if (const auto document = request.document()) {
						_regularWindow->openDocument(document, false, {});
					}
				} else {
					_inlineResultChosen.fire_copy(result);
				}
			});
			_inlineResults->setSendMenuDetails([=] {
				return sendMenuDetails();
			});
			_inlineResults->requesting(
			) | rpl::on_next([=](bool requesting) {
				_tabbedSelectorToggle->setLoading(requesting);
			}, _inlineResults->lifetime());
			updateOuterGeometry(_wrap->geometry());
		}
		_inlineResults->queryInlineBot(_inlineBot, _history->peer, query);
		if (_autocomplete) {
			_autocomplete->hideAnimated();
		}
	} else {
		clearInlineBot();
	}
}

Fn<void()> ComposeControls::restoreTextCallback(
		const QString &insertTextOnCancel) {
	const auto cursor = _field->textCursor();
	const auto position = cursor.position();
	const auto anchor = cursor.anchor();
	const auto text = getTextWithAppliedMarkdown();

	if (_draftWriter.writes(draftBinding())) {
		_field->setTextWithTags({});
	} else {
		clearFieldText(0, FieldHistoryAction::NewEntry);
	}

	return crl::guard(_field, [=] {
		using Event = TextUpdateEvent;
		restoreFieldText(
			text,
			anchor,
			position,
			insertTextOnCancel,
			(_draftWriter.writes(draftBinding())
				? (Event::SaveDraft | Event::SendTyping)
				: TextUpdateEvents(Event::SendTyping)));
	});
}

Ui::InputField *ComposeControls::fieldForMention() const {
	return (_writeRestriction.current() || !_field->isVisible())
		? nullptr
		: _field.get();
}

not_null<Ui::InputField*> ComposeControls::field() const {
	return _field.get();
}

auto ComposeControls::fieldTabbed() const
-> rpl::producer<not_null<Ui::InputField::TabbedRequest*>> {
	return _field->tabbed();
}

void ComposeControls::insertTextToField(const QString &text) {
	_field->setFocus();
	_field->textCursor().insertText(text);
	_field->ensureCursorVisible();
}

QString ComposeControls::fieldLastText() const {
	return _field->getLastText();
}

void ComposeControls::undoFieldChange() {
	_field->document()->undo();
}

void ComposeControls::selectAllFieldText() {
	_field->selectAll();
}

TextWithEntities ComposeControls::prepareTextForEditMsg() const {
	if (!_history) {
		return {};
	}
	const auto textWithTags = getTextWithAppliedMarkdown();
	const auto prepareFlags = Ui::ItemTextOptions(
		_history,
		session().user()).flags;
	auto left = TextWithEntities {
		textWithTags.text,
		TextUtilities::ConvertTextTagsToEntities(textWithTags.tags) };
	TextUtilities::PrepareForSending(left, prepareFlags);
	return left;
}

void ComposeControls::checkCharsLimitation() {
	if (!_history || !isEditingMessage()) {
		_charsLimitation = nullptr;
		return;
	}
	const auto item = _history->owner().message(_header->editMsgId());
	if (!item) {
		_charsLimitation = nullptr;
		return;
	}
	const auto hasMediaWithCaption = item->media()
		&& item->media()->allowsEditCaption();
	const auto limits = Data::PremiumLimits(&session());
	const auto maxTextSize = hasMediaWithCaption
		? limits.captionLengthCurrent()
		: limits.messageLengthCurrent();
	const auto remove = Ui::ComputeFieldCharacterCount(_field)
		- maxTextSize;
	if (remove > 0) {
		if (!_charsLimitation) {
			using namespace Controls;
			_charsLimitation = base::make_unique_q<CharactersLimitLabel>(
				_wrap.get(),
				_send.get(),
				style::al_bottom);
			_charsLimitation->show();
		}
		_charsLimitation->setLeft(remove);
	} else {
		_charsLimitation = nullptr;
	}
}

rpl::producer<int> SlowmodeSecondsLeft(not_null<PeerData*> peer) {
	return peer->session().changes().peerFlagsValue(
		peer,
		Data::PeerUpdate::Flag::Slowmode
	) | rpl::map([=] {
		return peer->slowmodeSecondsLeft();
	}) | rpl::map([=](int delay) -> rpl::producer<int> {
		auto start = rpl::single(delay);
		if (!delay) {
			return start;
		}
		return std::move(
			start
		) | rpl::then(base::timer_each(
			kRefreshSlowmodeLabelTimeout
		) | rpl::map([=] {
			return peer->slowmodeSecondsLeft();
		}) | rpl::take_while([=](int delay) {
			return delay > 0;
		})) | rpl::then(rpl::single(0));
	}) | rpl::flatten_latest();
}

rpl::producer<bool> SendDisabledBySlowmode(not_null<PeerData*> peer) {
	const auto history = peer->owner().history(peer);
	auto hasSendingMessage = peer->session().changes().historyFlagsValue(
		history,
		Data::HistoryUpdate::Flag::ClientSideMessages
	) | rpl::map([=] {
		return history->latestSendingMessage() != nullptr;
	}) | rpl::distinct_until_changed();

	using namespace rpl::mappers;
	const auto channel = peer->asChannel();
	return (!channel || channel->amCreator())
		? (rpl::single(false) | rpl::type_erased)
		: rpl::combine(
			channel->slowmodeAppliedValue(),
			std::move(hasSendingMessage),
			_1 && _2);
}

} // namespace HistoryView

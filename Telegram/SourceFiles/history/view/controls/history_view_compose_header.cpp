/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/controls/history_view_compose_header.h"

#include "api/api_forward_reply.h"
#include "api/api_suggest_post.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/event_filter.h"
#include "base/qt/qt_key_modifiers.h"
#include "base/timer_rpl.h"
#include "base/unixtime.h"
#include "boxes/edit_caption_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/click_handler_types.h"
#include "core/ui_integration.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_drafts.h"
#include "data/data_peer_values.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/data_web_page.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "history/view/controls/history_view_compose_ai_rewrite.h"
#include "history/view/controls/history_view_forward_panel.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "history/view/history_view_reply.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "menu/menu_send.h"
#include "mtproto/mtproto_config.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/click_handler.h"
#include "ui/effects/spoiler_mess.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/text/text_options.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "window/window_session_controller.h"

namespace HistoryView {
namespace {

constexpr auto kMouseEvents = {
	QEvent::MouseMove,
	QEvent::MouseButtonPress,
	QEvent::MouseButtonDblClick,
	QEvent::MouseButtonRelease
};

constexpr auto kDisplayEditTimeWarningMs = 300 * 1000;
constexpr auto kFullDayInMs = 86400 * 1000;

using SetHistoryArgs = ComposeControls::SetHistoryArgs;
using MessageToEdit = ComposeControls::MessageToEdit;
using ForwardPanel = Controls::ForwardPanel;

} // namespace

FieldHeader::FieldHeader(
	QWidget *parent,
	std::shared_ptr<ChatHelpers::Show> show,
	Fn<bool()> hasSendText)
: RpWidget(parent)
, _show(std::move(show))
, _hasSendText(std::move(hasSendText))
, _forwardPanel(
	std::make_unique<ForwardPanel>([=] { customEmojiRepaint(); }))
, _data(&_show->session().data())
, _cancel(Ui::CreateChild<Ui::IconButton>(this, st::historyReplyCancel)) {
	_cancel->setAccessibleName(tr::lng_cancel(tr::now));
	_updateEditTimeLeftDisplay.setCallback([=] { update(); });
	resize(QSize(parent->width(), st::historyReplyHeight));
	init();
}

FieldHeader::~FieldHeader() = default;

void FieldHeader::setHistory(const SetHistoryArgs &args) {
	_mediaEditManager.setViewLookup(args.lookupView);
	_history = *args.history;
	_topicRootId = args.topicRootId;
	_monoforumPeerId = args.monoforumPeerId;
}

void FieldHeader::updateTopicRootId(MsgId topicRootId) {
	_topicRootId = topicRootId;
}

void FieldHeader::init() {
	sizeValue(
	) | rpl::on_next([=](QSize size) {
		updateControlsGeometry(size);
	}, lifetime());

	_mediaEditManager.updateRequests(
	) | rpl::on_next([=] {
		update();
	}, lifetime());

	_forwardPanel->itemsUpdated(
	) | rpl::on_next([=] {
		updateVisible();
	}, lifetime());

	const auto updateDisplayedReply = [=] {
		if (!_editMsgId.current()) {
			setShownMessage(_data->message(displayedReplyingToMessage().messageId));
		}
	};

	paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(this);
		const auto paused = _show->paused(Window::GifPauseReason::Any);

		const auto position = st::historyReplyIconPosition;
		if (_suggestOptions) {
			_suggestOptions->paintIcon(p, 0, 0, width());
		} else if (_preview.parsed) {
			st::historyLinkIcon.paint(
				p,
				st::historyLinkIconPosition,
				width());
		} else if (isEditingMessage()) {
			st::historyEditIcon.paint(p, position, width());
		} else if (const auto reply = displayedReplyingToMessage(); reply.replying()) {
			if (!HistoryView::Reply::ComposePreviewQuote(reply).empty()) {
				st::historyQuoteIcon.paint(p, position, width());
			} else {
				st::historyReplyIcon.paint(p, position, width());
			}
		} else if (readyToForward()) {
			st::historyForwardIcon.paint(p, position, width());
		}

		if (_preview.parsed) {
			paintWebPage(p, paused);
		} else if (isEditingMessage() || displayedReplyingToMessage()) {
			paintEditOrReplyToMessage(p, paused);
		} else if (readyToForward()) {
			paintForwardInfo(p, paused);
		}
	}, lifetime());

	_editMsgId.value(
	) | rpl::on_next([=](FullMsgId value) {
		const auto shown = value ? value : displayedReplyingToMessage().messageId;
		setShownMessage(_data->message(shown));
	}, lifetime());

	_replyTo.value(
	) | rpl::on_next([=](const FullReplyTo &) {
		updateDisplayedReply();
	}, lifetime());

	_replyToExternal.value(
	) | rpl::on_next([=](const FullReplyTo &) {
		updateDisplayedReply();
	}, lifetime());

	_data->session().changes().messageUpdates(
		Data::MessageUpdate::Flag::Edited
		| Data::MessageUpdate::Flag::Destroyed
	) | rpl::filter([=](const Data::MessageUpdate &update) {
		const auto fullId = update.item->fullId();
		return (update.item == _shownMessage)
			|| (_replyTo.current().messageId == fullId)
			|| (_replyToExternal.current().messageId == fullId);
	}) | rpl::on_next([=](const Data::MessageUpdate &update) {
		const auto fullId = update.item->fullId();
		const auto realReply = _replyTo.current();
		const auto externalReply = _replyToExternal.current();
		if (update.flags & Data::MessageUpdate::Flag::Destroyed) {
			if (_editMsgId.current() == fullId) {
				_editCancelled.fire({});
			}
			if (realReply.messageId == fullId) {
				_replyCancelled.fire({});
			}
			if (externalReply.messageId == fullId && realReply.messageId != fullId) {
				_replyCancelledExternally.fire({});
			} else if (externalReply.messageId == fullId) {
				_replyToExternal = {};
			}
		} else if (realReply.messageId == fullId
			&& IsAnchoredEphemeral(update.item)) {
			_replyCancelled.fire({});
		} else if (update.item == _shownMessage) {
			updateShownMessageText();
		}
	}, lifetime());

	_cancel->addClickHandler([=] {
		if (hasPreview()) {
			_preview = {};
			_previewCancelled.fire({});
		} else if (_editMsgId.current()) {
			_editCancelled.fire({});
		} else if (_replyTo.current()) {
			_replyCancelled.fire({});
		} else if (_replyToExternal.current()) {
			_replyCancelledExternally.fire({});
		} else if (readyToForward()) {
			_forwardCancelled.fire({});
		}
		updateVisible();
		update();
	});

	setMouseTracking(true);
	events(
	) | rpl::filter([=](not_null<QEvent*> event) {
		const auto type = event->type();
		const auto leaving = (type == QEvent::Leave);
		return (ranges::contains(kMouseEvents, type) || leaving)
			&& (isEditingMessage()
				|| readyToForward()
				|| displayedReplyingToMessage()
				|| _preview.parsed);
	}) | rpl::on_next([=](not_null<QEvent*> event) {
		const auto updateOver = [&](
			bool inClickable,
			bool inMediaEdit) {
			if (_inClickable != inClickable) {
				_inClickable = inClickable;
				setCursor(_inClickable
					? style::cur_pointer
					: style::cur_default);
			}
			if (_inMediaEdit != inMediaEdit) {
				_inMediaEdit = inMediaEdit;
				_inMediaEditOver.start(
					[=] { update(); },
					_inMediaEdit ? 0. : 1.,
					_inMediaEdit ? 1. : 0.,
					st::defaultMessageBar.duration);
			}
		};
		const auto type = event->type();
		if (type == QEvent::Leave) {
			updateOver(false, false);
			return;
		}
		const auto e = static_cast<QMouseEvent*>(event.get());
		const auto pos = e->pos();
		const auto inPreviewRect = _clickableRect.contains(pos);
		const auto inMediaEdit = _shownMessageHasPreview
			&& _previewEditAllowed
			&& !_mediaEditManager.hasReplacementGif()
			&& _shownMessagePreviewRect.contains(pos);

		if (type == QEvent::MouseMove) {
			updateOver(inPreviewRect, inMediaEdit);
			return;
		}
		const auto isLeftButton = (e->button() == Qt::LeftButton);
		if (type == QEvent::MouseButtonPress
			|| type == QEvent::MouseButtonDblClick) {
			if (isLeftButton && inMediaEdit) {
				_editMediaRequests.fire({});
			} else if (isLeftButton && inPreviewRect) {
				const auto reply = displayedReplyingToMessage();
				if (_preview.parsed) {
					_editOptionsRequests.fire({});
				} else if (isEditingMessage()) {
					if (_suggestOptions) {
						_suggestOptions->edit();
					} else {
						_jumpToItemRequests.fire(FullReplyTo{
							.messageId = _editMsgId.current()
						});
					}
				} else if (reply && (e->modifiers() & Qt::ControlModifier)) {
					_jumpToItemRequests.fire_copy(reply);
				} else if (reply || readyToForward()) {
					_editOptionsRequests.fire({});
				}
			} else if (!isLeftButton) {
				if (inPreviewRect && isEditingMessage()) {
					_mediaEditManager.showMenu(
						this,
						_hasSendText(),
						_show);
				} else if (const auto reply = displayedReplyingToMessage()) {
					_jumpToItemRequests.fire_copy(reply);
				} else if (readyToForward()) {
					_forwardPanel->editToNextOption();
				}
			}
		}
	}, lifetime());
}

void FieldHeader::updateShownMessageText() {
	Expects(_shownMessage != nullptr);

	const auto context = Core::TextContext({
		.session = &_data->session(),
		.repaint = [=] { customEmojiRepaint(); },
	});
	const auto reply = displayedReplyingToMessage();
	const auto &quote = HistoryView::Reply::ComposePreviewQuote(reply);
	_shownMessageText.setMarkedText(
		st::messageTextStyle,
		((isEditingMessage()
				|| quote.empty()
				|| !_shownMessage->computeUnavailableReason().isEmpty())
			? _shownMessage->inReplyText()
			: quote),
		Ui::DialogTextOptions(),
		context);
}

void FieldHeader::customEmojiRepaint() {
	if (_repaintScheduled) {
		return;
	}
	_repaintScheduled = true;
	update();
}

void FieldHeader::setShownMessage(HistoryItem *item) {
	_shownMessage = item;
	if (item) {
		updateShownMessageText();
	} else {
		_shownMessageText.clear();
		resolveMessageData();
	}
	if (isEditingMessage()) {
		_shownMessageName.setText(
			st::msgNameStyle,
			tr::lng_edit_message(tr::now),
			Ui::NameTextOptions());
	} else if (item) {
		const auto context = Core::TextContext({
			.session = &_history->session(),
			.customEmojiLoopLimit = 1,
		});
		const auto replyTo = displayedReplyingToMessage();
		_shownMessageName.setMarkedText(
			st::fwdTextStyle,
			HistoryView::Reply::ComposePreviewName(_history, item, replyTo),
			Ui::NameTextOptions(),
			context);
	} else {
		_shownMessageName.clear();
	}
	updateVisible();
	update();
}

void FieldHeader::resolveMessageData() {
	const auto id = isEditingMessage()
		? _editMsgId.current()
		: displayedReplyingToMessage().messageId;
	if (!id) {
		return;
	}
	const auto peer = _data->peer(id.peer);
	const auto itemId = id.msg;
	const auto callback = crl::guard(this, [=] {
		const auto now = isEditingMessage()
			? _editMsgId.current()
			: displayedReplyingToMessage().messageId;
		if (now == id && !_shownMessage) {
			if (const auto message = _data->message(peer, itemId)) {
				setShownMessage(message);
			} else if (isEditingMessage()) {
				_editCancelled.fire({});
			} else {
				_replyCancelled.fire({});
			}
		}
	});
	_data->session().api().requestMessageData(peer, itemId, callback);
}

void FieldHeader::previewReady(
		rpl::producer<Controls::WebpageParsed> parsed) {
	_previewLifetime.destroy();

	std::move(
		parsed
	) | rpl::on_next([=](Controls::WebpageParsed parsed) {
		_preview.parsed = std::move(parsed);
		_preview.title.setText(
			st::msgNameStyle,
			_preview.parsed.title,
			Ui::NameTextOptions());
		_preview.description.setText(
			st::messageTextStyle,
			_preview.parsed.description,
			Ui::DialogTextOptions());
		updateVisible();
	}, _previewLifetime);
}

void FieldHeader::previewUnregister() {
	_previewLifetime.destroy();
}

void FieldHeader::setupReplaceHover(
		not_null<Ui::RpWidget*> button,
		not_null<QWidget*> parent) {
	_mediaEditManager.setupReplaceHover(button, parent, _hasSendText, _show);
}

void FieldHeader::mediaEditManagerApply(SendMenu::Action action) {
	_mediaEditManager.apply(action, _show);
}

bool FieldHeader::mediaEditCoverUploading() const {
	return _mediaEditManager.videoCoverUploading();
}

void FieldHeader::paintWebPage(QPainter &p, bool paused) {
	Expects(!!_preview.parsed);

	const auto textTop = st::msgReplyPadding.top();
	auto previewLeft = st::historyReplySkip;

	const QRect to(
		previewLeft,
		(st::historyReplyHeight - st::historyReplyPreview) / 2,
		st::historyReplyPreview,
		st::historyReplyPreview);
	if (_preview.parsed.drawPreview(p, to)) {
		previewLeft += st::historyReplyPreview + st::msgReplyBarSkip;
	}
	const auto elidedWidth = width()
		- previewLeft
		- _cancel->width()
		- st::msgReplyPadding.right();

	p.setPen(st::historyReplyNameFg);
	_preview.title.draw(
		p,
		{
			.position = { previewLeft, textTop },
			.availableWidth = elidedWidth,
			.paused = paused,
			.elisionLines = 1,
		});

	p.setPen(st::historyComposeAreaFg);
	_preview.description.draw(
		p,
		{
			.position = QPoint(
				previewLeft,
				textTop + st::msgServiceNameFont->height),
			.availableWidth = elidedWidth,
			.paused = paused,
			.elisionLines = 1,
		});
}

void FieldHeader::paintEditOrReplyToMessage(QPainter &p, bool paused) {
	_repaintScheduled = false;

	const auto replySkip = st::historyReplySkip;
	const auto availableWidth = width()
		- replySkip
		- _cancel->width()
		- st::msgReplyPadding.right();

	if (!_shownMessage) {
		p.setFont(st::msgDateFont);
		p.setPen(st::historyComposeAreaFgService);
		const auto top = (st::historyReplyHeight - st::msgDateFont->height) / 2;
		p.drawText(
			replySkip,
			top + st::msgDateFont->ascent,
			st::msgDateFont->elided(
				tr::lng_profile_loading(tr::now),
				availableWidth));
		return;
	}

	const auto media = _shownMessage->computeUnavailableReason().isEmpty()
		? _shownMessage->media()
		: nullptr;
	const auto poll = media ? media->poll() : nullptr;
	const auto reply = displayedReplyingToMessage();
	const auto pollAnswer = poll
		? poll->answerByOption(reply.pollOption)
		: nullptr;
	const auto pollMediaPtr = pollAnswer
		? &pollAnswer->media
		: (poll && reply.pollOption.isEmpty())
		? &poll->attachedMedia
		: nullptr;
	const auto pollMediaHasPreview = pollMediaPtr
		&& (pollMediaPtr->photo || pollMediaPtr->document);
	const auto hasMediaPreview = media && media->hasReplyPreview();
	const auto preview = _mediaEditManager
		? _mediaEditManager.mediaPreview()
		: pollMediaHasPreview
		? (pollMediaPtr->photo
			? pollMediaPtr->photo->getReplyPreview(_shownMessage)
			: pollMediaPtr->document->getReplyPreview(_shownMessage))
		: hasMediaPreview
		? media->replyPreview()
		: nullptr;
	_shownMessageHasPreview = preview || pollMediaHasPreview || hasMediaPreview;
	const auto spoilered = _mediaEditManager.spoilered();
	if (!spoilered) {
		_shownPreviewSpoiler = nullptr;
	} else if (!_shownPreviewSpoiler) {
		_shownPreviewSpoiler = std::make_unique<Ui::SpoilerAnimation>([=] {
			update();
		});
	}
	const auto previewSkipValue = st::historyReplyPreview
		+ st::msgReplyBarSkip;
	const auto previewSkip = _shownMessageHasPreview ? previewSkipValue : 0;
	const auto textLeft = replySkip + previewSkip;
	const auto textAvailableWidth = availableWidth - previewSkip;
	if (preview) {
		const auto overEdit = (_previewEditAllowed
			&& !_mediaEditManager.hasReplacementGif())
			? _inMediaEditOver.value(_inMediaEdit ? 1. : 0.)
			: 0.;
		const auto to = QRect(
			replySkip,
			(st::historyReplyHeight - st::historyReplyPreview) / 2,
			st::historyReplyPreview,
			st::historyReplyPreview);
		p.drawPixmap(to.x(), to.y(), preview->pixSingle(
			preview->size() / style::DevicePixelRatio(),
			{
				.options = Images::Option::RoundSmall,
				.outer = to.size(),
			}));
		if (_shownPreviewSpoiler) {
			if (overEdit > 0.) {
				p.setOpacity(1. - overEdit);
			}
			Ui::FillSpoilerRect(
				p,
				to,
				Ui::DefaultImageSpoiler().frame(
					_shownPreviewSpoiler->index(crl::now(), paused)));
		}
		MediaEditManager::PaintPreviewHover(p, to, overEdit);
		_mediaEditManager.paintCoverUpload(p, to);
	}

	if (_suggestOptions) {
		_suggestOptions->paintLines(p, textLeft, 0, width());
		return;
	}

	p.setPen(st::historyReplyNameFg);
	p.setFont(st::msgServiceNameFont);
	_shownMessageName.draw(
		p,
		{
			.position = { textLeft, st::msgReplyPadding.top() },
			.availableWidth = textAvailableWidth,
			.paused = paused,
			.elisionLines = 1,
		});
	if (isEditingMessage()) {
		paintEditTimeLeft(p, textLeft, textAvailableWidth);
	}

	p.setPen(st::historyComposeAreaFg);
	_shownMessageText.draw(
		p,
		{
			.position = QPoint(
				textLeft,
				st::msgReplyPadding.top() + st::msgServiceNameFont->height),
			.availableWidth = textAvailableWidth,
			.palette = &st::historyComposeAreaPalette,
			.spoiler = Ui::Text::DefaultSpoilerCache(),
			.now = crl::now(),
			.pausedEmoji = paused || On(PowerSaving::kEmojiChat),
			.pausedSpoiler = paused || On(PowerSaving::kChatSpoiler),
			.elisionLines = 1,
		});
}

void FieldHeader::paintEditTimeLeft(
		QPainter &p,
		int textLeft,
		int availableWidth) {
	if (!_shownMessage
		|| _shownMessage->isScheduled()
		|| _shownMessage->history()->peer->canEditMessagesIndefinitely()) {
		return;
	}
	auto editTimeLeftText = QString();
	auto updateIn = int(-1);
	const auto timeSinceMessage = ItemDateTime(_shownMessage).msecsTo(
		QDateTime::currentDateTime());
	auto editTimeLeft = (_data->session().serverConfig().editTimeLimit
		* 1000LL) - timeSinceMessage;
	if (editTimeLeft < 2) {
		editTimeLeftText = u"0:00"_q;
	} else if (editTimeLeft > kDisplayEditTimeWarningMs) {
		updateIn = static_cast<int>(std::min(
			editTimeLeft - kDisplayEditTimeWarningMs,
			qint64(kFullDayInMs)));
	} else {
		updateIn = static_cast<int>(editTimeLeft % 1000);
		if (!updateIn) {
			updateIn = 1000;
		}
		++updateIn;

		editTimeLeft = (editTimeLeft - 1) / 1000; // seconds
		editTimeLeftText = u"%1:%2"_q
			.arg(editTimeLeft / 60)
			.arg(editTimeLeft % 60, 2, 10, QChar('0'));
	}
	if (updateIn > 0) {
		_updateEditTimeLeftDisplay.callOnce(updateIn);
	}
	if (editTimeLeftText.isEmpty()) {
		return;
	}
	const auto nameWidth = st::msgServiceNameFont->width(
		tr::lng_edit_message(tr::now));
	if (nameWidth + st::normalFont->spacew >= availableWidth) {
		return;
	}
	p.setFont(st::normalFont);
	p.setPen(st::historyComposeAreaFgService);
	p.drawText(
		textLeft + nameWidth + st::normalFont->spacew,
		st::msgReplyPadding.top() + st::msgServiceNameFont->ascent,
		editTimeLeftText);
}

void FieldHeader::paintForwardInfo(QPainter &p, bool paused) {
	_repaintScheduled = false;

	const auto replySkip = st::historyReplySkip;
	const auto availableWidth = width()
		- replySkip
		- _cancel->width()
		- st::msgReplyPadding.right();
	_forwardPanel->paint(p, replySkip, 0, availableWidth, width(), paused);
}

void FieldHeader::updateVisible() {
	isDisplayed() ? show() : hide();
	_visibleChanged.fire(isVisible());
}

rpl::producer<bool> FieldHeader::visibleChanged() {
	return _visibleChanged.events();
}

bool FieldHeader::isDisplayed() const {
	return isEditingMessage()
		|| readyToForward()
		|| displayedReplyingToMessage()
		|| hasPreview();
}

bool FieldHeader::isEditingMessage() const {
	return !!_editMsgId.current();
}

FullMsgId FieldHeader::editMsgId() const {
	return _editMsgId.current();
}

bool FieldHeader::readyToForward() const {
	return !_forwardPanel->empty();
}

const HistoryItemsList &FieldHeader::forwardItems() const {
	return _forwardPanel->items();
}

const Data::ResolvedForwardDraft &FieldHeader::forwardDraft() const {
	return _forwardPanel->draft();
}

FullReplyTo FieldHeader::replyingToMessage() const {
	return _replyTo.current();
}

FullReplyTo FieldHeader::replyingToMessageExternal() const {
	return _replyToExternal.current();
}

FullReplyTo FieldHeader::displayedReplyingToMessage() const {
	const auto reply = replyingToMessage();
	return reply.replying()
		? reply
		: replyingToMessageExternal();
}

bool FieldHeader::hasPreview() const {
	return !!_preview.parsed;
}

FullReplyTo FieldHeader::getDraftReply() const {
	return isEditingMessage()
		? FullReplyTo{ _editMsgId.current() }
		: _replyTo.current();
}

SuggestOptions FieldHeader::getDraftSuggest(
		const Fn<SuggestOptions()> &currentSuggest) const {
	return isEditingMessage()
		? suggestOptions()
		: currentSuggest
		? currentSuggest()
		: SuggestOptions();
}

SuggestOptions FieldHeader::suggestOptions() const {
	return _suggestOptions
		? _suggestOptions->values()
		: SuggestOptions();
}

void FieldHeader::updateControlsGeometry(QSize size) {
	_cancel->moveToRight(0, 0);
	_clickableRect = QRect(
		0,
		0,
		width() - _cancel->width(),
		height());
	_shownMessagePreviewRect = QRect(
		st::historyReplySkip,
		(st::historyReplyHeight - st::historyReplyPreview) / 2,
		st::historyReplyPreview,
		st::historyReplyPreview);
}

void FieldHeader::editMessage(
		FullMsgId id,
		SuggestOptions suggest,
		bool previewEditAllowed) {
	_previewEditAllowed = previewEditAllowed;
	_editMsgId = id;
	if (!id) {
		_mediaEditManager.cancel();
	} else if (const auto item = _show->session().data().message(id);
			item && !item->richPage()) {
		_mediaEditManager.start(item);
	} else {
		_mediaEditManager.cancel();
	}
	if (!previewEditAllowed) {
		_inMediaEdit = false;
		_inMediaEditOver.stop();
	}
	if (id && suggest) {
		applySuggestOptions(suggest, SuggestMode::Change);
	} else {
		cancelSuggestPost();
	}
	update();
}

void FieldHeader::applySuggestOptions(
		SuggestOptions suggest,
		SuggestMode mode) {
	Expects(suggest.exists);

	using namespace HistoryView;
	_suggestOptions = std::make_unique<SuggestOptionsBar>(
		_show,
		_history->peer,
		suggest,
		mode);
	_suggestOptions->updates() | rpl::on_next([=] {
		update();
		_saveDraftRequests.fire({});
	}, _suggestOptions->lifetime());
}

void FieldHeader::cancelSuggestPost() {
	if (!_suggestOptions) {
		return;
	}
	_suggestOptions = nullptr;
}

void FieldHeader::replyToMessage(FullReplyTo id) {
	const auto item = _data->message(id.messageId);
	if (item && IsAnchoredEphemeral(item)) {
		id = {};
	}
	id.monoforumPeerId = 0;
	_replyTo = id;
}

void FieldHeader::replyToMessageExternal(FullReplyTo id) {
	id.monoforumPeerId = 0;
	_replyToExternal = id;
}

void FieldHeader::updateForwarding(
		Data::Thread *thread,
		Data::ResolvedForwardDraft items) {
	_forwardPanel->update(thread, std::move(items));
	updateControlsGeometry(size());
}

rpl::producer<FullMsgId> FieldHeader::editMsgIdValue() const {
	return _editMsgId.value();
}

rpl::producer<FullReplyTo> FieldHeader::replyingToMessageValue() const {
	return _replyTo.value();
}

rpl::producer<FullReplyTo> FieldHeader::jumpToItemRequests() const {
	return _jumpToItemRequests.events();
}

rpl::producer<> FieldHeader::editMediaRequests() const {
	return _editMediaRequests.events();
}

rpl::producer<> FieldHeader::editOptionsRequests() const {
	return _editOptionsRequests.events();
}

MessageToEdit FieldHeader::queryToEdit() {
	const auto item = _data->message(_editMsgId.current());
	if (!isEditingMessage() || !item) {
		return {};
	}
	return {
		.fullId = item->fullId(),
		.options = {
			.scheduled = item->isScheduled() ? item->date() : 0,
			.shortcutId = item->shortcutId(),
			.invertCaption = _mediaEditManager.invertCaption(),
			.suggest = suggestOptions(),
		},
		.media = _mediaEditManager.mediaEdit(),
	};
}

SendMenu::Details FieldHeader::saveMenuDetails(bool hasSendText) const {
	const auto item = _data->message(_editMsgId.current());
	return isEditingMessage()
		&& item
		&& !item->richPage()
		? _mediaEditManager.sendMenuDetails(hasSendText)
		: SendMenu::Details();
}

} // namespace HistoryView

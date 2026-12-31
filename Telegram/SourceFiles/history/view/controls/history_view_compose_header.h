/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/controls/history_view_compose_media_edit_manager.h"
#include "history/view/controls/history_view_webpage_processor.h"
#include "ui/text/text.h"

namespace Data {
class Session;
} // namespace Data

namespace Ui {
class SpoilerAnimation;
} // namespace Ui

namespace HistoryView {

enum class SuggestMode;
class SuggestOptionsBar;

namespace Controls {
class ForwardPanel;
} // namespace Controls

class FieldHeader final : public Ui::RpWidget {
public:
	FieldHeader(
		QWidget *parent,
		std::shared_ptr<ChatHelpers::Show> show,
		Fn<bool()> hasSendText);

	~FieldHeader() override;

	void setHistory(const ComposeControls::SetHistoryArgs &args);
	void updateTopicRootId(MsgId topicRootId);
	void init();

	void editMessage(
		FullMsgId id,
		SuggestOptions suggest,
		bool previewEditAllowed = false);
	void replyToMessage(FullReplyTo id);
	void replyToMessageExternal(FullReplyTo id);
	void updateForwarding(
		Data::Thread *thread,
		Data::ResolvedForwardDraft items);
	void previewReady(rpl::producer<Controls::WebpageParsed> parsed);
	void previewUnregister();

	void setupReplaceHover(
		not_null<Ui::RpWidget*> button,
		not_null<QWidget*> parent);
	void mediaEditManagerApply(SendMenu::Action action);
	[[nodiscard]] bool mediaEditCoverUploading() const;

	[[nodiscard]] bool isDisplayed() const;
	[[nodiscard]] bool isEditingMessage() const;
	[[nodiscard]] bool readyToForward() const;
	[[nodiscard]] const HistoryItemsList &forwardItems() const;
	[[nodiscard]] const Data::ResolvedForwardDraft &forwardDraft() const;
	[[nodiscard]] FullReplyTo replyingToMessage() const;
	[[nodiscard]] rpl::producer<FullReplyTo> replyingToMessageValue() const;
	[[nodiscard]] FullReplyTo replyingToMessageExternal() const;
	[[nodiscard]] rpl::producer<FullReplyTo> replyingToMessageExternalValue()
		const {
		return _replyToExternal.value();
	}
	[[nodiscard]] FullReplyTo displayedReplyingToMessage() const;
	[[nodiscard]] FullMsgId editMsgId() const;
	[[nodiscard]] rpl::producer<FullMsgId> editMsgIdValue() const;
	[[nodiscard]] rpl::producer<FullReplyTo> jumpToItemRequests() const;
	[[nodiscard]] rpl::producer<> editMediaRequests() const;
	[[nodiscard]] rpl::producer<> editOptionsRequests() const;
	[[nodiscard]] ComposeControls::MessageToEdit queryToEdit();
	[[nodiscard]] SendMenu::Details saveMenuDetails(bool hasSendText) const;

	[[nodiscard]] FullReplyTo getDraftReply() const;
	[[nodiscard]] SuggestOptions getDraftSuggest(
		const Fn<SuggestOptions()> &currentSuggest) const;
	[[nodiscard]] SuggestOptions suggestOptions() const;
	[[nodiscard]] rpl::producer<> editCancelled() const {
		return _editCancelled.events();
	}
	[[nodiscard]] rpl::producer<> replyCancelled() const {
		return _replyCancelled.events();
	}
	[[nodiscard]] rpl::producer<> replyCancelledExternal() const {
		return _replyCancelledExternally.events();
	}
	[[nodiscard]] rpl::producer<> forwardCancelled() const {
		return _forwardCancelled.events();
	}
	[[nodiscard]] rpl::producer<> previewCancelled() const {
		return _previewCancelled.events();
	}
	[[nodiscard]] rpl::producer<> saveDraftRequests() const {
		return _saveDraftRequests.events();
	}

	[[nodiscard]] rpl::producer<bool> visibleChanged();

private:
	void updateControlsGeometry(QSize size);
	void updateVisible();
	void setShownMessage(HistoryItem *message);
	void resolveMessageData();
	void updateShownMessageText();
	void customEmojiRepaint();

	void paintWebPage(QPainter &p, bool paused);
	void paintEditOrReplyToMessage(QPainter &p, bool paused);
	void paintEditTimeLeft(QPainter &p, int textLeft, int availableWidth);
	void paintForwardInfo(QPainter &p, bool paused);

	bool hasPreview() const;

	void applySuggestOptions(SuggestOptions suggest, SuggestMode mode);
	void cancelSuggestPost();

	struct Preview {
		Controls::WebpageParsed parsed;
		Ui::Text::String title;
		Ui::Text::String description;
	};

	const std::shared_ptr<ChatHelpers::Show> _show;
	const Fn<bool()> _hasSendText;

	History *_history = nullptr;
	MsgId _topicRootId = 0;
	PeerId _monoforumPeerId = 0;

	Preview _preview;
	rpl::event_stream<> _editCancelled;
	rpl::event_stream<> _replyCancelled;
	rpl::event_stream<> _replyCancelledExternally;
	rpl::event_stream<> _forwardCancelled;
	rpl::event_stream<> _previewCancelled;
	rpl::event_stream<> _saveDraftRequests;
	rpl::lifetime _previewLifetime;

	rpl::variable<FullMsgId> _editMsgId;
	rpl::variable<FullReplyTo> _replyTo;
	rpl::variable<FullReplyTo> _replyToExternal;
	std::unique_ptr<Controls::ForwardPanel> _forwardPanel;
	std::unique_ptr<SuggestOptionsBar> _suggestOptions;
	rpl::producer<> _toForwardUpdated;

	HistoryItem *_shownMessage = nullptr;
	Ui::Text::String _shownMessageName;
	Ui::Text::String _shownMessageText;
	std::unique_ptr<Ui::SpoilerAnimation> _shownPreviewSpoiler;
	Ui::Animations::Simple _inMediaEditOver;
	bool _shownMessageHasPreview : 1 = false;
	bool _inMediaEdit : 1 = false;
	bool _previewEditAllowed : 1 = false;
	bool _repaintScheduled : 1 = false;
	bool _inClickable : 1 = false;

	HistoryView::MediaEditManager _mediaEditManager;

	base::Timer _updateEditTimeLeftDisplay;

	const not_null<Data::Session*> _data;
	const not_null<Ui::IconButton*> _cancel;

	QRect _clickableRect;
	QRect _shownMessagePreviewRect;

	rpl::event_stream<bool> _visibleChanged;
	rpl::event_stream<FullReplyTo> _jumpToItemRequests;
	rpl::event_stream<> _editOptionsRequests;
	rpl::event_stream<> _editMediaRequests;

};

} // namespace HistoryView

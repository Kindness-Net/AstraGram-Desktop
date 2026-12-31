/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/controls/history_view_compose_header.h"

#include "api/api_suggest_post.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "boxes/message_video_edit.h"
#include "chat_helpers/compose/compose_show.h"
#include "chat_helpers/field_autocomplete.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_compose_stash.h"
#include "data/data_drafts.h"
#include "data/data_file_origin.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_entry.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/controls/history_view_characters_limit.h"
#include "history/view/controls/history_view_compose_ai_rewrite.h"
#include "history/view/controls/history_view_compose_stash_hint.h"
#include "history/view/controls/history_view_forward_panel.h"
#include "history/view/controls/history_view_rich_draft_preview.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "history/view/controls/history_view_voice_record_bar.h"
#include "history/view/history_view_schedule_box.h"
#include "iv/editor/iv_editor_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "storage/storage_account.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "support/support_helper.h"
#include "ui/text/text_utilities.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "window/window_session_controller.h"

namespace HistoryView {
namespace {

constexpr auto kSaveDraftTimeout = crl::time(1000);
constexpr auto kSaveDraftAnywayTimeout = 5 * crl::time(1000);
constexpr auto kSaveCloudDraftIdleTimeout = 14 * crl::time(1000);

} // namespace

void ComposeControls::saveFieldToHistoryLocalDraft(bool save) {
	if (bypassNormalDraftHandling()) {
		return;
	}
	const auto key = draftKeyCurrent();
	if (!_history || !key) {
		return;
	}
	const auto id = _header->getDraftReply();
	const auto suggest = _header->getDraftSuggest(_currentSuggest);
	if (localDraftHeld(key)) {
		// The field does not have this draft yet.
	} else if (_preview && (id || suggest.exists || !_field->empty())) {
		auto draft = std::make_unique<Data::Draft>(
			_field,
			id,
			suggest,
			_preview->draft());
		draft->aiApplied = _aiRewrite->appliedFromEditor();
		_history->setDraft(key, std::move(draft));
	} else {
		_history->clearDraft(key);
	}
	if (save) {
		saveDraftWithTextNow();
	}
}

Data::Draft *ComposeControls::cloudDraft() const {
	return _history
		? _history->cloudDraft(_topicRootId, _monoforumPeerId)
		: nullptr;
}

std::shared_ptr<const Iv::RichPage> ComposeControls::shownRichMessage() const {
	if (const auto draft = shouldShowRichDraftPreview() ? cloudDraft() : nullptr) {
		return draft->richMessage;
	}
	return nullptr;
}

bool ComposeControls::isComposeBoxOpen() const {
	return _history
		&& hasRichDraftThreadScope()
		&& Iv::Editor::IsComposeBoxOpen(
			_session,
			_history->peer->id,
			_topicRootId,
			_monoforumPeerId);
}

bool ComposeControls::hasRichDraftThreadScope() const {
	return _features.richEditor
		&& draftKey(DraftType::Normal).isLocal();
}

bool ComposeControls::isShortcutComposeEligible() const {
	return _features.richEditor
		&& _history
		&& !isEditingMessage()
		&& (_mode == Mode::Normal)
		&& (_currentDialogsEntryState.section
			== Dialogs::EntryState::Section::ShortcutMessages)
		&& (_shortcutId > 0);
}

bool ComposeControls::isWelcomeComposeEligible() const {
	return _features.richEditor
		&& _history
		&& !isEditingMessage()
		&& (_mode == Mode::Normal)
		&& (_currentDialogsEntryState.section
			== Dialogs::EntryState::Section::WelcomeMessages);
}

bool ComposeControls::hasEditDraft() const {
	return _history
		&& (_history->draft(draftKey(DraftType::Edit)) != nullptr);
}

bool ComposeControls::bypassNormalDraftHandling() const {
	if (_history && _history->peer->isSecretChat()) {
		return true;
	}
	return !isEditingMessage()
		&& !hasEditDraft()
		&& isComposeBoxOpen();
}

bool ComposeControls::localDraftHeld(Data::DraftKey key) const {
	if (key == _draftHeldByRecording || key == _draftHeldWithoutField) {
		return true;
	} else if (key != Data::DraftKey::Local(_topicRootId, _monoforumPeerId)) {
		return false;
	} else if (shouldShowRichDraftPreview()) {
		return true;
	} else if (!_field->empty()) {
		return false;
	}
	const auto thread = _history->threadFor(_topicRootId, _monoforumPeerId);
	return thread && session().changes().localDraftAwaitsField(thread);
}

bool ComposeControls::shouldShowRichDraftPreview() const {
	const auto draft = cloudDraft();
	return !_threadFieldVisible
		&& !isEditingMessage()
		&& hasRichDraftThreadScope()
		&& draft
		&& draft->hasRichMessage();
}

void ComposeControls::clearRichDraft() {
	if (!_history) {
		return;
	}
	const auto key = draftKey(DraftType::Normal);
	const auto reply = replyingToMessage();
	const auto discard = Data::PrepareRichDraftDiscard(
		_history,
		key,
		reply,
		shouldShowRichDraftPreview());
	clearFieldText();
	if (key && !discard.keepLocal) {
		if (reply.messageId) {
			_history->setDraft(
				key,
				std::make_unique<Data::Draft>(discard.cloud));
		} else {
			_history->clearDraft(key);
		}
	}
	_history->clearCloudDraft(_topicRootId, _monoforumPeerId);
	applyDraft(Ui::InputField::HistoryAction::NewEntry);
	if (const auto thread = _history->threadFor(
			_topicRootId,
			_monoforumPeerId)) {
		if (const auto cloudDraft = _history->createCloudDraft(
				_topicRootId,
				_monoforumPeerId,
				&discard.cloud)) {
			session().api().saveDraftToCloud(
				not_null{ thread },
				*cloudDraft);
		}
	}
}

void ComposeControls::migrateFieldToRichEditor() {
	if (!_history) {
		return;
	}
	if (isEditingMessage()) {
		cancelEditMessage();
	} else {
		clearRichDraft();
	}
}

Data::DraftKey ComposeControls::composeStashKey() const {
	return draftKey(DraftType::Normal);
}

bool ComposeControls::canUseComposeStash() const {
	return _history
		&& composeStashKey()
		&& !isEditingMessage()
		&& !_writeRestriction.current()
		&& !_voiceRecordBar->isActive();
}

bool ComposeControls::hasStashableContent() const {
	return _history
		&& (!_field->empty()
			|| replyingToMessage().replying()
			|| readyToForward()
			|| shouldShowRichDraftPreview()
			|| (_currentSuggest && _currentSuggest().exists));
}

bool ComposeControls::canSendTexts() const {
	return _canSendTexts.current();
}

std::unique_ptr<Data::ComposeStash> ComposeControls::takeComposeStash() {
	Expects(_history != nullptr);

	if (!hasStashableContent()) {
		return nullptr;
	}
	auto result = std::make_unique<Data::ComposeStash>();
	const auto rich = shouldShowRichDraftPreview() ? cloudDraft() : nullptr;
	if (rich) {
		result->draft = *rich;
		result->draft.saveRequestId = 0;
		clearRichDraft();
		cancelReplyMessage();
	} else {
		result->draft = Data::Draft(
			_field,
			replyingToMessage(),
			_currentSuggest ? _currentSuggest() : SuggestOptions(),
			_preview ? _preview->draft() : Data::WebPageDraft());
		result->draft.aiApplied = _aiRewrite->appliedFromEditor();
		clear();
	}
	saveDraftWithTextNow();
	saveCloudDraft();
	result->forward = _history->forwardDraft(_topicRootId, _monoforumPeerId);
	if (!result->forward.ids.empty()) {
		cancelForward();
	}
	if (_stashHintManager) {
		_stashHintManager->markUsed();
	}
	return result;
}

void ComposeControls::applyComposeStash(Data::ComposeStash &&stash) {
	Expects(_history != nullptr);

	const auto key = composeStashKey();
	if (stash.draft.hasRichMessage()) {
		_history->clearDraft(key);
		const auto cloud = _history->createCloudDraft(
			_topicRootId,
			_monoforumPeerId,
			&stash.draft);
		applyDraft();
		const auto thread = _history->threadFor(
			_topicRootId,
			_monoforumPeerId);
		if (cloud && thread) {
			session().api().saveDraftToCloud(not_null{ thread }, *cloud);
		}
	} else {
		const auto reply = stash.draft.reply;
		if (canSendTexts() || stash.hasText()) {
			_history->setDraft(
				key,
				std::make_unique<Data::Draft>(std::move(stash.draft)));
			applyDraft();
		}
		if (!canSendTexts() && reply.replying()) {
			replyToMessage(reply);
		}
		saveDraftWithTextNow();
	}
	if (!stash.forward.ids.empty()) {
		_history->setForwardDraft(
			_topicRootId,
			_monoforumPeerId,
			std::move(stash.forward));
		updateForwarding();
	}
	if (_stashHintManager) {
		_stashHintManager->markUsed();
	}
	focus();
}

void ComposeControls::migrateScheduledFieldToRichEditor() {
	Expects(_history != nullptr);
	Expects(!isEditingMessage());
	Expects(_mode == Mode::Scheduled);

	cancelPendingDraftSaves();
	clearFieldText();
	_history->clearDraft(draftKey(DraftType::Normal));
}

void ComposeControls::migrateShortcutFieldToRichEditor(
		BusinessShortcutId expectedShortcutId) {
	if (!isShortcutComposeEligible()
		|| _shortcutId != expectedShortcutId) {
		return;
	}

	cancelPendingDraftSaves();
	clearFieldText();
	_history->clearDraft(Data::DraftKey::Shortcut(expectedShortcutId));
}

void ComposeControls::migrateWelcomeFieldToRichEditor() {
	if (!isWelcomeComposeEligible()) {
		return;
	}

	cancelPendingDraftSaves();
	clearFieldText();
	_history->clearDraft(Data::DraftKey::WelcomeMessages());
}

void ComposeControls::saveDraftDelayed() {
	if (bypassNormalDraftHandling()) {
		cancelPendingDraftSaves();
		return;
	}
	if (!_history || !(_textUpdateEvents & TextUpdateEvent::SaveDraft)) {
		return;
	}
	if (!_field->textCursor().position()
		&& !_field->textCursor().anchor()
		&& !_field->scrollTop().current()
		&& !session().local().hasDraftCursors(_history->peer->id)) {
		return;
	}
	saveDraft(true);
}

Data::DraftKey ComposeControls::draftKey(DraftType type) const {
	using Section = Dialogs::EntryState::Section;
	using Key = Data::DraftKey;

	if (!_currentDialogsEntryState.key) {
		return Key::None();
	}
	switch (_currentDialogsEntryState.section) {
	case Section::History:
	case Section::Replies:
	case Section::SavedSublist:
		return (type == DraftType::Edit)
			? Key::LocalEdit(_topicRootId, _monoforumPeerId)
			: Key::Local(_topicRootId, _monoforumPeerId);
	case Section::Scheduled:
		return (type == DraftType::Edit)
			? Key::ScheduledEdit()
			: Key::Scheduled();
	case Section::ShortcutMessages:
		return (type == DraftType::Edit)
			? Key::ShortcutEdit(_shortcutId)
			: Key::Shortcut(_shortcutId);
	case Section::WelcomeMessages:
		return (type == DraftType::Edit)
			? Key::WelcomeMessagesEdit()
			: Key::WelcomeMessages();
	}
	return Key::None();
}

Data::DraftKey ComposeControls::draftKeyCurrent() const {
	return draftKey(isEditingMessage() ? DraftType::Edit : DraftType::Normal);
}

void ComposeControls::saveDraftWithTextNow() {
	if (bypassNormalDraftHandling()) {
		cancelPendingDraftSaves();
		return;
	}
	_saveDraftText = true;
	_saveDraftStart = crl::now();
	saveDraft();
}

void ComposeControls::saveDraft(bool delayed) {
	if (delayed) {
		const auto now = crl::now();
		if (!_saveDraftStart) {
			_saveDraftStart = now;
			return _saveDraftTimer.callOnce(kSaveDraftTimeout);
		} else if (now - _saveDraftStart < kSaveDraftAnywayTimeout) {
			return _saveDraftTimer.callOnce(kSaveDraftTimeout);
		}
	}
	writeDrafts();
}

void ComposeControls::saveCloudDraft() {
	if (bypassNormalDraftHandling()) {
		_saveCloudDraftTimer.cancel();
		return;
	}
	session().api().saveCurrentDraftToCloud();
}

void ComposeControls::cancelPendingDraftSaves() {
	_saveDraftStart = 0;
	_saveDraftText = false;
	_saveDraftTimer.cancel();
	_saveCloudDraftTimer.cancel();
}

void ComposeControls::writeDraftTexts() {
	Expects(_history != nullptr);

	session().local().writeDrafts(_history);
	if (const auto migrated = _history->migrateFrom()) {
		migrated->clearDrafts();
		session().local().writeDrafts(migrated);
	}
}

void ComposeControls::writeDraftCursors() {
	Expects(_history != nullptr);

	session().local().writeDraftCursors(_history);
	if (const auto migrated = _history->migrateFrom()) {
		migrated->clearDrafts();
		session().local().writeDraftCursors(migrated);
	}
}

Controls::DraftBinding ComposeControls::draftBinding() const {
	return {
		.history = _history,
		.topicRootId = _topicRootId,
		.monoforumPeerId = _monoforumPeerId,
		.normal = draftKey(DraftType::Normal),
		.current = draftKeyCurrent(),
	};
}

void ComposeControls::unregisterDraftSources() {
	if (!_history) {
		return;
	}
	const auto normal = draftKey(DraftType::Normal);
	const auto edit = draftKey(DraftType::Edit);
	if ((normal != Data::DraftKey::None())
		&& _draftWriter.unregisters(draftBinding())) {
		session().local().unregisterDraftSource(_history, normal);
	}
	if (edit != Data::DraftKey::None()) {
		session().local().unregisterDraftSource(_history, edit);
	}
}

void ComposeControls::registerDraftSource() {
	const auto allowed = _draftWriter.registers(draftBinding());
	if (!_history || !_preview || !allowed) {
		return;
	}
	const auto key = draftKeyCurrent();
	if (key != Data::DraftKey::None()) {
		const auto normal = draftKey(DraftType::Normal);
		if ((key == normal) && isComposeBoxOpen()) {
			return;
		}
		const auto draft = [=] {
			if (localDraftHeld(key)) {
				return Storage::MessageDraftFrom(_history->draft(key));
			}
			return Storage::MessageDraft{
				_header->getDraftReply(),
				_header->getDraftSuggest(_currentSuggest),
				_field->getTextWithTags(),
				_preview->draft(),
			};
		};
		auto draftSource = Storage::MessageDraftSource{
			.draft = draft,
			.cursor = [=] { return MessageCursor(_field); },
			.owner = &_draftWriter,
		};
		session().local().registerDraftSource(
			_history,
			key,
			std::move(draftSource));
	}
}

void ComposeControls::untrackThreadFieldVisibility() {
	_threadFieldVisibleLifetime.destroy();
	_threadFieldVisible = false;
}

void ComposeControls::trackThreadFieldVisibility() {
	if (!_history || !hasRichDraftThreadScope()) {
		_threadFieldVisible = false;
		updateFieldVisibility();
		return;
	}
	const auto peerId = _history->peer->id;
	const auto topicRootId = _topicRootId;
	const auto monoforumPeerId = _monoforumPeerId;
	Iv::Editor::FieldVisibleValue(
		_session,
		peerId,
		topicRootId,
		monoforumPeerId
	) | rpl::distinct_until_changed(
	) | rpl::on_next([=](bool visible) {
		_threadFieldVisible = visible;
		if (visible && !isEditingMessage()) {
			cancelPendingDraftSaves();
		}
		unregisterDraftSources();
		registerDraftSource();
		updateFieldVisibility();
		updateSendButtonType();
		updateControlsVisibility();
		updateHeight();
		updateControlsGeometry(_wrap->size());
	}, _threadFieldVisibleLifetime);
}

bool ComposeControls::fieldDisabledShown() const {
	return _history
		&& !_canSendTexts.current()
		&& !isEditingMessage();
}

void ComposeControls::updateFieldDisabled() {
	const auto shown = fieldDisabledShown();
	if (shown && !_fieldDisabled) {
		if (Ui::InFocusChain(_field)) {
			_parent->setFocus();
		}
		_fieldDisabled = CreateDisabledFieldView(
			_wrap.get(),
			_history->peer,
			_parent);
		_fieldDisabled->show();
		orderControls();
		updateHeight();
		updateControlsGeometry(_wrap->size());
	} else if (!shown && _fieldDisabled) {
		_fieldDisabled = nullptr;
		updateHeight();
	}
}

void ComposeControls::updateFieldVisibility() {
	updateFieldDisabled();
	const auto disabled = (_fieldDisabled != nullptr);
	const auto showPreview = shouldShowRichDraftPreview() && !disabled;
	const auto showField = !disabled
		&& !_recording.current()
		&& !showPreview;
	_field->setVisible(showField);
	_hasSendText = hasVisibleSendText();
	if (_richDraftPreview) {
		if (showPreview && !_recording.current()) {
			if (const auto draft = cloudDraft()) {
				_richDraftPreview->setDraft(*draft, Data::FileOriginCloudDraft{
					.peerId = _history->peer->id,
					.topicRootId = _topicRootId,
					.monoforumPeerId = _monoforumPeerId,
				});
			}
			_richDraftPreview->show();
		} else {
			_richDraftPreview->hide();
		}
	}
	updateLikeShown();
	updateSendLockBadge();
	updateDiscardRichDraftVisibility();
}

void ComposeControls::writeDrafts() {
	if (bypassNormalDraftHandling()) {
		cancelPendingDraftSaves();
		return;
	}
	const auto save = (_history != nullptr)
		&& (_saveDraftStart > 0)
		&& (draftKeyCurrent() != Data::DraftKey::None());
	_saveDraftStart = 0;
	_saveDraftTimer.cancel();
	if (save) {
		if (_saveDraftText) {
			const auto binding = draftBinding();
			const auto draft = _history->draft(binding.current);
			if (draft
				&& !localDraftHeld(binding.current)
				&& Controls::SavesThroughHistory(binding, _regularWindow)
				&& (draft->textWithTags == _field->getTextWithTags())) {
				// Changed in place, applyDraft() may be reading this draft.
				draft->webpage = _preview->draft();
			}
			writeDraftTexts();
		}
		writeDraftCursors();
	}
	_saveDraftText = false;

	if (!isEditingMessage() && !_inlineBot) {
		_saveCloudDraftTimer.callOnce(kSaveCloudDraftIdleTimeout);
	}
}

void ComposeControls::applyCloudDraft() {
	if (session().supportMode()
		|| isEditingMessage()
		|| bypassNormalDraftHandling()) {
		return;
	}
	if (_preview && _preview->draft().manual) {
		const auto draft = _history->draft(draftKey(DraftType::Normal));
		if (draft && !draft->webpage.manual && !draft->webpage.removed) {
			_preview->dropManual();
		}
	}
	applyDraft(Ui::InputField::HistoryAction::NewEntry);
}

void ComposeControls::applyLocalDraftAddition(
		const Data::LocalDraftAddition &addition) {
	const auto key = draftKey(DraftType::Normal);
	if (!key || isEditingMessage() || bypassNormalDraftHandling()) {
		return;
	}
	const auto suggested = _currentSuggest && _currentSuggest().exists;
	if ((_header->getDraftReply() || suggested || !_field->empty())
		&& !localDraftHeld(key)) {
		saveFieldToHistoryLocalDraft(false);
		addition.append();
	}
	applyDraft(Ui::InputField::HistoryAction::NewEntry);
}

bool ComposeControls::applyReleasedDraft(not_null<Dialogs::Entry*> entry) {
	if (!_draftWriter.loadsReleased(draftBinding(), entry)
		|| bypassNormalDraftHandling()) {
		return false;
	}
	applyDraft(Ui::InputField::HistoryAction::NewEntry);
	return true;
}

bool ComposeControls::applySentRichDraft() {
	if (_richDraftPreview->isHidden() || shouldShowRichDraftPreview()) {
		return false;
	}
	const auto kept = _history->draft(draftKey(DraftType::Normal));
	if (_field->empty() && kept && !kept->textWithTags.text.isEmpty()) {
		applyDraft(Ui::InputField::HistoryAction::NewEntry);
	}
	return true;
}

void ComposeControls::applyDraft(FieldHistoryAction fieldHistoryAction) {
	Expects(_history != nullptr);
	if (bypassNormalDraftHandling()) {
		_draftHeldByRecording = Data::DraftKey::None();
		_draftHeldWithoutField = Data::DraftKey::None();
		clearFieldText(0, fieldHistoryAction);
		if (_preview) {
			_preview->apply({ .removed = true });
		}
		updateFieldVisibility();
		return;
	}
	const auto key = draftKey(DraftType::Normal);
	const auto localDraft = _history->draft(key);
	const auto editDraft = _history->draft(draftKey(DraftType::Edit));
	const auto richDraft = (!editDraft && shouldShowRichDraftPreview())
		? cloudDraft()
		: nullptr;
	const auto refused = !canSendTexts() && !editDraft && !richDraft;
	const auto held = _draftHeldWithoutField;
	if (!editDraft) {
		_draftHeldWithoutField = (refused && localDraft)
			? key
			: Data::DraftKey::None();
	}
	if (_draftHeldWithoutField && _draftHeldWithoutField != held) {
		_replyAtFieldHold = _header->replyingToMessage();
	}
	if (_voiceRecordBar->isActive()) {
		_draftHeldByRecording = localDraft ? key : Data::DraftKey::None();
		return;
	}
	const auto draft = editDraft ? editDraft : localDraft;
	const auto editingId = (draft && draft == editDraft)
		? draft->reply.messageId
		: FullMsgId();
	const auto editingSuggest = (draft && draft == editDraft)
		? draft->suggest
		: SuggestOptions();

	InvokeQueued(_autocomplete.get(), [=] {
		if (_autocomplete) {
			_autocomplete->requestStickersUpdate();
		}
	});
	const auto guard = gsl::finally([&] {
		updateSendButtonType();
		updateReplaceMediaButton();
		updateFieldPlaceholder();
		updateControlsVisibility();
		updateControlsGeometry(_wrap->size());
	});

	const auto hadFocus = Ui::InFocusChain(_field);
	if (refused) {
		clearFieldText(0, fieldHistoryAction);
		_header->editMessage({}, {});
		if (_preview) {
			_preview->apply({ .removed = true });
			_preview->setDisabled(false);
		}
		_canReplaceMedia = _canAddMedia = false;
		_photoEditMedia = nullptr;
		updateFieldVisibility();
		return;
	}
	_draftHeldByRecording = Data::DraftKey::None();
	if (richDraft) {
		_textUpdateEvents = 0;
		clearFieldText(0, fieldHistoryAction);
		_textUpdateEvents = TextUpdateEvent::SaveDraft
			| TextUpdateEvent::SendTyping;
		_header->replyToMessage(richDraft->reply);
		_header->editMessage({}, {});
		if (_preview) {
			_preview->apply({ .removed = true });
			_preview->setDisabled(false);
		}
		_canReplaceMedia = _canAddMedia = false;
		_photoEditMedia = nullptr;
		updateFieldVisibility();
		return;
	}
	if (!draft) {
		clearFieldText(0, fieldHistoryAction);
		if (hadFocus) {
			_field->setFocus();
		}
		_header->editMessage({}, {});
		_header->replyToMessage({});
		if (_preview) {
			_preview->apply({ .removed = true });
			_preview->setDisabled(false);
		}
		_canReplaceMedia = _canAddMedia = false;
		_photoEditMedia = nullptr;
		updateFieldVisibility();
		if (_draftWriter.take(draftBinding(), true)) {
			registerDraftSource();
		}
		return;
	}

	_textUpdateEvents = 0;
	setFieldText(draft->textWithTags, 0, fieldHistoryAction);
	_aiRewrite->setAppliedFromEditor(draft->aiApplied);
	if (hadFocus) {
		_field->setFocus();
	}
	draft->cursor.applyTo(_field);
	_textUpdateEvents = TextUpdateEvent::SaveDraft | TextUpdateEvent::SendTyping;
	if (_preview) {
		_preview->apply(draft->webpage, draft != editDraft);
	}

	if (draft == editDraft) {
		const auto resolve = [=](SuggestOptions suggest) {
			if (const auto item = _history->owner().message(editingId)) {
				const auto richPage = item->richPage();
				const auto media = item->media();
				_canReplaceMedia = !richPage && item->allowsEditMedia();
				if (_canReplaceMedia && media && media->allowsEditMedia()) {
					_canAddMedia = false;
				} else {
					_canAddMedia = base::take(_canReplaceMedia);
				}
				if (_canReplaceMedia || _canAddMedia) {
					// Invalidate the button, maybe icon has changed.
					_replaceMedia = nullptr;
				}
				_photoEditMedia = (_canReplaceMedia
					&& _regularWindow
					&& media
					&& media->photo()
					&& !media->photo()->isNull())
					? media->photo()->createMediaView()
					: nullptr;
				if (_photoEditMedia) {
					_photoEditMedia->wanted(
						Data::PhotoSize::Large,
						item->fullId());
				}
				const auto canEditVideo = _regularWindow
					&& FindEditableMessageVideo(item);
				if (!suggest
					&& (item->computeSuggestionActions()
						== SuggestionActions::AcceptAndDecline)) {
					suggest = Api::SuggestOptionsFromItem(item);
				}
				_header->editMessage(
					editingId,
					suggest,
					_photoEditMedia || canEditVideo);
				if (_preview) {
					_preview->setDisabled(media && !media->webpage());
				}
				return true;
			}
			_canReplaceMedia = _canAddMedia = false;
			_photoEditMedia = nullptr;
			_header->editMessage(editingId, suggest, false);
			return false;
		};
		if (!resolve(editingSuggest)) {
			const auto callback = crl::guard(_header.get(), [=] {
				if (_header->editMsgId() == editingId
					&& resolve(_header->suggestOptions())
					&& updateReplaceMediaButton()) {
					updateControlsVisibility();
					updateControlsGeometry(_wrap->size());
				}
			});
			_history->session().api().requestMessageData(
				_history->peer,
				editingId.msg,
				callback);
		}
		_header->replyToMessage({});
	} else {
		_canReplaceMedia = _canAddMedia = false;
		_photoEditMedia = nullptr;
		if (held != key
			|| !_header->replyingToMessage().replying()
			|| _header->replyingToMessage() == _replyAtFieldHold) {
			_header->replyToMessage(draft->reply);
		}
		_header->editMessage({}, {});
		if (_preview) {
			_preview->setDisabled(false);
		}
		if (_draftWriter.take(draftBinding(), true)) {
			registerDraftSource();
		}
	}
	updateFieldVisibility();
	checkCharsLimitation();
}

} // namespace HistoryView

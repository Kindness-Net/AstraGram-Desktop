/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/history_view_chat_section.h"
#include "window/section_layer.h"
#include "window/section_background.h"
#include "window/window_animation_snapshot.h"

#include "api/api_bot.h"
#include "api/api_chat_participants.h"
#include "api/api_editing.h"
#include "api/api_forward_reply.h"
#include "api/api_news_feed.h"
#include "api/api_sending.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/event_filter.h"
#include "boxes/peers/edit_peer_permissions_box.h"
#include "boxes/delete_messages_box.h"
#include "boxes/premium_limits_box.h"
#include "boxes/premium_preview_box.h"
#include "boxes/send_files_box.h"
#include "chat_helpers/bot_keyboard.h"
#include "chat_helpers/message_field.h"
#include "chat_helpers/tabbed_selector.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/mime_type.h"
#include "core/shortcuts.h"
#include "data/business/data_shortcut_messages.h"
#include "data/components/ephemeral_messages.h"
#include "data/components/recent_inline_bots.h"
#include "data/components/scheduled_messages.h"
#include "data/components/sponsored_messages.h"
#include "data/notify/data_notify_settings.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_compose_stash.h"
#include "data/data_drafts.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_histories.h"
#include "data/data_history_messages.h"
#include "data/data_msg_id.h"
#include "data/data_peer_values.h"
#include "data/data_premium_limits.h"
#include "data/data_replies_list.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "data/data_send_action.h"
#include "data/data_session.h"
#include "data/data_shared_media.h"
#include "data/data_user.h"
#include "history/admin_log/history_admin_log_section.h"
#include "history/view/controls/history_view_agent_model.h"
#include "history/view/controls/history_view_bottom_controls.h"
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/controls/history_view_compose_search.h"
#include "history/view/controls/history_view_compose_stash.h"
#include "history/view/controls/history_view_draft_options.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "history/view/controls/history_view_top_controls.h"
#include "history/view/history_view_about_view.h"
#include "history/view/history_view_bot_thread_button.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_draw_to_reply.h"
#include "history/view/history_view_group_members_widget.h"
#include "history/view/history_view_paid_reaction_toast.h"
#include "history/view/history_view_pinned_section.h"
#include "history/view/history_view_pinned_tracker.h"
#include "history/view/history_view_read_metrics_tracker.h"
#include "history/view/history_view_schedule_box.h"
#include "history/view/history_view_scheduled_section.h"
#include "history/view/history_view_self_forwards_tagger.h"
#include "history/view/history_view_service_message.h"
#include "history/view/history_view_sticker_toast.h"
#include "history/view/history_view_subsection_tabs.h"
#include "history/view/history_view_top_bar_widget.h"
#include "history/view/history_view_translate_tracker.h"
#include "history/view/history_view_visit_actions.h"
#include "extras/features/forward/extras_forward.h"
#include "history/history.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h" // GetErrorForSending.
#include "history/history_item_reply_markup.h"
#include "history/history_view_pull_to_next_channel.h"
#include "history/history_view_timed_video.h"
#include "info/profile/info_profile_values.h"
#include "inline_bots/inline_bot_result.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/iv_rich_message_serializer.h"
#include "iv/iv_rich_page.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "media/player/media_player_instance.h"
#include "menu/menu_timecode_action.h"
#include "settings/business/settings_quick_replies.h"
#include "storage/localimageloader.h"
#include "storage/storage_account.h"
#include "storage/storage_folder_archive.h"
#include "storage/storage_media_prepare.h"
#include "support/support_autocomplete.h"
#include "support/support_common.h"
#include "support/support_preload.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/choose_theme_controller.h"
#include "ui/chat/pinned_bar.h"
#include "ui/controls/swipe_handler.h"
#include "ui/layers/generic_box.h"
#include "ui/text/format_values.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/inner_dropdown.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "ui/rect.h"
#include "ui/screen_reader_mode.h"
#include "ui/ui_utility.h"
#include "window/window_controller.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_window.h"

#include <QtGui/QPainter>
#include <limits>
#include <QtCore/QMimeData>

// AyuGram includes
#include "extras/extras_settings.h"
#include "extras/ui/components/floating_surface_host.h"
#include "history/view/history_view_list_frosted.h"
#include "extras/features/message_shot/message_shot.h"
#include "base/unixtime.h"


namespace HistoryView {

void ChatWidget::chooseAttach(
		std::optional<bool> overrideSendImagesAsPhotos) {
	_choosingAttach = false;
	if (monoforumReplyRequired()) {
		return;
	}
	if (!session().ephemeralMessages().isEphemeralBotReply(
			replyTo().messageId)) {
		if (const auto error = Data::AnyFileRestrictionError(_peer)) {
			Data::ShowSendErrorToast(controller(), _peer, error);
			return;
		} else if (showSlowmodeError()) {
			return;
		}
	}

	const auto filter = (overrideSendImagesAsPhotos == true)
		? FileDialog::PhotoVideoFilesFilter()
		: FileDialog::AllOrImagesFilter();
	FileDialog::GetOpenPaths(this, tr::lng_choose_files(tr::now), filter, crl::guard(this, [=](
			FileDialog::OpenResult &&result) {
		if (result.paths.isEmpty() && result.remoteContent.isEmpty()) {
			return;
		}

		if (!result.remoteContent.isEmpty()) {
			auto read = Images::Read({
				.content = result.remoteContent,
			});
			if (!read.image.isNull() && !read.animated) {
				confirmSendingFiles(
					std::move(read.image),
					std::move(result.remoteContent),
					overrideSendImagesAsPhotos);
			} else {
				uploadFile(result.remoteContent, SendMediaType::File);
			}
		} else {
			const auto premium = controller()->session().user()->isPremium();
			auto list = Storage::PrepareMediaList(
				result.paths,
				st::sendMediaPreviewSize,
				premium);
			list.overrideSendImagesAsPhotos = overrideSendImagesAsPhotos;
			confirmSendingFiles(std::move(list));
		}
	}), nullptr);
}

bool ChatWidget::confirmSendingFiles(
		not_null<const QMimeData*> data,
		std::optional<bool> overrideSendImagesAsPhotos,
		const QString &insertTextOnCancel) {
	if (_composeSearch) {
		_composeSearch->hideAnimated();
	}
	const auto hasImage = data->hasImage();
	const auto premium = controller()->session().user()->isPremium();

	if (const auto urls = Core::ReadMimeUrls(data); !urls.empty()) {
		const auto folder = Storage::SingleFolderPath(urls);
		if (!folder.isEmpty()) {
			if (overrideSendImagesAsPhotos == false
				&& !_composeControls->isEditingMessage()) {
				const auto files = Storage::FolderFilesForSending(folder);
				if (!files.isEmpty()) {
					auto list = Storage::PrepareMediaList(
						files,
						st::sendMediaPreviewSize,
						premium);
					confirmSendingFiles(std::move(list), QString());
				}
			} else {
				auto list = Ui::PreparedList();
				list.files.push_back(Storage::PrepareFolderArchive(folder));
				confirmSendingFiles(std::move(list), QString());
			}
			return true;
		}
		auto list = Storage::PrepareMediaList(
			urls,
			st::sendMediaPreviewSize,
			premium);
		if (list.error != Ui::PreparedList::Error::NonLocalUrl) {
			if (list.error == Ui::PreparedList::Error::None
				|| !hasImage) {
				const auto emptyTextOnCancel = QString();
				list.overrideSendImagesAsPhotos = overrideSendImagesAsPhotos;
				confirmSendingFiles(std::move(list), emptyTextOnCancel);
				return true;
			}
		}
	}

	if (auto read = Core::ReadMimeImage(data)) {
		confirmSendingFiles(
			std::move(read.image),
			std::move(read.content),
			overrideSendImagesAsPhotos,
			insertTextOnCancel);
		return true;
	}
	return false;
}

bool ChatWidget::confirmSendingFiles(
		Ui::PreparedList &&list,
		const QString &insertTextOnCancel,
		const TextWithTags *caption) {
	if (_composeControls->confirmMediaEdit(list)) {
		return true;
	} else if (monoforumReplyMissing() || showSendingFilesError(list)) {
		return false;
	}

	auto box = Box<SendFilesBox>(
		controller(),
		std::move(list),
		caption ? *caption : _composeControls->getTextWithAppliedMarkdown(),
		_peer,
		Api::SendType::Normal,
		sendMenuDetails(),
		[=](const TextWithTags &text) { _composeControls->setText(text); });
	box->setReplyTo(_composeControls->replyingToMessage());
	box->setComposerReplyTo(crl::guard(this, [=] {
		return SendFilesComposerReply{
			.explicitReply = _composeControls->replyingToMessage().messageId,
			.sendReply = replyTo().messageId,
		};
	}));
	_sendFilesBox = box.data();

	box->setConfirmedCallback(crl::guard(this, [=](
			std::shared_ptr<Ui::PreparedBundle> bundle,
			Api::SendOptions options,
			FullReplyTo currentReplyTo) {
		if (!currentReplyTo.messageId
				&& _composeControls->replyingToMessage().messageId) {
			_composeControls->cancelReplyMessage();
		}
		options.suggest = suggestOptions();
		sendingFilesConfirmed(std::move(bundle), options, replyTo());
	}));
	_stash->setupBox(box.data());
	box->setCancelledCallback(_composeControls->restoreTextCallback(
		insertTextOnCancel));
	box->takeTextWithTagsRequests() | rpl::on_next([=](TextWithTags &&text) {
		_composeControls->restoreText(text);
	}, box->lifetime());

	Window::ActivateWindow(controller());
	controller()->show(std::move(box));

	return true;
}

bool ChatWidget::checkSendPayment(
		int messagesCount,
		Api::SendOptions options,
		Fn<void(int)> withPaymentApproved,
		Fn<void(int)> resendDisplaced) {
	return _sendPayment.check(
		controller(),
		_peer,
		options,
		messagesCount,
		(withPaymentApproved
			? crl::guard(this, std::move(withPaymentApproved))
			: Fn<void(int)>()),
		{},
		std::move(resendDisplaced));
}

void ChatWidget::sendingFilesConfirmed(
		std::shared_ptr<Ui::PreparedBundle> bundle,
		Api::SendOptions options,
		FullReplyTo reply) {
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(reply.messageId);
	if (monoforumReplyMissing(reply)
		|| Data::ShowSendError(
			controller()->uiShow(),
			_peer,
			*bundle,
			false,
			ephemeralReply)) {
		return;
	}
	if (bundle->totalCount > 1 && ephemeralReply) {
		controller()->showToast(
			tr::lng_ephemeral_reply_single_message(tr::now));
		return;
	}

	auto action = prepareSendAction(options, reply);
	action.clearDraft = false;
	if (options.skipComposerCleanup) {
		action.options.sendAs = options.sendAs;
	}
	const auto ephemeralCaption = IsEphemeralCommandFile(
		_history,
		*bundle,
		options);
	if (!ephemeralReply && !ephemeralCaption) {
		const auto withPaymentApproved = [=](int approved) {
			auto copy = options;
			copy.starsApproved = approved;
			sendingFilesConfirmed(bundle, copy, reply);
		};
		const auto resendDisplaced = [=](int approved) {
			auto copy = action.options;
			copy.starsApproved = approved;
			copy.skipComposerCleanup = true;
			sendingFilesConfirmed(bundle, copy, reply);
		};
		const auto checked = checkSendPayment(
			bundle->totalCount,
			action.options,
			(options.skipComposerCleanup
				? Fn<void(int)>()
				: crl::guard(this, withPaymentApproved)),
			crl::guard(this, resendDisplaced));
		if (!checked) {
			return;
		}
	}

	const auto compress = bundle->way.sendImagesAsPhotos();
	const auto type = compress ? SendMediaType::Photo : SendMediaType::File;
	auto &api = session().api();
	for (auto &group : bundle->groups) {
		const auto album = (group.type != Ui::AlbumType::None)
			? std::make_shared<SendingAlbum>()
			: nullptr;
		api.sendFiles(std::move(group.list), type, album, action);
	}
	if (options.skipComposerCleanup) {
		return;
	}
	if (_composeControls->replyingToMessage().messageId
			== action.replyTo.messageId) {
		_composeControls->cancelReplyMessage();
		refreshTopBarActiveChat();
	}
	if (cancelSuggestPost()) {
		api.saveCurrentDraftToCloud();
	}
	finishSending(options);
}

bool ChatWidget::confirmSendingFiles(
		QImage &&image,
		QByteArray &&content,
		std::optional<bool> overrideSendImagesAsPhotos,
		const QString &insertTextOnCancel) {
	if (image.isNull()) {
		return false;
	}

	auto list = Storage::PrepareMediaFromImage(
		std::move(image),
		std::move(content),
		st::sendMediaPreviewSize);
	list.overrideSendImagesAsPhotos = overrideSendImagesAsPhotos;
	return confirmSendingFiles(std::move(list), insertTextOnCancel);
}

bool ChatWidget::showSlowmodeError() {
	const auto text = [&] {
		if (const auto left = _peer->slowmodeSecondsLeft()) {
			return tr::lng_slowmode_enabled(
				tr::now,
				lt_left,
				Ui::FormatDurationWordsSlowmode(left));
		} else if (_peer->slowmodeApplied()) {
			if (const auto item = _history->latestSendingMessage()) {
				showAtPosition(item->position());
				return tr::lng_slowmode_no_many(tr::now);
			}
		}
		return QString();
	}();
	if (text.isEmpty()) {
		return false;
	}
	controller()->showToast(text);
	return true;
}

bool ChatWidget::showScheduleSendError() {
	if (!_canSendMessages) {
		return false;
	}
	const auto richPage = _composeControls->shownRichMessage();
	const auto richMessage = (richPage != nullptr);
	const auto text = _composeControls->getTextWithAppliedMarkdown();
	auto request = SendingErrorRequest{
		.topicRootId = resolvedTopicRootId(),
		.forward = &_composeControls->forwardItems(),
		.text = richMessage ? nullptr : &text,
		.ignoreSlowmodeCountdown = true,
		.richMessage = richMessage,
	};
	request.messagesCount = ComputeSendingMessagesCount(_history, request);
	const auto error = GetErrorForSending(_peer, request);
	if (error) {
		Data::ShowSendErrorToast(controller(), _peer, error);
		return true;
	}
	return false;
}

void ChatWidget::pushReplyReturn(not_null<HistoryItem*> item) {
	if (_repliesRootId) {
		if (item->history() == _history && item->inThread(_repliesRootId)) {
			_cornerButtons.pushReplyReturn(item);
		}
	}
}

void ChatWidget::checkReplyReturns() {
	const auto currentTop = _scroll->scrollTop();
	while (const auto replyReturn = _cornerButtons.replyReturn()) {
		const auto position = replyReturn->position();
		const auto scrollTop = _inner->scrollTopForPosition(position);
		const auto below = scrollTop
			? (currentTop >= std::min(*scrollTop, _scroll->scrollTopMax()))
			: _inner->isBelowPosition(position);
		if (below) {
			_cornerButtons.calculateNextReplyReturn();
		} else {
			break;
		}
	}
}

void ChatWidget::uploadFile(
		const QByteArray &fileContent,
		SendMediaType type) {
	if (monoforumReplyMissing()) {
		return;
	}
	session().api().sendFile(fileContent, type, prepareSendAction({}));
}

bool ChatWidget::showSendingFilesError(
		const Ui::PreparedList &list) const {
	const auto show = controller()->uiShow();
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(replyTo().messageId);
	return Data::ShowSendError(
		show,
		_peer,
		list,
		std::nullopt,
		false,
		ephemeralReply);
}

Api::SendAction ChatWidget::prepareSendAction(
		Api::SendOptions options,
		std::optional<FullReplyTo> reply) const {
	auto result = Api::SendAction(_history, options);
	result.replyTo = reply ? std::move(*reply) : replyTo();

	if (mode() == Mode::History) {
		if (const auto forum = _history->asForum()) {
			if (forum->bot()
				&& Data::IsBotUserCreatesTopics(_history->peer)) {
				const auto readyRootId = [&]() -> MsgId {
					const auto id = result.replyTo.messageId;
					if (id.peer == _history->peer->id) {
						if (const auto item = session().data().message(id)) {
							return item->topicRootId();
						}
					}
					return {};
				}();
				if (readyRootId) {
					result.replyTo.topicRootId = readyRootId;
				} else {
					const auto existing = _creatingBotTopic.get();
					const auto topic = existing
						? existing
						: forum->reserveNewBotTopic();
					const auto rootId = topic->rootId();
					if (!existing) {
						_creatingBotTopic = topic;
						auto draft = _history->forwardDraft(MsgId(0), PeerId());
						if (!draft.ids.empty()) {
							_history->setForwardDraft(MsgId(0), PeerId(), {});
							_history->setForwardDraft(
								rootId,
								PeerId(),
								std::move(draft));
						}
					}
					if (!result.replyTo.messageId) {
						result.replyTo.messageId = FullMsgId(
							_history->peer->id,
							rootId);
					}
					result.replyTo.topicRootId = rootId;
				}
			}
		}
	}

	result.options.sendAs = _composeControls->sendAsPeer();
	result.options.suggest = reply ? options.suggest : suggestOptions();
	result.clearDraft = !Iv::Editor::IsComposeBoxOpen(
		&session(),
		_peer->id,
		_repliesRootId,
		_monoforumPeerId);
	return result;
}

void ChatWidget::send() {
	if (_composeControls->getTextWithAppliedMarkdown().text.isEmpty()) {
		if (const auto page = _composeControls->shownRichMessage()) {
			sendRichDraft(page, {});
		}
		return;
	}
	send({});
}

void ChatWidget::sendVoice(const ComposeControls::VoiceToSend &data) {
	if (data.outdated && data.outdated()) {
		_composeControls->applyDraftHeldByRecording();
		return;
	}
	auto action = prepareSendAction(data.options);
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(action.replyTo.messageId);
	if (ephemeralReply) {
		_sendPayment.clearRetry();
	} else {
		const auto reply = replyTo();
		const auto withPaymentApproved = [=](int approved) {
			if (!CanRetryPaidMedia(&session(), reply, replyTo())) {
				_composeControls->applyDraftHeldByRecording();
				return;
			}
			auto copy = data;
			copy.options.starsApproved = approved;
			sendVoice(copy);
		};
		const auto checked = checkSendPayment(
			1,
			action.options,
			withPaymentApproved,
			PrepareDisplacedVoiceSend(
				&_sendPayment,
				controller()->uiShow(),
				data,
				action,
				1));
		if (!checked) {
			return;
		}
	}

	session().api().sendVoiceMessage(
		data.bytes,
		data.waveform,
		data.duration,
		data.video,
		data.videoSource,
		data.transcription,
		std::move(action));

	_composeControls->cancelReplyMessage();
	_composeControls->clearListenState(data.preview);
	if (cancelSuggestPost()) {
		session().api().saveCurrentDraftToCloud();
	}
	finishSending(data.options);
}

void ChatWidget::send(Api::SendOptions options) {
	if (monoforumReplyMissing()) {
		return;
	} else if (const auto page = _composeControls->shownRichMessage()) {
		sendRichDraft(page, options);
		return;
	}
	if (!options.scheduled) {
		auto message = Api::MessageToSend(prepareSendAction(options));
		message.textWithTags = _composeControls->getTextWithAppliedMarkdown();
		if (!session().ephemeralMessages().wouldSend(message)
			&& showSlowmodeError()) {
			return;
		}
	}

	options.fromStickerSet = _composeControls->hasEmojiFromPack();
	const auto intercepted = _composeControls->interceptSendWithAiStyle(
		options,
		[=] { return showScheduleSendError(); },
		[=](TextWithTags result, Api::SendOptions chosen) {
			if (!monoforumReplyMissing()) {
				sendTextWithTags(std::move(result), true, chosen, nullptr);
			}
		});
	if (intercepted) {
		return;
	}
	sendTextWithTags(
		_composeControls->getTextWithAppliedMarkdown(),
		true,
		options,
		nullptr,
		true);
}

void ChatWidget::supportInitAutocomplete() {
	_supportAutocomplete->hide();

	_supportAutocomplete->insertRequests(
	) | rpl::on_next([=](const QString &text) {
		supportInsertText(text);
	}, _supportAutocomplete->lifetime());

	_supportAutocomplete->shareContactRequests(
	) | rpl::on_next([=](const Support::Contact &contact) {
		supportShareContact(contact);
	}, _supportAutocomplete->lifetime());
}

void ChatWidget::supportInsertText(const QString &text) {
	_composeControls->insertTextToField(text);
}

void ChatWidget::supportShareContact(Support::Contact contact) {
	const auto field = _composeControls->fieldForMention();
	const auto undoOnClose = !contact.comment.isEmpty()
		|| !field
		|| field->textCursor().hasSelection();
	if (contact.comment.isEmpty() || !field) {
		supportInsertText(contact.comment);
	} else {
		field->setFocus();
		auto cursor = field->textCursor();
		cursor.beginEditBlock();
		cursor.insertText(contact.comment);
		cursor.endEditBlock();
		field->ensureCursorVisible();
	}
	contact.comment = _composeControls->fieldLastText();

	const auto submit = [=](Qt::KeyboardModifiers modifiers) {
		auto options = Api::SendOptions{
			.sendAs = prepareSendAction({}).options.sendAs,
		};
		auto action = Api::SendAction(_history);
		sendTextWithTags(
			_composeControls->getTextWithAppliedMarkdown(),
			true,
			options,
			nullptr);
		options.handleSupportSwitch = Support::HandleSwitch(modifiers);
		action.options = options;
		session().api().shareContact(
			contact.phone,
			contact.firstName,
			contact.lastName,
			action);
	};
	const auto box = controller()->show(Box<Support::ConfirmContactBox>(
		controller(),
		_history,
		contact,
		crl::guard(this, submit)));
	if (undoOnClose) {
		box->boxClosing(
		) | rpl::on_next([=] {
			_composeControls->undoFieldChange();
		}, lifetime());
	}
}

void ChatWidget::sendRichDraft(
		std::shared_ptr<const Iv::RichPage> page,
		Api::SendOptions options,
		std::optional<TextWithEntities> summary) {
	if (!page) {
		return;
	}
	const auto reply = replyTo();
	if (!summary) {
		summary = Iv::FlattenRichPageSummary(page);
	}
	const auto ephemeral = session().ephemeralMessages().wouldSendMedia(
		_peer,
		reply,
		summary->text);
	if (ephemeral && options.scheduled) {
		controller()->showToast(tr::lng_ephemeral_cant_schedule(tr::now));
		return;
	}
	if (!options.scheduled) {
		_cornerButtons.clearReplyReturns();
		if (!ephemeral && showSlowmodeError()) {
			return;
		}
	}

	auto request = SendingErrorRequest{
		.topicRootId = resolvedTopicRootId(),
		.forward = &_composeControls->forwardItems(),
		.messagesCount = 1,
		.ignoreSlowmodeCountdown = (options.scheduled != 0),
		.richMessage = true,
		.ignoreRestrictions = ephemeral,
	};
	request.messagesCount = ComputeSendingMessagesCount(_history, request);
	const auto error = GetErrorForSending(_peer, request);
	if (error) {
		Data::ShowSendErrorToast(controller(), _peer, error);
		return;
	}

	const auto serialized = Iv::SerializeInputRichMessage(
		&session(),
		*page,
		Iv::SerializeInputRichMessageMode::FinalSubmit);
	if (serialized.status == Iv::SerializeInputRichMessageStatus::EmptyContent) {
		controller()->showToast(tr::lng_article_submit_empty(tr::now));
		return;
	} else if (serialized.status != Iv::SerializeInputRichMessageStatus::Success
		|| !serialized.value) {
		controller()->showToast(tr::lng_attach_failed(tr::now));
		return;
	}
	if (!session().premium()
		&& Iv::RichPageUsesPremiumFormatting(*page)) {
		if (Iv::RichPageIsFlattenSafe(*page)) {
			const auto ephemeralReply = session().ephemeralMessages()
				.isEphemeralBotReply(reply.messageId);
			Iv::Editor::OfferRichMessagePremiumChoice(
				controller()->uiShow(),
				ephemeralReply ? nullptr : _peer.get(),
				*page,
				crl::guard(this, [=] {
					const auto valid = !ephemeralReply
						|| (_composeControls->shownRichMessage() == page
							&& session().ephemeralMessages()
								.isEphemeralBotReply(reply.messageId));
					if (valid && replyTo() == reply) {
						sendRichDraftWithoutFormatting(page, options);
					}
				}));
		} else {
			Iv::Editor::ShowRichMessagesPremiumToast(
				controller()->uiShow());
		}
		return;
	}
	auto action = prepareSendAction(options);
	if (!options.scheduled && !ephemeral) {
		const auto withPaymentApproved = [=](int approved) {
			if (CanRetryPaidMedia(&session(), reply, replyTo())) {
				auto copy = options;
				copy.starsApproved = approved;
				sendRichDraft(page, copy, summary);
			}
		};
		const auto checked = checkSendPayment(
			request.messagesCount,
			action.options,
			crl::guard(this, withPaymentApproved));
		if (!checked) {
			return;
		}
	}
	if (ephemeral) {
		_sendPayment.clearRetry();
	}

	session().api().sendRichMessage(
		page,
		*summary,
		*serialized.value,
		action);

	_composeControls->clear();
	_composeControls->applyCloudDraft();
	session().sendProgressManager().update(
		_history,
		_repliesRootId,
		Api::SendProgressType::Typing,
		-1);
	finishSending(options);
}

void ChatWidget::sendRichDraftWithoutFormatting(
		std::shared_ptr<const Iv::RichPage> page,
		Api::SendOptions options) {
	if (!page) {
		return;
	}
	const auto flattened = Iv::FlattenRichPageToSimpleText(*page);
	sendTextWithTags(
		{
			flattened.text,
			TextUtilities::ConvertEntitiesToTextTags(flattened.entities),
		},
		false,
		options,
		nullptr);
	_composeControls->applyCloudDraft();
}

void ChatWidget::sendReplyToForward(Api::SendOptions options) {
	if (!_canSendMessages || monoforumReplyMissing()) {
		return;
	}
	const auto action = prepareSendAction(options);
	const auto withPaymentApproved = [=](int approved) {
		auto copy = options;
		copy.starsApproved = approved;
		sendReplyToForward(copy);
	};
	const auto sent = Api::SendForwardWithReply({
		.show = controller()->uiShow(),
		.action = action,
		.text = _composeControls->getTextWithAppliedMarkdown(),
		.webPage = _composeControls->webPageDraft(),
		.checkPayment = [=](int messagesCount) {
			return checkSendPayment(
				messagesCount,
				action.options,
				withPaymentApproved);
		},
		.forwarded = crl::guard(this, [=](FullMsgId id) {
			replyToMessage(FullReplyTo{ .messageId = id });
		}),
	});
	if (sent) {
		_cornerButtons.clearReplyReturns();
		_composeControls->clear();
		finishSending(options);
	}
}

void ChatWidget::sendTextWithTags(
		TextWithTags textWithTags,
		bool useCurrentWebPageDraft,
		Api::SendOptions options,
		Fn<void()> done,
		bool fromField) {
	if (!options.scheduled) {
		_cornerButtons.clearReplyReturns();
	}

	auto message = Api::MessageToSend(prepareSendAction(options));
	message.textWithTags = textWithTags;
	if (useCurrentWebPageDraft) {
		message.webPage = _composeControls->webPageDraft();
	}
	if (options.scheduled
		&& session().ephemeralMessages().wouldSend(message)) {
		controller()->showToast(tr::lng_ephemeral_cant_schedule(tr::now));
		return;
	}

	const auto ephemeral = session().ephemeralMessages().wouldSend(message);
	auto request = SendingErrorRequest{
		.topicRootId = resolvedTopicRootId(),
		.forward = &_composeControls->forwardItems(),
		.text = &message.textWithTags,
		.ignoreSlowmodeCountdown = (options.scheduled != 0),
		.ignoreRestrictions = ephemeral,
	};
	request.messagesCount = ComputeSendingMessagesCount(_history, request);
	if (_canSendMessages) {
		const auto error = GetErrorForSending(_peer, request);
		if (error) {
			Data::ShowSendErrorToast(controller(), _peer, error);
			return;
		}
		if (!ephemeral) {
			const auto reply = replyTo();
			const auto withPaymentApproved = [=](int approved) {
				if (replyTo() != reply
					|| session().ephemeralMessages().wouldSend(message)) {
					return;
				}
				auto copy = options;
				copy.starsApproved = approved;
				sendTextWithTags(
					message.textWithTags,
					useCurrentWebPageDraft,
					copy,
					done,
					fromField);
			};
			const auto checked = checkSendPayment(
				request.messagesCount,
				message.action.options,
				crl::guard(&_textSendGuard, withPaymentApproved));
			if (!checked) {
				return;
			}
		}
	}
	if (ephemeral) {
		_sendPayment.clearRetry();
	}

	const auto nextLocalMessageId = session().data().nextLocalMessageId();
	const auto hasText = !message.textWithTags.text.trimmed().isEmpty();

	const auto justMarkingAsRead = !hasText
		&& message.webPage.url.isEmpty();
	_justMarkingAsRead = justMarkingAsRead;
	session().api().sendMessage(std::move(message), nextLocalMessageId);
	_justMarkingAsRead = false;

	const auto created = fromField
		&& session().data().message(_peer, nextLocalMessageId);
	_composeControls->clear(
		justMarkingAsRead,
		created ? &textWithTags : nullptr);
	session().sendProgressManager().update(
		_history,
		_repliesRootId,
		Api::SendProgressType::Typing,
		-1);

	//_saveDraftText = true;
	//_saveDraftStart = crl::now();
	//onDraftSave();

	finishSending(options);
	if (done) {
		done();
	}
}

void ChatWidget::sendWithTextOverride(
		TextWithEntities text,
		Api::SendOptions options,
		Fn<void()> done) {
	const auto useCurrentWebPageDraft
		= (text.text == _composeControls->prepareTextForEditMsg().text);
	sendTextWithTags({
		text.text,
		TextUtilities::ConvertEntitiesToTextTags(text.entities),
	}, useCurrentWebPageDraft, options, std::move(done));
}

void ChatWidget::edit(
		not_null<HistoryItem*> item,
		Api::SendOptions options,
		mtpRequestId *const saveEditMsgRequestId,
		Api::MediaEdit mediaEdit) {
	if (*saveEditMsgRequestId) {
		return;
	}
	const auto webpage = _composeControls->webPageDraft();
	const auto sending = _composeControls->prepareTextForEditMsg();

	const auto hasMediaWithCaption = item
		&& item->media()
		&& item->media()->allowsEditCaption();
	if (sending.text.isEmpty()
		&& (webpage.removed
			|| webpage.url.isEmpty()
			|| !webpage.manual
			|| (!item->originalText().text.isEmpty()
				&& webpage.url == Data::WebPageDraft::FromItem(item).url))
		&& !hasMediaWithCaption) {
		if (item->computeSuggestionActions() == SuggestionActions::None) {
			controller()->show(Box<DeleteMessagesBox>(item));
		}
		return;
	} else {
		const auto limits = Data::PremiumLimits(&session());
		const auto maxTextSize = hasMediaWithCaption
			? limits.captionLengthCurrent()
			: limits.messageLengthCurrent();
		const auto remove = _composeControls->fieldCharacterCount()
			- maxTextSize;
		if (remove > 0) {
			controller()->showToast(
				tr::lng_edit_limit_reached(tr::now, lt_count, remove));
			return;
		}
	}

	const auto weak = base::make_weak(this);
	const auto history = _history;
	const auto editingId = item->fullId();
	const auto submitted = _composeControls->fieldLastText();
	const auto topicRootId = resolvedTopicRootId();
	const auto monoforumPeerId = _monoforumPeerId;
	const auto clearEditDraft = [=] {
		const auto draft = history->localEditDraft(
			topicRootId,
			monoforumPeerId);
		if (draft
			&& draft->reply.messageId == editingId
			&& draft->textWithTags.text == submitted) {
			history->clearLocalEditDraft(topicRootId, monoforumPeerId);
			history->session().local().writeDrafts(history);
		}
	};
	const auto finishSave = [=](mtpRequestId requestId) {
		if (requestId != *saveEditMsgRequestId) {
			return false;
		}
		*saveEditMsgRequestId = 0;
		return (_composeControls->editMsgId() == editingId)
			&& (_composeControls->fieldLastText() == submitted);
	};

	const auto done = [=](mtpRequestId requestId) {
		if (!weak) {
			clearEditDraft();
		} else if (finishSave(requestId)) {
			_composeControls->cancelEditMessage();
		}
	};

	const auto fail = [=](const QString &error, mtpRequestId requestId) {
		crl::guard(weak, [=] {
			const auto current = finishSave(requestId);
			if (error == Api::kAlbumOrderFailed) {
				controller()->showToast(
					tr::lng_unconfirmed_auth_review_failed(tr::now));
			} else if (ranges::contains(
					Api::kDefaultEditMessagesErrors,
					error)) {
				controller()->showToast(tr::lng_edit_error(tr::now));
			} else if (error == u"MESSAGE_NOT_MODIFIED"_q) {
				if (current) {
					_composeControls->cancelEditMessage();
				}
			} else if (error == u"MESSAGE_EMPTY"_q) {
				_composeControls->selectAllFieldText();
				doSetInnerFocus();
			} else {
				controller()->showToast(tr::lng_edit_error(tr::now));
			}
			update();
		})();
		return true;
	};

	if (item->computeSuggestionActions()
		== SuggestionActions::AcceptAndDecline) {
		if (!options.suggest) {
			return;
		}
		const auto fullId = item->fullId();
		const auto withPaymentApproved = [=](int approved) {
			if (const auto item = session().data().message(fullId)) {
				auto copy = options;
				copy.starsApproved = approved;
				edit(item, copy, saveEditMsgRequestId, mediaEdit);
			}
		};
		const auto messagesCount = hasMediaWithCaption
			? 1
			: (1 + int(_composeControls->forwardItems().size()));
		const auto checked = checkSendPayment(
			messagesCount,
			options,
			crl::guard(&_editPaymentGuard, withPaymentApproved));
		if (!checked) {
			return;
		}
	}

	// Not guarded by 'this': 'done' and 'fail' check the weak pointer
	// themselves and still clear the local edit draft if we're already gone.
	*saveEditMsgRequestId = Api::EditTextMessage(
		item,
		sending,
		webpage,
		options,
		done,
		fail,
		mediaEdit);

	_composeControls->hidePanelsAnimated();
	doSetInnerFocus();
}

bool ChatWidget::sendExistingDocument(
		not_null<DocumentData*> document,
		Api::MessageToSend messageToSend,
		std::optional<MsgId> localId) {
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(messageToSend.action.replyTo.messageId);
	const auto error = !ephemeralReply
		? Data::RestrictionError(_peer, ChatRestriction::SendStickers)
		: Data::SendError();
	if (error) {
		Data::ShowSendErrorToast(controller(), _peer, error);
		return false;
	} else if (!_canSendMessages
		|| (!ephemeralReply && showSlowmodeError())
		|| ShowSendPremiumError(controller(), document)
		|| (messageToSend.textWithTags.text.isEmpty()
			&& closeModesHidingReply())) {
		return false;
	}
	const auto ephemeralCaption = !ephemeralReply
		&& Api::IsEphemeralCommandMedia(messageToSend);
	if (ephemeralCaption) {
		_sendPayment.clearRetry();
	} else if (!ephemeralReply) {
		const auto withPaymentApproved = [=](int approved) {
			auto copy = messageToSend;
			copy.action.options.starsApproved = approved;
			sendExistingDocument(document, std::move(copy), localId);
		};
		const auto checked = checkSendPayment(
			1,
			messageToSend.action.options,
			withPaymentApproved);
		if (!checked) {
			return false;
		}
	}

	const auto options = messageToSend.action.options;
	Api::SendExistingDocument(
		std::move(messageToSend),
		document,
		localId);

	_composeControls->clearFieldAfterStickerSend();
	_composeControls->cancelReplyMessage();
	finishSending(options);
	return true;
}

void ChatWidget::sendExistingPhoto(not_null<PhotoData*> photo) {
	sendExistingPhoto(photo, {});
}

bool ChatWidget::sendExistingPhoto(
		not_null<PhotoData*> photo,
		Api::SendOptions options) {
	if (monoforumReplyMissing()) {
		return false;
	}
	const auto reply = replyTo();
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(reply.messageId);
	const auto error = !ephemeralReply
		? Data::RestrictionError(_peer, ChatRestriction::SendPhotos)
		: Data::SendError();
	if (error) {
		Data::ShowSendErrorToast(controller(), _peer, error);
		return false;
	} else if ((!ephemeralReply && showSlowmodeError())
		|| closeModesHidingReply()) {
		return false;
	}

	const auto action = prepareSendAction(options);
	if (!ephemeralReply) {
		const auto withPaymentApproved = [=](int approved) {
			if (CanRetryPaidMedia(&session(), reply, replyTo())) {
				auto copy = options;
				copy.starsApproved = approved;
				sendExistingPhoto(photo, copy);
			}
		};
		const auto checked = checkSendPayment(
			1,
			action.options,
			crl::guard(this, withPaymentApproved));
		if (!checked) {
			return false;
		}
	}

	Api::SendExistingPhoto(
		Api::MessageToSend(action),
		photo);

	_composeControls->cancelReplyMessage();
	finishSending(options);
	return true;
}

void ChatWidget::sendInlineResult(
		std::shared_ptr<InlineBots::Result> result,
		not_null<UserData*> bot) {
	if (!_canSendMessages) {
		return;
	} else if (showSlowmodeError()) {
		return;
	} else if (const auto error = result->getErrorOnSend(_history)) {
		Data::ShowSendErrorToast(controller(), _peer, error);
		return;
	}
	sendInlineResult(std::move(result), bot, {}, std::nullopt);
	//const auto callback = [=](Api::SendOptions options) {
	//	sendInlineResult(result, bot, options);
	//};
	//Ui::show(
	//	PrepareScheduleBox(this, sendMenuType(), callback),
	//	Ui::LayerOption::KeepOther);
}

void ChatWidget::sendInlineResult(
		std::shared_ptr<InlineBots::Result> result,
		not_null<UserData*> bot,
		Api::SendOptions options,
		std::optional<MsgId> localMessageId) {
	if (monoforumReplyMissing()
		|| closeModesHidingReply()
		|| ShowEphemeralReplyTextOnlyError(
			controller()->uiShow(),
			&session(),
			replyTo().messageId)) {
		return;
	}
	auto action = prepareSendAction(options);
	action.generateLocal = true;
	const auto reply = replyTo();
	const auto withPaymentApproved = [=](int approved) {
		if (CanRetryPaidMedia(&session(), reply, replyTo())) {
			auto copy = options;
			copy.starsApproved = approved;
			sendInlineResult(result, bot, copy, localMessageId);
		}
	};
	const auto checked = checkSendPayment(
		1,
		action.options,
		crl::guard(this, withPaymentApproved));
	if (!checked) {
		return;
	}

	session().api().sendInlineResult(
		bot,
		result.get(),
		action,
		localMessageId);

	_composeControls->clear();
	//_saveDraftText = true;
	//_saveDraftStart = crl::now();
	//onDraftSave();

	bot->session().recentInlineBots().bump(bot);
	finishSending(options);
}

SendMenu::Details ChatWidget::sendMenuDetails() const {
	using Type = SendMenu::Type;
	const auto ephemeralReply = session().ephemeralMessages()
		.isEphemeralBotReply(replyTo().messageId);
	const auto type = (monoforumReplyMissing() || ephemeralReply)
		? Type::Disabled
		: (mode() != Mode::History)
		? ((_topic && !_peer->starsPerMessageChecked())
			? Type::Scheduled
			: Type::SilentOnly)
		: _peer->starsPerMessageChecked()
		? Type::SilentOnly
		: _peer->isSelf()
		? Type::Reminder
		: HistoryView::CanScheduleUntilOnline(_peer)
		? Type::ScheduledToUser
		: Type::Scheduled;
	return SendMenu::Details{
		.type = type,
		.barePeerId = (_sublist
			? _sublist->owningHistory()
			: _history)->peer->id.value,
		.bareTopicRootId = _topic ? _topic->rootId().bare : 0,
		.effectAllowed = _peer->isUser(),
	};
}

bool ChatWidget::processChosenSticker(ChatHelpers::FileChosen &&chosen) {
	_composeControls->processChosenSticker(std::move(chosen));
	return true;
}

FullReplyTo ChatWidget::replyTo() const {
	if (auto custom = _composeControls->replyingToMessage()) {
		const auto item = custom.messageId
			? session().data().message(custom.messageId)
			: nullptr;
		const auto sublistPeerId = item ? item->sublistPeerId() : PeerId();
		if (!item
			|| !_monoforumPeerId
			|| (sublistPeerId == _monoforumPeerId)) {
			const auto topicRootId = resolvedTopicRootId();
			// Never answer to a message in a wrong monoforum peer id.
			custom.topicRootId = topicRootId;
			custom.monoforumPeerId = _monoforumPeerId;
			return custom;
		}
	}
	if (const auto keyboard = keyboardReplyTo()) {
		return keyboard;
	}
	const auto topicRootId = resolvedTopicRootId();
	return FullReplyTo{
		.messageId = (topicRootId
			? FullMsgId(_peer->id, topicRootId)
			: FullMsgId()),
		.topicRootId = topicRootId,
		.monoforumPeerId = _monoforumPeerId,
	};
}

FullReplyTo ChatWidget::keyboardReplyTo() const {
	if (!_kbReplyTo) {
		return {};
	}
	const auto topicRootId = resolvedTopicRootId();
	return FullReplyTo{
		.messageId = _kbReplyTo->fullId(),
		.topicRootId = topicRootId,
		.monoforumPeerId = _monoforumPeerId,
	};
}

void ChatWidget::sendBotCommand(
		Bot::SendCommandRequest request,
		Api::SendOptions options) {
	if (_peer != request.peer.get()) {
		return;
	}
	const auto action = prepareSendAction(options);
	const auto keyboardId = keyboardSourceIdForHiddenState();
	const auto lastKeyboardUsed = keyboardId
		&& (keyboardId == request.replyTo.messageId);
	const auto outgoingReplyTo = request.replyTo
		? (!_peer->isUser() ? request.replyTo : replyTo())
		: ((mode() != Mode::History) ? replyTo() : FullReplyTo());
	const auto toSend = request.replyTo
		? request.command
		: Bot::WrapCommandInChat(_peer, request.command, request.context);
	auto message = Api::MessageToSend(action);
	message.textWithTags = { toSend, TextWithTags::Tags() };
	message.action.replyTo = outgoingReplyTo;
	const auto ephemeral = session().ephemeralMessages().wouldSend(message);
	if (!ephemeral && showSlowmodeError()) {
		return;
	}
	if (!ephemeral) {
		const auto groupReplyFromComposer = !request.replyTo
			&& (mode() != Mode::History)
			&& (_peer->isChat() || _peer->isMegagroup());
		const auto withPaymentApproved = [=, request = request](int approved) {
			if ((groupReplyFromComposer
					&& (replyTo() != message.action.replyTo
						|| session().ephemeralMessages().wouldSend(message)))
				|| !Bot::CanRetryPaidCommand(request, toSend)) {
				return;
			}
			auto copy = options;
			copy.starsApproved = approved;
			sendBotCommand(request, copy);
		};
		const auto checked = checkSendPayment(
			1,
			message.action.options,
			crl::guard(this, withPaymentApproved));
		if (!checked) {
			return;
		}
	}
	session().api().sendMessage(std::move(message));
	if (request.replyTo) {
		const auto replyMatches = (_composeControls->replyingToMessage()
			.messageId == outgoingReplyTo.messageId);
		if (replyMatches) {
			cancelReply();
		}
		if (_keyboard
				&& _keyboard->singleUse()
				&& _keyboard->hasMarkup()
				&& lastKeyboardUsed) {
			if (_kbShown) {
				toggleBotKeyboard(false);
			}
			markKeyboardUsed();
		}
	}
	finishSending(options);
}

} // namespace HistoryView

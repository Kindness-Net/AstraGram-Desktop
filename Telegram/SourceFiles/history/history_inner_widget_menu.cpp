/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/history_inner_widget.h"
#include "extras/ui/context_menu/downloaded_file_menu.h"
#include "history/view/history_view_item_animation.h"
#include "styles/style_chat_helpers.h"

#include "ui/chat/message_bubble.h"

#include "extras/features/message_selection/selection_range.h"

#include "api/api_attached_stickers.h"
#include "api/api_polls.h"
#include "api/api_stickers_creator.h"
#include "api/api_suggest_post.h"
#include "api/api_toggling_media.h"
#include "api/api_views.h"
#include "api/api_who_reacted.h"
#include "apiwrap.h"
#include "base/platform/base_platform_info.h"
#include "base/qt/qt_common_adapters.h"
#include "base/qt/qt_key_modifiers.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "boxes/about_sponsored_box.h"
#include "boxes/delete_messages_box.h"
#include "boxes/moderate_messages_box.h"
#include "boxes/pin_messages_box.h"
#include "boxes/report_messages_box.h"
#include "boxes/send_gif_with_caption_box.h"
#include "boxes/sticker_set_box.h"
#include "boxes/translate_box.h"
#include "chat_helpers/emoji_interactions.h"
#include "chat_helpers/message_field.h"
#include "chat_helpers/stickers_emoji_pack.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/file_utilities.h"
#include "core/phone_click_handler.h"
#include "data/components/factchecks.h"
#include "data/components/sponsored_messages.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_participant_status.h"
#include "data/data_document.h"
#include "data/data_file_click_handler.h"
#include "data/data_forum_topic.h"
#include "data/data_histories.h"
#include "data/data_message_reaction_id.h"
#include "data/data_messages.h"
#include "data/data_peer_values.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_poll.h"
#include "data/data_saved_music.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/ui/dialogs_video_userpic.h"
#include "history/view/controls/history_view_draft_options.h"
#include "history/view/controls/history_view_forward_panel.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "history/view/media/history_view_gram_transfer.h"
#include "history/view/media/history_view_save_document_action.h"
#include "history/view/media/history_view_sticker.h"
#include "history/view/media/history_view_web_page.h"
#include "history/view/reactions/history_view_reactions.h"
#include "history/view/reactions/history_view_reactions_button.h"
#include "history/view/reactions/history_view_reactions_selector_keyboard.h"
#include "history/view/history_view_about_view.h"
#include "history/view/history_view_add_poll_option.h"
#include "history/view/history_view_bot_thread_button.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_copy_selection.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_drag.h"
#include "history/view/history_view_element_overlay.h"
#include "history/view/history_view_emoji_interactions.h"
#include "history/view/history_view_message.h"
#include "history/view/history_view_quick_action.h"
#include "history/view/history_view_reaction_preview.h"
#include "history/view/history_view_read_metrics_tracker.h"
#include "history/view/history_view_reply_button.h"
#include "history/view/history_view_selection_modifier.h"
#include "history/view/history_view_service_message.h"
#include "history/view/history_view_top_peers_selector.h"
#include "history/view/history_view_touch_speed.h"
#include "history/view/history_view_translate_tracker.h"
#include "history/history_inner_widget_accessibility.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "history/history_item_text.h"
#include "history/history_widget.h"
#include "info/statistics/info_statistics_widget.h"
#include "info/info_memento.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/iv_rich_message_html_export.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwidget.h"
#include "media/player/media_player_instance.h"
#include "menu/menu_item_download_files.h"
#include "menu/menu_item_rate_transcribe.h"
#include "menu/menu_item_rate_transcribe_session.h"
#include "menu/menu_sponsored.h"
#include "menu/menu_timecode_action.h"
#include "payments/payments_reaction_process.h"
#include "tgw/tgw_log_box.h"
#include "tgw/tgw_scroll.h"
#include "tgw/tgw_selection.h"
#include "tgw/tgw_touch.h"
#include "ui/accessible/ui_accessible_item.h"
#include "ui/boxes/edit_factcheck_box.h"
#include "ui/controls/delete_message_context_action.h"
#include "ui/controls/swipe_handler.h"
#include "ui/controls/who_reacted_context_action.h"
#include "ui/effects/path_shift_gradient.h"
#include "ui/effects/reaction_fly_animation.h"
#include "ui/text/text_isolated_emoji.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/menu/menu_multiline_action.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/popup_menu.h"
#include "ui/delayed_activation.h"
#include "ui/inactive_press.h"
#include "ui/power_saving.h"
#include "ui/rect.h"
#include "ui/screen_reader_mode.h"
#include "ui/ui_utility.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>

// AyuGram includes
#include "extras/extras_settings.h"
#include "extras/features/translator/message_translation.h"
#include "extras/features/filters/filters_cache_controller.h"
#include "extras/features/forward/extras_forward.h"
#include "extras/ui/context_menu/context_menu.h"
#include "extras/ui/settings/filters/edit_filter.h"
#include "extras/utils/telegram_helpers.h"
#include "data/data_document_media.h"
#include "ui/toast/toast.h"


void HistoryInner::toggleFavoriteReaction(not_null<Element*> view) const {
	const auto item = view->data();
	const auto favorite = session().data().reactions().favoriteId();
	if (Window::ShowReactPremiumError(_controller, item, favorite)
		|| !ranges::contains(
			Data::LookupPossibleReactions(item).recent,
			favorite,
			&Data::Reaction::id)) {
		return;
	} else if (!ranges::contains(item->chosenReactions(), favorite)) {
		if (const auto top = itemTop(view); top >= 0) {
			view->animateReaction({ .id = favorite, .haptic = true });
		}
	}
	item->toggleReaction(favorite, HistoryReactionSource::Quick);
}

HistoryView::SelectedQuote HistoryInner::selectedQuote(
		not_null<HistoryItem*> item) const {
	if (!hasSelectedText() || _selectedTextItem != item) {
		return {};
	}
	const auto view = item->mainView();
	if (!view) {
		return {};
	}
	return view->selectedReplyQuote(_selectedTextSelection);
}

void HistoryInner::contextMenuEvent(QContextMenuEvent *e) {
	if (e->reason() == QContextMenuEvent::Mouse) {
		mouseActionUpdate(e->globalPos());
	}
	if (_widgetTouch->mouseMenu(e)) {
		e->accept();
		return;
	}
	showContextMenu(e);
	_widgetSelection->watch(_menu.get());
}

void HistoryInner::showContextMenu(QContextMenuEvent *e, bool showFromTouch) {
	if (e->reason() == QContextMenuEvent::Mouse) {
		mouseActionUpdate(e->globalPos());
	} else if (e->reason() == QContextMenuEvent::Keyboard) {
		if (_accessibilityFocusedItem) {
			_dragStateItem = _accessibilityFocusedItem;
		}
	}

	const auto link = ClickHandler::getActive();
	if (_controller->showFrozenError()) {
		return;
	} else if (link
		&& !link->property(
			kSendReactionEmojiProperty).value<Data::ReactionId>().empty()
		&& _reactionsManager->showContextMenu(
			this,
			e,
			session().data().reactions().favoriteId())) {
		return;
	} else if (link && link->property(kFastShareProperty).value<bool>()) {
		if (const auto item = _dragStateItem) {
			const auto view = viewByItem(item);
			const auto rightSize = view->rightActionSize().value_or(QSize());
			const auto parameters = view->reactionButtonParameters({}, {});
			const auto reactionsSkip = view->embedReactionsInBubble()
				? 0
				: parameters.reactionsHeight;
			const auto top = itemTop(view)
				+ view->height()
				- reactionsSkip
				- parameters.keyboardHeight
				- _visibleAreaTop
				- rightSize.height();
			const auto right = rect::right(view->innerGeometry())
				- st::historyFastShareLeft
				- rightSize.width();
			HistoryView::ShowTopPeersSelector(
				this,
				_controller->uiShow(),
				item->fullId(),
				parentWidget()->mapToGlobal(QPoint(right, top)));
			return;
		}
	}
	auto selectedState = getSelectionState();

	const auto collectForwardItemsFromSelected = [](
		const SelectedItems &selected) -> HistoryItemsList {
		return HistoryItemsList(selected.begin(), selected.end());
	};

	const auto collectForwardItemsForItem = [](
			not_null<HistoryItem*> item,
			bool asGroup = true) -> HistoryItemsList {
		if (asGroup) {
			if (const auto group = item->history()->owner().groups().find(item)) {
				return HistoryItemsList(group->items.begin(), group->items.end());
			}
		}
		HistoryItemsList items;
		items.push_back(item);
		return items;
	};

	const auto isExtrasForwardForItems = [](
			const HistoryItemsList &items) -> bool {
		if (items.empty()) {
			return false;
		}
		return ExtrasForward::isFullExtrasForwardNeeded(items.front())
			|| ExtrasForward::isExtrasForwardNeeded(items);
	};

	const HistoryItemsList forwardSelectionItems =
		collectForwardItemsFromSelected(_selected);
	const bool isExtrasForwardSelection =
		isExtrasForwardForItems(forwardSelectionItems);


	// -2 - has full selected items, but not over, -1 - has selection, but no over, 0 - no selection, 1 - over text, 2 - over full selected items
	auto isUponSelected = 0;
	auto hasSelected = 0;
	if (hasSelectedItems()) {
		hasSelected = 2;
		if (_dragStateItem && _selected.contains(_dragStateItem)) {
			isUponSelected = 2;
		} else {
			isUponSelected = -2;
		}
	} else if (hasSelectedText()) {
		isUponSelected = -1;
		hasSelected = _selectedTextSelection.empty() ? 0 : 1;
		if (Element::Moused()
			&& Element::Moused() == Element::Hovered()
			&& _selectedTextItem == Element::Moused()->data()) {
			auto mousePos = mapPointToItem(mapFromGlobal(_mousePosition), Element::Moused());
			StateRequest request;
			request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
			auto dragState = Element::Moused()->textState(mousePos, request);
			if (Element::Moused()->selectionContains(
					_selectedTextSelection,
					dragState)) {
				isUponSelected = 1;
			}
		}
	}
	if (showFromTouch && hasSelected && isUponSelected < hasSelected) {
		isUponSelected = hasSelected;
	}

	const auto groupLeaderOrSelf = [](HistoryItem *item) -> HistoryItem* {
		if (!item) {
			return nullptr;
		} else if (const auto group = item->history()->owner().groups().find(item)) {
			return group->items.front();
		}
		return item;
	};
	const auto leaderOrSelf = groupLeaderOrSelf(_dragStateItem);
	using namespace HistoryView::Reactions;
	const auto clickedReaction = ReactionIdOfLink(link);
	const auto linkPhoneNumber = link
		? link->property(kPhoneNumberLinkProperty).toString()
		: QString();
	const auto linkUserpicPeerId = (link && _dragStateUserpic)
		? link->property(kPeerLinkPeerIdProperty).toULongLong()
		: 0;
	const auto todoListTaskId = link
		? link->property(kTodoListItemIdProperty).toInt()
		: 0;
	const auto pollOptionLink = link
		? link->property(kPollOptionProperty).toByteArray()
		: QByteArray();
	const auto session = &this->session();
	_whoReactedMenuLifetime.destroy();
	if (!clickedReaction.empty() && leaderOrSelf) {
		if (clickedReaction.paid()) {
			Payments::ShowPaidReactionDetails(
				_controller,
				leaderOrSelf,
				viewByItem(leaderOrSelf),
				HistoryReactionSource::Selector);
			e->accept();
			return;
		} else if (Api::WhoReactedExists(
				leaderOrSelf,
				Api::WhoReactedList::One)) {
			HistoryView::ShowWhoReactedMenu(
				&_menu,
				e->globalPos(),
				this,
				leaderOrSelf,
				clickedReaction,
				_controller,
				_whoReactedMenuLifetime);
			e->accept();
			return;
		} else if (HistoryView::ShowReactionPreview(
				_controller,
				leaderOrSelf->fullId(),
				clickedReaction)) {
			return;
		}
	}
	if (!linkPhoneNumber.isEmpty()) {
		PhoneClickHandler(session, linkPhoneNumber).onClick(
			prepareClickContext(
				Qt::LeftButton,
				_dragStateItem ? _dragStateItem->fullId() : FullMsgId()));
		return;
	}
	if (linkUserpicPeerId) {
		_menu = base::make_unique_q<Ui::PopupMenu>(this, st::popupMenuWithIcons);
		_widget->fillSenderUserpicMenu(
			_menu.get(),
			session->data().peer(PeerId(linkUserpicPeerId)));
		Window::AddSenderUserpicModerateAction(
			_controller,
			[&] {
				auto moderateItem = _dragStateItem;
				const auto contextY = mapFromGlobal(e->globalPos()).y();
				enumerateItems<EnumItemsDirection::TopToBottom>(
					[&](not_null<Element*> view, int top, int bottom) {
						if (bottom <= contextY) {
							return true;
						} else if (top > contextY) {
							return false;
						}
						const auto item = view->data();
						if (item->from()->id == PeerId(linkUserpicPeerId)) {
							moderateItem = item;
						}
						return false;
					}, _scroll->scrollTop());
				return moderateItem;
			}(),
			Ui::Menu::CreateAddActionCallback(_menu.get()));
		if (_menu->empty()) {
			_menu = nullptr;
		} else {
			_menu->setForcedOrigin(Ui::PanelAnimation::Origin::BottomLeft);
			_menu->popup(e->globalPos());
			e->accept();
		}
		return;
	}
	const auto controller = _controller;
	const auto canViewMessageStats = [&](HistoryItem *item) {
		if (!item
			|| item->isService()
			|| !peerIsChannel(item->fullId().peer)
			|| _peer->isMegagroup()) {
			return false;
		}
		const auto channel = _peer->asChannel();
		if (!channel) {
			return false;
		}
		constexpr auto kMinViewsCount = 10;
		return ((channel->flags() & ChannelDataFlag::CanGetStatistics)
			|| (channel->canPostMessages()
				&& item->viewsCount() >= kMinViewsCount));
	};
	const auto createMenu = [&](HistoryView::ContextMenuAnchorInfoPlacement
			anchorInfoPlacement) {
		_menu = base::make_unique_q<Ui::PopupMenu>(this, st::popupMenuWithIcons);
		const auto anchorInfoActions = (leaderOrSelf
			&& anchorInfoPlacement
				== HistoryView::ContextMenuAnchorInfoPlacement::Top)
			? [&] {
				const auto before = int(_menu->actions().size());
				if (Api::WhoReactedExists(leaderOrSelf, Api::WhoReactedList::All)) {
					HistoryView::AddWhoReactedAction(
						_menu,
						this,
						leaderOrSelf,
						_controller);
				} else {
					HistoryView::MaybeAddWhenEditedForwardedAction(
						_menu,
						leaderOrSelf,
						viewByItem(leaderOrSelf),
						_controller,
						false);
				}
				return int(_menu->actions().size()) - before;
			}()
			: 0;
		if (anchorInfoActions > 0) {
			_menu->addSeparator(&st::expandedMenuSeparator);
		}

	const auto addItemActions = [&](
			HistoryItem *item,
			HistoryItem *albumPartItem) {
		if (!item
			|| !item->isRegular()
			|| IsAnchoredEphemeral(item)
			|| isUponSelected == 2
			|| isUponSelected == -2) {
			return;
		}
		const auto itemId = item->fullId();
		const auto repliesCount = item->repliesCount();
		const auto withReplies = (repliesCount > 0);
		const auto topicRootId = item->history()->isForum()
			? item->topicRootId()
			: 0;
		if (topicRootId
			|| (withReplies && item->history()->peer->isMegagroup())) {
			const auto highlightId = topicRootId ? item->id : 0;
			const auto rootId = topicRootId
				? topicRootId
				: repliesCount
				? item->id
				: item->replyToTop();
			const auto phrase = topicRootId
				? tr::lng_replies_view_topic(tr::now)
				: tr::lng_replies_view(
					tr::now,
					lt_count,
					repliesCount);
			_menu->addAction(phrase, [=] {
				controller->showRepliesForMessage(
					_history,
					rootId,
					highlightId);
			}, &st::menuIconViewReplies);
		}
		const auto t = base::unixtime::now();
		const auto editItem = (albumPartItem && albumPartItem->allowsEdit(t))
			? albumPartItem
			: item->allowsEdit(t)
			? item
			: nullptr;
		if (editItem) {
			const auto editItemId = editItem->fullId();
			_menu->addAction(tr::lng_context_edit_msg(tr::now), [=] {
				if (const auto item = session->data().message(editItemId)) {
					const auto selection = getSelectedTextRange(item);
					if (!selection.empty()) {
						clearSelected(true);
					}
					if (item->richPage()
						|| Iv::Editor::HasEditWindowFor(
							session,
							editItemId)) {
						Ui::PreventDelayedActivation();
					}
					_widget->editMessage(item, selection);
				}
			}, &st::menuIconEdit);
		}
		if (session->factchecks().canEdit(item)) {
			const auto text = item->factcheckText();
			const auto phrase = text.empty()
				? tr::lng_context_add_factcheck(tr::now)
				: tr::lng_context_edit_factcheck(tr::now);
			_menu->addAction(phrase, [=] {
				const auto limit = session->factchecks().lengthLimit();
				controller->show(Box(EditFactcheckBox, text, limit, [=](
						TextWithEntities result) {
					const auto show = controller->uiShow();
					session->factchecks().save(itemId, text, result, show);
				}, FactcheckFieldIniter(controller->uiShow())));
			}, &st::menuIconFactcheck);
		}
		const auto pinItem = (item->canPin() && item->isPinned())
			? item
			: groupLeaderOrSelf(item);
		if (pinItem->canPin()) {
			const auto isPinned = pinItem->isPinned();
			const auto pinItemId = pinItem->fullId();
			_menu->addAction(isPinned ? tr::lng_context_unpin_msg(tr::now) : tr::lng_context_pin_msg(tr::now), crl::guard(controller, [=] {
				Window::ToggleMessagePinned(controller, pinItemId, !isPinned);
			}), isPinned ? &st::menuIconUnpin : &st::menuIconPin);
		}
		if (canViewMessageStats(item)) {
			const auto channel = _peer->asChannel();
			auto callback = crl::guard(controller, [=] {
				controller->showSection(
					Info::Statistics::Make(channel, itemId, {}));
			});
			_menu->addAction(
				tr::lng_stats_title(tr::now),
				std::move(callback),
				&st::menuIconStats);
		}

		ExtrasUi::AddHistoryAction(_menu, item);
		ExtrasUi::AddUserMessagesAction(_menu, item);
		ExtrasUi::AddMessageDetailsAction(_menu, item);
	};
	const auto addPhotoActions = [&](not_null<PhotoData*> photo, HistoryItem *item) {
		const auto media = photo->activeMediaView();
		const auto itemId = item ? item->fullId() : FullMsgId();
		if (!photo->isNull() && media && media->loaded() && !hasCopyMediaRestriction(item)) {
			_menu->addAction(tr::lng_context_save_image(tr::now), base::fn_delayed(st::defaultDropdownMenu.menu.ripple.hideDuration, this, [=] {
				savePhotoToFile(photo);
			}), &st::menuIconSaveImage);
			_menu->addAction(tr::lng_context_copy_image(tr::now), [=] {
				copyContextImage(photo, itemId);
			}, &st::menuIconCopy);
		}
		if (photo->hasAttachedStickers()) {
			_menu->addAction(tr::lng_context_attached_stickers(tr::now), [=] {
				session->api().attachedStickers().requestAttachedStickerSets(
					controller,
					photo);
			}, &st::menuIconStickers);
		}
	};
	auto rateTranscriptionItem = (HistoryItem*)(nullptr);
	const auto addDocumentActions = [&](not_null<DocumentData*> document, HistoryItem *item) {
		if (document->loading()) {
			_menu->addAction(tr::lng_context_cancel_download(tr::now), [=] {
				cancelContextDownload(document);
			}, &st::menuIconCancel);
			// 封面不依赖视频文件，下载中也保留入口。
			ExtrasUi::AddVideoCoverAction(_menu, controller, item, document);
			return;
		}
		const auto itemId = item ? item->fullId() : FullMsgId();
		if (document->isGifv()) {
			const auto notAutoplayedGif = [&] {
				return item
					&& !Data::AutoDownload::ShouldAutoPlay(
						session->settings().autoDownload(),
						item->history()->peer,
						document);
			}();
			if (notAutoplayedGif) {
				_menu->addAction(tr::lng_context_open_gif(tr::now), [=] {
					openContextGif(itemId);
				}, &st::menuIconShowInChat);
			}
			if (!hasCopyMediaRestriction(item)) {
				_menu->addAction(tr::lng_context_save_gif(tr::now), [=] {
					saveContextGif(itemId);
				}, &st::menuIconGif);
			}
		}
		ExtrasUi::AddVideoCoverAction(_menu, controller, item, document);
		ExtrasUi::addDeleteDownloadedFileAction(
			Ui::Menu::CreateAddActionCallback(_menu), controller, document);
		if (!document->filepath(true).isEmpty()) {
			_menu->addAction(Platform::IsMac() ? tr::lng_context_show_in_finder(tr::now) : tr::lng_context_show_in_folder(tr::now), [=] {
				showContextInFolder(document);
			}, &st::menuIconShowInFolder);
		}
		if (item
			&& !hasCopyMediaRestriction(item)
			&& !HistoryView::ItemHasTtl(item)) {
			HistoryView::AddSaveSoundForNotifications(
				_menu,
				item,
				document,
				controller);
			HistoryView::AddSaveDocumentAction(
				Ui::Menu::CreateAddActionCallback(_menu),
				item,
				document,
				controller);
			HistoryView::AddCopyFilename(
				_menu,
				document,
				[=] { return showCopyRestrictionForSelected(); });
		}
		if (document->hasAttachedStickers()) {
			_menu->addAction(tr::lng_context_attached_stickers(tr::now), [=] {
				session->api().attachedStickers().requestAttachedStickerSets(
					controller,
					document);
			}, &st::menuIconStickers);
		}
		if (item
			&& (document->isVoiceMessage() || document->isVideoMessage())
			&& Menu::HasRateTranscribeItem(item)) {
			rateTranscriptionItem = item;
		}
	};

#ifdef _DEBUG // Sometimes we need to save emoji to files.
	if (const auto item = _dragStateItem) {
		const auto emojiStickers = &session->emojiStickersPack();
		if (const auto view = item->media() ? nullptr : item->mainView()) {
			if (const auto isolated = view->isolatedEmoji()) {
				if (const auto sticker = emojiStickers->stickerForEmoji(
						isolated)) {
					addDocumentActions(sticker.document, item);
				} else if (v::is<QString>(isolated.items.front())
					&& v::is_null(isolated.items[1])) {
					const auto id = v::get<QString>(isolated.items.front());
					const auto docId = id.toULongLong();
					const auto document = session->data().document(docId);
					if (document->sticker()) {
						addDocumentActions(document, item);
					}
				}
			}
		}
	}
#endif

	const auto asGroup = !Element::Moused()
		|| (Element::Moused() != Element::Hovered())
		|| (Element::Moused()->pointState(
			mapPointToItem(
				mapFromGlobal(_mousePosition),
				Element::Moused())
		) != HistoryView::PointState::GroupPart);
	const auto addSelectMessageAction = [&](not_null<HistoryItem*> item) {
		if (item->canBeSelected() && !hasSelectRestriction()) {
			const auto itemId = item->fullId();
			_menu->addAction(tr::lng_context_select_msg(tr::now), [=] {
				if (const auto item = session->data().message(itemId)) {
					if ([[maybe_unused]] const auto view = viewByItem(item)) {
						clearTextSelection();
						if (asGroup) {
							changeSelectionAsGroup(
								&_selected,
								item,
								SelectAction::Select);
						} else {
							changeSelection(&_selected, item, SelectAction::Select);
						}
						_accessibilitySelectionAnchor = nullptr;
						repaintItem(item);
						_widget->updateTopBarSelection();
					}
				}
			}, &st::menuIconSelect);
			const auto collectBetween = [=](
					not_null<HistoryItem*> from,
					not_null<HistoryItem*> to,
					int max) -> HistoryItemsList {
				auto current = from;
				auto collected = HistoryItemsList();
				collected.reserve(max);
				collected.push_back(from);
				collected.push_back(to);
				const auto toId = to->fullId();
				while (true) {
					if (collected.size() > max) {
						return {};
					}
					const auto view = viewByItem(current);
					const auto nextView = nextItem(view);
					if (!nextView) {
						return {};
					}
					const auto nextItem = nextView->data();
					if (nextItem->fullId() == toId) {
						return collected;
					}
					if (nextItem->canBeSelected()) {
						collected.push_back(nextItem);
					}
					current = nextItem;
				}
			};

			[&] { // Select up to this message.
				if (selectedState.count <= 0) {
					return;
				}
				const auto toItem = groupLeaderOrSelf(item);
				auto topToBottom = false;
				auto nearestItem = (HistoryItem*)(nullptr);
				{
					auto minDiff = std::numeric_limits<int>::max();
					for (const auto &item : _selected) {
						const auto diff = item->fullId().msg.bare
							- toItem->fullId().msg.bare;
						if (std::abs(diff) < minDiff) {
							nearestItem = item;
							minDiff = std::abs(diff);
							topToBottom = (diff < 0);
						}
					}
				}
				if (!nearestItem) {
					return;
				}
				const auto start = (topToBottom ? nearestItem : toItem);
				const auto end = (topToBottom ? toItem : nearestItem);
				const auto left = MaxSelectedItems
					- selectedState.count
					+ (topToBottom ? 0 : 1);
				if (collectBetween(start, end, left).empty()) {
					return;
				}
				const auto startId = start->fullId();
				const auto endId = end->fullId();
				const auto callback = [=] {
					const auto from = session->data().message(startId);
					const auto to = session->data().message(endId);
					if (from && to) {
						for (const auto &i : collectBetween(from, to, left)) {
							changeSelectionAsGroup(
								&_selected,
								i,
								SelectAction::Select);
						}
						_accessibilitySelectionAnchor = nullptr;
						update();
						_widget->updateTopBarSelection();
					}
				};
				_menu->addAction(
					tr::lng_context_select_msg_bulk(tr::now),
					callback,
					&st::menuIconSelect);
			}();
		}

		ExtrasUi::AddReadUntilAction(_menu, item);
		ExtrasUi::AddBurnAction(_menu, item);
	};

	const auto addReplyAction = [&](HistoryItem *item) {
		if (!item || !CanReplyToItem(item)) {
			return;
		}
		const auto canSendReply = CanSendReply(item);
		const auto canReply = canSendReply || item->allowsForward();
		if (canReply) {
			const auto selected = selectedQuote(item);
			auto text = (selected
				? tr::lng_context_quote_and_reply
				: todoListTaskId
				? tr::lng_context_reply_to_task
				: tr::lng_context_reply_msg)(
					tr::now,
					Ui::Text::FixAmpersandInAction);
			const auto replyToItem = selected.item ? selected.item : item;
			const auto itemId = replyToItem->fullId();
			_menu->addAction(std::move(text), [=] {
				_widget->replyToMessage({
					.messageId = itemId,
					.quote = selected.highlight.quote,
					.quoteOffset = selected.highlight.quoteOffset,
					.todoItemId = todoListTaskId,
					.richQuote = selected.highlight.richQuote,
				});
				if (selected) {
					_widget->clearSelected();
				}
			}, &st::menuIconReply);
			const auto media = item->media();
			const auto document = media
				? media->document()
				: nullptr;
			if (canSendReply && document && document->isVoiceMessage()) {
				const auto msgId = item->fullId();
				if (const auto t = HistoryView::CurrentVoiceTimecode(msgId)) {
					Menu::AddTimecodeAction(
						_menu.get(),
						*t,
						HistoryView::VoiceTimecodeUpdates(msgId),
						[=] {
							const auto cur
								= HistoryView::CurrentVoiceTimecode(msgId);
							_widget->replyToMessage({ .messageId = msgId });
							_widget->insertTextAtCursor(cur.value_or(*t));
						});
				}
			}
		}
	};

	const auto addPinSelectedActions = [&] {
		const auto selected = getSelectedItems();
		AddPinSelectedMessagesAction(
			_menu.get(),
			controller,
			selected,
			crl::guard(this, [=] { _widget->clearSelected(); }));
		auto ids = Window::MessagesToUnpin(session, selected);
		if (ids.empty()) {
			return;
		}
		_menu->addAction(
			tr::lng_context_unpin_selected(tr::now),
			crl::guard(this, [=] {
				Window::UnpinMessages(controller, ids, crl::guard(this, [=] {
					_widget->clearSelected();
				}));
			}),
			&st::menuIconUnpin);
	};

	const auto addTodoListAction = [&](HistoryItem *item) {
		if (!item || !Window::PeerMenuShowAddTodoListTasks(item)) {
			return;
		}
		const auto itemId = item->fullId();
		_menu->addAction(
			tr::lng_todo_add_title(tr::now),
			crl::guard(this, [=] {
				if (const auto item = session->data().message(itemId)) {
					Window::PeerMenuAddTodoListTasks(_controller, item);
				}
			}),
			&st::menuIconAdd);
	};
	const auto lnkPhoto = link
		? reinterpret_cast<PhotoData*>(
			link->property(kPhotoLinkMediaProperty).toULongLong())
		: nullptr;
	const auto lnkDocument = link
		? reinterpret_cast<DocumentData*>(
			link->property(kDocumentLinkMediaProperty).toULongLong())
		: nullptr;
	if (lnkPhoto || lnkDocument) {
		const auto item = _dragStateItem;
		const auto itemId = item ? item->fullId() : FullMsgId();
		addReplyAction(item);

		const auto isExtrasForwardMenu = item
			? isExtrasForwardForItems(collectForwardItemsForItem(item))
			: false;

		if (isUponSelected > 0) {
			const auto selectedText = getSelectedText();
			if (!hasCopyRestrictionForSelected()
				&& !selectedText.empty()) {
				_menu->addAction(
					(isUponSelected > 1
						? tr::lng_context_copy_selected_items(tr::now)
						: tr::lng_context_copy_selected(tr::now)),
					[=] {
						copySelectedText();
						if (hasSelectedItems()) {
							clearSelected();
						}
					},
					&st::menuIconCopy);
			}
			if (item && !Ui::SkipTranslate(session, selectedText.rich)) {
				const auto peer = item->history()->peer;
				_menu->addAction(tr::lng_context_translate_selected({}), [=] {
					_controller->show(Box(
						Ui::TranslateBox,
						peer,
						MsgId(),
						getSelectedText().rich,
						hasCopyRestrictionForSelected()));
				}, &st::menuIconTranslate);
			}
		}
		addItemActions(item, item);
		if (!selectedState.count) {
			if (lnkPhoto) {
				addPhotoActions(lnkPhoto, item);
			} else {
				addDocumentActions(lnkDocument, item);
			}
		}
		if (item
			&& item->hasDirectLink()
			&& isUponSelected != 2
			&& isUponSelected != -2
			&& !IsAnchoredEphemeral(item)) {
			_menu->addAction(item->history()->peer->isMegagroup() ? tr::lng_context_copy_message_link(tr::now) : tr::lng_context_copy_post_link(tr::now), [=] {
				HistoryView::CopyPostLink(controller, itemId, HistoryView::Context::History);
			}, &st::menuIconLink);
		}
		if (isUponSelected > 1) {
			if (selectedState.count > 0 && selectedState.canForwardCount == selectedState.count) {
				if (!isExtrasForwardSelection) {
					_menu->addAction(tr::lng_context_forward_selected(tr::now), [=] {
						_widget->forwardSelected();
					}, &st::menuIconForward);
				}
				_menu->addAction(tr::extras_ContextForwardSelectedNoQuote(tr::now), [=] {
					_widget->forwardNoQuoteSelected();
				}, &st::menuIconUserHide);
				if (ItemsForwardCaptionsCount(forwardSelectionItems) > 0) {
					_menu->addAction(tr::extras_ContextForwardSelectedNoCaption(tr::now), [=] {
						_widget->forwardNoCaptionSelected();
					}, &st::menuIconCaptionHide);
				}
			}
			if (selectedState.count > 0 && selectedState.canDeleteCount == selectedState.count) {
				_menu->addAction(tr::lng_context_delete_selected(tr::now), [=] {
					_widget->confirmDeleteSelected();
				}, &st::menuIconDelete);
			}
			addPinSelectedActions();
			if (selectedState.count > 0 && !hasCopyRestrictionForSelected()) {
				Menu::AddDownloadFilesAction(
					_menu,
					controller,
					selectedItemsForExport(),
					this);
				Iv::AddSaveRichMessageHtmlAction(
					_menu,
					controller,
					selectedItemsForExport(),
					this);
			}
			_menu->addAction(tr::lng_context_clear_selection(tr::now), [=] {
				_widget->clearSelected();
			}, &st::menuIconSelect);
		} else if (item) {
			const auto itemId = item->fullId();
			const auto blockSender = item->history()->peer->isRepliesChat();
			if (isUponSelected != -2) {
				if (item->allowsForward() && !IsAnchoredEphemeral(item)) {
					auto fwdSubmenu = std::make_unique<Ui::PopupMenu>(
						this,
						st::popupMenuWithIcons);
					if (!isExtrasForwardMenu) {
						fwdSubmenu->addAction(
							tr::lng_context_forward_msg(tr::now),
							[=] { forwardItem(itemId); },
							&st::menuIconForward);
					}
					fwdSubmenu->addAction(
						tr::extras_ContextForwardMsgNoQuote(tr::now),
						[=] { forwardItemNoQuote(itemId); },
						&st::menuIconUserHide);
					if (ItemsForwardCaptionsCount(
							collectForwardItemsForItem(item, false)) > 0) {
						fwdSubmenu->addAction(
							tr::extras_ContextForwardMsgNoCaption(tr::now),
							[=] { forwardItemNoCaption(itemId); },
							&st::menuIconCaptionHide);
					}
					if (!fwdSubmenu->empty()) {
						_menu->addAction(
							tr::extras_ContextForward(tr::now),
							std::move(fwdSubmenu),
							&st::menuIconForward);
					}
				}

				ExtrasUi::AddRepeatMessageAction(
					_menu,
					item,
					HistoryView::Context::History);

				if (HistoryView::CanAddOfferToMessage(item)) {
					_menu->addAction(tr::lng_context_add_offer(tr::now), [=] {
						Api::AddOfferToMessage(_controller->uiShow(), itemId);
					}, &st::menuIconTagSell);
				}
				if (item->canDelete()) {
					const auto callback = [=] { deleteItem(itemId); };
					if (item->isUploading()) {
						if (item->media()
							&& item->media()->allowsEditCaption()) {
							_menu->addAction(
								tr::lng_context_upload_edit_caption(tr::now),
								[=] { editCaptionUploadLayer(item); },
								&st::menuIconEdit);
						}
						_menu->addAction(tr::lng_context_cancel_upload(tr::now), callback, &st::menuIconCancel);
					} else {
						_menu->addAction(Ui::DeleteMessageContextAction(
							_menu->menu(),
							callback,
							item->ttlDestroyAt(),
							[=] { _menu = nullptr; }));
					}
				}
				if (!blockSender && item->suggestReport()) {
					_menu->addAction(tr::lng_context_report_msg(tr::now), [=] {
						reportItem(itemId);
					}, &st::menuIconReport);
				}
				HistoryView::AddEphemeralMessageActions(
					_menu,
					_controller->uiShow(),
					item);
			}
			addSelectMessageAction(item);
			if (isUponSelected != -2) {
				HistoryView::AddEphemeralAboutAction(_menu, item);
			}
			if (isUponSelected != -2 && blockSender) {
				_menu->addAction(tr::lng_profile_block_user(tr::now), [=] {
					blockSenderItem(itemId);
				}, &st::menuIconBlock);
			}
		}
	} else { // maybe cursor on some text history item?
		const auto albumPartItem = _dragStateItem;
		const auto item = [&]() -> HistoryItem* {
			if (e->reason() == QContextMenuEvent::Keyboard
				&& _dragStateItem) {
				return groupLeaderOrSelf(_dragStateItem);
			}
			const auto result = Element::Hovered()
				? Element::Hovered()->data().get()
				: Element::HoveredLink()
				? Element::HoveredLink()->data().get()
				: Element::Moused()
				? Element::Moused()->data().get()
				: nullptr;
			return result ? groupLeaderOrSelf(result) : nullptr;
		}();
		const auto partItemOrLeader = (asGroup || !albumPartItem)
			? item
			: albumPartItem;
		const auto itemId = item ? item->fullId() : FullMsgId();
		const auto canDelete = item
			&& item->canDelete()
			&& (item->isRegular() || !item->isService());
		const auto canForward = item
			&& item->allowsForward()
			&& !IsAnchoredEphemeral(item);
		const auto canReport = item && item->suggestReport();
		const auto canBlockSender = item && item->history()->peer->isRepliesChat();
		const auto view = viewByItem(item);
		const auto actionText = link
			? link->copyToClipboardContextItemText()
			: QString();

		const auto sponsored = (item && item->isSponsored())
			? item
			: (Element::Moused() && Element::Moused()->data()->isSponsored())
			? Element::Moused()->data().get()
			: nullptr;
		if (sponsored) {
			Menu::FillSponsored(
				Ui::Menu::CreateAddActionCallback(_menu),
				controller->uiShow(),
				sponsored->fullId());
		}

		if (isUponSelected > 0) {
			addReplyAction(item);
			const auto selectedText = getSelectedText();
			if (!hasCopyRestrictionForSelected() && !selectedText.empty()) {
				_menu->addAction(
					((isUponSelected > 1)
						? tr::lng_context_copy_selected_items(tr::now)
						: tr::lng_context_copy_selected(tr::now)),
					[=] {
						copySelectedText();
						if (hasSelectedItems()) {
							clearSelected();
						}
					},
					&st::menuIconCopy);
			}
			if (item && !Ui::SkipTranslate(session, selectedText.rich)) {
				const auto peer = item->history()->peer;
				_menu->addAction(tr::lng_context_translate_selected({}), [=] {
					const auto text = getSelectedText().rich;
					if (text.empty()) {
						return;
					}
					_controller->show(Box(
						Ui::TranslateBox,
						peer,
						MsgId(),
						text,
						hasCopyRestrictionForSelected()));
				}, &st::menuIconTranslate);
			}
			ExtrasUi::AddCreateFilterAction(_menu, _controller, item, selectedText.rich.text);
			const auto editItem = [&]() -> HistoryItem* {
				const auto view = (item && item->groupId())
					? viewByItem(item)
					: nullptr;
				if (!view) {
					return item;
				} else if (const auto part = view->selectedQuote(
						_selectedTextSelection).item) {
					return part;
				} else if (const auto textItem = view->textItem()) {
					return textItem;
				}
				return item;
			}();
			addItemActions(item, editItem);
		} else {
			addReplyAction(partItemOrLeader);
			Tgw::ListSelection::FillMenu(this, item);
			addTodoListAction(partItemOrLeader);
			addItemActions(item, albumPartItem);
			if (item && !isUponSelected) {
				const auto media = (view ? view->media() : nullptr);
				const auto mediaHasTextForCopy = media && media->hasTextForCopy();
				if (const auto document = media ? media->getDocument() : nullptr) {
					if (!view->isIsolatedEmoji() && document->sticker()) {
						const auto sending = item->isSending();
						if (document->sticker()->set) {
							_menu->addAction(document->isStickerSetInstalled() ? tr::lng_context_pack_info(tr::now) : tr::lng_context_pack_add(tr::now), [=] {
								showStickerPackInfo(document);
							}, &st::menuIconStickers);
						} else if (!sending) {
							Api::AddAddToOwnedSetAction(
								Ui::Menu::CreateAddActionCallback(_menu),
								_controller->uiShow(),
								document);
						}
						if (!sending) {
							const auto isFaved = session->data().stickers().isFaved(document);
							_menu->addAction(isFaved ? tr::lng_faved_stickers_remove(tr::now) : tr::lng_faved_stickers_add(tr::now), [=] {
								Api::ToggleFavedSticker(controller->uiShow(), document, itemId);
							}, isFaved ? &st::menuIconUnfave : &st::menuIconFave);
						}
						if (!hasCopyMediaRestriction(item)) {
							_menu->addAction(tr::lng_context_save_image(tr::now), base::fn_delayed(st::defaultDropdownMenu.menu.ripple.hideDuration, this, [=] {
								saveDocumentToFile(itemId, document);
							}), &st::menuIconDownload);
						}
					}
				}
				if (const auto media = item->media()) {
					if (const auto poll = media->poll()) {
						HistoryView::AddPollActions(
							_menu,
							poll,
							item,
							HistoryView::Context::History,
							_controller,
							!pollOptionLink.isEmpty(),
							canViewMessageStats(item));
					} else if (media->sharedContact()) {
						HistoryView::AddContactActions(
							_menu,
							item,
							controller);
					} else if (media->gift()) {
						HistoryView::AddGiftMessageAction(
							_menu,
							item,
							controller);
					} else if (!rateTranscriptionItem && media->document()) {
						if ((media->document()->isVoiceMessage()
								|| media->document()->isVideoMessage())
							&& Menu::HasRateTranscribeItem(item)) {
							rateTranscriptionItem = item;
						}
					}
				}
				if (item->isRegular()
					&& item->Has<HistoryServiceGramTransfer>()) {
					if (const auto user = item->history()->peer->asUser()) {
						Window::AddSendMoneyAction(
							controller,
							user,
							Ui::Menu::CreateAddActionCallback(_menu));
					}
				}
				if (!item->isService() && view && actionText.isEmpty()) {
					const auto hasRestriction = hasCopyRestriction(item);
					if (!hasRestriction
						&& (view->hasVisibleText() || mediaHasTextForCopy)) {
						_menu->addAction(
							tr::lng_context_copy_text(tr::now),
							[=] { copyContextText(itemId); },
							&st::menuIconCopy);
					}
					if ((view->hasVisibleText() || mediaHasTextForCopy)
						&& !(item->media() && item->media()->poll())) {
						Extras::Translator::addMessageTranslationActions(
							_menu, item, _controller);
					}
				}
				if (view) {
					Tgw::AddLogAction(_menu, view, controller->uiShow());
				}
			}
		}
		if (!actionText.isEmpty()) {
			_menu->addAction(
				actionText,
				[text = link->copyToClipboardText()] {
					QGuiApplication::clipboard()->setText(text);
				},
				&st::menuIconCopy);
		} else if (item
			&& item->hasDirectLink()
			&& isUponSelected != 2
			&& isUponSelected != -2
			&& !IsAnchoredEphemeral(item)) {
			_menu->addAction(item->history()->peer->isMegagroup() ? tr::lng_context_copy_message_link(tr::now) : tr::lng_context_copy_post_link(tr::now), [=] {
				HistoryView::CopyPostLink(controller, itemId, HistoryView::Context::History);
			}, &st::menuIconLink);
		}
		if (sponsored) {
			const auto about = tr::lng_sponsored_menu_revenued_about(tr::now);
			const auto hasAbout = ranges::contains(
				_menu->items(),
				about,
				&Ui::Menu::ItemBase::text);
			if (!hasAbout) {
				if (!_menu->empty()) {
					_menu->addSeparator(&st::expandedMenuSeparator);
				}
				auto item = base::make_unique_q<Ui::Menu::MultilineAction>(
					_menu->menu(),
					st::menuWithIcons,
					st::historyHasCustomEmoji,
					st::historySponsoredAboutMenuLabelPosition,
					TextWithEntities{ tr::lng_sponsored_title(tr::now) },
					&st::menuIconInfo);
				item->clicks(
				) | rpl::on_next([=] {
					controller->show(Box(Ui::AboutSponsoredBox));
				}, item->lifetime());
				_menu->addAction(std::move(item));
			}
		}
		if (isUponSelected > 1) {
			if (selectedState.count > 0 && selectedState.count == selectedState.canForwardCount) {
				if (!isExtrasForwardSelection) {
					_menu->addAction(tr::lng_context_forward_selected(tr::now), [=] {
						_widget->forwardSelected();
					}, &st::menuIconForward);
				}
				_menu->addAction(tr::extras_ContextForwardSelectedNoQuote(tr::now), [=] {
					_widget->forwardNoQuoteSelected();
				}, &st::menuIconUserHide);
				if (ItemsForwardCaptionsCount(forwardSelectionItems) > 0) {
					_menu->addAction(tr::extras_ContextForwardSelectedNoCaption(tr::now), [=] {
						_widget->forwardNoCaptionSelected();
					}, &st::menuIconCaptionHide);
				}
			}
			if (selectedState.count > 0 && selectedState.count == selectedState.canDeleteCount) {
				_menu->addAction(tr::lng_context_delete_selected(tr::now), [=] {
					_widget->confirmDeleteSelected();
				}, &st::menuIconDelete);
			}
			addPinSelectedActions();
			if (selectedState.count > 0 && !hasCopyRestrictionForSelected()) {
				Menu::AddDownloadFilesAction(
					_menu,
					controller,
					selectedItemsForExport(),
					this);
				Iv::AddSaveRichMessageHtmlAction(
					_menu,
					controller,
					selectedItemsForExport(),
					this);
			}
			_menu->addAction(tr::lng_context_clear_selection(tr::now), [=] {
				_widget->clearSelected();
			}, &st::menuIconSelect);
		} else if (item
			&& ((isUponSelected != -2 && (canForward || canDelete))
				|| item->isRegular()
				|| item->isEphemeral())) {
			if (isUponSelected != -2) {
				auto fwdSubmenu = std::make_unique<Ui::PopupMenu>(this, st::popupMenuWithIcons);
				if (canForward) {
					const bool isExtrasForwardMenu = isExtrasForwardForItems(collectForwardItemsForItem(item));
					if (!isExtrasForwardMenu) {
						fwdSubmenu->addAction(tr::lng_context_forward_msg(tr::now), [=] {
							forwardItem(itemId);
						}, &st::menuIconForward);
					}
					fwdSubmenu->addAction(tr::extras_ContextForwardMsgNoQuote(tr::now), [=] {
						forwardAsGroupNoQuote(itemId);
					}, &st::menuIconUserHide);
					if (ItemsForwardCaptionsCount(collectForwardItemsForItem(item)) > 0) {
						fwdSubmenu->addAction(tr::extras_ContextForwardMsgNoCaption(tr::now), [=] {
							forwardAsGroupNoCaption(itemId);
						}, &st::menuIconCaptionHide);
					}
					if (!fwdSubmenu->empty()) {
						_menu->addAction(tr::extras_ContextForward(tr::now), std::move(fwdSubmenu), &st::menuIconForward);
					}
				}

				ExtrasUi::AddRepeatMessageAction(
					_menu,
					item,
					HistoryView::Context::History,
					true);

				if (HistoryView::CanAddOfferToMessage(item)) {
					_menu->addAction(tr::lng_context_add_offer(tr::now), [=] {
						Api::AddOfferToMessage(_controller->uiShow(), itemId);
					}, &st::menuIconTagSell);
				}
				if (canDelete) {
					const auto callback = [=] {
						deleteAsGroup(itemId);
					};
					if (item->isUploading()) {
						if (item->media()
							&& item->media()->allowsEditCaption()) {
							_menu->addAction(
								tr::lng_context_upload_edit_caption(tr::now),
								[=] { editCaptionUploadLayer(item); },
								&st::menuIconEdit);
						}
						_menu->addAction(tr::lng_context_cancel_upload(tr::now), callback, &st::menuIconCancel);
					} else {
						_menu->addAction(Ui::DeleteMessageContextAction(
							_menu->menu(),
							callback,
							item->ttlDestroyAt(),
							[=] { _menu = nullptr; }));
					}
				}
				if (!canBlockSender && canReport) {
					_menu->addAction(tr::lng_context_report_msg(tr::now), [=] {
						reportAsGroup(itemId);
					}, &st::menuIconReport);
				}
				HistoryView::AddEphemeralMessageActions(
					_menu,
					_controller->uiShow(),
					item);
			}
			addSelectMessageAction(partItemOrLeader);
			if (isUponSelected != -2) {
				HistoryView::AddEphemeralAboutAction(_menu, item);
			}
			if (isUponSelected != -2 && canBlockSender) {
				_menu->addAction(tr::lng_profile_block_user(tr::now), [=] {
					blockSenderAsGroup(itemId);
				}, &st::menuIconBlock);
			}
		} else if (Element::Moused()) {
			addSelectMessageAction(Element::Moused()->data());
		}
	}

	if (_dragStateItem) {
		const auto view = viewByItem(_dragStateItem);
		const auto textItem = view ? view->textItem() : _dragStateItem;
		const auto wasAmount = _menu->items().size();
		HistoryView::AddEmojiPacksAction(
			_menu,
			textItem ? textItem : _dragStateItem,
			HistoryView::EmojiPacksSource::Message,
			_controller);
		const auto added = (_menu->items().size() > wasAmount);
		HistoryView::AddSelectRestrictionAction(
			_menu,
			textItem ? textItem : _dragStateItem,
			!added);
	}
	if (leaderOrSelf
		&& anchorInfoPlacement == HistoryView::ContextMenuAnchorInfoPlacement::Bottom) {
		if (!_menu->empty()) {
			_menu->addSeparator(&st::expandedMenuSeparator);
		}
		if (Api::WhoReactedExists(leaderOrSelf, Api::WhoReactedList::All)) {
			[[maybe_unused]] const auto added = HistoryView::AddContextMenuAnchorInfo(
				_menu,
				this,
				leaderOrSelf,
				_controller);
		} else {
			HistoryView::MaybeAddWhenEditedForwardedAction(
				_menu,
				leaderOrSelf,
				viewByItem(leaderOrSelf),
				_controller,
				false);
		}
	}
	_menu->menu()->clearLastSeparator();

	if (!_menu->empty() && rateTranscriptionItem) {
		_menu->insertAction(
			(anchorInfoPlacement == HistoryView::ContextMenuAnchorInfoPlacement::Top)
				? anchorInfoActions
				: 0,
			base::make_unique_q<Menu::RateTranscribe>(
			_menu,
			_menu->st().menu,
			Menu::RateTranscribeCallbackFactory(rateTranscriptionItem)));
	}
	};

	createMenu(HistoryView::ContextMenuAnchorInfoPlacement::Bottom);

	if (!pollOptionLink.isEmpty() && leaderOrSelf && !_menu->empty()) {
		const auto pollItemId = leaderOrSelf->fullId();
		_menu->stashContent([=](not_null<Ui::PopupMenu*> menu) {
			HistoryView::FillPollOptionPage(
				menu,
				&session->data(),
				pollItemId,
				pollOptionLink,
				_controller,
				[=] {
					_widget->replyToMessage({
						.messageId = pollItemId,
						.pollOption = pollOptionLink,
					});
				});
		});
	}

	if (leaderOrSelf && !_menu->empty()) {
		const auto media = leaderOrSelf->media();
		const auto poll = media ? media->poll() : nullptr;
		if (poll && !poll->closed()) {
			if (poll->hideResultsUntilClose()) {
				HistoryView::InsertPollHiddenResultsLabel(_menu.get());
			}
			HistoryView::InsertPollVoteRestrictionsLabel(
				_menu.get(),
				leaderOrSelf,
				poll);
		}
	}

	if (_menu->empty()) {
		_menu = nullptr;
		return;
	}
	using namespace HistoryView::Reactions;
	const auto desiredPosition = e->globalPos();
	const auto reactItem = Element::Hovered()
		? Element::Hovered()->data().get()
		: Element::Moused()
		? Element::Moused()->data().get()
		: nullptr;
	const auto prepareMenu = [&](not_null<Ui::PopupMenu*> menu) {
		if (reactItem) {
			const auto attached = AttachSelectorToMenu(
				menu,
				controller,
				desiredPosition,
				reactItem,
				[=](ChosenReaction reaction) { reactionChosen(reaction); },
				ItemReactionsAbout(reactItem));
			if (attached != AttachSelectorResult::Skipped) {
				return attached;
			}
		}
		if (!menu->prepareGeometryFor(desiredPosition)) {
			return AttachSelectorResult::Failed;
		}
		return AttachSelectorResult::Skipped;
	};
	auto attached = prepareMenu(_menu.get());
	if (attached == AttachSelectorResult::Failed) {
		_menu = nullptr;
		return;
	}
	if (leaderOrSelf
		&& HistoryView::ResolveContextMenuAnchorInfoPlacement(_menu.get())
			== HistoryView::ContextMenuAnchorInfoPlacement::Top) {
		createMenu(HistoryView::ContextMenuAnchorInfoPlacement::Top);
		if (_menu->empty()) {
			_menu = nullptr;
			return;
		}
		attached = prepareMenu(_menu.get());
		if (attached == AttachSelectorResult::Failed) {
			_menu = nullptr;
			return;
		}
	}
	_menu->animatePhaseValue(
	) | rpl::filter([](Ui::PopupMenu::AnimatePhase phase) {
		return (phase == Ui::PopupMenu::AnimatePhase::Shown);
	}) | rpl::take(1) | rpl::on_next([menu = _menu.get()] {
		menu->menu()->clearSelection();
	}, _menu->lifetime());
	_menu->popupPrepared();
	e->accept();
}

bool HistoryInner::hasCopyRestriction(HistoryItem *item) const {
	return !_peer->allowsForwarding() || (item && item->forbidsForward());
}

bool HistoryInner::hasCopyMediaRestriction(
		not_null<HistoryItem*> item) const {
	return hasCopyRestriction(item) || item->forbidsSaving();
}

bool HistoryInner::showCopyRestriction(HistoryItem *item) {
	if (!hasCopyRestriction(item)) {
		return false;
	}
	_controller->showToast(_peer->isBroadcast()
		? tr::lng_error_nocopy_channel(tr::now)
		: _peer->isUser()
		? tr::lng_error_nocopy_user(tr::now)
		: tr::lng_error_nocopy_group(tr::now));
	return true;
}

bool HistoryInner::showCopyMediaRestriction(not_null<HistoryItem*> item) {
	if (!hasCopyMediaRestriction(item)) {
		return false;
	}
	_controller->showToast(_peer->isBroadcast()
		? tr::lng_error_nocopy_channel(tr::now)
		: _peer->isUser()
		? tr::lng_error_nocopy_user(tr::now)
		: tr::lng_error_nocopy_group(tr::now));
	return true;
}

bool HistoryInner::hasCopyRestrictionForSelected() const {
	if (hasCopyRestriction()) {
		return true;
	}
	for (const auto &item : _selected) {
		if (item && item->forbidsForward()) {
			return true;
		}
	}
	const auto textItem = hasSelectedText()
		? _selectedTextItem
		: _widgetSelection->item();
	return textItem && textItem->forbidsForward();
}

bool HistoryInner::showCopyRestrictionForSelected() {
	for (const auto &item : _selected) {
		if (showCopyRestriction(item)) {
			return true;
		}
	}
	const auto textItem = hasSelectedText()
		? _selectedTextItem
		: _widgetSelection->item();
	return textItem && showCopyRestriction(textItem);
}

void HistoryInner::copySelectedText(bool withImageText) {
	if (showCopyRestrictionForSelected()) {
		return;
	}
	auto text = getSelectedTextParts();
	if (text.empty() && (!withImageText || text.images.empty())) {
		return;
	}
	HistoryView::CopySelection({
		.show = _controller->uiShow(),
		.session = &session(),
		.text = std::move(text),
		.blocks = getSelectedRichBlocks(),
		.withImageText = withImageText,
	});
}

void HistoryInner::editCaptionUploadLayer(not_null<HistoryItem*> item) {
	if (const auto view = viewByItem(item)) {
		if (item->isUploading()) {
			_controller->uiShow()->show(Box(Ui::EditCaptionBox, view));
		}
	}
}

void HistoryInner::savePhotoToFile(not_null<PhotoData*> photo) {
	const auto media = photo->activeMediaView();
	if (photo->isNull() || !media || !media->loaded()) {
		return;
	}

	auto filter = u"JPEG Image (*.jpg);;"_q + FileDialog::AllFilesFilter();
	FileDialog::GetWritePath(
		this,
		tr::lng_save_photo(tr::now),
		filter,
		filedialogDefaultName(u"photo"_q, u".jpg"_q),
		crl::guard(this, [=](const QString &result) {
			if (!result.isEmpty()) {
				media->saveToFile(result);
			}
		}));
}

void HistoryInner::copyContextImage(
		not_null<PhotoData*> photo,
		FullMsgId itemId) {
	const auto item = session().data().message(itemId);
	const auto media = photo->activeMediaView();
	const auto restricted = item
		? showCopyMediaRestriction(item)
		: IsServerMsgId(itemId.msg);
	if (photo->isNull() || !media || !media->loaded()) {
		return;
	} else if (!restricted) {
		media->setToClipboard();
	}
}

void HistoryInner::showStickerPackInfo(not_null<DocumentData*> document) {
	StickerSetBox::Show(_controller->uiShow(), document);
}

void HistoryInner::cancelContextDownload(not_null<DocumentData*> document) {
	document->cancel();
}

void HistoryInner::showContextInFolder(not_null<DocumentData*> document) {
	const auto filepath = document->filepath(true);
	if (!filepath.isEmpty()) {
		File::ShowInFolder(filepath);
	}
}

void HistoryInner::saveDocumentToFile(
		FullMsgId contextId,
		not_null<DocumentData*> document) {
	DocumentSaveClickHandler::SaveAndTrack(
		contextId,
		document,
		DocumentSaveClickHandler::Mode::ToNewFile);
}

void HistoryInner::openContextGif(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		if (const auto media = item->media()) {
			if (const auto document = media->document()) {
				_controller->openDocument(document, true, { itemId });
			}
		}
	}
}

void HistoryInner::saveContextGif(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		if (!hasCopyMediaRestriction(item)) {
			if (const auto media = item->media()) {
				if (const auto document = media->document()) {
					Api::ToggleSavedGif(
						_controller->uiShow(),
						document,
						item->fullId(),
						true);
				}
			}
		}
	}
}

void HistoryInner::copyContextText(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		if (!showCopyRestriction(item)) {
			if (const auto group = session().data().groups().find(item)) {
				TextUtilities::SetClipboardText(HistoryGroupText(group));
			} else {
				Iv::SetRichBlocksClipboard(
					HistoryItemText(item),
					HistoryItemRichBlocks(item),
					&session());
			}
		}
	}
}

void HistoryInner::forwardItem(FullMsgId itemId) {
	const auto weak = base::make_weak(this);
	Window::ShowNewForwardMessagesBox(_controller, { 1, itemId }, false, false, [=] {
		if (const auto strong = weak.get()) {
			strong->clearSelected();
		}
	});
}

void HistoryInner::forwardAsGroup(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		const auto weak = base::make_weak(this);
		Window::ShowNewForwardMessagesBox(
			_controller,
			session().data().itemOrItsGroup(item),
			false,
			false,
			[=] {
				if (const auto strong = weak.get()) {
					strong->clearSelected();
				}
			});
	}
}

void HistoryInner::forwardItemNoQuote(FullMsgId itemId) {
	const auto weak = base::make_weak(this);
	Window::ShowNewForwardMessagesBox(_controller, { 1, itemId }, true, false, [=] {
		if (const auto strong = weak.get()) {
			strong->clearSelected();
		}
	});
}

void HistoryInner::forwardAsGroupNoQuote(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		const auto weak = base::make_weak(this);
		Window::ShowNewForwardMessagesBox(
			_controller,
			session().data().itemOrItsGroup(item),
			true,
			false,
			[=] {
				if (const auto strong = weak.get()) {
					strong->clearSelected();
				}
			});
	}
}

void HistoryInner::forwardItemNoCaption(FullMsgId itemId) {
	const auto weak = base::make_weak(this);
	Window::ShowNewForwardMessagesBox(_controller, { 1, itemId }, false, true, [=] {
		if (const auto strong = weak.get()) {
			strong->clearSelected();
		}
	});
}

void HistoryInner::forwardAsGroupNoCaption(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		const auto weak = base::make_weak(this);
		Window::ShowNewForwardMessagesBox(
			_controller,
			session().data().itemOrItsGroup(item),
			false,
			true,
			[=] {
				if (const auto strong = weak.get()) {
					strong->clearSelected();
				}
			});
	}
}

void HistoryInner::deleteItem(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		deleteItem(item);
	}
}

void HistoryInner::deleteItem(not_null<HistoryItem*> item) {
	if (item->isUploading()) {
		_controller->cancelUploadLayer(item);
		return;
	}
	const auto list = HistoryItemsList{ item };
	if (CanCreateModerateMessagesBox(list)) {
		const auto opt = DefaultModerateMessagesBoxOptions();
		_controller->show(Box(
			CreateModerateMessagesBox,
			ModerateMessagesBoxEntry{ .items = list },
			nullptr,
			opt));
	} else {
		_controller->show(Box<DeleteMessagesBox>(item));
	}
}

void HistoryInner::deleteAsGroup(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		const auto group = session().data().groups().find(item);
		if (!group) {
			return deleteItem(item);
		} else if (CanCreateModerateMessagesBox(group->items)) {
			_controller->show(Box(
				CreateModerateMessagesBox,
				ModerateMessagesBoxEntry{ .items = group->items },
				nullptr,
				ModerateMessagesBoxOptions{}));
		} else {
			_controller->show(Box<DeleteMessagesBox>(
				&session(),
				session().data().itemsToIds(group->items)));
		}
	}
}

void HistoryInner::reportItem(FullMsgId itemId) {
	ShowReportMessageBox(_controller->uiShow(), _peer, { itemId.msg }, {});
}

void HistoryInner::reportAsGroup(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		const auto group = session().data().groups().find(item);
		const auto ids = group
			? (ranges::views::all(
				group->items
			) | ranges::views::transform([](const auto &i) {
				return i->fullId().msg;
			}) | ranges::to_vector)
			: std::vector<MsgId>{ 1, itemId.msg };
		ShowReportMessageBox(_controller->uiShow(), _peer, ids, {});
	}
}

void HistoryInner::blockSenderItem(FullMsgId itemId) {
	if ([[maybe_unused]] const auto item = session().data().message(itemId)) {
		_controller->show(Box(
			Window::BlockSenderFromRepliesBox,
			_controller,
			itemId));
	}
}

void HistoryInner::blockSenderAsGroup(FullMsgId itemId) {
	blockSenderItem(itemId);
}

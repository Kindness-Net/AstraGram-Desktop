/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/history_view_list_widget.h"
#include "history/view/history_view_item_animation.h"
#include "window/window_animation_snapshot.h"
#include "extras/ui/components/smooth_scroll.h"
#include "extras/data/conversation_cache.h"
#include "window/window_slide_animation.h"

#include "ui/chat/message_bubble.h"

#include "api/api_views.h"
#include "api/api_who_reacted.h"
#include "apiwrap.h"
#include "base/qt/qt_common_adapters.h"
#include "base/qt/qt_key_modifiers.h"
#include "base/unixtime.h"
#include "boxes/delete_messages_box.h"
#include "boxes/moderate_messages_box.h"
#include "boxes/premium_preview_box.h"
#include "boxes/send_gif_with_caption_box.h"
#include "chat_helpers/emoji_interactions.h"
#include "chat_helpers/message_field.h"
#include "chat_helpers/stickers_emoji_pack.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/core_settings.h"
#include "core/phone_click_handler.h"
#include "core/shortcuts.h"
#include "data/components/sponsored_messages.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_file_click_handler.h"
#include "data/data_folder.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_message_reactions.h"
#include "data/data_peer.h"
#include "data/data_peer_values.h"
#include "data/data_photo.h"
#include "data/data_poll.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/ui/dialogs_video_userpic.h"
#include "history/view/media/history_view_gram_transfer.h"
#include "history/view/media/history_view_media.h"
#include "history/view/media/history_view_sticker.h"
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
#include "history/view/history_view_element.h"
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
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "history/history_item_text.h"
#include "history/history_streamed_drafts.h"
#include "lang/lang_keys.h"
#include "lang/lang_tag.h"
#include "layout/layout_selection.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "media/player/media_player_instance.h"
#include "payments/payments_reaction_process.h"
#include "tgw/tgw_scroll.h"
#include "tgw/tgw_selection.h"
#include "tgw/tgw_touch.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/effects/path_shift_gradient.h"
#include "ui/effects/reaction_fly_animation.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/inactive_press.h"
#include "ui/power_saving.h"
#include "ui/rect.h"
#include "ui/screen_reader_mode.h"
#include "ui/ui_utility.h"
#include "window/section_widget.h"
#include "window/window_adaptive.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_extras_styles.h"
#include "styles/style_window.h" // columnMaximalWidthLeft

#include <QtCore/QMimeData>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>

// AyuGram includes
#include "extras/extras_settings.h"
#include "extras/features/filters/filters_cache_controller.h"
#include "extras/utils/telegram_helpers.h"


#include "history/view/history_view_list_widget_internal.h"

namespace HistoryView {

void ListWidget::keyPressEvent(QKeyEvent *e) {
	const auto key = e->key();
	const auto modifiers = e->modifiers()
		& ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
	const auto hasModifiers = (modifiers != Qt::NoModifier);
	if (_middleClickAutoscroll.active() && key == Qt::Key_Escape) {
		_middleClickAutoscroll.stop();
		return;
	}

	const auto count = accessibilityChildCount();
	if (count > 0 && Ui::ScreenReaderModeActive()) {
		if (_accessibilityFocusedItem) {
			const auto elements = accessibleElements();
			const auto barIndex
				= accessibilityUnreadBarIndex();
			if (AccessibilityItemAtIndex(
					_accessibilityFocusedIndex,
					elements,
					barIndex) != _accessibilityFocusedItem) {
				// The focused item is still the same message, but
				// its index in accessibleElements() shifted (the list
				// was mutated since the last navigation, possibly by
				// an unread bar appearing right at the cached index).
				// Repair the cached index in-place without emitting a
				// focus change — the framework still thinks the
				// focused child is _accessibilityFocusedItem and we
				// are only catching up our bookkeeping. If the item
				// is not in the loaded slice anymore the index is
				// invalidated instead: selection and media actions
				// dispatch by index, and a stale one would silently
				// operate on whatever unrelated row occupies it now.
				_accessibilityFocusedIndex = -1;
				for (auto i = 0, n = int(elements.size());
					i < n; ++i) {
					if (elements[i]->data().get()
						== _accessibilityFocusedItem) {
						_accessibilityFocusedIndex =
							(barIndex >= 0 && i >= barIndex)
							? (i + 1)
							: i;
						break;
					}
				}
			}
		} else if (_accessibilityFocusedIndex >= 0) {
			// A nonnegative index with no cached item means the unread
			// bar was focused. Follow the bar to wherever it sits now
			// (rows inserted or removed above shift its index), or
			// invalidate the focus when the bar is gone: the row that
			// occupies the old index was never announced to the user.
			_accessibilityFocusedIndex = accessibilityUnreadBarIndex();
		}
		const auto plainKey = (modifiers == Qt::NoModifier);
		const auto shiftRange = (modifiers == Qt::ShiftModifier)
			&& (key == Qt::Key_Up || key == Qt::Key_Down);
		auto newIndex = _accessibilityFocusedIndex;
		switch (key) {
		case Qt::Key_Down:
			if (plainKey || shiftRange) {
				newIndex = std::min(
					(newIndex < 0)
						? accessibilityNewestIndex(count)
						: (newIndex + 1),
					count - 1);
			}
			break;
		case Qt::Key_Up:
			if (plainKey || shiftRange) {
				newIndex = std::max(
					(newIndex < 0)
						? accessibilityNewestIndex(count)
						: (newIndex - 1),
					0);
			}
			break;
		case Qt::Key_PageDown: {
			if (plainKey) {
				const auto pageHeight = _visibleBottom - _visibleTop;
				auto remaining = pageHeight;
				while (newIndex + 1 < count && remaining > 0) {
					++newIndex;
					const auto rect = accessibilityChildRect(newIndex);
					remaining -= rect.height();
				}
			}
			break;
		}
		case Qt::Key_PageUp: {
			if (plainKey) {
				const auto pageHeight = _visibleBottom - _visibleTop;
				auto remaining = pageHeight;
				while (newIndex - 1 >= 0 && remaining > 0) {
					--newIndex;
					const auto rect = accessibilityChildRect(newIndex);
					remaining -= rect.height();
				}
			}
			break;
		}
		case Qt::Key_Home:
			if (plainKey) {
				newIndex = 0;
			}
			break;
		case Qt::Key_End:
			if (plainKey) {
				newIndex = count - 1;
			}
			break;
		default:
			break;
		}
		if (newIndex != _accessibilityFocusedIndex
			&& newIndex >= 0
			&& newIndex < count) {
			const auto elements = accessibleElements();
			const auto barIndex
				= accessibilityUnreadBarIndex();
			const auto item = AccessibilityItemAtIndex(
				newIndex,
				elements,
				barIndex);
			_explicitNavigations.fire(item ? item->fullId() : FullMsgId());
			if (shiftRange) {
				extendAccessibilitySelection(
					_accessibilityFocusedIndex,
					newIndex);
			} else {
				_accessibilitySelectionAnchor = nullptr;
			}
			setAccessibilityFocusedItem(newIndex, item);

			const auto rect = accessibilityChildRect(newIndex);
			if (!rect.isEmpty()) {
				if (rect.top() < _visibleTop) {
					_delegate->listScrollTo(rect.top());
				} else if (rect.bottom() > _visibleBottom) {
					_delegate->listScrollTo(
						rect.bottom()
							- (_visibleBottom - _visibleTop));
				}
			}

			if (markingMessagesRead() && item) {
				_delegate->listMarkReadTill(item);
			}

			e->accept();
			return;
		}

		if (shiftRange) {
			e->accept();
			return;
		}

		if (key == Qt::Key_Space) {
			// Ctrl+Space toggles selection of the focused message and
			// thereby enters "selection mode". While any message stays
			// selected, plain Space keeps toggling (mirroring how mouse
			// clicks work for sighted users once selection is active);
			// with nothing selected it plays/pauses the focused media.
			if (modifiers == Qt::ControlModifier) {
				_accessibilitySelectionAnchor = nullptr;
				toggleMessageSelection();
				e->accept();
				return;
			} else if (modifiers == Qt::NoModifier) {
				if (hasSelectedItems()) {
					_accessibilitySelectionAnchor = nullptr;
					toggleMessageSelection();
				} else {
					playPauseFocusedMedia();
				}
				e->accept();
				return;
			}
		}
	}

	if (key == Qt::Key_Escape || key == Qt::Key_Back) {
		if (hasSelectedText()
			|| hasSelectedItems()
			|| _widgetSelection->has()) {
			cancelSelection();
		} else {
			_delegate->listCancelRequest();
		}
	} else if (e == QKeySequence::Copy
		&& canCopySelected()
		&& !showCopyRestriction()
		&& (_widgetSelection->has() || !hasCopyRestrictionForSelected())) {
		copySelectedText();
	} else if (IsCopyWithImageTextShortcut(e, &session())
		&& canCopySelected()
		&& !showCopyRestriction()
		&& (_widgetSelection->has() || !hasCopyRestrictionForSelected())) {
		copySelectedText(true);
#ifdef Q_OS_MACOS
	} else if (key == Qt::Key_E
		&& e->modifiers().testFlag(Qt::ControlModifier)
		&& !showCopyRestriction()
		&& !hasCopyRestrictionForSelected()) {
		TextUtilities::SetClipboardText(getSelectedText(), QClipboard::FindBuffer);
#endif // Q_OS_MACOS
	} else if (e == QKeySequence::Delete || key == Qt::Key_Backspace) {
		_delegate->listDeleteRequest();
	} else if (KeyboardTextSelection::IsExtendKey(key)
		&& (e->modifiers() & Qt::ShiftModifier)
		&& hasSelectedText()) {
		const auto view = viewForItem(_selectedTextItem);
		const auto next = view
			? _keyboardTextSelection.extend(
				view,
				_selectedTextSelection,
				key,
				e->modifiers())
			: std::optional<MessageSelection>();
		if (next) {
			setTextSelection(view, *next);
			e->accept();
		} else {
			e->ignore();
		}
	} else if (!hasModifiers
		&& ((key == Qt::Key_Up)
			|| (key == Qt::Key_Down)
			|| (key == Qt::Key_PageUp)
			|| (key == Qt::Key_PageDown))) {
		_scrollKeyEvents.fire(std::move(e));
	} else if (((key == Qt::Key_O)
		&& (modifiers == Qt::ControlModifier))
		|| (!(modifiers & ~Qt::ShiftModifier)
			&& key != Qt::Key_Shift)) {
		_delegate->listTryProcessKeyInput(e);
	} else {
		e->ignore();
	}
}

auto ListWidget::scrollKeyEvents() const
-> rpl::producer<not_null<QKeyEvent*>> {
	return _scrollKeyEvents.events();
}

void ListWidget::mouseDoubleClickEvent(QMouseEvent *e) {
	registerReadMetricsActivity();
	mouseActionStart(e->globalPos(), e->button());
	trySwitchToWordSelection();
	if (!ClickHandler::getActive()
		&& !ClickHandler::getPressed()
		&& (_mouseCursorState == CursorState::None
			|| _mouseCursorState == CursorState::Date)
		&& _selected.empty()
		&& _overElement
		&& (_overElement->data()->isRegular()
			|| CanReplyToEphemeral(_overElement->data())
			|| (_overElement->data()->history()->peer->isSecretChat()
				&& _overElement->data()->canBeSelected()))) {
		mouseActionCancel();
		switch (CurrentQuickAction()) {
		case DoubleClickQuickAction::Reply: {
			replyToMessageRequestNotify({ _overElement->data()->fullId() });
		} break;
		case DoubleClickQuickAction::React: {
			toggleFavoriteReaction(_overElement);
		} break;
		default: break;
		}
	}
}

void ListWidget::toggleFavoriteReaction(not_null<Element*> view) const {
	const auto item = view->data();
	const auto favorite = session().data().reactions().favoriteId();
	if (_delegate->listShowReactPremiumError(item, favorite)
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

void ListWidget::trySwitchToWordSelection() {
	auto selectingSome = (_mouseAction == MouseAction::Selecting)
		&& hasSelectedText();
	auto willSelectSome = (_mouseAction == MouseAction::None)
		&& !hasSelectedItems();
	auto checkSwitchToWordSelection = _overElement
		&& (_mouseSelectType == TextSelectType::Letters)
		&& (selectingSome || willSelectSome);
	if (checkSwitchToWordSelection) {
		switchToWordSelection();
	}
}

void ListWidget::switchToWordSelection() {
	Expects(_overElement != nullptr);

	StateRequest request;
	request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
	auto dragState = _overElement->textState(_pressState.point, request);
	if (dragState.cursor != CursorState::Text) {
		return;
	}
	_mouseTextAnchor = dragState;
	_mouseSelectType = TextSelectType::Words;
	if (_mouseAction == MouseAction::None) {
		_mouseAction = MouseAction::Selecting;
		setTextSelection(
			_overElement,
			_overElement->selectionFromStates(
				_mouseTextAnchor,
				dragState,
				_mouseSelectType));
	}
	mouseActionUpdate();

	_trippleClickPoint = _mousePosition;
	_trippleClickStartTime = crl::now();
}

void ListWidget::validateTrippleClickStartTime() {
	if (_trippleClickStartTime) {
		const auto elapsed = (crl::now() - _trippleClickStartTime);
		if (elapsed >= QApplication::doubleClickInterval()) {
			_trippleClickStartTime = 0;
		}
	}
}

void ListWidget::contextMenuEvent(QContextMenuEvent *e) {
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

void ListWidget::setupHighlightedMenuShortcut() {
	_highlighter.highlightingValue() | rpl::on_next([=](bool active) {
		Shortcuts::SetHighlightedMenuShortcut(this, active);
	}, lifetime());
	Shortcuts::Requests(
	) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
		if (!isVisible()
			|| !window()->isActiveWindow()
			|| !controllerOrNull()
			|| controller()->isLayerShown()) {
			return;
		}
		const auto highlighted = _highlighter.highlightedId();
		const auto id = highlighted
			? highlighted
			: controller()->activeChatEntryCurrent().fullId;
		if (id
			&& (highlighted || viewForItem(id))
			&& request->check(
				Shortcuts::Command::ShowHighlightedMessageMenu,
				highlighted ? 2 : 1)) {
			request->handle([=] {
				if (const auto view = viewForItem(id)) {
					showHighlightedMenu(view);
					return true;
				}
				return false;
			});
		}
	}, lifetime());
}

void ListWidget::showHighlightedMenu(not_null<Element*> view) {
	if (view->isHiddenByGroup()) {
		const auto group = session().data().groups().find(view->data());
		const auto leader = group
			? viewForItem(group->items.front())
			: nullptr;
		if (!leader) {
			return;
		}
		view = leader;
	}
	const auto local = view->countGeometry().translated(0, itemTop(view));
	if (!visibleRegion().intersects(local)) {
		return;
	}
	const auto point = QPoint(rect::center(local).x(), rect::bottom(local));
	auto event = QContextMenuEvent(
		QContextMenuEvent::Keyboard,
		point,
		mapToGlobal(point));
	showContextMenu(&event, false, HighlightedMenuTarget{ view, local });
	_widgetSelection->watch(_menu.get());
}

void ListWidget::showContextMenu(
		QContextMenuEvent *e,
		bool showFromTouch,
		std::optional<HighlightedMenuTarget> highlighted) {
	if (!controllerOrNull()) {
		// Every entry of this menu needs a window, like in the chat preview.
		return;
	}
	if (e->reason() == QContextMenuEvent::Mouse) {
		mouseActionUpdate(e->globalPos());
	} else if (e->reason() == QContextMenuEvent::Keyboard
		&& !highlighted
		&& _accessibilityFocusedItem) {
		_overItemExact = _accessibilityFocusedItem;
		if (const auto view = viewForItem(_accessibilityFocusedItem)) {
			_overElement = view;
		}
	}

	const auto link = highlighted ? nullptr : ClickHandler::getActive();
	if (controller()->showFrozenError()) {
		return;
	} else if (link
		&& !link->property(
			kSendReactionEmojiProperty).value<Data::ReactionId>().empty()
		&& _reactionsManager
		&& _reactionsManager->showContextMenu(
			this,
			e,
			session().data().reactions().favoriteId())) {
		return;
	}
	const auto overItem = highlighted
		? highlighted->view->data().get()
		: _overItemExact
		? _overItemExact
		: _overElement
		? _overElement->data().get()
		: nullptr;
	if (link
		&& link->property(kFastShareProperty).value<bool>()
		&& overItem) {
		if (const auto view = viewForItem(overItem)) {
			const auto rightSize = view->rightActionSize().value_or(QSize());
			const auto parameters = view->reactionButtonParameters({}, {});
			const auto reactionsSkip = view->embedReactionsInBubble()
				? 0
				: parameters.reactionsHeight;
			const auto top = itemTop(view)
				+ view->height()
				- reactionsSkip
				- parameters.keyboardHeight
				- _visibleTop
				- rightSize.height();
			const auto right = rect::right(view->innerGeometry())
				- st::historyFastShareLeft
				- rightSize.width();
			ShowTopPeersSelector(
				this,
				controller()->uiShow(),
				overItem->fullId(),
				parentWidget()->mapToGlobal(QPoint(right, top)));
			return;
		}
	}
	const auto clickedReaction = Reactions::ReactionIdOfLink(link);
	const auto linkPhoneNumber = link
		? link->property(kPhoneNumberLinkProperty).toString()
		: QString();
	const auto linkUserpicPeerId = (link && _overSenderUserpicItemId)
		? PeerId(link->property(kPeerLinkPeerIdProperty).toULongLong())
		: PeerId();
	_whoReactedMenuLifetime.destroy();
	const auto leaderOrSelf = [&]() -> HistoryItem* {
		if (!overItem) {
			return nullptr;
		}
		const auto group = session().data().groups().find(overItem);
		return group ? group->items.front().get() : overItem;
	}();
	if (!clickedReaction.empty() && leaderOrSelf) {
		if (clickedReaction.paid()) {
			Payments::ShowPaidReactionDetails(
				controller(),
				leaderOrSelf,
				viewForItem(leaderOrSelf),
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
				controller(),
				_whoReactedMenuLifetime);
			e->accept();
			return;
		} else if (HistoryView::ShowReactionPreview(
				controller(),
				leaderOrSelf->fullId(),
				clickedReaction)) {
			return;
		}
	}
	if (!linkPhoneNumber.isEmpty()) {
		PhoneClickHandler(&session(), linkPhoneNumber).onClick(
			prepareClickContext(
				Qt::LeftButton,
				_overItemExact ? _overItemExact->fullId() : FullMsgId()));
		return;
	} else if (linkUserpicPeerId) {
		_menu = _delegate->listFillSenderUserpicMenu(linkUserpicPeerId);
		if (_menu) {
			Window::AddSenderUserpicModerateAction(
				controller(),
				session().data().message(_overSenderUserpicItemId),
				Ui::Menu::CreateAddActionCallback(_menu.get()));
			_menu->setForcedOrigin(Ui::PanelAnimation::Origin::BottomLeft);
			_menu->popup(e->globalPos());
			e->accept();
			return;
		}
	}

	auto request = ContextMenuRequest(controller());

	if (highlighted) {
		request.view = highlighted->view;
		request.item = overItem;
		request.pointState = PointState::Inside;
	} else {
		request.link = link;
		request.view = _overElement;
		request.item = overItem;
		request.pointState = _overState.pointState;
		request.quote = (_overElement
			&& _selectedTextItem == _overElement->data())
			? _overElement->selectedReplyQuote(_selectedTextSelection)
			: SelectedQuote();
		request.selectedText = _selectedText;
		request.selectedItems = collectSelectedItems();
		const auto hasSelection = !request.selectedItems.empty()
			|| !request.selectedText.empty();
		request.overSelection = (showFromTouch && hasSelection)
			|| (_overElement
				&& isInsideSelection(_overElement, overItem, _overState));
	}

	_menu = FillContextMenu(this, request);
	if (_menu->empty()) {
		_menu = nullptr;
		return;
	}

	using namespace HistoryView::Reactions;
	const auto desiredPosition = e->globalPos();
	const auto reactItem = highlighted
		? overItem
		: _overElement
		? _overElement->data().get()
		: nullptr;
	auto reactionTop = std::optional<int>();
	const auto prepareMenu = [&](not_null<Ui::PopupMenu*> menu) {
		if (reactItem) {
			const auto attached = AttachSelectorToMenu(
				menu,
				controller(),
				desiredPosition,
				reactItem,
				[=](ChosenReaction reaction) { reactionChosen(reaction); },
				ItemReactionsAbout(reactItem),
				&reactionTop);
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
	if (request.item
		&& ResolveContextMenuAnchorInfoPlacement(_menu.get())
			== ContextMenuAnchorInfoPlacement::Top) {
		_menu = FillContextMenu(
			this,
			request,
			ContextMenuAnchorInfoPlacement::Top);
		if (_menu->empty()) {
			_menu = nullptr;
			return;
		}
		reactionTop.reset();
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
	if (highlighted) {
		HistoryView::PopupAtHighlightedMessage(
			_menu.get(),
			this,
			highlighted->bounds,
			highlighted->view->hasRightLayout(),
			reactionTop);
	} else {
		_menu->popupPrepared();
	}
	e->accept();
}

void ListWidget::reactionChosen(ChosenReaction reaction) {
	const auto item = session().data().message(reaction.context);
	if (!item) {
		return;
	} else if (reaction.id.paid()) {
		Payments::ShowPaidReactionDetails(
			controller(),
			item,
			viewForItem(item),
			HistoryReactionSource::Selector);
		return;
	} else if (_delegate->listShowReactPremiumError(item, reaction.id)) {
		if (_menu) {
			_menu->hideMenu();
		}
		return;
	}
	item->toggleReaction(reaction.id, HistoryReactionSource::Selector);
	if (!ranges::contains(item->chosenReactions(), reaction.id)) {
		return;
	} else if (const auto view = viewForItem(item)) {
		const auto geometry = reaction.localGeometry.isEmpty()
			? mapFromGlobal(reaction.globalGeometry)
			: reaction.localGeometry;
		if (const auto top = itemTop(view); top >= 0) {
			view->animateReaction({
				.id = reaction.id,
				.flyIcon = reaction.icon,
				.flyFrom = geometry.translated(0, -top),
				.haptic = true,
			});
		}
	}
}

void ListWidget::mousePressEvent(QMouseEvent *e) {
	_widgetSelection->listPress(e->button(), bool(_menu));
	if (_menu) {
		e->accept();
		return; // ignore mouse press, that was hiding context menu
	}
	if (_overlayHost) {
		_overlayHost->handleClickOutside(e->pos());
	}
	if (_middleClickAutoscroll.active()) {
		_middleClickAutoscroll.stop();
		e->accept();
		return;
	}
	if (e->button() == Qt::MiddleButton) {
		mouseActionCancel();
		ClickHandler::unpressed();
		_middleClickAutoscroll.toggleOrBeginHold(e->globalPos());
		e->accept();
		return;
	}
	_mouseActive = true;
	registerReadMetricsActivity();
	mouseActionStart(e->globalPos(), e->button());
}

void ListWidget::onTouchScrollTimer() {
	auto nowTime = crl::now();
	if (_touchScrollState == Ui::TouchScrollState::Acceleration && _touchWaitingAcceleration && (nowTime - _touchAccelerationTime) > 40) {
		_touchScrollState = Ui::TouchScrollState::Manual;
		touchResetSpeed();
	} else if (_touchScrollState == Ui::TouchScrollState::Auto || _touchScrollState == Ui::TouchScrollState::Acceleration) {
		const auto elapsed = int(nowTime - _touchTime);
		const auto delta = _touchSpeed * elapsed / 1000;
		const auto consumedHorizontal = consumeScrollAction(
			delta,
			Qt::NoScrollPhase,
			_touchPos);
		if (consumedHorizontal) {
			_horizontalScrollLocked = true;
		} else if (!_horizontalScrollLocked && delta.y()) {
			Tgw::ListScroll::Input(this);
		}
		const auto weak = base::make_weak(this);
		const auto hasScrolled = consumedHorizontal
			|| (!_horizontalScrollLocked
				&& _touchElastic.fling(delta));
		if (!weak) {
			return;
		}
		if (_touchSpeed.isNull() || !hasScrolled) {
			_touchScrollState = Ui::TouchScrollState::Manual;
			_touchScroll = false;
			_horizontalScrollLocked = false;
			_touchScrollTimer.cancel();
			_touchElastic.finish();
			if (!weak) {
				return;
			}
		} else {
			_touchTime = nowTime;
		}
		touchDeaccelerate(elapsed);
	}
}

void UpdateTouchSpeed(
		QPoint &speed,
		crl::time &speedTime,
		QPoint &prevPos,
		bool &prevPosValid,
		QPoint pos,
		Ui::TouchScrollState state) {
	const auto nowTime = crl::now();
	if (prevPosValid) {
		const int elapsed = nowTime - speedTime;
		if (elapsed) {
			const QPoint newPixelDiff = (pos - prevPos);
			const QPoint pixelsPerSecond = newPixelDiff * (1000 / elapsed);

			// fingers are inacurates, we ignore small changes to avoid stopping the autoscroll because
			// of a small horizontal offset when scrolling vertically
			const int newSpeedY = (std::abs(pixelsPerSecond.y())
				> Ui::kFingerAccuracyThreshold)
				? pixelsPerSecond.y()
				: 0;
			const int newSpeedX = (std::abs(pixelsPerSecond.x())
				> Ui::kFingerAccuracyThreshold)
				? pixelsPerSecond.x()
				: 0;
			if (state == Ui::TouchScrollState::Auto) {
				const int oldSpeedY = speed.y();
				const int oldSpeedX = speed.x();
				if ((oldSpeedY <= 0 && newSpeedY <= 0) || ((oldSpeedY >= 0 && newSpeedY >= 0)
					&& (oldSpeedX <= 0 && newSpeedX <= 0)) || (oldSpeedX >= 0 && newSpeedX >= 0)) {
					speed.setY(std::clamp(
						(oldSpeedY + (newSpeedY / 4)),
						-Ui::kMaxScrollAccelerated,
						+Ui::kMaxScrollAccelerated));
					speed.setX(std::clamp(
						(oldSpeedX + (newSpeedX / 4)),
						-Ui::kMaxScrollAccelerated,
						+Ui::kMaxScrollAccelerated));
				} else {
					speed = QPoint();
				}
			} else {
				// we average the speed to avoid strange effects with the last delta
				if (!speed.isNull()) {
					speed.setX(std::clamp(
						(speed.x() / 4) + (newSpeedX * 3 / 4),
						-Ui::kMaxScrollFlick,
						+Ui::kMaxScrollFlick));
					speed.setY(std::clamp(
						(speed.y() / 4) + (newSpeedY * 3 / 4),
						-Ui::kMaxScrollFlick,
						+Ui::kMaxScrollFlick));
				} else {
					speed = QPoint(newSpeedX, newSpeedY);
				}
			}
		}
	} else {
		prevPosValid = true;
	}
	speedTime = nowTime;
	prevPos = pos;
}

void ListWidget::touchUpdateSpeed() {
	UpdateTouchSpeed(
		_touchSpeed,
		_touchSpeedTime,
		_touchPrevPos,
		_touchPrevPosValid,
		_touchPos,
		_touchScrollState);
}

void ListWidget::touchResetSpeed() {
	_touchSpeed = QPoint();
	_touchPrevPosValid = false;
}

void ListWidget::touchDeaccelerate(int32 elapsed) {
	int32 x = _touchSpeed.x();
	int32 y = _touchSpeed.y();
	_touchSpeed.setX((x == 0)
		? x
		: (x > 0)
		? std::max(0, x - elapsed)
		: std::min(0, x + elapsed));
	_touchSpeed.setY((y == 0)
		? y
		: (y > 0)
		? std::max(0, y - elapsed)
		: std::min(0, y + elapsed));
}

void ListWidget::touchEvent(QTouchEvent *e) {
	const auto bridge = Tgw::TouchBridge();
	if (e->type() == QEvent::TouchCancel) { // cancel
		if (!_touchInProgress) return;
		_touchInProgress = false;
		_touchSelectTimer.cancel();
		_touchScroll = _touchSelect = false;
		_horizontalScrollLocked = false;
		_touchScrollState = Ui::TouchScrollState::Manual;
		_touchScrollTimer.cancel();
		touchResetSpeed();
		_touchMaybeSelecting = false;
		mouseActionCancel();
		_widgetTouch->cancel();
		_touchElastic.finish(true);
		return;
	}

	if (!e->touchPoints().isEmpty()) {
		_touchPrevPos = _touchPos;
		_touchPos = e->touchPoints().cbegin()->screenPos().toPoint();
	}
	registerReadMetricsActivity();

	switch (e->type()) {
	case QEvent::TouchBegin: {
		_widgetSelection->dismiss();
		if (_menu) {
			e->accept();
			return; // ignore mouse press, that was hiding context menu
		}
		_widgetTouch->retire();
		if (_touchInProgress) return;
		if (e->touchPoints().isEmpty()) return;

		_touchInProgress = true;
		_horizontalScrollLocked = false;
		if (_touchScrollState == Ui::TouchScrollState::Auto) {
			sendingLandingUserScroll();
			_touchMaybeSelecting = false;
			_touchScrollState = Ui::TouchScrollState::Acceleration;
			_touchWaitingAcceleration = true;
			_touchAccelerationTime = crl::now();
			touchUpdateSpeed();
			_touchStart = _touchPos;
		} else {
			_touchScroll = false;
			if (!_widgetTouch->begin(_touchPos)) {
				_touchMaybeSelecting = true;
				_touchSelectTimer.callOnce(QApplication::startDragTime());
			}
		}
		_touchSelect = false;
		_touchStart = _touchPrevPos = _touchPos;
	} break;

	case QEvent::TouchUpdate: {
		if (!_touchInProgress) return;
		const auto widget = _widgetTouch->update(_touchPos);
		if (widget == false) {
			return;
		} else if (_touchSelect) {
			mouseActionUpdate(_touchPos);
		} else if (!_touchScroll
			&& widget.value_or((_touchPos - _touchStart).manhattanLength()
				>= QApplication::startDragDistance())) {
			_touchSelectTimer.cancel();
			_touchMaybeSelecting = false;
			_touchScroll = true;
			sendingLandingUserScroll();
			_touchElastic.start(_touchPos - _touchStart);
			touchUpdateSpeed();
		}
		if (_touchScroll) {
			if (_touchScrollState == Ui::TouchScrollState::Manual) {
				touchScrollUpdated(_touchPos);
			} else if (_touchScrollState == Ui::TouchScrollState::Acceleration) {
				touchUpdateSpeed();
				_touchAccelerationTime = crl::now();
				if (_touchSpeed.isNull()) {
					_touchScrollState = Ui::TouchScrollState::Manual;
				}
			}
		}
	} break;

	case QEvent::TouchEnd: {
		if (!_touchInProgress) {
			return;
		}
		_touchInProgress = false;
		auto weak = base::make_weak(this);
		const auto notMoved = (_touchPos - _touchStart).manhattanLength()
			< QApplication::startDragDistance();
		const auto widget = _widgetTouch->end(_touchPos);
		_touchScroll = widget.value_or(_touchScroll);
		if (_touchSelect) {
			if (notMoved || _touchMaybeSelecting.current()) {
				mouseActionFinish(_touchPos, Qt::RightButton);
				auto contextMenu = QContextMenuEvent(
					QContextMenuEvent::Mouse,
					mapFromGlobal(_touchPos),
					_touchPos);
				showContextMenu(&contextMenu, true);
			}
			_touchScroll = false;
		} else if (_touchScroll) {
			_touchElastic.release();
			if (!weak) {
				return;
			}
			if (_touchScrollState == Ui::TouchScrollState::Manual) {
				_touchScrollState = Ui::TouchScrollState::Auto;
				_touchPrevPosValid = false;
				_touchScrollTimer.callEach(15);
				_touchTime = crl::now();
			} else if (_touchScrollState == Ui::TouchScrollState::Auto) {
				_touchScrollState = Ui::TouchScrollState::Manual;
				_horizontalScrollLocked = false;
				_touchScroll = false;
				touchResetSpeed();
				_touchElastic.finish();
			} else if (_touchScrollState == Ui::TouchScrollState::Acceleration) {
				_touchScrollState = Ui::TouchScrollState::Auto;
				_touchWaitingAcceleration = false;
				_touchPrevPosValid = false;
			}
		} else if (notMoved && !widget) { // One short tap is like left mouse click.
			mouseActionStart(_touchPos, Qt::LeftButton, true);
			mouseActionFinish(_touchPos, Qt::LeftButton);
		}
		if (weak) {
			_touchSelectTimer.cancel();
			_touchMaybeSelecting = false;
			_touchSelect = false;
		}
	} break;
	}
}

void ListWidget::mouseMoveEvent(QMouseEvent *e) {
	static auto lastGlobalPosition = e->globalPos();
	auto reallyMoved = (lastGlobalPosition != e->globalPos());
	if (_middleClickAutoscroll.active()) {
		if (reallyMoved) {
			_mouseActive = true;
			lastGlobalPosition = e->globalPos();
		}
		e->accept();
		return;
	}
	auto buttonsPressed = (e->buttons() & (Qt::LeftButton | Qt::MiddleButton));
	if (!buttonsPressed && _mouseAction != MouseAction::None) {
		mouseReleaseEvent(e);
	}
	if (reallyMoved) {
		_mouseActive = true;
		registerReadMetricsActivity();
		lastGlobalPosition = e->globalPos();
		if (!buttonsPressed
			|| (_scrollDateLink
				&& ClickHandler::getPressed() == _scrollDateLink)) {
			keepScrollDateForNow();
		}
	}
	mouseActionUpdate(e->globalPos());
}

void ListWidget::mouseReleaseEvent(QMouseEvent *e) {
	if (_middleClickAutoscroll.finishHold(e->button())) {
		e->accept();
		return;
	}
	if (_middleClickAutoscroll.active()) {
		_widgetTouch->mouseRelease(e->button());
		e->accept();
		return;
	}
	registerReadMetricsActivity();
	mouseActionFinish(e->globalPos(), e->button());
	_widgetTouch->mouseRelease(e->button());
	if (!rect().contains(e->pos())) {
		leaveEvent(e);
	}
}

void ListWidget::markReadMetricsStale() {
	_readMetricsStale = true;
	update();
}

void ListWidget::refreshReadMetricTags() {
	if (_readMetricsTracker) {
		_readMetricsTracker->refreshTags();
		markReadMetricsStale();
	}
}

void ListWidget::registerReadMetricsActivity() {
	if (_readMetricsTracker && countingReads()) {
		_readMetricsTracker->registerActivity();
	}
}

void ListWidget::touchScrollUpdated(const QPoint &screenPos) {
	_touchPos = screenPos;
	if (consumeScrollAction(
			_touchPos - _touchPrevPos,
			Qt::NoScrollPhase,
			_touchPos)) {
		_horizontalScrollLocked = true;
	} else if (!_horizontalScrollLocked) {
		if ((_touchPos - _touchPrevPos).y()) {
			Tgw::ListScroll::Input(this);
		}
		if (!_touchElastic.drag(_touchPos - _touchPrevPos)) {
			return;
		}
	}
	touchUpdateSpeed();
}

rpl::producer<bool> ListWidget::touchMaybeSelectingValue() const {
	return _touchMaybeSelecting.value();
}

void ListWidget::enterEventHook(QEnterEvent *e) {
	_mouseActive = true;
	mouseActionUpdate(QCursor::pos());
	return RpWidget::enterEventHook(e);
}

void ListWidget::leaveEventHook(QEvent *e) {
	if (_reactionsManager) {
		_reactionsManager->updateButton({ .cursorLeft = true });
	}
	if (_replyButtonManager) {
		_replyButtonManager->updateButton({});
	}
	if (const auto view = _overElement) {
		if (_overState.pointState != PointState::Outside) {
			repaintItem(view);
			_overState.pointState = PointState::Outside;
		}
	}
	ClickHandler::clearActive();
	Ui::Tooltip::Hide();
	if (!ClickHandler::getPressed() && _cursor != style::cur_default) {
		_cursor = style::cur_default;
		setCursor(_cursor);
	}
	_mouseActive = false;
	return RpWidget::leaveEventHook(e);
}

void ListWidget::updateDragSelection() {
	if (!_overState.itemId
		|| !_pressState.itemId
		|| hasSelectRestriction()) {
		clearDragSelection();
		return;
	} else if (_items.empty() || !_overElement || !_selectEnabled) {
		return;
	}
	const auto pressItem = session().data().message(_pressState.itemId);
	if (!pressItem) {
		return;
	}

	const auto overView = _overElement;
	const auto pressView = viewForItem(pressItem);
	const auto selectingUp = _delegate->listIsLessInOrder(
		overView->data(),
		pressItem);
	if (selectingUp != _dragSelectDirectionUp) {
		_dragSelectDirectionUp = selectingUp;
		_dragSelectAction = DragSelectAction::None;
	}
	const auto fromView = selectingUp ? overView : pressView;
	const auto tillView = selectingUp ? pressView : overView;
	const auto fromState = selectingUp ? _overState : _pressState;
	const auto tillState = selectingUp ? _pressState : _overState;
	updateDragSelection(fromView, fromState, tillView, tillState);
}

void ListWidget::onTouchSelect() {
	const auto bridge = Tgw::TouchBridge();
	_touchSelect = true;
	_touchMaybeSelecting = true;
	mouseActionStart(_touchPos, Qt::LeftButton, true);
}

void ListWidget::updateDragSelection(
		const Element *fromView,
		const MouseState &fromState,
		const Element *tillView,
		const MouseState &tillState) {
	Expects(fromView != nullptr || tillView != nullptr);

	const auto delta = QApplication::startDragDistance();

	const auto includeFrom = [&] (
			not_null<const Element*> view,
			const MouseState &state) {
		const auto bottom = view->height() - view->marginBottom();
		return (state.point.y() < bottom - delta);
	};
	const auto includeTill = [&] (
			not_null<const Element*> view,
			const MouseState &state) {
		const auto top = view->marginTop();
		return (state.point.y() >= top + delta);
	};
	const auto includeSingleItem = [&] (
			not_null<const Element*> view,
			const MouseState &state1,
			const MouseState &state2) {
		const auto top = view->marginTop();
		const auto bottom = view->height() - view->marginBottom();
		const auto y1 = std::min(state1.point.y(), state2.point.y());
		const auto y2 = std::max(state1.point.y(), state2.point.y());
		return (y1 < bottom - delta && y2 >= top + delta)
			? (y2 - y1 >= delta)
			: false;
	};

	const auto from = [&] {
		const auto result = fromView ? ranges::find(
			_items,
			fromView,
			[](auto view) { return view.get(); }) : end(_items);
		return (result == end(_items))
			? begin(_items)
			: (fromView == tillView || includeFrom(fromView, fromState))
			? result
			: (result + 1);
	}();
	const auto till = [&] {
		if (fromView == tillView) {
			return (from == end(_items))
				? from
				: includeSingleItem(fromView, fromState, tillState)
				? (from + 1)
				: from;
		}
		const auto result = tillView ? ranges::find(
			_items,
			tillView,
			[](auto view) { return view.get(); }) : end(_items);
		return (result == end(_items))
			? end(_items)
			: includeTill(tillView, tillState)
			? (result + 1)
			: result;
	}();
	if (from < till) {
		updateDragSelection(from, till);
	} else {
		clearDragSelection();
	}
}

void ListWidget::updateDragSelection(
		std::vector<not_null<Element*>>::const_iterator from,
		std::vector<not_null<Element*>>::const_iterator till) {
	Expects(from < till);

	const auto &groups = session().data().groups();
	const auto changeItem = [&](not_null<HistoryItem*> item, bool add) {
		const auto itemId = item->fullId();
		if (add) {
			_dragSelected.emplace(itemId);
		} else {
			_dragSelected.remove(itemId);
		}
	};
	const auto changeGroup = [&](not_null<HistoryItem*> item, bool add) {
		if (const auto group = groups.find(item)) {
			for (const auto &item : group->items) {
				if (!_delegate->listIsItemGoodForSelection(item)) {
					return;
				}
			}
			for (const auto &item : group->items) {
				changeItem(item, add);
			}
		} else if (_delegate->listIsItemGoodForSelection(item)) {
			changeItem(item, add);
		}
	};
	const auto changeView = [&](not_null<Element*> view, bool add) {
		if (!view->isHidden()) {
			changeGroup(view->data(), add);
		}
	};
	for (auto i = begin(_items); i != from; ++i) {
		changeView(*i, false);
	}
	for (auto i = from; i != till; ++i) {
		changeView(*i, true);
	}
	for (auto i = till; i != end(_items); ++i) {
		changeView(*i, false);
	}

	ensureDragSelectAction(from, till);
	update();
}

void ListWidget::ensureDragSelectAction(
		std::vector<not_null<Element*>>::const_iterator from,
		std::vector<not_null<Element*>>::const_iterator till) {
	if (_dragSelectAction != DragSelectAction::None) {
		return;
	}
	const auto start = _dragSelectDirectionUp ? (till - 1) : from;
	const auto startId = (*start)->data()->fullId();
	_dragSelectAction = _selected.contains(startId)
		? DragSelectAction::Deselecting
		: DragSelectAction::Selecting;
	if (!_wasSelectedText
		&& !_dragSelected.empty()
		&& _dragSelectAction == DragSelectAction::Selecting) {
		_wasSelectedText = true;
		setFocus();
	}
}

void ListWidget::clearDragSelection() {
	_dragSelectAction = DragSelectAction::None;
	if (!_dragSelected.empty()) {
		_dragSelected.clear();
		update();
	}
}

void ListWidget::mouseActionStart(
		const QPoint &globalPosition,
		Qt::MouseButton button,
		bool fromTouch) {
	mouseActionUpdate(globalPosition);
	if (button != Qt::LeftButton) {
		_widgetTouch->mousePress(button);
		return;
	}

	ClickHandler::pressed();
	_widgetSelection->press();
	if (_pressState != _overState) {
		if (_pressState.itemId != _overState.itemId) {
			repaintItem(_pressState.itemId);
		}
		_pressState = _overState;
		repaintItem(_overState.itemId);
	}
	_pressItemExact = _overItemExact;
	const auto pressElement = _overElement;

	_mouseAction = MouseAction::None;
	_pressWasInactive = Ui::WasInactivePress(window());
	if (_pressWasInactive) {
		Ui::MarkInactivePress(window(), false);
	}

	const auto pressed = ClickHandler::getPressed();
	if (pressed
		&& (!_overElement
			|| _overState.pointState == PointState::Outside
			|| !_overElement->allowTextSelectionByHandler(
				pressed,
				fromTouch))) {
		_mouseAction = MouseAction::PrepareDrag;
	} else if (inSelectionMode().inSelectionMode) {
		if (overSelectedItems()) {
			_mouseAction = MouseAction::PrepareDrag;
		} else if (!_pressWasInactive) {
			_mouseAction = MouseAction::PrepareSelect;
		}
	}
	if (_mouseAction == MouseAction::None && pressElement) {
		validateTrippleClickStartTime();
		TextState dragState;
		const auto startDistance = (globalPosition - _trippleClickPoint)
			.manhattanLength();
		const auto validStartPoint = startDistance
			< QApplication::startDragDistance();
		StateRequest request;
		request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
		dragState = pressElement->textState(_pressState.point, request);
		if (_trippleClickStartTime != 0
			&& validStartPoint
			&& dragState.cursor == CursorState::Text) {
			_mouseTextAnchor = dragState;
			_mouseSelectType = TextSelectType::Paragraphs;
			setTextSelection(
				pressElement,
				pressElement->selectionFromStates(
					_mouseTextAnchor,
					dragState,
					HistoryView::MouseTextSelectType(
						_mouseSelectType,
						_mouseTextAnchor)));
			_mouseAction = MouseAction::Selecting;
			mouseActionUpdate();
			_trippleClickStartTime = crl::now();
		}
		if (_mouseSelectType != TextSelectType::Paragraphs) {
			if (isPressInSelectedText(pressElement, dragState)) {
				_mouseAction = MouseAction::PrepareDrag;
			} else if (!_pressWasInactive) {
				if (requiredToStartDragging(pressElement)
					&& _pressState.pointState != PointState::Outside) {
					_mouseAction = MouseAction::PrepareDrag;
				} else if (!hasSelectedItems()
					&& _overState.pointState != PointState::Outside) {
					_mouseTextAnchor = dragState;
					setTextSelection(
						pressElement,
						pressElement->selectionFromStates(
							_mouseTextAnchor,
							dragState,
							_mouseSelectType));
					_mouseAction = MouseAction::Selecting;
				} else if (!hasSelectRestriction()) {
					_mouseAction = MouseAction::PrepareSelect;
				}
			}
		}
	}
	if (!pressElement) {
		_mouseAction = MouseAction::None;
	} else if (_mouseAction == MouseAction::None) {
		mouseActionCancel();
	}
}

StateRequest ListWidget::rowTextStateRequest() const {
	auto result = StateRequest();
	if (_mouseAction == MouseAction::Selecting) {
		result.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
	}
	if (base::IsAltPressed()) {
		result.flags &= ~Ui::Text::StateRequest::Flag::LookupLink;
	}
	return result;
}

Reactions::ButtonParameters ListWidget::reactionButtonParameters(
		not_null<const Element*> view,
		QPoint position,
		const TextState &reactionState) const {
	if (!_useCornerReaction) {
		return {};
	}
	const auto top = int(std::round(itemVisualTop(view)));
	if (top < 0
		|| !view->data()->canReact()
		|| _mouseAction == MouseAction::Dragging
		|| inSelectionMode().inSelectionMode) {
		return {};
	}
	auto result = view->reactionButtonParameters(
		position,
		reactionState
	).translated({ 0, top });
	result.visibleTop = _visibleTop;
	result.visibleBottom = _visibleBottom;
	result.globalPointer = _mousePosition;
	return result;
}

ReplyButton::ButtonParameters ListWidget::replyButtonParameters(
		not_null<const Element*> view,
		QPoint position,
		const TextState &replyState) const {
	if (!_useCornerReply) {
		return {};
	}
	const auto top = int(std::round(itemVisualTop(view)));
	if (top < 0
		|| _mouseAction == MouseAction::Dragging
		|| inSelectionMode().inSelectionMode) {
		return {};
	}
	auto result = view->replyButtonParameters(
		position,
		replyState
	).translated({ 0, top });
	result.visibleTop = _visibleTop;
	result.visibleBottom = _visibleBottom;
	result.globalPointer = _mousePosition;
	return result;
}

void ListWidget::mouseActionUpdate(const QPoint &globalPosition) {
	_mousePosition = globalPosition;
	mouseActionUpdate();
}

void ListWidget::mouseActionCancel() {
	_pressState = MouseState();
	_pressItemExact = nullptr;
	_mouseAction = MouseAction::None;
	_mouseTextAnchor = TextState();
	clearDragSelection();
	_wasSelectedText = false;
	_selectScroll.cancel();
}

void ListWidget::mouseActionFinish(
		const QPoint &globalPosition,
		Qt::MouseButton button) {
	mouseActionUpdate(globalPosition);

	auto pressState = base::take(_pressState);
	const auto pressExact = base::take(_pressItemExact);
	const auto pressExactId = pressExact ? pressExact->fullId() : FullMsgId();
	repaintItem(pressState.itemId);

	const auto toggleByHandler = [&](const ClickHandlerPtr &handler) {
		// If we are in selecting items mode perhaps we want to
		// toggle selection instead of activating the pressed link.
		return _overElement
			&& _overElement->toggleSelectionByHandlerClick(handler);
	};

	const auto wasPressed = bool(ClickHandler::getPressed());
	auto activated = ClickHandler::unpressed();
	_widgetSelection->release();
	if (const auto view = Element::HoveredLink()) {
		if (wasPressed && !activated && view == _overElement) {
			view->updatePressed(_overState.point);
		}
	}
	auto simpleSelectionChange = pressState.itemId
		&& !_pressWasInactive
		&& (button != Qt::RightButton)
		&& (_mouseAction == MouseAction::PrepareSelect
			|| _mouseAction == MouseAction::PrepareDrag);
	auto needItemSelectionToggle = simpleSelectionChange
		&& (!activated || toggleByHandler(activated))
		&& inSelectionMode().inSelectionMode;
	auto needTextSelectionClear = simpleSelectionChange
		&& hasSelectedText();

	_wasSelectedText = false;

	if (_mouseAction == MouseAction::Dragging || needItemSelectionToggle) {
		activated = nullptr;
	} else if (activated) {
		auto context = prepareClickHandlerContext(pressState.itemId);
		if (_context != Context::ChatPreview) {
			const auto scroll = _delegate->listScrollArea();
			context.preview = _linkPreview.handlers(
				this,
				scroll,
				controllerOrNull(),
				_delegate->listSendDestination(),
				globalPosition);
		}
		mouseActionCancel();
		context.exactItemId = pressExactId;
		ActivateClickHandler(window(), activated, {
			button,
			QVariant::fromValue(context)
		});
		return;
	}
	if (needItemSelectionToggle) {
		if (const auto item = session().data().message(pressState.itemId)) {
			clearTextSelection();
			if (pressState.pointState == PointState::GroupPart) {
				changeSelection(
					_selected,
					_overItemExact ? _overItemExact : item,
					SelectAction::Invert);
			} else {
				changeSelectionAsGroup(
					_selected,
					item,
					SelectAction::Invert);
			}
			pushSelectedItems();
		}
	} else if (needTextSelectionClear) {
		clearTextSelection();
	} else if (simpleSelectionChange
		&& _mouseCursorState == CursorState::Date
		&& !hasSelectRestriction()) {
		if (const auto item = session().data().message(pressState.itemId)) {
			if (_delegate->listIsItemGoodForSelection(item)) {
				clearTextSelection();
				changeSelectionAsGroup(
					_selected,
					item,
					SelectAction::Select);
				pushSelectedItems();
				update();
			}
		}
	} else if (_mouseAction == MouseAction::Selecting) {
		if (!_dragSelected.empty()) {
			applyDragSelection();
		} else if (_selectedTextItem && !_pressWasInactive) {
			if (_selectedTextSelection.empty()) {
				clearTextSelection();
				_delegate->listWindowSetInnerFocus();
			}
		}
	}
	// A mouse action replaces whatever range the keyboard was building,
	// the next Shift+arrow re-anchors at the focused row.
	_accessibilitySelectionAnchor = nullptr;
	_mouseAction = MouseAction::None;
	_mouseSelectType = TextSelectType::Letters;
	_mouseTextAnchor = TextState();
	_selectScroll.cancel();
	_delegate->listTextSelectionUpdated();

	if (QGuiApplication::clipboard()->supportsSelection()
		&& _selectedTextItem
		&& !_selectedTextSelection.empty()
		&& !hasCopyRestriction(_selectedTextItem)) {
		TextUtilities::SetClipboardText(_selectedText, QClipboard::Selection);
	}
}

ClickHandlerContext ListWidget::prepareClickHandlerContext(FullMsgId id) {
	return {
		.itemId = id,
		.elementDelegate = [weak = base::make_weak(this)] {
			return (ElementDelegate*)weak.get();
		},
		.sessionWindow = base::make_weak(controllerOrNull()),
	};
}

ClickContext ListWidget::prepareClickContext(
		Qt::MouseButton button,
		FullMsgId itemId) {
	return {
		button,
		QVariant::fromValue(prepareClickHandlerContext(itemId)),
	};
}

int ListWidget::SelectionViewOffset(
		not_null<const ListWidget*> inner,
		not_null<const Element*> view) {
	if (inner->_lastInSelectionMode) {
		const auto translation
			= Element::AdditionalSpaceForSelectionCheckbox(view);
		const auto progress = inner->_inSelectionModeAnimation.value(1.);
		return translation * progress;
	}
	return 0;
}


void ListWidget::mouseActionUpdate() {
	if (!_mouseActive && !window()->isActiveWindow()) {
		return;
	}

	auto mousePosition = mapFromGlobal(_mousePosition);
	auto point = QPoint(
		std::clamp(mousePosition.x(), 0, width()),
		std::clamp(
			mousePosition.y(),
			_visibleTop - _topPadding,
			_visibleBottom));

	// Voice message seek support.
	if (_pressState.pointState != PointState::Outside
		&& ClickHandler::getPressed()) {
		if (const auto item = session().data().message(_pressState.itemId)) {
			if (const auto view = viewForItem(item)) {
				auto adjustedPoint = mapPointToItem(mousePosition, view);
				view->updatePressed(adjustedPoint);
			}
		}
	}
	_widgetSelection->update();

	auto underParameters = Reactions::ButtonParameters();
	const auto underButton = stateUnderReactionButton(
		point,
		&underParameters);
	const auto textWins = underButton.state.overMessageText
		&& (underButton.state.link
			|| !(underButton.request->flags
				& Ui::Text::StateRequest::Flag::LookupLink));
	const auto reactionState = _reactionsManager
		? _reactionsManager->buttonTextState(point, textWins)
		: TextState();
	const auto reactionItem = session().data().message(reactionState.itemId);
	const auto reactionView = viewForItem(reactionItem);
	const auto replyBtnState = (_replyButtonManager && !reactionView)
		? _replyButtonManager->buttonTextState(point)
		: TextState();
	const auto replyBtnItem = session().data().message(replyBtnState.itemId);
	const auto replyBtnView = viewForItem(replyBtnItem);
	const auto aboutView = (_aboutView
		&& _aboutView->view()
		&& point.y() >= _aboutView->top
		&& point.y() < _aboutView->top + _aboutView->view()->height())
		? _aboutView->view()
		: nullptr;
	const auto view = reactionView
		? reactionView
		: replyBtnView
		? replyBtnView
		: aboutView
		? aboutView
		: underButton.view
		? *underButton.view
		: lookupItemByVisualPoint(point);
	const auto item = view ? view->data().get() : nullptr;
	const auto itemPoint = mapPointToItem(point, view);
	const auto wasInside = (_overState.pointState != PointState::Outside);
	_overState = MouseState(
		item ? item->fullId() : FullMsgId(),
		view ? view->height() : 0,
		itemPoint,
		view ? view->pointState(itemPoint) : PointState::Outside);
	_overItemExact = nullptr;
	const auto viewChanged = (_overElement != view);
	if (viewChanged) {
		repaintItem(_overElement);
		_overElement = view;
		repaintItem(_overElement);
	} else if (wasInside
			!= (_overState.pointState != PointState::Outside)) {
		repaintItem(_overElement);
	}
	if (_reactionsManager) {
		const auto calculated = view
			&& (underButton.view == view)
			&& view->bubbleless()
			&& !reactionState.itemId;
		auto parameters = calculated
			? underParameters
			: view
			? reactionButtonParameters(
				view,
				itemPoint,
				reactionState)
			: Reactions::ButtonParameters();
		parameters.textWins = textWins;
		_reactionsManager->updateButton(parameters);
	}
	if (_replyButtonManager) {
		_replyButtonManager->updateButton(view
			? replyButtonParameters(view, itemPoint, replyBtnState)
			: ReplyButton::ButtonParameters());
	}
	if (viewChanged && view) {
		_reactionsItem = item;
	}

	TextState dragState;
	auto lnkhost = (ClickHandlerHost*)nullptr;
	auto inTextSelection = (_overState.pointState != PointState::Outside)
		&& (_overState.itemId == _pressState.itemId)
		&& hasSelectedText();
	auto dragStateUserpicItemId = FullMsgId();
	const auto overReplyBtn = replyBtnView && replyBtnState.link;
	const auto overReaction = reactionView && reactionState.link;
	if (overReaction) {
		dragState = reactionState;
		lnkhost = reactionView;
	} else if (overReplyBtn) {
		dragState = replyBtnState;
		lnkhost = _replyButtonManager.get();
	} else if (view) {
		auto cursorDeltaLength = [&] {
			auto cursorDelta = (_overState.point - _pressState.point);
			return cursorDelta.manhattanLength();
		};
		auto dragStartLength = [] {
			return QApplication::startDragDistance();
		};
		if (_overState.itemId != _pressState.itemId
			|| cursorDeltaLength() >= dragStartLength()) {
			if (_mouseAction == MouseAction::PrepareDrag) {
				_mouseAction = MouseAction::Dragging;
				InvokeQueued(this, [this] { performDrag(); });
			} else if (_mouseAction == MouseAction::PrepareSelect) {
				_mouseAction = MouseAction::Selecting;
			}
		}
		const auto request = rowTextStateRequest();
		if (_mouseAction != MouseAction::Selecting) {
			inTextSelection = false;
		}

		const auto dateHeight = st::msgServicePadding.bottom()
			+ st::msgServiceFont->height
			+ st::msgServicePadding.top();
		const auto scrollDateOpacity = _scrollDateOpacity.value(_scrollDateShown ? 1. : 0.);
		enumerateDates([&](not_null<Element*> view, int itemtop, int dateTop) {
			// stop enumeration if the date is above our point
			if (dateTop + dateHeight <= point.y()) {
				return false;
			}

			const auto displayDate = view->displayDate();
			auto dateInPlace = displayDate;
			if (dateInPlace) {
				const auto correctDateTop = itemtop + st::msgServiceMargin.top();
				dateInPlace = (dateTop < correctDateTop + dateHeight);
			}

			// stop enumeration if we've found a date under the cursor
			if (dateTop <= point.y()) {
				auto opacity = (dateInPlace/* || noFloatingDate*/) ? 1. : scrollDateOpacity;
				if (opacity > 0.) {
					auto dateWidth = 0;
					if (const auto date = view->Get<HistoryView::DateBadge>()) {
						dateWidth = date->width;
					} else {
						dateWidth = st::msgServiceFont->width(langDateForChat(view->dateTime().date()));
					}
					dateWidth += st::msgServicePadding.left() + st::msgServicePadding.right();
					auto dateLeft = st::msgServiceMargin.left();
					auto maxwidth = view->width();
					if (_isChatWide) {
						maxwidth = std::min(
							maxwidth,
							int32(st::msgMaxWidth
								+ 2 * st::msgPhotoSkip
								+ 2 * st::msgMargin.left()));
					}
					auto widthForDate = maxwidth - st::msgServiceMargin.left() - st::msgServiceMargin.left();

					dateLeft += (widthForDate - dateWidth) / 2;

					if (point.x() >= dateLeft && point.x() < dateLeft + dateWidth) {
						_delegate->listUpdateDateLink(_scrollDateLink, view);
						dragState = TextState(
							nullptr,
							_scrollDateLink);
						_overItemExact = session().data().message(dragState.itemId);
						lnkhost = view;
					}
				}
				return false;
			}
			return true;
		});
		if (!dragState.link) {
			enumerateForumThreadBars([&](not_null<Element*> view, int itemtop, int barTop) {
				// stop the enumeration if the bar is above our point
				if (barTop + dateHeight <= point.y()) {
					return false;
				}

				// stop enumeration if we've found a bar under the cursor
				if (barTop <= point.y()) {
					auto barWidth = 0;
					if (const auto bar = view->Get<ForumThreadBar>()) {
						if (bar->thread.get() == view->history()) {
							return false;
						}
						barWidth = bar->width;
					} else {
						barWidth = _forumThreadBarWidth;
					}
					auto barLeft = st::msgServiceMargin.left();
					auto maxwidth = view->width();
					if (_isChatWide) {
						maxwidth = std::min(
							maxwidth,
							int32(st::msgMaxWidth
								+ 2 * st::msgPhotoSkip
								+ 2 * st::msgMargin.left()));
					}
					auto widthForBar = maxwidth - st::msgServiceMargin.left() - st::msgServiceMargin.left();

					barLeft += (widthForBar - barWidth) / 2;

					if (point.x() >= barLeft && point.x() < barLeft + barWidth) {
						const auto item = view->data();
						if (!_forumThreadBarLink) {
							_forumThreadBarLink = std::make_shared<Window::ForumThreadClickHandler>(item);
						} else {
							static_cast<Window::ForumThreadClickHandler*>(
								_forumThreadBarLink.get())->update(item);
						}
						dragState = TextState(
							nullptr,
							_forumThreadBarLink);
						_overItemExact = session().data().message(dragState.itemId);
						lnkhost = view;
					}
				}
				return true;
			});
		}
		if (!dragState.link) {
			const auto resolved = underButton.request
				&& (underButton.view == view)
				&& (underButton.request->flags == request.flags);
			dragState = resolved
				? underButton.state
				: view->textState(itemPoint, request);
			_overItemExact = session().data().message(dragState.itemId);
			lnkhost = view;
			const auto overUserpic = [&](not_null<Element*> view) {
				dragState = TextState(nullptr, view->fromPhotoLink());
				dragState.cursor = CursorState::FromPhoto;
				dragStateUserpicItemId = view->data()->fullId();
				_overItemExact = nullptr;
				lnkhost = view;
			};
			if (!dragState.link && view->bubbleless()) {
				if (view->hasPlainNameLine()
					&& view->plainUserpicGeometry().contains(itemPoint)) {
					overUserpic(view);
				}
			} else if (!dragState.link
				&& itemPoint.x() >= st::historyPhotoLeft
				&& itemPoint.x() < st::historyPhotoLeft + st::msgPhotoSize
				&& view->hasFromPhoto()) {
				enumerateUserpics([&](not_null<Element*> view, QRect geometry) {
					// stop enumeration if the userpic is below our point
					if (geometry.y() > point.y()) {
						return _itemsRevealHeight > 0 || !_itemReorderAnimations.empty();
					}

					// stop enumeration if we've found a userpic under the cursor
					if (geometry.contains(itemPoint.x(), point.y())) {
						overUserpic(view);
						return !_itemReorderAnimations.empty();
					}
					return true;
				}, _visibleTop - _topPadding, true);
			}
		}
	}
	const auto lnkChanged = ClickHandler::setActive(dragState.link, lnkhost);
	_overSenderUserpicItemId = dragStateUserpicItemId;
	if (lnkChanged || dragState.cursor != _mouseCursorState) {
		Ui::Tooltip::Hide();
	}
	if (dragState.link
		|| dragState.cursor == CursorState::Date
		|| dragState.cursor == CursorState::Forwarded
		|| dragState.cursor == CursorState::FromPhoto
		|| dragState.customTooltip) {
		Ui::Tooltip::Show(1000, this);
	}

	if (_mouseAction == MouseAction::None) {
		_mouseCursorState = dragState.cursor;
		auto cursor = computeMouseCursor();
		if (_cursor != cursor) {
			setCursor((_cursor = cursor));
		}
	} else if (view) {
		if (_mouseAction == MouseAction::Selecting) {
			if (inTextSelection) {
				setTextSelection(
					view,
					view->selectionFromStates(
						_mouseTextAnchor,
						dragState,
						HistoryView::MouseTextSelectType(
							_mouseSelectType,
							_mouseTextAnchor)));
				clearDragSelection();
			} else if (_pressState.itemId) {
				updateDragSelection();
			}
		} else if (_mouseAction == MouseAction::Dragging) {
		}
	}

	if (view && !ClickHandler::getPressed()) {
		view->updatePressed(itemPoint);
	}

	if (_mouseAction == MouseAction::Selecting) {
		_selectScroll.checkDeltaScroll(
			mousePosition,
			_visibleTop,
			_visibleBottom);
	} else {
		_selectScroll.cancel();
	}
}

style::cursor ListWidget::computeMouseCursor() const {
	if (ClickHandler::getPressed()
		|| (ClickHandler::getActive()
			&& _mouseCursorState != CursorState::Default)) {
		return style::cur_pointer;
	} else if (!hasSelectedItems()
		&& (_mouseCursorState == CursorState::Text)) {
		return style::cur_text;
	}
	return style::cur_default;
}

std::unique_ptr<QMimeData> ListWidget::prepareDrag() {
	if (_mouseAction != MouseAction::Dragging) {
		return nullptr;
	}
	auto pressedHandler = ClickHandler::getPressed();
	if (dynamic_cast<VoiceSeekClickHandler*>(pressedHandler.get())
		|| hasCopyRestriction()) {
		return nullptr;
	}

	const auto pressedItem = session().data().message(_pressState.itemId);
	const auto pressedView = viewForItem(pressedItem);
	const auto uponSelected = pressedView && isInsideSelection(
		pressedView,
		_pressItemExact ? _pressItemExact : pressedItem,
		_pressState);
	if (uponSelected && hasCopyRestrictionForSelected()) {
		return nullptr;
	}

	auto urls = QList<QUrl>();
	const auto selectedText = [&] {
		if (uponSelected) {
			return getSelectedText();
		} else if (pressedHandler) {
			//if (!sel.isEmpty() && sel.at(0) != '/' && sel.at(0) != '@' && sel.at(0) != '#') {
			//	urls.push_back(QUrl::fromEncoded(sel.toUtf8())); // Google Chrome crashes in Mac OS X O_o
			//}
			return TextForMimeData::Simple(pressedHandler->dragText());
		}
		return TextForMimeData();
	}();
	const auto canForwardAll = [&] {
		for (const auto &[itemId, data] : _selected) {
			if (!data.canForward) {
				return false;
			}
		}
		return true;
	};
	const auto forwardSelection = uponSelected
		&& (_selected.size() == 1 || !_delegate->listAllowsDragForward())
		&& !_selected.empty()
		&& canForwardAll();
	if (auto mimeData = TextUtilities::MimeDataFromText(selectedText)) {
		clearDragSelection();
		_selectScroll.cancel();

		if (!urls.isEmpty()) {
			mimeData->setUrls(urls);
		}
		if (forwardSelection) {
			session().data().setMimeForwardIds(
				mimeData.get(),
				collectSelectedIds());
		}
		return mimeData;
	} else if (pressedView) {
		auto forwardIds = MessageIdsList();
		const auto exactItem = _pressItemExact
			? _pressItemExact
			: pressedItem;
		if (hasCopyRestriction(exactItem)) {
			return nullptr;
		}
		if (forwardSelection) {
			forwardIds = collectSelectedIds();
		} else if (_mouseCursorState == CursorState::Date) {
			if (_overElement->data()->allowsForward()) {
				forwardIds = session().data().itemOrItsGroup(
					_overElement->data());
			}
		} else if (_pressState.pointState == PointState::GroupPart) {
			if (exactItem->allowsForward()) {
				forwardIds = MessageIdsList(1, exactItem->fullId());
			}
		} else if (const auto media = pressedView->media()) {
			if (pressedView->data()->allowsForward()
				&& media->dragItemByHandler(pressedHandler)) {
				forwardIds = MessageIdsList(1, exactItem->fullId());
			}
		}

		auto photoData = PhotoDragData();
		if (pressedHandler) {
			const auto lnkDocument = reinterpret_cast<DocumentData*>(
				pressedHandler->property(
					kDocumentLinkMediaProperty).toULongLong());
			if (lnkDocument) {
				const auto filepath = lnkDocument->filepath(true);
				if (!filepath.isEmpty()) {
					urls.push_back(QUrl::fromLocalFile(filepath));
				}
			}
			const auto lnkPhoto = reinterpret_cast<PhotoData*>(
				pressedHandler->property(
					kPhotoLinkMediaProperty).toULongLong());
			if (lnkPhoto) {
				photoData = PreparePhotoDragData(lnkPhoto);
			}
		}

		auto result = std::make_unique<QMimeData>();
		const auto hasText = !uponSelected
			&& (_mouseCursorState == CursorState::Date)
			&& FillDragMimeWithMessageText(result.get(), exactItem);
		if (!hasText
			&& forwardIds.empty()
			&& urls.isEmpty()
			&& photoData.image.isNull()) {
			return nullptr;
		}

		if (!forwardIds.empty()) {
			session().data().setMimeForwardIds(
				result.get(),
				std::move(forwardIds));
		}
		if (!urls.isEmpty()) {
			result->setUrls(urls);
		}
		FillDragMimeWithPhoto(result.get(), std::move(photoData));
		return result;
	}
	return nullptr;
}

void ListWidget::performDrag() {
	// Fades started below must tick inside the drag's nested event loop.
	Ui::Animations::Manager::SetScheduleWithInvokeQueued(true);
	const auto guard = gsl::finally([] {
		Ui::Animations::Manager::SetScheduleWithInvokeQueued(false);
	});
	if (auto mimeData = prepareDrag()) {
		// This call enters event loop and can destroy any QObject.
		if (_reactionsManager) {
			_reactionsManager->updateButton({});
		}
		if (_replyButtonManager) {
			_replyButtonManager->updateButton({});
		}
		_delegate->listLaunchDrag(
			std::move(mimeData),
			crl::guard(this, [=] { mouseActionUpdate(QCursor::pos()); }));
	}
}

int ListWidget::itemTop(not_null<const Element*> view) const {
	if (_aboutView && view == _aboutView->view()) {
		return _aboutView->top;
	}
	return _itemsTop + view->y();
}

const std::vector<Ui::CollapseGap> &ListWidget::collapseGaps() const {
	static const auto kNone = std::vector<Ui::CollapseGap>();
	return _thanosController ? _thanosController->renderGaps() : kNone;
}

int ListWidget::collapseGapsTotal() const {
	auto result = 0;
	for (const auto &gap : collapseGaps()) {
		result += gap.height;
	}
	return result;
}

AboutView *ListWidget::aboutView() const {
	return _aboutView ? _aboutView : _delegate->listAboutView();
}

int ListWidget::countBottomPadding() const {
	if (_botThreadButton) {
		return st::historyPaddingBottom + _botThreadButton->reservedHeight();
	}
	const auto about = aboutView();
	const auto padding = (about && about->view() && !about->aboveHistory())
		? std::max(st::historyPaddingBottom, about->height)
		: st::historyPaddingBottom;
	return padding + _bottomPadding;
}

int ListWidget::countItemsTop() const {
	const auto full = _itemsHeight
		+ collapseGapsTotal()
		+ countBottomPadding();
	const auto result = std::max(
		{ _topPadding, std::max(_minHeight - full, 0), keptRoom() });
	const auto about = aboutView();
	return (about && about->view() && about->aboveHistory())
		? std::max(result, _topPadding + about->height)
		: result;
}

} // namespace HistoryView

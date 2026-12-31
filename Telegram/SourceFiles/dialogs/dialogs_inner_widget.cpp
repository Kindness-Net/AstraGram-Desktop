/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_inner_widget_internal.h"

#include "api/api_chat_filters.h"
#include "api/api_feed_events.h"
#include "api/api_read_metrics.h"
#include "apiwrap.h"
#include "base/platform/base_platform_info.h"
#include "base/call_delayed.h"
#include "boxes/filters/edit_filter_box.h"
#include "boxes/peers/edit_forum_topic_box.h"
#include "boxes/contacts_box.h"
#include "boxes/delete_messages_box.h"
#include "boxes/peer_list_box.h"
#include "extras/data/conversation_cache.h"
#include "extras/features/window_material/window_material.h"
#include "extras/ui/components/empty_state_icon.h"
#include "dialogs/ui/dialogs_pill.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/file_utilities.h"
#include "core/shortcuts.h"
#include "core/ui_integration.h"
#include "data/components/sponsored_messages.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/stickers/data_stickers.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_filters.h"
#include "data/data_community.h"
#include "data/data_document.h"
#include "data/data_drafts.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_icons.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_message_reactions.h"
#include "data/data_peer_values.h"
#include "data/data_premium_limits.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "data/data_send_action.h"
#include "data/data_session.h"
#include "data/data_stories.h"
#include "data/data_user.h"
#include "dialogs/ui/chat_search_empty.h"
#include "dialogs/ui/chat_search_in.h"
#include "dialogs/ui/dialogs_layout.h"
#include "dialogs/ui/dialogs_message_view.h"
#include "dialogs/ui/dialogs_video_userpic.h"
#include "dialogs/dialogs_community_requestable_list.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_list_views.h"
#include "dialogs/dialogs_quick_action.h"
#include "dialogs/dialogs_row.h"
#include "dialogs/dialogs_search_tags.h"
#include "dialogs/dialogs_selection.h"
#include "dialogs/dialogs_three_state_icon.h"
#include "dialogs/dialogs_widget.h"
#include "history/view/media/history_view_save_document_action.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_subsection_tabs.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "lottie/lottie_icon.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwindow.h"
#include "menu/menu_mark_as_read.h"
#include "menu/menu_sponsored.h"
#include "settings/settings_common.h"
#include "storage/storage_account.h"
#include "ui/chat/chats_filter_tag.h"
#include "ui/controls/delete_message_context_action.h"
#include "ui/effects/ripple_animation.h"
#include "ui/effects/skeleton_rows.h"
#include "ui/effects/thanos_effect_session.h"
#include "ui/text/text_options.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/selecting_scroll.h"
#include "ui/delayed_activation.h"
#include "ui/dynamic_thumbnails.h"
#include "ui/painter.h"
#include "ui/rect.h"
#include "ui/screen_reader_mode.h"
#include "ui/ui_utility.h"
#include "ui/unread_badge.h"
#include "ui/unread_badge_paint.h"
#include "ui/vertical_list.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_boxes.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_chat_helpers.h"
#include "styles/style_color_indices.h"
#include "styles/style_dialogs.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

#include <QtCore/QMimeData>
#include <QtWidgets/QApplication>
#include <unordered_map>

// AyuGram includes
#include "extras/extras_settings.h"
#include "extras/ui/extras_userpic.h"
#include "extras/utils/telegram_helpers.h"
#include "styles/style_extras_icons.h"
#include "styles/style_extras_styles.h"


namespace Dialogs {
namespace {

constexpr auto kStartReorderThreshold = 30;
constexpr auto kStartDragToFilterThresholdX = kStartReorderThreshold;
constexpr auto kStartDragToFilterThresholdY = 75;
constexpr auto kQueryPreviewLimit = 32;

[[nodiscard]] InnerWidget::ChatsFilterTagsKey SerializeFilterTagsKey(
		FilterId filterId,
		uint8 more,
		bool active) {
	return (filterId & 0xFFFFFFFF)
		| (static_cast<int64_t>(more) << 32)
		| (static_cast<int64_t>(active) << 40);
}

[[nodiscard]] int FixedOnTopDialogsCount(not_null<Dialogs::IndexedList*> list) {
	auto result = 0;
	for (const auto &row : *list) {
		if (!row->entry()->fixedOnTopIndex()) {
			break;
		}
		++result;
	}
	return result;
}

[[nodiscard]] int PinnedDialogsCount(
		FilterId filterId,
		not_null<Dialogs::IndexedList*> list) {
	auto result = 0;
	for (const auto &row : *list) {
		if (row->entry()->fixedOnTopIndex()) {
			continue;
		} else if (!row->entry()->isPinnedDialog(filterId)) {
			break;
		}
		++result;
	}
	return result;
}

[[nodiscard]] object_ptr<SearchEmpty> MakeSearchEmpty(
		QWidget *parent,
		SearchState state,
		Fn<void()> resetSearchFilters) {
	const auto query = state.query.trimmed();
	const auto hashtag = !query.isEmpty() && (query[0] == '#');
	const auto trimmed = hashtag ? query.mid(1).trimmed() : query;
	const auto fromPeer = (state.tab == ChatSearchTab::MyMessages
		|| state.tab == ChatSearchTab::PublicPosts
		|| state.tab == ChatSearchTab::Archive
		|| state.tab == ChatSearchTab::ThisCommunity
		|| !state.inChat.peer()
		|| !(state.inChat.peer()->isChat()
			|| state.inChat.peer()->isMegagroup()))
		? nullptr
		: state.fromPeer;
	const auto waiting = trimmed.isEmpty()
		&& state.tags.empty()
		&& !fromPeer;
	const auto suggestAllChats = !waiting
		&& state.tab == ChatSearchTab::MyMessages
		&& (state.filter != ChatTypeFilter::All || !state.fromArchive);
	const auto icon = waiting
		? SearchEmptyIcon::Search
		: SearchEmptyIcon::NoResults;
	auto text = TextWithEntities();
	if (waiting) {
		if (hashtag) {
			text.append(tr::lng_search_tab_by_hashtag(tr::now));
		} else {
			text.append(tr::lng_dlg_search_for_messages(tr::now));
		}
	} else {
		text.append(tr::lng_search_tab_no_results(
			tr::now,
			tr::bold));
		if (!trimmed.isEmpty()) {
			const auto preview = (trimmed.size() > kQueryPreviewLimit + 3)
				? (trimmed.mid(0, kQueryPreviewLimit) + Ui::kQEllipsis)
				: trimmed;
			text.append("\n").append(
				tr::lng_search_tab_no_results_text(
					tr::now,
					lt_query,
					trimmed.mid(0, kQueryPreviewLimit)));
			if (suggestAllChats) {
				text.append("\n\n").append(
					tr::link(tr::lng_search_tab_try_in_all(tr::now)));
			} else if (hashtag) {
				text.append("\n").append(
					tr::lng_search_tab_no_results_retry(tr::now));
			}
		}
	}
	auto result = object_ptr<SearchEmpty>(
		parent,
		icon,
		rpl::single(std::move(text)));
	if (suggestAllChats) {
		result->handlerActivated(
		) | rpl::on_next(resetSearchFilters, result->lifetime());
	}
	result->show();
	result->resizeToWidth(parent->width());
	return result;
}

} // namespace

Key InnerWidget::FilterResult::key() const {
	return row->key();
}

int InnerWidget::FilterResult::bottom() const {
	return top + row->height();
}

InnerWidget::InnerWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	rpl::producer<ChildListShown> childListShown)
: RpWidget(parent)
, _controller(controller)
, _pendingChatsList(std::make_unique<IndexedList>(SortMode::Date))
, _shownList(_pendingChatsList.get())
, _st(&st::defaultDialogRow)
, _pinnedShiftAnimation([=](crl::time now) {
	return pinnedShiftAnimationCallback(now);
})
, _narrowWidth(st::defaultDialogRow.padding.left()
	+ st::defaultDialogRow.photoSize
	+ st::defaultDialogRow.padding.left())
, _childListShown(std::move(childListShown))
, _freezeTimer([=] {
	if (canDragSelect() && (QApplication::mouseButtons() & Qt::LeftButton)) {
		_freezeTimer.callOnce(details::kFreezeTimeout);
	} else {
		unfreezeShownListShifted();
		update();
	}
})
, _listViews(std::make_unique<ListViews>(
	[=] { return listViewRows(); },
	[=](FullMsgId id, TimeId start, crl::time duration) {
		session().api().feedEvents().add({
			.peer = session().data().peer(id.peer),
			.msgId = id.msg,
			.action = Api::FeedAction::ListView,
			.tag = { .surface = Api::EventSurface::ChatList },
		}, start, duration);
	}))
, _rowsShift([=] { update(); }, [=](not_null<const Row*> row) {
	auto result = std::make_unique<Row>(row->key(), 0, 0);
	result->recountHeight(_narrowRatio, _filterId);
	return result;
}) {
	setAttribute(Qt::WA_OpaquePaintEvent, true);
#ifdef _DEBUG
	setObjectName(u"dialogsList"_q);
#endif
	ExtrasFeatures::WindowMaterial::watchSurface(this);
	ExtrasFeatures::WindowMaterial::changes(this) | rpl::on_next([=] {
		_rowsScrollCache.clear();
	}, lifetime());
	setAccessibleName(tr::lng_recent_chats(tr::now));

	_communityViewable.setRepaint([=] { update(); });

	style::PaletteChanged(
	) | rpl::on_next([=] {
		_topicJumpCache = nullptr;
		_chatsFilterTags.clear();
		_rightButtons.clear();
		_pressedRightButtonData = nullptr;
		for (const auto &result : _peerSearchResults) {
			if (const auto sponsored = result->sponsored.get()) {
				sponsored->button = {};
			}
		}
	}, lifetime());

	Ui::SubscribeToVideoUserpicsPowerSaving(this, &_videoUserpics);

	session().api().readMetrics().flushRequests(
	) | rpl::on_next([=] {
		_listViews->setShown(false);
	}, lifetime());

	_controller->activeChatChanges(
	) | rpl::on_next([=] {
		refreshListViews();
	}, lifetime());

	session().downloaderTaskFinished(
	) | rpl::on_next([=] {
		invalidateLoadedUserpics();
		update();
	}, lifetime());

	Core::App().notifications().settingsChanged(
	) | rpl::on_next([=](Window::Notifications::ChangeType change) {
		if (change == Window::Notifications::ChangeType::CountMessages) {
			// Folder rows change their unread badge with this setting.
			update();
		}
	}, lifetime());

	session().data().contactsLoaded().changes(
	) | rpl::on_next([=] {
		refresh();
		refreshEmpty();
	}, lifetime());

	session().data().itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		itemRemoved(item);
	}, lifetime());

	session().data().dialogsRowReplacements(
	) | rpl::on_next([=](Data::Session::DialogsRowReplacement r) {
		dialogRowReplaced(r.old, r.now);
	}, lifetime());

	session().data().sendActionManager().animationUpdated(
	) | rpl::on_next([=](
			const Data::SendActionManager::AnimationUpdate &update) {
		const auto updateRect = Ui::RowPainter::SendActionAnimationRect(
			update.thread,
			_filterId,
			update.rect,
			width(),
			update.textUpdated);
		updateDialogRow(
			RowDescriptor(update.thread, FullMsgId()),
			updateRect,
			UpdateRowSection::Default | UpdateRowSection::Filtered);
	}, lifetime());

	session().data().sendActionManager().speakingAnimationUpdated(
	) | rpl::on_next([=](not_null<History*> history) {
		repaintDialogRowCornerStatus(history);
	}, lifetime());

	setupOnlineStatusCheck();

	rpl::merge(
		session().data().chatsListChanges(),
		session().data().chatsListLoadedEvents()
	) | rpl::filter([=](Data::Folder *folder) {
		return !_savedSublists
			&& !_openedForum
			&& (folder == _openedFolder);
	}) | rpl::on_next([=] {
		if (_state == WidgetState::Filtered && !_filter.isEmpty()) {
			refreshFilterResults();
		}
		refresh();
	}, lifetime());

	Ui::ScheduleThanosEffectWarmUp(&session(), lifetime());

	session().settings().archiveCollapsedChanges(
	) | rpl::on_next([=] {
		refreshWithArchiveSlide();
	}, lifetime());

	const auto newsWindow = (_controller->windowId().type
		== Window::SeparateType::News);
	rpl::merge(
		session().data().chatsFilters().changed(),
		session().data().chatsFilters().tagsEnabledChanges() | rpl::to_empty
	) | rpl::on_next([=] {
		_chatsFilterTags.clear();
		if (!newsWindow) {
			_shownList->updateHeights(_narrowRatio);
		}
		refreshWithCollapsedRows();
	}, lifetime());

	session().data().chatsFilters().tagsEnabledValue(
	) | rpl::on_next([=](bool tags) {
		_handleChatListEntryTagRefreshesLifetime.destroy();
		if (!tags) {
			return;
		}
		using Event = Data::Session::ChatListEntryRefresh;
		session().data().chatListEntryRefreshes(
		) | rpl::filter([=](const Event &event) {
			if (newsWindow || _waitingAllChatListEntryRefreshesForTags) {
				return false;
			}
			if (event.existenceChanged) {
				if (event.key.entry()->inChatList(_filterId)) {
					_waitingAllChatListEntryRefreshesForTags = true;
					return true;
				}
			}
			return false;
		}) | rpl::on_next([=](const Event &event) {
			Ui::PostponeCall(crl::guard(this, [=] {
				_waitingAllChatListEntryRefreshesForTags = false;
				if (_shownList->updateHeights(_narrowRatio)) {
					refresh();
				}
			}));
		}, _handleChatListEntryTagRefreshesLifetime);

		session().data().chatsFilters().tagColorChanged(
		) | rpl::on_next([=](Data::TagColorChanged data) {
			const auto filterId = data.filterId;
			const auto key = SerializeFilterTagsKey(filterId, 0, false);
			const auto activeKey = SerializeFilterTagsKey(filterId, 0, true);
			{
				auto &tags = _chatsFilterTags;
				if (const auto it = tags.find(key); it != tags.end()) {
					tags.erase(it);
				}
				if (const auto it = tags.find(activeKey); it != tags.end()) {
					tags.erase(it);
				}
			}
			if (data.colorExistenceChanged) {
				auto &filters = session().data().chatsFilters();
				for (const auto &filter : filters.list()) {
					if (filter.id() != filterId) {
						continue;
					}
					const auto c = filter.colorIndex();
					const auto list = filters.chatsList(filterId);
					for (const auto &row : list->indexed()->all()) {
						row->entry()->setColorIndexForFilterId(filterId, c);
					}
				}
				if (!newsWindow && _shownList->updateHeights(_narrowRatio)) {
					refresh();
				}
			} else {
				update();
			}
		}, _handleChatListEntryTagRefreshesLifetime);
	}, lifetime());

	rpl::merge(
		session().settings().archiveInMainMenuChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().hideGroupCallsChanges() | rpl::to_empty,
		ExtrasSettings::getInstance().showArchiveInDrawerValue(
		) | rpl::skip(1) | rpl::to_empty
	) | rpl::on_next([=] {
		refreshWithArchiveSlide();
	}, lifetime());

	session().changes().historyUpdates(
		Data::HistoryUpdate::Flag::IsPinned
		| Data::HistoryUpdate::Flag::ChatOccupied
	) | rpl::on_next([=](const Data::HistoryUpdate &update) {
		if (update.flags & Data::HistoryUpdate::Flag::IsPinned) {
			stopReorderPinned();
		}
		if (update.flags & Data::HistoryUpdate::Flag::ChatOccupied) {
			this->update();
			_updated.fire({});
		}
	}, lifetime());

	using UpdateFlag = Data::PeerUpdate::Flag;
	session().changes().peerUpdates(
		UpdateFlag::Name
		| UpdateFlag::Photo
		| UpdateFlag::IsContact
		| UpdateFlag::FullInfo
		| UpdateFlag::EmojiStatus
		| UpdateFlag::BarSettings
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		if (update.flags
			& (UpdateFlag::Name
				| UpdateFlag::Photo
				| UpdateFlag::FullInfo
				| UpdateFlag::EmojiStatus
				| UpdateFlag::BarSettings)) {
			if (update.flags & UpdateFlag::Photo) {
				invalidateLoadedUserpics();
			}
			const auto peer = update.peer;
			const auto history = peer->owner().historyLoaded(peer);
			if (update.flags & UpdateFlag::BarSettings) {
				if (history) {
					invalidateCachedRow(details::RowsCacheKey(history));
				}
				const auto sublist = _savedSublists
					? _savedSublists->sublistLoaded(peer)
					: nullptr;
				if (sublist) {
					refreshDialogRow({ sublist, FullMsgId() });
				}
			}
			if (_state == WidgetState::Default) {
				if (history) {
					updateDialogRow({ history, FullMsgId() });
				}
			} else {
				this->update();
			}
			_updated.fire({});
		}
		if (update.flags & UpdateFlag::IsContact) {
			// contactsNoChatsList could've changed.
			Ui::PostponeCall(this, [=] { refresh(); });
		}
	}, lifetime());

	session().changes().peerUpdates(
		UpdateFlag::SpamMark
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto peer = update.peer;
		if (const auto history = peer->owner().historyLoaded(peer)) {
			_activeSubItemsRow = nullptr;
			invalidateCachedRow(details::RowsCacheKey(history));
			updateDialogRow(
				RowDescriptor(history, FullMsgId()),
				QRect(),
				UpdateRowSection::Default | UpdateRowSection::Filtered);
		}
	}, lifetime());

	session().changes().messageUpdates(
		Data::MessageUpdate::Flag::DialogRowRefresh
	) | rpl::on_next([=](const Data::MessageUpdate &update) {
		refreshDialogRow({ update.item->history(), update.item->fullId() });
	}, lifetime());

	session().changes().entryUpdates(
		Data::EntryUpdate::Flag::Repaint
		| Data::EntryUpdate::Flag::Height
		| Data::EntryUpdate::Flag::Visibility
	) | rpl::on_next([=](const Data::EntryUpdate &update) {
		const auto entry = update.entry;
		if (update.flags & Data::EntryUpdate::Flag::Visibility) {
			if (_state == WidgetState::Filtered) {
				setFilteredPressed(-1, false, false);
				_filteredSelected = -1;
				refreshFilterResults();
			}
			if (communityModeShown()) {
				rebuildCommunitySections();
			}
			_listViews->moved();
			refresh();
		}
		if (update.flags & Data::EntryUpdate::Flag::Height) {
			if (updateEntryHeight(entry)) {
				refresh();
			}
			return;
		}
		const auto repaintId = (_state == WidgetState::Default)
			? _filterId
			: 0;
		if (const auto links = entry->chatListLinks(repaintId)) {
			repaintDialogRow(repaintId, links->main);
		}
		if (session().supportMode()
			&& !session().settings().supportAllSearchResults()) {
			repaintDialogRow({ entry, FullMsgId() });
		}
	}, lifetime());

	_controller->activeChatEntryValue(
	) | rpl::combine_previous(
	) | rpl::on_next([=](
			RowDescriptor previous,
			RowDescriptor next) {
		const auto update = [=](const RowDescriptor &descriptor) {
			const auto msgId = descriptor.fullId;
			if (const auto topic = descriptor.key.topic()) {
				if (_openedForum == topic->forum()) {
					updateDialogRow(descriptor);
				} else {
					updateDialogRow({ { topic->owningHistory() }, msgId });
				}
			} else if (const auto sublist = descriptor.key.sublist()) {
				if (_savedSublists == sublist->parent()) {
					updateDialogRow(descriptor);
				} else {
					updateDialogRow({ { sublist->owningHistory() }, msgId });
				}
			} else {
				updateDialogRow(descriptor);
			}
		};
		update(previous);
		update(next);
		_activeFadeFrom = previous;
		_activeFade.start([=] {
			update(previous);
			update(next);
		}, 0., 1., st::extrasInPlaceFadeDuration, anim::easeOutCubic);
	}, lifetime());

	// 淡出中的话题或子列表被删除时结束淡化，不再访问它。
	session().changes().entryUpdates(
		Data::EntryUpdate::Flag::Destroyed
	) | rpl::on_next([=](const Data::EntryUpdate &update) {
		if (_activeFadeFrom.key
			&& _activeFadeFrom.key.entry() == update.entry) {
			_activeFade.stop();
			_activeFadeFrom = RowDescriptor();
		}
		_rowsShift.forget(update.entry);
	}, lifetime());

	_controller->window().widget()->globalForceClicks(
	) | rpl::on_next([=](QPoint globalPosition) {
		processGlobalForceClick(globalPosition);
	}, lifetime());

	session().data().stories().incrementPreloadingMainSources();

	handleChatListEntryRefreshes();

	rpl::merge(
		session().data().chatsFilters().changed(),
		ExtrasSettings::getInstance().hideAllChatsFolderChanges() | rpl::to_empty
	) | rpl::on_next([=] {
		refreshShownList();
		refreshWithCollapsedRows(true);
		refreshEmpty();
	}, lifetime());
	refreshShownList();
	refreshWithCollapsedRows(true);

	setupShortcuts();
}

InnerWidget::~InnerWidget() {
	_listViews->setShown(false);
	_freezeTimer.cancel();
	_shownList->unfreeze();
	session().data().stories().decrementPreloadingMainSources();
	clearSearchResults();
}

bool InnerWidget::updateEntryHeight(not_null<Entry*> entry) {
	if (!_geometryInited) {
		return false;
	}
	auto changing = false;
	auto top = 0;
	for (auto &result : _filterResults) {
		if (changing) {
			result.top = top;
		}
		if (result.row->key().entry() == entry) {
			result.row->recountHeight(_narrowRatio, _filterId);
			changing = true;
			top = result.top;
		}
		if (changing) {
			top += result.row->height();
		}
	}
	if (communityModeShown()) {
		if (const auto history = entry->asHistory()) {
			const auto recount = [&](CommunityRowsView &view) {
				if (view.contains(history)) {
					view.recountHeights(_narrowRatio);
					changing = true;
				}
			};
			recount(_communityViewable);
		}
	}
	return _shownList->updateHeight(entry, _narrowRatio) || changing;
}

void InnerWidget::setNarrowRatio(float64 narrowRatio) {
	if (_geometryInited && _narrowRatio == narrowRatio) {
		return;
	}
	_geometryInited = true;
	_narrowRatio = narrowRatio;
	refreshListViews(); // Userpics only: no post shown.
	auto changed = _shownList->updateHeights(_narrowRatio);
	if (communityModeShown()) {
		const auto recount = [&](CommunityRowsView &view) {
			const auto was = view.height();
			view.recountHeights(_narrowRatio);
			if (view.height() != was) {
				changed = true;
			}
		};
		recount(_communityViewable);
	}
	if (changed || !height()) {
		refresh();
	}
}

Main::Session &InnerWidget::session() const {
	return _controller->session();
}

void InnerWidget::refreshWithCollapsedRows(bool toTop) {
	const auto pressed = _collapsedPressed;
	const auto selected = _collapsedSelected;

	setCollapsedPressed(-1);
	_collapsedSelected = -1;

	_collapsedRows.clear();
	const auto archive = !_shownList->empty()
		? _shownList->begin()->get()->folder()
		: nullptr;
	const auto inMainMenu = isArchiveInMainMenu(&session());
	if (archive && (session().settings().archiveCollapsed() || inMainMenu)) {
		if (_selected && _selected->folder() == archive) {
			_selected = nullptr;
		}
		if (_pressed && _pressed->folder() == archive) {
			clearPressed();
		}
		_skipTopDialog = true;
		if (!inMainMenu && !_filterId) {
			_collapsedRows.push_back(
				std::make_unique<CollapsedRow>(archive));
		}
	} else {
		_skipTopDialog = false;
	}

	Assert(!needCollapsedRowsRefresh());
	refresh(toTop);

	if (selected >= 0 && selected < _collapsedRows.size()) {
		_collapsedSelected = selected;
	}
	if (pressed >= 0 && pressed < _collapsedRows.size()) {
		setCollapsedPressed(pressed);
	}
}

int InnerWidget::skipTopHeight() const {
	return (_skipTopDialog && !_shownList->empty())
		? _shownList->begin()->get()->height()
		: 0;
}

int InnerWidget::archiveBandHeight() const {
	if (_shownList->empty() || !_shownList->begin()->get()->folder()) {
		return 0;
	}
	return int(_collapsedRows.size()) * st::dialogsImportantBarHeight
		+ (_skipTopDialog ? 0 : _shownList->begin()->get()->height());
}

void InnerWidget::refreshWithArchiveSlide() {
	_archiveSlide.stop();
	const auto slideAllowed = [&](int band) {
		return (_state == WidgetState::Default)
			&& !communityModeShown()
			&& isVisible()
			&& (_visibleTop < band);
	};
	const auto archive = _shownList->empty()
		? nullptr
		: _shownList->begin()->get()->folder();
	const auto grab = [&](int height) {
		return GrabArchiveBand(
			this,
			height,
			!_collapsedRows.empty(),
			*_st,
			archive ? archive->chatListName() : QString());
	};
	const auto from = archiveBandHeight();
	auto was = slideAllowed(from) ? grab(from) : ArchiveBand();
	refreshWithCollapsedRows();
	const auto to = archiveBandHeight();
	if (from != to && (!was.image.isNull() || slideAllowed(to))) {
		auto now = (from && to && !was.image.isNull())
			? grab(to)
			: ArchiveBand();
		_archiveSlide.start(
			from,
			to,
			std::move(was),
			std::move(now),
			_controller->window().layerShownValue());
	}
}

int InnerWidget::collapsedRowsOffset() const {
	return 0;
}

int InnerWidget::dialogsOffset() const {
	return collapsedRowsOffset()
		+ (_collapsedRows.size() * st::dialogsImportantBarHeight)
		- skipTopHeight()
		+ ((communityModeShown() && !_shownList->empty())
			? st::communityBarHeight
			: 0);
}

int InnerWidget::fixedOnTopCount() const {
	auto result = 0;
	for (const auto &row : *_shownList) {
		if (row->entry()->fixedOnTopIndex()) {
			++result;
		} else {
			break;
		}
	}
	return result;
}

int InnerWidget::shownHeight(int till) const {
	return !till
		? 0
		: (till > 0 && till < _shownList->size())
		? (_shownList->begin() + till)->get()->top()
		: _shownList->height();
}

int InnerWidget::pinnedOffset() const {
	return dialogsOffset() + shownHeight(fixedOnTopCount());
}

int InnerWidget::hashtagsOffset() const {
	return searchInChatOffset() + searchInChatSkip();
}

int InnerWidget::filteredOffset() const {
	return hashtagsOffset() + (_hashtagResults.size() * st::mentionHeight);
}

int InnerWidget::filteredIndex(int y) const {
	return ranges::upper_bound(
		_filterResults,
		y,
		ranges::less(),
		&FilterResult::bottom
	) - begin(_filterResults);
}

int InnerWidget::filteredHeight(int till) const {
	return (!till || _filterResults.empty())
		? 0
		: (till > 0 && till < _filterResults.size())
		? _filterResults[till].top
		: (_filterResults.back().top + _filterResults.back().row->height());
}

int InnerWidget::idSearchOffset() const {
	return filteredOffset()
		+ filteredHeight()
		+ st::searchedBarHeight;
}

int InnerWidget::peerSearchOffset() const {
	auto result = idSearchOffset();
	if (!_idSearchResults.empty()) {
		result += (_idSearchResults.size() * st::dialogsRowHeight)
			+ st::searchedBarHeight;
	}
	return result;
}

int InnerWidget::searchInChatOffset() const {
	return (_searchTags ? _searchTags->height() : 0);
}

int InnerWidget::searchInChatSkip() const {
	return _searchIn ? _searchIn->height() : 0;
}

int InnerWidget::previewOffset() const {
	auto result = peerSearchOffset();
	if (!_peerSearchResults.empty()) {
		result += (_peerSearchResults.size() * st::dialogsRowHeight)
			+ st::searchedBarHeight;
	}
	return result;
}

int InnerWidget::searchedOffset() const {
	auto result = previewOffset();
	if (!_previewResults.empty()) {
		result += (_previewResults.size() * _st->height)
			+ st::searchedBarHeight;
	}
	return result;
}

int InnerWidget::communityViewableTop() const {
	return dialogsOffset() + _shownList->height();
}

int InnerWidget::communityRequestableTop() const {
	auto result = communityViewableTop();
	if (!_communityViewable.empty()) {
		result += st::communityBarHeight + _communityViewable.height();
	}
	return result;
}

int InnerWidget::communitySectionsBottom() const {
	auto result = communityRequestableTop();
	if (_communityRequestableList && (_communityRequestableCount > 0)) {
		result += st::communityBarHeight + _communityRequestableList->height();
	}
	return result;
}

int InnerWidget::communityRowCount() const {
	return _communityViewable.size();
}

Row *InnerWidget::communityRowAt(int index) const {
	if (index < 0 || index >= communityRowCount()) {
		return nullptr;
	}
	return _communityViewable.rowAt(index);
}

int InnerWidget::communityRowAbsoluteTop(int index) const {
	return communityViewableTop()
		+ st::communityBarHeight
		+ _communityViewable.rowTop(index);
}

bool InnerWidget::communityModeShown() const {
	return _openedCommunity && !_openedForum;
}

void InnerWidget::changeOpenedFolder(Data::Folder *folder) {
	Expects(!folder || !_savedSublists);

	if (_openedFolder == folder) {
		return;
	}
	stopReorderPinned();
	clearSelection();
	if (folder) {
		saveChatsFilterScrollState(_filterId);
	}
	// 归档内按全部对话处理置顶与菜单，当前分组退出归档后再应用。
	_openedFolder = folder;
	_filterId = folder ? 0 : _controller->activeChatsFilterCurrent();
	refreshShownList();
	refreshWithCollapsedRows(true);
	if (_loadMoreCallback) {
		_loadMoreCallback();
	}
	if (!folder) {
		restoreChatsFilterScrollState(_filterId);
	}
}

void InnerWidget::changeOpenedForum(Data::Forum *forum) {
	Expects(!forum || !_savedSublists);

	if (_openedForum == forum) {
		return;
	}
	stopReorderPinned();
	clearSelection();

	if (forum) {
		saveChatsFilterScrollState(_filterId);
	}
	_filterId = (forum || _openedFolder)
		? 0
		: _controller->activeChatsFilterCurrent();
	if (_openedForum) {
		// If we close it inside forum destruction we should not schedule.
		session().data().forumIcons().scheduleUserpicsReset(_openedForum);
	}
	_openedForum = forum;
	if (!forum) {
		updateSearchIn();
		moveSearchIn();
	}
	_st = forum ? &st::forumTopicRow : &st::defaultDialogRow;
	refreshShownList();
	if (!forum && _openedCommunity) {
		rebuildCommunitySections();
	}

	_openedForumLifetime.destroy();
	if (forum) {
		rpl::merge(
			forum->chatsListChanges(),
			forum->chatsListLoadedEvents()
		) | rpl::on_next([=] {
			refresh();
		}, _openedForumLifetime);
	}

	refreshWithCollapsedRows(true);
	if (_loadMoreCallback) {
		_loadMoreCallback();
	}

	if (!forum) {
		restoreChatsFilterScrollState(_filterId);
	}
}

void InnerWidget::rebuildCommunitySections() {
	_communityViewable.clear();
	_communitySelected = -1;
	setCommunityPressed(-1);
	if (!communityModeShown()) {
		return;
	}
	const auto owner = &session().data();
	for (const auto &linked : _openedCommunity->linkedPeers()) {
		if (linked.peer->isUser()) {
			continue;
		} else if (Data::CommunityChatJoined(linked.peer)) {
			continue;
		}
		const auto history = owner->history(linked.peer);
		if (_shownList->getRow(Key(history))) {
			continue;
		}
		if (Data::IsCommunityChatViewable(linked)) {
			_communityViewable.add(history, _narrowRatio);
		}
	}
	_communityViewable.finalize();
}

void InnerWidget::changeOpenedCommunity(Data::CommunityInfo *community) {
	Expects(!community || !_savedSublists);

	if (_openedCommunity == community) {
		return;
	}
	stopReorderPinned();
	clearSelection();
	if (community) {
		_communityScrollTop = _visibleTop;
	}
	const auto was = _openedCommunity;
	_openedCommunity = community;
	refreshShownList();
	_openedCommunityLifetime.destroy();
	_communityRequestableList.destroy();
	_communityRequestableCount = 0;
	if (community) {
		_communityRequestableList = object_ptr<CommunityRequestableList>(
			this,
			_controller,
			community);
		_communityRequestableList->countValue(
		) | rpl::on_next([=](int count) {
			_communityRequestableCount = count;
			refresh();
		}, _openedCommunityLifetime);

		_communityRequestableList->heightValue(
		) | rpl::skip(1) | rpl::on_next([=] {
			refresh();
		}, _openedCommunityLifetime);

		community->linkedPeersValue(
		) | rpl::on_next([=] {
			rebuildCommunitySections();
			refresh();
		}, _openedCommunityLifetime);

		community->refreshed(
		) | rpl::on_next([=] {
			update();
		}, _openedCommunityLifetime);
	} else {
		rebuildCommunitySections();
	}
	refreshWithCollapsedRows(true);
	if (_loadMoreCallback) {
		_loadMoreCallback();
	}

	if (!community && was) {
		restoreScrollShowingCommunity(was);
	}
}

void InnerWidget::restoreScrollShowingCommunity(
		not_null<Data::CommunityInfo*> community) {
	const auto was = std::max(_communityScrollTop, 0);
	const auto history = session().data().history(community->channel());
	const auto row = _shownList->getRow(Key(history));
	const auto visible = _visibleBottom - _visibleTop;
	if (row && visible > 0) {
		const auto top = dialogsOffset() + row->top();
		if (top < was || top + row->height() > was + visible) {
			scrollToItem(top, row->height());
			return;
		}
	}
	_mustScrollTo.fire({ was, -1 });
}

void InnerWidget::showSavedSublists() {
	Expects(!_geometryInited);
	Expects(!_savedSublists);

	_savedSublists = &session().data().savedMessages();

	stopReorderPinned();
	clearSelection();

	_filterId = 0;
	_openedForum = nullptr;
	_st = &st::defaultDialogRow;
	refreshShownList();

	_openedForumLifetime.destroy();

	//session().data().savedMessages().chatsListChanges(
	//) | rpl::on_next([=] {
	//	refresh();
	//}, lifetime());

	refreshWithCollapsedRows(true);
	if (_loadMoreCallback) {
		_loadMoreCallback();
	}
}

void InnerWidget::showPeerMenu() {
	if (selecting()) {
		_selection->showMenu();
		return;
	} else if (!_selected) {
		return;
	}
	const auto &padding = st::defaultDialogRow.padding;
	const auto pos = QPoint(
		width() - padding.right(),
		_selected->top() + _selected->height() + padding.bottom());
	auto event = QContextMenuEvent(
		QContextMenuEvent::Keyboard,
		pos,
		mapToGlobal(pos));
	InnerWidget::contextMenuEvent(&event);
}

void InnerWidget::mouseMoveEvent(QMouseEvent *e) {
	if (_chatPreviewTouchGlobal || _touchDragStartGlobal) {
		return;
	}
	const auto globalPosition = e->globalPos();
	if (!_lastMousePosition) {
		_lastMousePosition = globalPosition;
		return;
	} else if (!_mouseSelection
		&& *_lastMousePosition == globalPosition) {
		return;
	}

	if (_lastMousePosition && *_lastMousePosition != globalPosition) {
		if (skipChatsListFreeze()) {
			unfreezeShownList(true);
		} else {
			if (!_freezeTimer.isActive()) {
				_shownList->freeze();
			}
			_freezeTimer.callOnce(details::kFreezeTimeout);
		}
	}

	if (_pressed && (e->buttons() & Qt::LeftButton)) {
		if (_qdragging) {
			return;
		}
		const auto delta = e->pos() - _dragStart;
		const auto dx = std::abs(delta.x());
		const auto dy = std::abs(delta.y());
		const auto horizontal = dx
			>= style::ConvertScale(kStartDragToFilterThresholdX);
		const auto thresholdY = _pressed->entry()->isPinnedDialog(_filterId)
			? kStartDragToFilterThresholdY
			: kStartDragToFilterThresholdX;
		const auto start = _selectionPress
			? (horizontal
				&& dx > dy
				&& canDragSelect()
				&& !_selection->dragging()
				&& _selection->contains(_pressed->history())
				&& (session().data().chatsFilters().has()
					|| _selection->canDragToField()))
			: (horizontal || dy >= style::ConvertScale(thresholdY));
		if (start && !_dragging && _pressed->history()) {
			unfreezeShownList(true);
			if (!_pressed) {
				return;
			}
			if (!_selectionPress) {
				_dragging = _pressed;
			}
			_qdragging = true;
			InvokeQueued(this, [=] { performDrag(); });
			return;
		}
	}

	selectByMouse(globalPosition);
	if (canDragSelect() && (e->buttons() & Qt::LeftButton)) {
		updateDragSelection(globalPosition);
	}
	if (_chatPreviewScheduled && !isUserpicPress()) {
		cancelChatPreview();
	}
}

bool InnerWidget::skipChatsListFreeze() const {
	return _dragging != nullptr;
}

void InnerWidget::unfreezeShownList(bool updateIfWasFrozen) {
	const auto wasFrozen = _freezeTimer.isActive();
	_freezeTimer.cancel();
	unfreezeShownListShifted();
	if (updateIfWasFrozen && wasFrozen) {
		update();
	}
}

// 冻结期间积压的换位在解冻时一次补上，离开原位的行走同一套过渡。
void InnerWidget::unfreezeShownListShifted() {
	if (!canShiftRows()) {
		_shownList->unfreeze();
		return;
	}
	const auto &list = _shownList->all();
	const auto was = RowsShift::Snapshot(list);
	_shownList->unfreeze();
	const auto offset = dialogsOffset();
	_rowsShift.reordered(
		was,
		list,
		_visibleTop - offset,
		_visibleBottom - offset);
}

// 置顶拖动和社群分区有各自的位移绘制，不叠加换位过渡。
bool InnerWidget::canShiftRows() const {
	return (_state == WidgetState::Default)
		&& !communityModeShown()
		&& !_dragging
		&& _pinnedRows.empty()
		&& !_pinnedShiftAnimation.animating()
		&& !anim::Disabled()
		&& isVisible();
}

// from 与 to 是列表坐标；wasVisibleTop 是滚动补偿之前的可见顶部。
void InnerWidget::shiftMovedRow(
		Key key,
		int from,
		int to,
		int wasVisibleTop) {
	const auto row = _shownList->getRow(key);
	if (!row || row->top() != to || !canShiftRows()) {
		return;
	}
	const auto &list = _shownList->all();
	const auto height = row->height();

	// 上移时原位之后的行不动；下移时原位由下一行接替。
	const auto nextTop = (to < from) ? (from + height) : from;
	const auto next = (nextTop < list.height())
		? list.rowAtY(nextTop)
		: nullptr;

	// 发生滚动补偿时上方新位已不影响可见内容，新位不再展开。
	const auto compensated = (_visibleTop != wasVisibleTop);
	const auto top = wasVisibleTop - dialogsOffset();
	const auto bottom = top + (_visibleBottom - _visibleTop);
	const auto above = (from + height <= top) && (to + height <= top);
	_rowsShift.leave(
		row,
		next ? next->key() : Key(),
		!above && (from < bottom));
	if (!above && !compensated && (to < bottom)) {
		_rowsShift.arrive(key);
	}
}

std::pair<Row*, int> InnerWidget::shownRowAtY(int y) const {
	if (!_rowsShift.animating()) {
		const auto row = _shownList->rowAtY(y);
		return { row, row ? row->top() : 0 };
	}
	const auto piece = _rowsShift.pieceAt(_shownList->all(), y);
	return piece.ghost
		? std::pair<Row*, int>()
		: std::pair<Row*, int>(piece.row, piece.top);
}

void InnerWidget::performDrag() {
	if (!_qdragging || !_pressed) {
		return;
	}
	const auto history = _pressed->history();
	if (!history
		|| (!_selectionPress && !session().data().chatsFilters().has())
		|| (_selectionPress && !_selection->contains(history))) {
		_qdragging = false;
		return;
	}

	auto mimeData = std::make_unique<QMimeData>();
	if (_selectionPress) {
		_selection->prepareDrag(_shownList, mimeData.get());
		if (mimeData->formats().isEmpty()) {
			_qdragging = false;
			return;
		}
	} else {
		auto byteArray = [&] {
			auto data = QByteArray();
			auto stream = QDataStream(&data, QIODevice::WriteOnly);
			stream << history->peer->id.value;
			stream << history->session().isTestMode();
			return data;
		}();
		mimeData->setData(
			u"application/x-telegram-dialog"_q,
			std::move(byteArray));

		if (const auto u = history->peer->username(); !u.isEmpty()) {
			mimeData->setText(session().createInternalLinkFull(u));
			mimeData->setData(
				u"application/x-telegram-input-field"_q,
				('@' + u).toUtf8());
		}
	}

	const auto &st = st::defaultDialogRow;
	auto pixmap = QPixmap(Size(st.height * style::DevicePixelRatio()));
	pixmap.setDevicePixelRatio(style::DevicePixelRatio());
	pixmap.fill(Qt::transparent);
	if (const auto draw = PaintUserpicCallback(history->peer, true)) {
		auto p = QPainter(&pixmap);
		p.setOpacity(0.7);
		const auto pos = (st.height - st.photoSize) / 2;
		draw(p, pos, pos, st.height, st.photoSize);
		if (_selectionPress) {
			const auto badge = Ui::UnreadBadgeStyle();
			p.setOpacity(1.);
			Ui::PaintUnreadBadge(
				p,
				QString::number(_selection->count()),
				st.height - pos,
				st.height - pos - badge.size,
				badge);
		}
	}

	Ui::Animations::Manager::SetScheduleWithInvokeQueued(true);

	_controller->cancelScheduledPreview();
	// This call enters event loop and can destroy any QObject.
	_controller->widget()->launchDrag(
		std::move(mimeData),
		[=, weak = base::make_weak(this)] {
			Ui::Animations::Manager::SetScheduleWithInvokeQueued(false);
			if (weak) {
				_selectionPress = false;
				clearPressed();
				finishReorderOnRelease();
				selectByMouse(QCursor::pos());
			}
		},
		pixmap);
}

void InnerWidget::cancelChatPreview() {
	_chatPreviewTouchGlobal = {};
	_chatPreviewScheduled = false;
	if (_chatPreviewRow.key) {
		updateDialogRow(base::take(_chatPreviewRow));
	}
	_controller->cancelScheduledPreview();
}

void InnerWidget::clearIrrelevantState() {
	if (_state == WidgetState::Default) {
		_hashtagSelected = -1;
		setHashtagPressed(-1);
		_hashtagDeleteSelected = _hashtagDeletePressed = false;
		_filteredSelected = -1;
		setFilteredPressed(-1, false, false);
		_idSearchSelected = -1;
		setIdSearchPressed(-1);
		_peerSearchSelected = -1;
		setPeerSearchPressed(-1, false);
		_previewSelected = -1;
		setPreviewPressed(-1);
		_searchedSelected = -1;
		setSearchedPressed(-1);
	} else if (_state == WidgetState::Filtered) {
		_collapsedSelected = -1;
		setCollapsedPressed(-1);
		_selected = nullptr;
		_communitySelected = -1;
		setCommunityPressed(-1);
		clearPressed();
	}
}

bool InnerWidget::lookupIsInBotAppButton(
		Row *row,
		QPoint localPosition) {
	if (_narrowRatio) {
		return false;
	}
	if (const auto user = details::MaybeBotWithApp(row)) {
		const auto it = _rightButtons.find(user->id);
		if (it != _rightButtons.end()) {
			return lookupIsInRightButton(it->second, localPosition);
		}
	}
	return false;
}

bool InnerWidget::lookupIsInRightButton(
		const RightButton &button,
		QPoint localPosition) {
	if (!button.st) {
		return false;
	}

	const auto s = button.bg.size() / style::DevicePixelRatio();
	const auto r = QRect(
		width() - s.width() - button.st->margin.right(),
		button.st->margin.top(),
		s.width(),
		s.height());
	return r.contains(localPosition);
}

void InnerWidget::selectByMouse(QPoint globalPosition) {
	const auto local = mapFromGlobal(globalPosition);
	if (updateReorderPinned(local)) {
		return;
	}
	_mouseSelection = true;
	_lastMousePosition = globalPosition;
	_lastRowLocalMouseX = local.x();

	const auto tagBase = QPoint(
		_searchTagsLeft,
		st::dialogsSearchTagBottom / 2);
	const auto tagPoint = local - tagBase;
	const auto inTags = _searchTags
		&& QRect(
			tagBase,
			QSize(width() - 2 * _searchTagsLeft, _searchTags->height())
		).contains(local);
	const auto tagLink = inTags
		? _searchTags->lookupHandler(tagPoint)
		: nullptr;
	ClickHandler::setActive(tagLink);
	if (inTags) {
		setCursor(tagLink ? style::cur_pointer : style::cur_default);
	}

	const auto w = width();
	const auto mouseY = local.y();
	clearIrrelevantState();
	if ((_pressButton == Qt::MiddleButton)
		&& _activeQuickAction
		&& (local.x() < 0 || local.x() >= w)) {
		deselectAllRows();
		return;
	}
	if (_state == WidgetState::Default) {
		const auto offset = dialogsOffset();
		const auto collapsedSelected = (mouseY >= 0
			&& mouseY < _collapsedRows.size() * st::dialogsImportantBarHeight)
			? (mouseY / st::dialogsImportantBarHeight)
			: -1;
		const auto hit = (collapsedSelected < 0 && mouseY >= offset)
			? shownRowAtY(mouseY - offset)
			: std::pair<Row*, int>();
		const auto selected = hit.first;
		const auto mappedY = selected ? mouseY - offset - hit.second : 0;
		const auto selectedTopicJump = selected
			&& selected->lookupIsInTopicJump(local.x(), mappedY);
		const auto selectedRightButton = selected
			&& lookupIsInBotAppButton(selected, QPoint(local.x(), mappedY));
		auto communitySelected = -1;
		if (communityModeShown() && !selected && collapsedSelected < 0) {
			const auto pick = [&](
					int sectionTop,
					int flatBase,
					const CommunityRowsView &view) {
				if (view.empty()) {
					return;
				}
				const auto localY = mouseY
					- (sectionTop + st::communityBarHeight);
				const auto index = view.indexByY(localY);
				if (index >= 0) {
					communitySelected = flatBase + index;
				}
			};
			pick(communityViewableTop(), 0, _communityViewable);
		}
		if (_collapsedSelected != collapsedSelected
			|| _selected != selected
			|| _communitySelected != communitySelected
			|| _selectedTopicJump != selectedTopicJump
			|| _selectedRightButton != selectedRightButton) {
			updateSelectedRow();
			_selected = selected;
			_communitySelected = communitySelected;
			_selectedTopicJump = selectedTopicJump;
			_selectedRightButton = selectedRightButton;
			_collapsedSelected = collapsedSelected;
			updateSelectedRow();
			setCursor((_selected
				|| _collapsedSelected >= 0
				|| _communitySelected >= 0)
				? style::cur_pointer
				: style::cur_default);
		}
	} else if (_state == WidgetState::Filtered) {
		auto wasSelected = isSelected();
		if (_hashtagResults.empty()) {
			_hashtagSelected = -1;
			_hashtagDeleteSelected = false;
		} else {
			auto skip = hashtagsOffset();
			auto hashtagSelected = (mouseY >= skip) ? ((mouseY - skip) / st::mentionHeight) : -1;
			if (hashtagSelected < 0 || hashtagSelected >= _hashtagResults.size()) {
				hashtagSelected = -1;
			}
			if (_hashtagSelected != hashtagSelected) {
				updateSelectedRow();
				_hashtagSelected = hashtagSelected;
				updateSelectedRow();
			}
			_hashtagDeleteSelected = (_hashtagSelected >= 0) && (local.x() >= w - st::mentionHeight);
		}
		if (!_filterResults.empty()) {
			auto skip = filteredOffset();
			auto filteredSelected = (mouseY >= skip)
				? filteredIndex(mouseY - skip)
				: -1;
			if (filteredSelected < 0 || filteredSelected >= _filterResults.size()) {
				filteredSelected = -1;
			}
			const auto mappedY = (filteredSelected >= 0)
				? mouseY - skip - _filterResults[filteredSelected].top
				: 0;
			const auto selectedTopicJump = (filteredSelected >= 0)
				&& _filterResults[filteredSelected].row->lookupIsInTopicJump(
					local.x(),
					mappedY);
			const auto selectedRightButton = (filteredSelected >= 0)
				? lookupIsInBotAppButton(
					_filterResults[filteredSelected].row,
					QPoint(local.x(), mappedY))
				: _selectedRightButton;
			if (_filteredSelected != filteredSelected
				|| _selectedTopicJump != selectedTopicJump
				|| _selectedRightButton != selectedRightButton) {
				updateSelectedRow();
				_filteredSelected = filteredSelected;
				_selectedTopicJump = selectedTopicJump;
				_selectedRightButton = selectedRightButton;
				updateSelectedRow();
			}
		}
		if (!_idSearchResults.empty()) {
			const auto skip = idSearchOffset();
			auto idSearchSelected = (mouseY >= skip) ? ((mouseY - skip) / st::dialogsRowHeight) : -1;
			if (idSearchSelected < 0 || idSearchSelected >= _idSearchResults.size()) {
				idSearchSelected = -1;
			}
			if (_idSearchSelected != idSearchSelected) {
				updateSelectedRow();
				_idSearchSelected = idSearchSelected;
				updateSelectedRow();
			}
		}
		if (!_peerSearchResults.empty()) {
			const auto skip = peerSearchOffset();
			auto peerSearchSelected = (mouseY >= skip) ? ((mouseY - skip) / st::dialogsRowHeight) : -1;
			if (peerSearchSelected < 0 || peerSearchSelected >= _peerSearchResults.size()) {
				peerSearchSelected = -1;
			}
			const auto mappedY = (peerSearchSelected >= 0)
				? mouseY - skip - (peerSearchSelected * st::dialogsRowHeight)
				: 0;
			const auto selectedRightButton = (peerSearchSelected >= 0)
				? (_peerSearchResults[peerSearchSelected]->sponsored
					&& lookupIsInRightButton(
						_peerSearchResults[peerSearchSelected]->sponsored->button,
						QPoint(local.x(), mappedY)))
				: _selectedRightButton;
			if (_peerSearchSelected != peerSearchSelected
				|| _selectedRightButton != selectedRightButton) {
				updateSelectedRow();
				_peerSearchSelected = peerSearchSelected;
				_selectedRightButton = selectedRightButton;
				updateSelectedRow();
			}
		}
		if (!_previewResults.empty()) {
			auto skip = previewOffset();
			auto previewSelected = (mouseY >= skip) ? ((mouseY - skip) / _st->height) : -1;
			if (previewSelected < 0 || previewSelected >= _previewResults.size()) {
				previewSelected = -1;
			}
			if (_previewSelected != previewSelected) {
				updateSelectedRow();
				_previewSelected = previewSelected;
				updateSelectedRow();
			}
			auto selectedMorePosts = false;
			const auto from = skip - st::searchedBarHeight;
			if (mouseY <= skip && mouseY >= from) {
				const auto left = width()
					- _morePostsWidth
					- 2 * st::searchedBarPosition.x();
				if (_morePostsWidth > 0 && local.x() >= left) {
					selectedMorePosts = true;
				}
			}
			if (_selectedMorePosts != selectedMorePosts) {
				update(0, from, width(), st::searchedBarHeight);
				_selectedMorePosts = selectedMorePosts;
			}
		}
		if (!_searchResults.empty()) {
			auto skip = searchedOffset();
			auto searchedSelected = (mouseY >= skip) ? ((mouseY - skip) / _st->height) : -1;
			if (searchedSelected < 0 || searchedSelected >= _searchResults.size()) {
				searchedSelected = -1;
			}
			if (_searchedSelected != searchedSelected) {
				updateSelectedRow();
				_searchedSelected = searchedSelected;
				updateSelectedRow();
			}
			auto selectedChatTypeFilter = false;
			const auto from = skip - st::searchedBarHeight;
			if (hasChatTypeFilter() && mouseY <= skip && mouseY >= from) {
				const auto left = width()
					- _chatTypeFilterWidth
					- 2 * st::searchedBarPosition.x();
				if (_chatTypeFilterWidth > 0 && local.x() >= left) {
					selectedChatTypeFilter = true;
				}
			}
			if (_selectedChatTypeFilter != selectedChatTypeFilter) {
				update(0, from, width(), st::searchedBarHeight);
				_selectedChatTypeFilter = selectedChatTypeFilter;
			}
		}
		if (!inTags && wasSelected != isSelected()) {
			setCursor(wasSelected ? style::cur_default : style::cur_pointer);
		}
	}
}

RowDescriptor InnerWidget::computeChatPreviewRow() const {
	auto result = computeChosenRow();
	if (const auto peer = result.key.peer()) {
		const auto topicId = _pressedTopicJump
			? _pressedTopicJumpRootId
			: MsgId();
		const auto sublistPeerId = _pressedTopicJump
			? _pressedSublistJumpPeerId
			: PeerId();
		if (const auto sublist = peer->monoforumSublistFor(sublistPeerId)) {
			return { sublist, FullMsgId() };
		} else if (const auto topic = peer->forumTopicFor(topicId)) {
			return { topic, FullMsgId() };
		}
	}
	return { result.key, result.message.fullId };
}

void InnerWidget::processGlobalForceClick(QPoint globalPosition) {
	const auto parent = parentWidget();
	if (_pressButton == Qt::LeftButton
		&& parent->rect().contains(parent->mapFromGlobal(globalPosition))) {
		showChatPreview();
	}
}

void InnerWidget::setupSelection(
		not_null<Ui::RpWidget*> parent,
		not_null<Ui::RpWidget*> header,
		Fn<void()> modeChanged) {
	_selection = std::make_unique<Selection>(
		this,
		_controller,
		parent,
		header,
		[=](History *history) {
			if (!history) {
				update(0, _visibleTop, width(), _visibleBottom - _visibleTop);
				return true;
			}
			if (const auto row = _shownList->getRow(history)) {
				const auto top = defaultRowTop(row);
				if (top < _visibleBottom
					&& top + row->height() > _visibleTop) {
					if (_archiveSlide.shift()
						|| _rowsShift.animating()
						|| _pinnedShiftAnimation.animating()) {
						const auto height = _visibleBottom - _visibleTop;
						update(0, _visibleTop, width(), height);
					} else {
						update(Selection::CheckRect().translated(0, top));
					}
					return true;
				}
			}
			return false;
		},
		std::move(modeChanged));
	const auto scrollBy = [=](int delta) {
		if (canDragSelect()) {
			_mustScrollTo.fire({ std::max(_visibleTop + delta, 0), -1 });
		}
	};
	const auto scrollDelta = [=](QPoint global) {
		return canDragSelect()
			? Ui::SelectingScrollDelta(
				QRect(0, _visibleTop, width(), _visibleBottom - _visibleTop),
				mapFromGlobal(global).y())
			: 0;
	};
	Ui::SetupSelectingScroll(this, scrollBy, scrollDelta);
}

bool InnerWidget::selecting() const {
	return _selection && _selection->active();
}

bool InnerWidget::canSelectChat(History *history) const {
	return _selection
		&& !_openedCommunity
		&& _state == WidgetState::Default
		&& Selection::CanSelect(history);
}

void InnerWidget::clearChatSelection() {
	if (selecting()) {
		_selection->clear();
		clearPressed();
	}
}

void InnerWidget::mousePressEvent(QMouseEvent *e) {
	if (activeMiddleQuickAction()) {
		clearPressed();
	}
	selectByMouse(e->globalPos());

	_selectionPress = selecting()
		|| ((e->modifiers() & Qt::ShiftModifier)
			&& e->button() == Qt::LeftButton
			&& _selected
			&& canSelectChat(_selected->history()));
	if (_selectionPress && e->button() != Qt::LeftButton) {
		return;
	}
	_pressButton = e->button();
	setPressed(_selected, _selectedTopicJump, _selectedRightButton);
	setCollapsedPressed(_collapsedSelected);
	setHashtagPressed(_hashtagSelected);
	_hashtagDeletePressed = _hashtagDeleteSelected;
	setFilteredPressed(
		_filteredSelected,
		_selectedTopicJump,
		_selectedRightButton);
	setIdSearchPressed(_idSearchSelected);
	setPeerSearchPressed(_peerSearchSelected, _selectedRightButton);
	setPreviewPressed(_previewSelected);
	setSearchedPressed(_searchedSelected);
	setCommunityPressed(_communitySelected);
	_pressedMorePosts = _selectedMorePosts;
	_pressedChatTypeFilter = _selectedChatTypeFilter;

	const auto alt = (e->modifiers() & Qt::AltModifier);
	if (!_selectionPress && alt && showChatPreview()) {
		return;
	} else if (!_selectionPress && !alt && isUserpicPress()) {
		scheduleChatPreview(e->globalPos());
	}

	if (_pressed) {
		auto row = _pressed;
		const auto weakThis = base::make_weak(this);
		const auto weakEntry = base::make_weak(row->entry());
		const auto updateCallback = [weakThis, weakEntry] {
			const auto that = weakThis.get();
			if (!that || !that->_pinnedShiftAnimation.animating()) {
				if (const auto entry = weakEntry.get()) {
					entry->updateChatListEntry();
				}
			}
		};
		const auto origin = e->pos()
			- QPoint(0, dialogsOffset() + _pressed->top());
		if (_pressButton != Qt::MiddleButton
			|| !addQuickActionRipple(row, updateCallback)) {
			addRightButtonRipple(origin, updateCallback);
		}
		_dragStart = e->pos();
	} else if (base::in_range(_filteredPressed, 0, _filterResults.size())) {
		const auto &result = _filterResults[_filteredPressed];
		const auto row = result.row;
		const auto filterId = _filterId;
		const auto origin = e->pos()
			- QPoint(0, filteredOffset() + result.top);
		// 右侧按钮可能比会话行存活更久，回调只持有弱引用。
		const auto weakThis = base::make_weak(this);
		const auto weakRow = base::make_weak(row);
		const auto updateCallback = [weakThis, weakRow, filterId] {
			const auto that = weakThis.get();
			const auto strong = weakRow.get();
			if (that && strong) {
				that->repaintDialogRow(filterId, strong);
			}
		};
		addRightButtonRipple(origin, updateCallback);
	} else if (base::in_range(_peerSearchPressed, 0, _peerSearchResults.size())) {
		auto &result = _peerSearchResults[_peerSearchPressed];
		const auto origin = e->pos()
			- QPoint(0, peerSearchOffset() + _peerSearchPressed * st::dialogsRowHeight);
		const auto updateCallback = [this, peer = result->peer] {
			updateSearchResult(peer);
		};
		addRightButtonRipple(origin, updateCallback);
	}
	ClickHandler::pressed();
	if (anim::Disabled()
		&& !canDragSelect()
		&& !activeMiddleQuickAction()
		&& !_chatPreviewScheduled
		&& (!_pressed || !_pressed->entry()->isPinnedDialog(_filterId))) {
		mousePressReleased(e->globalPos(), e->button(), e->modifiers());
	}
}

bool InnerWidget::addRightButtonRipple(QPoint origin, Fn<void()> updateCallback) {
	if (!(_pressedRightButton && _pressedRightButtonData)) {
		return false;
	}
	const auto size = _pressedRightButtonData->bg.size()
		/ style::DevicePixelRatio();
	// The ripple outlives the row it was created for: it is owned per peer by
	// _rightButtons, which is cleared only on a palette change. Keep the
	// callback in the button and refresh it on every press, so a ripple never
	// keeps calling the one captured on the very first press.
	//
	// Capturing the RightButton raw is safe: _rightButtons is a node based
	// unordered_map, so inserting more buttons never invalidates pointers to
	// the existing ones, and the only thing that removes this one - clear()
	// above - destroys the ripple that holds this callback along with it.
	const auto data = _pressedRightButtonData;
	data->rippleUpdate = std::move(updateCallback);
	if (!data->ripple) {
		data->ripple = std::make_unique<Ui::RippleAnimation>(
			data->st->button.ripple,
			Ui::RippleAnimation::RoundRectMask(size, size.height() / 2),
			[=] {
				if (const auto &callback = data->rippleUpdate) {
					callback();
				}
			});
	}
	const auto shift = QPoint(
		width() - size.width() - _pressedRightButtonData->st->margin.right(),
		_pressedRightButtonData->st->margin.top());
	_pressedRightButtonData->ripple->add(origin - shift);
	return true;
}

bool InnerWidget::addQuickActionRipple(
		not_null<Row*> row,
		Fn<void()> updateCallback) {
	if (_activeQuickAction) {
		return false;
	}
	const auto action = Core::App().settings().quickDialogAction();
	if (action == Dialogs::Ui::QuickDialogAction::Disabled) {
		return false;
	}
	const auto history = row->history();
	if (!history) {
		return false;
	}
	const auto type = ResolveQuickDialogLabel(history, action, _filterId);
	if (type == Dialogs::Ui::QuickDialogActionLabel::Disabled) {
		return false;
	}
	const auto key = history->peer->id.value;
	const auto context = ensureQuickAction(
		key,
		Ui::QuickActionTrigger::MiddleButton);

	auto name = ResolveQuickDialogLottieIconName(type);
	const auto rowHeight = row->height();
	context->icon = Lottie::MakeIcon({
		.name = std::move(name),
		.sizeOverride = Size(st::dialogsQuickActionSize),
	});
	context->action = action;
	context->label = type;
	const auto frame = context->icon->framesCount() - 1;
	if (anim::Disabled()) {
		context->staticFeedback = true;
		context->icon->jumpTo(frame, std::move(updateCallback));
		updateQuickActionRow(key);
		return true;
	}
	auto ready = [=] {
		if (_activeQuickAction.get() != context) {
			return;
		}
		const auto size = QSize(
			st::dialogsQuickActionRippleSize,
			rowHeight);
		if (!context->ripple) {
			context->ripple = std::make_unique<Ui::RippleAnimation>(
				st::defaultRippleAnimation,
				Ui::RippleAnimation::RectMask(size),
				updateCallback);
		}
		if (!context->rippleFg) {
			context->rippleFg = std::make_unique<Ui::RippleAnimation>(
				st::defaultRippleAnimation,
				Ui::RippleAnimation::MaskByDrawer(
					size,
					true,
					[&](QPainter &p) {
						p.setCompositionMode(
							QPainter::CompositionMode_Source);
						p.fillRect(Rect(size), Qt::transparent);
						DrawQuickAction(
							p,
							Rect(size),
							context->icon.get(),
							type);
					}),
				std::move(updateCallback));
		}
		context->ripple->add(QPoint(size.width() / 2, size.height() / 2));
		context->rippleFg->add(QPoint(size.width() / 2, size.height() / 2));
	};
	context->icon->jumpTo(
		frame,
		crl::guard(this, std::move(ready)));

	return true;
}

const std::vector<Key> &InnerWidget::pinnedChatsOrder() const {
	const auto owner = &session().data();
	return _savedSublists
		? owner->pinnedChatsOrder(_savedSublists)
		: _openedForum
		? owner->pinnedChatsOrder(_openedForum)
		: _filterId
		? owner->pinnedChatsOrder(_filterId)
		: owner->pinnedChatsOrder(_openedFolder);
}

void InnerWidget::checkReorderPinnedStart(QPoint localPosition) {
	if (!_pressed
		|| _selectionPress
		|| _dragging
		|| (_state != WidgetState::Default)
		|| _pressedRightButtonData) {
		return;
	} else if (std::abs(localPosition.y() - _dragStart.y())
		< style::ConvertScale(kStartReorderThreshold)) {
		return;
	}
	if ((_pressButton == Qt::MiddleButton)
		&& (Core::App().settings().quickDialogAction()
			!= Dialogs::Ui::QuickDialogAction::Disabled)) {
		return;
	}
	unfreezeShownList(true);
	_dragging = _pressed;
	startReorderPinned(localPosition);
}

void InnerWidget::startReorderPinned(QPoint localPosition) {
	Expects(_dragging != nullptr);

	_rowsShift.clear();

	cancelChatPreview();
	if (updateReorderIndexGetCount() < 2) {
		_dragging = nullptr;
	} else {
		const auto &order = pinnedChatsOrder();
		_pinnedOnDragStart = base::flat_set<Key>{
			order.begin(),
			order.end()
		};
		_pinnedRows[_draggingIndex].yadd = anim::value(0, localPosition.y() - _dragStart.y());
		_pinnedRows[_draggingIndex].animStartTime = crl::now();
		_pinnedShiftAnimation.start();
	}
}

int InnerWidget::countPinnedIndex(Row *ofRow) {
	if (!ofRow || !ofRow->entry()->isPinnedDialog(_filterId)) {
		return -1;
	}
	auto result = 0;
	for (const auto &row : *_shownList) {
		if (row->entry()->fixedOnTopIndex()) {
			continue;
		} else if (!row->entry()->isPinnedDialog(_filterId)) {
			break;
		} else if (row == ofRow) {
			return result;
		}
		++result;
	}
	return -1;
}

void InnerWidget::savePinnedOrder() {
	if (_savedSublists && _savedSublists->parentChat()) {
		return;
	}
	const auto &newOrder = pinnedChatsOrder();
	if (newOrder.size() != _pinnedOnDragStart.size()) {
		return; // Something has changed in the set of pinned chats.
	}
	for (const auto &key : newOrder) {
		if (!_pinnedOnDragStart.contains(key)) {
			return; // Something has changed in the set of pinned chats.
		}
	}
	if (_savedSublists) {
		session().api().savePinnedOrder(&session().data().savedMessages());
	} else if (_openedForum) {
		session().api().savePinnedOrder(_openedForum);
	} else if (_filterId) {
		Api::SaveNewFilterPinned(&session(), _filterId);
	} else {
		session().api().savePinnedOrder(_openedFolder);
	}
}

void InnerWidget::finishReorderPinned() {
	auto wasDragging = (_dragging != nullptr);
	if (wasDragging) {
		savePinnedOrder();
		_dragging = nullptr;
		_touchDragStartGlobal = {};
		_qdragging = false;
	}

	_draggingIndex = -1;
	if (!_pinnedShiftAnimation.animating()) {
		_pinnedRows.clear();
		_aboveIndex = -1;
	}
	if (wasDragging) {
		_draggingScroll.cancel();
	}
}

bool InnerWidget::finishReorderOnRelease() {
	if (!_dragging) {
		return false;
	}
	updateReorderIndexGetCount();
	if (_draggingIndex >= 0) {
		_pinnedRows[_draggingIndex].yadd.start(0.);
		_pinnedRows[_draggingIndex].animStartTime = crl::now();
		if (!_pinnedShiftAnimation.animating()) {
			_pinnedShiftAnimation.start();
		}
	}
	finishReorderPinned();
	return true;
}

void InnerWidget::stopReorderPinned() {
	_pinnedShiftAnimation.stop();
	finishReorderPinned();
}

int InnerWidget::updateReorderIndexGetCount() {
	auto index = countPinnedIndex(_dragging);
	if (index < 0) {
		finishReorderPinned();
		return 0;
	}

	const auto count = Dialogs::PinnedDialogsCount(_filterId, _shownList);
	Assert(index < count);
	if (count < 2) {
		stopReorderPinned();
		return 0;
	}

	_draggingIndex = index;
	_aboveIndex = _draggingIndex;
	while (count > _pinnedRows.size()) {
		_pinnedRows.emplace_back();
	}
	while (count < _pinnedRows.size()) {
		_pinnedRows.pop_back();
	}
	return count;
}

bool InnerWidget::updateReorderPinned(QPoint localPosition) {
	checkReorderPinnedStart(localPosition);
	auto pinnedCount = updateReorderIndexGetCount();
	if (pinnedCount < 2) {
		return false;
	}

	const auto draggingHeight = _dragging->height();
	const auto promoted = fixedOnTopCount();
	auto yaddWas = _pinnedRows[_draggingIndex].yadd.current();
	auto shift = 0;
	auto shiftHeight = 0;
	auto now = crl::now();
	const auto crossThreshold = [&](int height) {
		return std::max(draggingHeight / 2, height - draggingHeight / 2);
	};
	if (_dragStart.y() > localPosition.y() && _draggingIndex > 0) {
		auto delta = _dragStart.y() - localPosition.y();
		for (auto from = _draggingIndex; from > 0; --from) {
			const auto height
				= (*(_shownList->cbegin() + promoted + from - 1))->height();
			if (delta < crossThreshold(height)) {
				break;
			}
			delta -= height;
			--shift;
			_shownList->movePinned(_dragging, -1);
			std::swap(_pinnedRows[from], _pinnedRows[from - 1]);
			_pinnedRows[from].yadd = anim::value(
				_pinnedRows[from].yadd.current() - draggingHeight,
				0);
			_pinnedRows[from].animStartTime = now;
			shiftHeight -= height;
		}
	} else if (_dragStart.y() < localPosition.y()
			&& _draggingIndex + 1 < pinnedCount) {
		auto delta = localPosition.y() - _dragStart.y();
		for (auto from = _draggingIndex; from + 1 < pinnedCount; ++from) {
			const auto height
				= (*(_shownList->cbegin() + promoted + from + 1))->height();
			if (delta < crossThreshold(height)) {
				break;
			}
			delta -= height;
			++shift;
			_shownList->movePinned(_dragging, 1);
			std::swap(_pinnedRows[from], _pinnedRows[from + 1]);
			_pinnedRows[from].yadd = anim::value(
				_pinnedRows[from].yadd.current() + draggingHeight,
				0);
			_pinnedRows[from].animStartTime = now;
			shiftHeight += height;
		}
	}
	if (shift) {
		_draggingIndex += shift;
		_aboveIndex = _draggingIndex;
		_dragStart.setY(_dragStart.y() + shiftHeight);
		if (!_pinnedShiftAnimation.animating()) {
			_pinnedShiftAnimation.start();
		}
	}
	_aboveTopShift = int(std::ceil(_pinnedRows[_aboveIndex].yadd.current()));
	_pinnedRows[_draggingIndex].yadd = anim::value(
		yaddWas - shiftHeight,
		localPosition.y() - _dragStart.y());
	if (!_pinnedRows[_draggingIndex].animStartTime) {
		_pinnedRows[_draggingIndex].yadd.finish();
	}
	pinnedShiftAnimationCallback(now);

	const auto delta = [&] {
		if (localPosition.y() < _visibleTop) {
			return localPosition.y() - _visibleTop;
		} else if ((localPosition.y() > _visibleBottom)
			&& (_savedSublists
				|| _openedFolder
				|| _openedForum
				|| _filterId)) {
			return localPosition.y() - _visibleBottom;
		}
		return 0;
	}();

	_draggingScroll.checkDeltaScroll(delta);
	return true;
}

bool InnerWidget::pinnedShiftAnimationCallback(crl::time now) {
	if (anim::Disabled()) {
		now += st::stickersRowDuration;
	}

	auto animating = false;
	auto updateMin = -1;
	auto updateMax = 0;
	for (auto i = 0, l = static_cast<int>(_pinnedRows.size()); i != l; ++i) {
		auto start = _pinnedRows[i].animStartTime;
		if (start) {
			if (updateMin < 0) updateMin = i;
			updateMax = i;
			if (start + st::stickersRowDuration > now && now >= start) {
				_pinnedRows[i].yadd.update(float64(now - start) / st::stickersRowDuration, anim::sineInOut);
				animating = true;
			} else {
				_pinnedRows[i].yadd.finish();
				_pinnedRows[i].animStartTime = 0;
			}
		}
	}
	updateReorderIndexGetCount();
	if (_draggingIndex >= 0) {
		if (updateMin < 0 || updateMin > _draggingIndex) {
			updateMin = _draggingIndex;
		}
		if (updateMax < _draggingIndex) updateMax = _draggingIndex;
	}
	if (updateMin >= 0) {
		const auto minHeight = _st->height;
		const auto maxHeight = st::taggedForumDialogRow.height;
		auto top = pinnedOffset();
		auto updateFrom = top + minHeight * (updateMin - 1);
		auto updateHeight = maxHeight * (updateMax - updateMin + 3);
		if (base::in_range(_aboveIndex, 0, _pinnedRows.size())) {
			// Always include currently dragged chat in its current and old positions.
			auto aboveRowBottom = top + (_aboveIndex + 1) * maxHeight;
			auto aboveTopShift
				= int(std::ceil(_pinnedRows[_aboveIndex].yadd.current()));
			accumulate_max(updateHeight, (aboveRowBottom - updateFrom) + _aboveTopShift);
			accumulate_max(updateHeight, (aboveRowBottom - updateFrom) + aboveTopShift);
			_aboveTopShift = aboveTopShift;
		}
		update(0, updateFrom, width(), updateHeight);
	}
	if (!animating) {
		_aboveIndex = _draggingIndex;
	}
	return animating;
}

void InnerWidget::mouseReleaseEvent(QMouseEvent *e) {
	mousePressReleased(e->globalPos(), e->button(), e->modifiers());
}

void InnerWidget::mousePressReleased(
		QPoint globalPosition,
		Qt::MouseButton button,
		Qt::KeyboardModifiers modifiers) {
	if (_chatPreviewScheduled) {
		_controller->cancelScheduledPreview();
	}
	if (button == Qt::LeftButton && canDragSelect()) {
		updateDragSelection(globalPosition);
	}
	const auto draggedSelection = _qdragging
		|| (_selection && _selection->dragging());
	const auto pressButton = base::take(_pressButton);
	const auto selectionPress = base::take(_selectionPress);

	const auto wasDragging = finishReorderOnRelease();

	auto collapsedPressed = _collapsedPressed;
	setCollapsedPressed(-1);
	const auto pressedTopicRootId = _pressedTopicJumpRootId;
	const auto pressedSublistPeerId = _pressedSublistJumpPeerId;
	const auto pressedTopicJump = _pressedTopicJump;
	const auto pressedRightButton = _pressedRightButton;
	auto pressed = _pressed;
	const auto quick = activeMiddleQuickAction();
	const auto quickHistory = (quick
		&& pressButton == Qt::MiddleButton
		&& button == Qt::MiddleButton
		&& pressed
		&& pressed == _selected)
		? pressed->history()
		: nullptr;
	const auto quickAction = quickHistory
		? quick->action
		: Ui::QuickDialogAction::Disabled;
	clearPressed();
	auto hashtagPressed = _hashtagPressed;
	setHashtagPressed(-1);
	auto hashtagDeletePressed = _hashtagDeletePressed;
	_hashtagDeletePressed = false;
	auto filteredPressed = _filteredPressed;
	setFilteredPressed(-1, false, false);
	auto idSearchPressed = _idSearchPressed;
	setIdSearchPressed(-1);
	auto peerSearchPressed = _peerSearchPressed;
	setPeerSearchPressed(-1, false);
	auto previewPressed = _previewPressed;
	setPreviewPressed(-1);
	auto searchedPressed = _searchedPressed;
	setSearchedPressed(-1);
	auto communityPressed = _communityPressed;
	setCommunityPressed(-1);
	const auto pressedMorePosts = _pressedMorePosts;
	_pressedMorePosts = false;
	const auto pressedChatTypeFilter = _pressedChatTypeFilter;
	_pressedChatTypeFilter = false;
	if (wasDragging) {
		selectByMouse(globalPosition);
	}
	if (_pressedRightButtonData && _pressedRightButtonData->ripple) {
		_pressedRightButtonData->ripple->lastStop();
	}
	if (quickHistory) {
		PerformQuickDialogAction(
			_controller,
			quickHistory->peer,
			quickAction,
			_filterId);
	}
	updateSelectedRow();
	if (selectionPress) {
		if (!draggedSelection
			&& button == Qt::LeftButton
			&& pressed
			&& pressed == _selected) {
			_selection->toggle(_shownList, pressed->history(), modifiers);
		}
	} else if (!wasDragging && button == Qt::LeftButton) {
		if ((collapsedPressed >= 0 && collapsedPressed == _collapsedSelected)
			|| (pressed
				&& pressed == _selected
				&& pressedTopicJump == _selectedTopicJump
				&& pressedRightButton == _selectedRightButton)
			|| (hashtagPressed >= 0
				&& hashtagPressed == _hashtagSelected
				&& hashtagDeletePressed == _hashtagDeleteSelected)
			|| (filteredPressed >= 0
				&& filteredPressed == _filteredSelected
				&& pressedRightButton == _selectedRightButton)
			|| (idSearchPressed >= 0
				&& idSearchPressed == _idSearchSelected)
			|| (peerSearchPressed >= 0
				&& peerSearchPressed == _peerSearchSelected
				&& pressedRightButton == _selectedRightButton)
			|| (previewPressed >= 0
				&& previewPressed == _previewSelected)
			|| (searchedPressed >= 0
				&& searchedPressed == _searchedSelected)
			|| (communityPressed >= 0
				&& communityPressed == _communitySelected)
			|| (pressedMorePosts
				&& pressedMorePosts == _selectedMorePosts)
			|| (pressedChatTypeFilter
				&& pressedChatTypeFilter == _selectedChatTypeFilter)) {
			if (pressedRightButton && (pressed || filteredPressed >= 0)) {
				const auto &row = pressed
					? pressed
					: _filterResults[filteredPressed].row.get();
				if (const auto user = details::MaybeBotWithApp(row)) {
					_openBotMainAppRequests.fire(peerToUser(user->id));
				}
			} else if (pressedRightButton && peerSearchPressed >= 0) {
				showSponsoredMenu(peerSearchPressed, globalPosition);
			} else {
				chooseRow(
					modifiers,
					pressedTopicRootId,
					pressedSublistPeerId);
			}
		}
	}
	if (auto activated = ClickHandler::unpressed()) {
		ActivateClickHandler(window(), activated, ClickContext{
			button,
			QVariant::fromValue(ClickHandlerContext{
				.sessionWindow = _controller,
			}) });
	}
}

void InnerWidget::setCollapsedPressed(int pressed) {
	_collapsedPressed = pressed;
}

void InnerWidget::setPressed(
		Row *pressed,
		bool pressedTopicJump,
		bool pressedRightButton) {
	if ((_pressed != pressed)
		|| (pressed && _pressedTopicJump != pressedTopicJump)
		|| (pressed && _pressedRightButton != pressedRightButton)) {
		if (_pressedRightButtonData && _pressedRightButtonData->ripple) {
			_pressedRightButtonData->ripple->lastStop();
		}
		_pressed = pressed;
		if (pressed || !pressedTopicJump || !pressedRightButton) {
			_pressedTopicJump = pressedTopicJump;
			_pressedRightButton = pressedRightButton;
			if (pressedRightButton) {
				if (const auto user = details::MaybeBotWithApp(pressed)) {
					const auto it = _rightButtons.find(user->id);
					if (it != _rightButtons.end()) {
						_pressedRightButtonData = &(it->second);
					}
				}
			}
			const auto history = (pressed && pressedTopicJump)
				? pressed->history()
				: nullptr;
			const auto item = history ? history->chatListMessage() : nullptr;
			_pressedTopicJumpRootId = item ? item->topicRootId() : MsgId();
			_pressedSublistJumpPeerId = item
				? item->sublistPeerId()
				: PeerId();
		}
	}
}

void InnerWidget::clearPressed() {
	_qdragging = false;
	if (_selection) {
		_selection->finishDrag();
	}
	if (activeMiddleQuickAction()) {
		deactivateQuickAction();
	}
	setPressed(nullptr, false, false);
}

void InnerWidget::setHashtagPressed(int pressed) {
	_hashtagPressed = pressed;
}

void InnerWidget::setFilteredPressed(
		int pressed,
		bool pressedTopicJump,
		bool pressedRightButton) {
	if (_filteredPressed != pressed
		|| (pressed >= 0 && _pressedTopicJump != pressedTopicJump)
		|| (pressed >= 0 && _pressedRightButton != pressedRightButton)) {
		if (_pressedRightButtonData && _pressedRightButtonData->ripple) {
			_pressedRightButtonData->ripple->lastStop();
		}
		_filteredPressed = pressed;
		if (pressed >= 0 || !pressedTopicJump || !pressedRightButton) {
			_pressedTopicJump = pressedTopicJump;
			_pressedRightButton = pressedRightButton;
			if (pressed >= 0 && pressedRightButton) {
				const auto &row = _filterResults[pressed].row;
				if (const auto history = row->history()) {
					const auto it = _rightButtons.find(history->peer->id);
					if (it != _rightButtons.end()) {
						_pressedRightButtonData = &(it->second);
					}
				}
			}
			const auto history = pressedTopicJump
				? _filterResults[pressed].row->history()
				: nullptr;
			const auto item = history ? history->chatListMessage() : nullptr;
			_pressedTopicJumpRootId = item ? item->topicRootId() : MsgId();
			_pressedSublistJumpPeerId = item
				? item->sublistPeerId()
				: PeerId();
		}
	}
}

void InnerWidget::setPeerSearchPressed(int pressed, bool pressedRightButton) {
	if (_peerSearchPressed != pressed
		|| (pressed >= 0 && _pressedRightButton != pressedRightButton)) {
		if (_pressedRightButtonData && _pressedRightButtonData->ripple) {
			_pressedRightButtonData->ripple->lastStop();
		}
		_peerSearchPressed = pressed;
		if (pressed >= 0 || !pressedRightButton) {
			_pressedRightButton = pressedRightButton;
			if (pressed >= 0 && pressedRightButton) {
				const auto &entry = _peerSearchResults[pressed];
				if (entry->sponsored) {
					_pressedRightButtonData = &entry->sponsored->button;
				}
			}
		}
	}
}

void InnerWidget::setIdSearchPressed(int pressed) {
	_idSearchPressed = pressed;
}

void InnerWidget::setPreviewPressed(int pressed) {
	_previewPressed = pressed;
}

void InnerWidget::setSearchedPressed(int pressed) {
	_searchedPressed = pressed;
}

void InnerWidget::setCommunityPressed(int pressed) {
	_communityPressed = pressed;
}

void InnerWidget::resizeEvent(QResizeEvent *e) {
	if (_searchTags) {
		_searchTags->resizeToWidth(width() - 2 * _searchTagsLeft);
	}
	resizeEmpty();
	moveSearchIn();
	updateCommunityRequestableGeometry();
}

void InnerWidget::moveSearchIn() {
	if (!_searchIn) {
		return;
	}
	const auto searchInWidth = std::max(
		width(),
		st::columnMinimalWidthLeft - _narrowWidth);
	_searchIn->resizeToWidth(searchInWidth);
	_searchIn->moveToLeft(0, searchInChatOffset());
}

void InnerWidget::dialogRowReplaced(
		Row *oldRow,
		Row *newRow) {
	if (oldRow
		&& !newRow
		&& (_shownList->getRow(oldRow->key()) == oldRow)) {
		// 此时行还在列表里，序号和位置仍是删除前的。
		const auto &list = _shownList->all();
		const auto index = oldRow->index() + 1;
		const auto next = (index < list.size())
			? (list.cbegin() + index)->get()
			: nullptr;
		const auto bottom = _visibleBottom - dialogsOffset();
		if (canShiftRows()) {
			_rowsShift.leave(
				oldRow,
				next ? next->key() : Key(),
				oldRow->top() < bottom);
		}
		if (_selection && _selection->visible()) {
			_selection->remove(oldRow->history());
		}
	}
	if (oldRow) {
		invalidateCachedRow(details::RowsCacheKey(oldRow->entry()));
	}
	if (newRow) {
		invalidateCachedRow(details::RowsCacheKey(newRow->entry()));
	}
	if (_activeSubItemsRow == oldRow) {
		_activeSubItemsRow = nullptr;
	}
	auto found = false;
	if (_state == WidgetState::Filtered) {
		const auto i = ranges::find(
			_filterResults,
			oldRow,
			[](const FilterResult &result) { return result.row.get(); });
		if (i != end(_filterResults)) {
			found = true;
			replaceFilterResult(i, newRow);
		}
	}
	if (_selected == oldRow) {
		_selected = newRow;
	}
	if (_pressed == oldRow) {
		if (newRow) {
			setPressed(newRow, _pressedTopicJump, _pressedRightButton);
		} else {
			clearPressed();
		}
	}
	if (_dragging == oldRow) {
		if (newRow) {
			_dragging = newRow;
		} else {
			stopReorderPinned();
		}
	}
	if (found) {
		refresh();
	}
}

void InnerWidget::replaceFilterResult(
		std::vector<FilterResult>::iterator first,
		Row *newRow) {
	const auto oldRow = first->row;
	auto top = first->top;
	for (auto i = first; i != end(_filterResults);) {
		if (i->row == oldRow) { // this row is shown in filtered and maybe is in contacts!
			if (!newRow) {
				if (i - begin(_filterResults) <= _filteredPressed) {
					setFilteredPressed(-1, false, false);
				}
				i = _filterResults.erase(i);
				continue;
			}
			i->row = newRow;
		}
		i->top = top;
		top += i->row->height();
		++i;
	}
	if (_filteredSelected >= int(_filterResults.size())) {
		_filteredSelected = -1;
	}
}

void InnerWidget::handleChatListEntryRefreshes() {
	using Event = Data::Session::ChatListEntryRefresh;
	session().data().chatListEntryRefreshes(
	) | rpl::filter([=](const Event &event) {
		if (event.filterId != _filterId) {
			return false;
		} else if (const auto topic = event.key.topic()) {
			return (topic->forum() == _openedForum);
		} else if (const auto sublist = event.key.sublist()) {
			return sublist->parent() == _savedSublists;
		} else if (communityModeShown()) {
			const auto history = event.key.history();
			return history
				&& (history->communityListInfo() == _openedCommunity);
		} else if (_openedForum) {
			return false;
		} else {
			const auto history = event.key.history();
			const auto info = history
				? history->communityListInfo()
				: nullptr;
			return !info || !info->collapsedInDialogs();
		}
	}) | rpl::on_next([=](const Event &event) {
		if (event.moved.from != event.moved.to) {
			_listViews->moved();
		}
		const auto offset = dialogsOffset();
		const auto from = offset + event.moved.from;
		const auto to = offset + event.moved.to;
		const auto &key = event.key;
		const auto entry = key.entry();
		const auto wasVisibleTop = _visibleTop;

		// Don't jump in chats list scroll position while dragging.
		if (!_dragging
			&& (from != to)
			&& (_state == WidgetState::Default)
			&& (key.topic()
				? (key.topic()->forum() == _openedForum)
				: key.sublist()
				? (key.sublist()->parent() == _savedSublists)
				: communityModeShown()
				? (entry->asHistory()
					&& entry->asHistory()->communityListInfo()
						== _openedCommunity)
				: _openedForum
				? false
				: (entry->folder() == _openedFolder
					&& !(entry->asHistory()
						&& entry->asHistory()->communityListInfo()
						&& entry->asHistory()->communityListInfo()
							->collapsedInDialogs())))) {
			_dialogMoved.fire({ from, to });
		}

		if (event.existenceChanged) {
			if (!entry->inChatList()) {
				if (key == _menuRow.key) {
					closeMenuForRemovedRow();
				}
				if (_selected && _selected->key() == key) {
					_selected = nullptr;
				}
				if (_pressed && _pressed->key() == key) {
					clearPressed();
				}
				const auto i = ranges::find(
					_filterResults,
					key,
					&FilterResult::key);
				if (i != _filterResults.end()) {
					replaceFilterResult(i, nullptr);
				}
				_updated.fire({});
			}
			if (communityModeShown()) {
				rebuildCommunitySections();
			}
			refresh();
		} else if (_state == WidgetState::Default && from != to) {
			shiftMovedRow(
				key,
				event.moved.from,
				event.moved.to,
				wasVisibleTop);
			update(
				0,
				std::min(from, to),
				width(),
				std::abs(from - to) + event.moved.height);
		}
	}, lifetime());
}

void InnerWidget::repaintCollapsedFolderRow(not_null<Data::Folder*> folder) {
	for (auto i = 0, l = int(_collapsedRows.size()); i != l; ++i) {
		if (_collapsedRows[i]->folder == folder) {
			update(0, i * st::dialogsImportantBarHeight, width(), st::dialogsImportantBarHeight);
			return;
		}
	}
}

int InnerWidget::defaultRowTop(not_null<Row*> row) const {
	const auto index = row->index();
	auto top = dialogsOffset();
	if (base::in_range(index, 0, _pinnedRows.size())) {
		top += int(base::SafeRound(_pinnedRows[index].yadd.current()));
	}
	return top + row->top();
}

void InnerWidget::repaintDialogRow(
		FilterId filterId,
		not_null<Row*> row) {
	if (!animatedPreviewCached(row)) {
		invalidateCachedRow(details::RowsCacheKey(row->entry()));
	}
	if (_state == WidgetState::Default) {
		if (_filterId == filterId) {
			if (const auto folder = row->folder()) {
				repaintCollapsedFolderRow(folder);
			}
			update(0, defaultRowTop(row), width(), row->height());
		}
	} else if (_state == WidgetState::Filtered) {
		if (!filterId) {
			for (auto i = 0, l = int(_filterResults.size()); i != l; ++i) {
				const auto &result = _filterResults[i];
				if (result.key() == row->key()) {
					update(
						0,
						filteredOffset() + result.top,
						width(),
						result.row->height());
					break;
				}
			}
		}
	}
}

void InnerWidget::repaintDialogRow(RowDescriptor row) {
	updateDialogRow(row);
}

void InnerWidget::refreshDialogRow(RowDescriptor row) {
	if (row.key) {
		invalidateCachedRow(details::RowsCacheKey(row.key.entry()));
	}
	if (row.fullId) {
		for (const auto &result : _searchResults) {
			if (result->item()->fullId() == row.fullId) {
				result->itemView().itemInvalidated(result->item());
			}
		}
	}
	repaintDialogRow(row);
}

void InnerWidget::updateSearchResult(not_null<PeerData*> peer) {
	if (_state == WidgetState::Filtered) {
		const auto i = ranges::find(
			_peerSearchResults,
			peer,
			&PeerSearchResult::peer);
		if (i != end(_peerSearchResults)) {
			const auto top = peerSearchOffset();
			const auto index = (i - begin(_peerSearchResults));
			rtlupdate(
				0,
				top + index * st::dialogsRowHeight,
				width(),
				st::dialogsRowHeight);
		}
	}
}

void InnerWidget::updateDialogRow(
		RowDescriptor row,
		QRect updateRect,
		UpdateRowSections sections) {
	if (IsServerMsgId(-row.fullId.msg)) {
		if (const auto peer = row.key.peer()) {
			if (const auto from = peer->migrateFrom()) {
				if (const auto migrated = from->owner().historyLoaded(from)) {
					row = RowDescriptor(
						migrated,
						FullMsgId(from->id, -row.fullId.msg));
				}
			}
		}
	}

	if (row.key) {
		const auto dialog = (_state == WidgetState::Default)
			? _shownList->getRow(row.key)
			: nullptr;
		if (!dialog || !animatedPreviewCached(dialog)) {
			invalidateCachedRow(details::RowsCacheKey(row.key.entry()));
		}
	}
	const auto updateRow = [&](int rowTop, int rowHeight) {
		if (!updateRect.isEmpty()) {
			rtlupdate(updateRect.translated(0, rowTop));
		} else {
			rtlupdate(0, rowTop, width(), rowHeight);
		}
	};
	if (_state == WidgetState::Default) {
		if (sections & UpdateRowSection::Default) {
			if (const auto folder = row.key.folder()) {
				repaintCollapsedFolderRow(folder);
			}
			if (const auto dialog = _shownList->getRow(row.key)) {
				const auto position = dialog->index();
				auto top = dialogsOffset();
				if (base::in_range(position, 0, _pinnedRows.size())) {
					const auto yadd = _pinnedRows[position].yadd.current();
					top += int(base::SafeRound(yadd));
				}
				updateRow(top + dialog->top(), dialog->height());
			}
			for (auto i = 0, count = communityRowCount(); i != count; ++i) {
				const auto viewable = communityRowAt(i);
				if (viewable->key() == row.key) {
					updateRow(
						communityRowAbsoluteTop(i),
						viewable->height());
					break;
				}
			}
		}
	} else if (_state == WidgetState::Filtered) {
		if ((sections & UpdateRowSection::Filtered)
			&& !_filterResults.empty()) {
			for (const auto &result : _filterResults) {
				if (result.key() == row.key) {
					updateRow(
						filteredOffset() + result.top,
						result.row->height());
					break;
				}
			}
		}
		if ((sections & UpdateRowSection::PeerSearch)
			&& !_peerSearchResults.empty()) {
			if (const auto peer = row.key.peer()) {
				const auto rowHeight = st::dialogsRowHeight;
				auto index = 0;
				for (const auto &result : _peerSearchResults) {
					if (result->peer == peer) {
						updateRow(
							peerSearchOffset() + index * rowHeight,
							rowHeight);
						break;
					}
					++index;
				}
			}
		}
		if ((sections & UpdateRowSection::MessageSearch)
			&& !_searchResults.empty()) {
			const auto add = searchedOffset();
			auto index = 0;
			for (const auto &result : _searchResults) {
				if (isSearchResultActive(result.get(), row)) {
					updateRow(add + index * _st->height, _st->height);
					break;
				}
				++index;
			}
		}
	}
}

void InnerWidget::enterEventHook(QEnterEvent *e) {
	setMouseTracking(true);
}

Row *InnerWidget::shownRowByKey(Key key) {
	const auto entry = key.entry();
	if (_savedSublists) {
		const auto sublist = entry->asSublist();
		if (!sublist || sublist->parent() != _savedSublists) {
			return nullptr;
		}
	} else if (_openedForum) {
		const auto topic = entry->asTopic();
		if (!topic || topic->forum() != _openedForum) {
			return nullptr;
		}
	} else if (_openedCommunity) {
		const auto history = entry->asHistory();
		if (!history || history->communityListInfo() != _openedCommunity) {
			return nullptr;
		}
	} else if (_openedFolder) {
		const auto history = entry->asHistory();
		if (!history || history->folder() != _openedFolder) {
			return nullptr;
		}
	} else {
		const auto history = entry->asHistory();
		if (!entry->asFolder() && !entry->asSecretChat()
			&& (!history || history->folder())) {
			return nullptr;
		}
	}
	const auto links = entry->chatListLinks(FilterId());
	return links ? links->main.get() : nullptr;
}

bool InnerWidget::animatedPreviewCached(not_null<Row*> row) {
	if (!_rowsScrollCache.scrolling()) {
		return false;
	}
	const auto i = _cachedRows.find(details::RowsCacheKey(row->entry()));
	if (i == end(_cachedRows)
		|| (i->second.preview.isEmpty()
			&& i->second.badge.isEmpty()
			&& !i->second.video)) {
		return false;
	}
	const auto thread = row->thread();
	const auto item = thread ? row->entry()->chatListMessage() : nullptr;
	if (!item) {
		return false;
	}
	const auto history = row->history();
	const auto peer = history ? history->peer.get() : nullptr;
	const auto forumish = peer
		&& (peer->displayAsForum() || history->amMonoforumAdmin());
	if (!thread->lastItemDialogsView().prepared(
			item,
			forumish ? peer->forum() : nullptr,
			forumish ? peer->monoforum() : nullptr)) {
		return false;
	}
	i->second.bandDirty = true;
	return true;
}

void InnerWidget::invalidateCachedRow(uint64 rowId) {
	_rowsScrollCache.invalidate(rowId);
	_cachedRows.erase(rowId);
}

void InnerWidget::invalidateLoadedUserpics() {
	if (!_rowsScrollCache.scrolling()
		|| (_state != WidgetState::Default)) {
		return;
	}
	const auto skip = dialogsOffset();
	const auto &list = _shownList->all();
	const auto till = _visibleBottom - skip;
	for (auto i = list.findByY(_visibleTop - skip), e = list.cend()
		; i != e
		; ++i) {
		const auto row = (*i).get();
		if (row->top() >= till) {
			break;
		}
		const auto history = row->history();
		if (!history) {
			continue;
		}
		const auto key = details::RowsCacheKey(row->entry());
		const auto it = _cachedRows.find(key);
		if (it == end(_cachedRows)) {
			continue;
		}
		const auto userpicKey = history->peer->userpicUniqueKey(
			row->userpicView());
		if (userpicKey != it->second.userpic) {
			invalidateCachedRow(key);
		}
	}
}

void InnerWidget::paintCachedRowOverlays(
		QPainter &p,
		not_null<Row*> row,
		uint64 rowId,
		const Ui::PaintContext &context) {
	auto i = _cachedRows.find(rowId);
	if (i == end(_cachedRows)) {
		return;
	}
	if (!context.narrow) {
		if (const auto videoUserpic = validateVideoUserpic(row)) {
			const auto history = row->history();
			row->paintUserpic(
				p,
				row->entry(),
				history ? history->peer.get() : nullptr,
				videoUserpic,
				context,
				false);

			// Starting the video may synchronously erase the cached row.
			i = _cachedRows.find(rowId);
			if (i == end(_cachedRows)) {
				return;
			}
		}
	}
	if (!i->second.badge.isEmpty()) {
		row->entry()->chatListPeerBadge().paintEmojiStatusFrame(
			p,
			context.now,
			context.paused,
			i->second.badge.topLeft());
	}
	if (!i->second.preview.isEmpty()) {
		if (const auto thread = row->thread()) {
			paintAnimatedPreview(
				p,
				&thread->lastItemDialogsView(),
				i->second,
				context);
		}
	}
}

void InnerWidget::paintAnimatedPreview(
		QPainter &p,
		not_null<Ui::MessageView*> view,
		CachedRow &cached,
		const Ui::PaintContext &context) {
	const auto geometry = cached.preview;
	const auto ratio = style::DevicePixelRatio();
	const auto size = geometry.size() * ratio;
	if (size.isEmpty()) {
		return;
	}
	if (cached.band.size() != size) {
		cached.band = QImage(size, QImage::Format_RGB32);
		cached.band.setDevicePixelRatio(ratio);
		cached.bandDirty = true;
	}
	if (cached.bandDirty) {
		cached.bandDirty = false;
		cached.band.fill(st::dialogsBg->c);
		auto q = QPainter(&cached.band);
		q.translate(-geometry.topLeft());
		view->paint(q, geometry, context);
	}
	p.drawImage(geometry.topLeft(), cached.band);
}

void InnerWidget::updateSelectedRow(Key key) {
	if (key) {
		invalidateCachedRow(details::RowsCacheKey(key.entry()));
	} else if (_selected) {
		invalidateCachedRow(details::RowsCacheKey(_selected->entry()));
	}
	if (_state == WidgetState::Default) {
		if (key) {
			const auto row = shownRowByKey(key);
			if (!row) {
				return;
			}
			auto position = row->index();
			auto top = dialogsOffset();
			if (base::in_range(position, 0, _pinnedRows.size())) {
				const auto yadd = _pinnedRows[position].yadd.current();
				top += int(base::SafeRound(yadd));
			}
			update(0, top + row->top(), width(), row->height());
		} else if (_selected) {
			update(0, dialogsOffset() + _selected->top(), width(), _selected->height());
		} else if (_collapsedSelected >= 0) {
			update(0, _collapsedSelected * st::dialogsImportantBarHeight, width(), st::dialogsImportantBarHeight);
		} else if (_communitySelected >= 0) {
			if (const auto row = communityRowAt(_communitySelected)) {
				update(
					0,
					communityRowAbsoluteTop(_communitySelected),
					width(),
					row->height());
			}
		}
	} else if (_state == WidgetState::Filtered) {
		if (key) {
			for (auto i = 0, l = int(_filterResults.size()); i != l; ++i) {
				const auto &result = _filterResults[i];
				if (result.key() == key) {
					update(0, filteredOffset() + result.top, width(), result.row->height());
					break;
				}
			}
		} else if (_hashtagSelected >= 0) {
			update(0, hashtagsOffset() + _hashtagSelected * st::mentionHeight, width(), st::mentionHeight);
		} else if (_filteredSelected >= 0) {
			if (_filteredSelected < _filterResults.size()) {
				const auto &result = _filterResults[_filteredSelected];
				update(0, filteredOffset() + result.top, width(), result.row->height());
			}
		} else if (_idSearchSelected >= 0) {
			update(0, idSearchOffset() + _idSearchSelected * st::dialogsRowHeight, width(), st::dialogsRowHeight);
		} else if (_peerSearchSelected >= 0) {
			update(0, peerSearchOffset() + _peerSearchSelected * st::dialogsRowHeight, width(), st::dialogsRowHeight);
		} else if (_previewSelected >= 0) {
			update(0, previewOffset() + _previewSelected * _st->height, width(), _st->height);
		} else if (_searchedSelected >= 0) {
			update(0, searchedOffset() + _searchedSelected * _st->height, width(), _st->height);
		}
	}
}

bool InnerWidget::waitingForChatsFilter() const {
	return _controller->isPrimary()
		&& !_savedSublists
		&& !_openedFolder
		&& !_openedForum
		&& !_openedCommunity
		&& ExtrasSettings::getInstance().hideAllChatsFolder()
		&& !session().data().chatsFilters().loaded();
}

void InnerWidget::refreshShownList() {
	const auto list = waitingForChatsFilter()
		? not_null<IndexedList*>(_pendingChatsList.get())
		: _savedSublists
		? _savedSublists->chatsList()->indexed()
		: _openedForum
		? _openedForum->topicsList()->indexed()
		: _openedCommunity
		? _openedCommunity->chatsList()->indexed()
		: _filterId
		? session().data().chatsFilters().chatsList(_filterId)->indexed()
		: session().data().chatsList(_openedFolder)->indexed();
	if (_shownList != list) {
		if (_selection) {
			_selection->clear(anim::type::instant);
		}
		clearPressed();
		_shownList->unfreeze();
		_rowsShift.clear();
		_shownList = list;
		_shownList->updateHeights(_narrowRatio);
		_activeSubItemsRow = nullptr;
		_listViews->moved();
	}
}

void InnerWidget::leaveEventHook(QEvent *e) {
	if (canDragSelect()) {
		return;
	}
	setMouseTracking(false);
	unfreezeShownList(false);
	clearSelection();
	update();
}

void InnerWidget::dragLeft() {
	setMouseTracking(false);
	unfreezeShownList(false);
	clearSelection();
	update();
}

FilterId InnerWidget::filterId() const {
	return _filterId;
}

void InnerWidget::clearSelection() {
	_mouseSelection = false;
	_lastMousePosition = std::nullopt;
	_lastRowLocalMouseX = -1;
	deselectAllRows();
	setCommunityPressed(-1);
}

bool InnerWidget::hasSelection() const {
	return isSelected();
}

void InnerWidget::deselectAllRows() {
	if (!isSelected()) {
		return;
	}
	updateSelectedRow();
	_collapsedSelected = -1;
	_selectedMorePosts = false;
	_selectedChatTypeFilter = false;
	_selected = nullptr;
	_communitySelected = -1;
	_filteredSelected
		= _searchedSelected
		= _previewSelected
		= _peerSearchSelected
		= _hashtagSelected
		= -1;
	setCursor(style::cur_default);
}

void InnerWidget::fillSupportSearchMenu(not_null<Ui::PopupMenu*> menu) {
	const auto globalSearch = (_searchState.tab == ChatSearchTab::MyMessages)
		|| (_searchState.tab == ChatSearchTab::PublicPosts)
		|| (_searchState.tab == ChatSearchTab::Archive)
		|| (_searchState.tab == ChatSearchTab::ThisCommunity);
	if (!globalSearch && _searchState.inChat) {
		return;
	}
	const auto all = session().settings().supportAllSearchResults();
	const auto text = all ? "Only one from chat" : "Show all messages";
	menu->addAction(text, [=] {
		session().settings().setSupportAllSearchResults(!all);
		session().saveSettingsDelayed();
	});
}

void InnerWidget::fillSearchResultMenu(
		not_null<Ui::PopupMenu*> menu,
		FullMsgId itemId) {
	const auto owner = &session().data();
	const auto item = owner->message(itemId);
	if (!item) {
		return;
	}
	const auto controller = _controller;
	if (item->isHistoryEntry()) {
		menu->addAction(tr::lng_context_to_msg(tr::now), [=] {
			if (const auto item = owner->message(itemId)) {
				JumpToMessageClickHandler(item)->onClick({});
			}
		}, &st::menuIconShowInChat);
	}
	const auto media = item->media();
	if (const auto document = media ? media->document() : nullptr) {
		if (document->loading()) {
			menu->addAction(tr::lng_context_cancel_download(tr::now), [=] {
				document->cancel();
			}, &st::menuIconCancel);
		} else {
			const auto filepath = document->filepath(true);
			if (!filepath.isEmpty()) {
				menu->addAction((Platform::IsMac()
					? tr::lng_context_show_in_finder(tr::now)
					: tr::lng_context_show_in_folder(tr::now)),
					base::fn_delayed(
						st::defaultDropdownMenu.menu.ripple.hideDuration,
						this,
						[=] { File::ShowInFolder(filepath); }),
					&st::menuIconShowInFolder);
			}
			if (item->allowsForward()) {
				HistoryView::AddSaveDocumentAction(
					Ui::Menu::CreateAddActionCallback(menu),
					item,
					document,
					controller);
			}
		}
	}
	HistoryView::AddPostLinkAction(
		menu,
		controller,
		item,
		HistoryView::Context::History);
	if (item->allowsForward()) {
		menu->addAction(tr::lng_context_forward_msg(tr::now), [=] {
			Window::ShowForwardMessagesBox(controller, { 1, itemId });
		}, &st::menuIconForward);
	}
	if (item->canDelete()) {
		menu->addAction(Ui::DeleteMessageContextAction(
			menu->menu(),
			[=] {
				if (const auto item = owner->message(itemId)) {
					controller->show(Box<DeleteMessagesBox>(item));
				}
			},
			item->ttlDestroyAt(),
			[=] { _menu = nullptr; }));
	}
}

void InnerWidget::fillFoundMessageMenu(
		not_null<Ui::PopupMenu*> menu,
		FullMsgId itemId) {
	const auto owner = &session().data();
	const auto item = owner->message(itemId);
	if (!item || _savedSublists) {
		return;
	}
	const auto addAction = Ui::Menu::CreateAddActionCallback(menu);
	const auto openInNewWindow = [=] {
		const auto item = owner->message(itemId);
		if (!item) {
			return;
		}
		Ui::PreventDelayedActivation();
		const auto topic = item->topic();
		const auto key = topic ? Key(topic) : Key(item->history());
		_chosenRow.fire({
			.key = key,
			.message = item->position(),
			.newWindow = true,
		});
	};
	addAction(
		tr::lng_context_new_window(tr::now),
		openInNewWindow,
		&st::menuIconNewWindow);
	const auto separated = std::make_shared<bool>(false);
	const auto addChatAction = [=](Ui::Menu::MenuCallback::Args &&args) {
		if (!*separated) {
			*separated = true;
			Window::AddSeparatorAndShiftUp(addAction);
		}
		return addAction(std::move(args));
	};
	Window::FillDialogsEntryMenu(
		_controller,
		EntryState{
			.key = item->history()->migrateToOrMe(),
			.section = EntryState::Section::SearchResultMenu,
		},
		Ui::Menu::MenuCallback(addChatAction));
}

bool InnerWidget::showChatPreview() {
	const auto row = computeChatPreviewRow();
	const auto callback = crl::guard(this, [=](bool shown) {
		chatPreviewShown(shown, row);
	});
	return _controller->showChatPreview(row, callback);
}

void InnerWidget::chatPreviewShown(bool shown, RowDescriptor row) {
	_chatPreviewScheduled = false;
	if (shown) {
		const auto chosen = computeChosenRow();
		if (!chosen.sponsoredRandomId.isEmpty() && row.key == chosen.key) {
			auto &messages = session().sponsoredMessages();
			messages.clicked(chosen.sponsoredRandomId, false, false);
		}
		_chatPreviewRow = row;
		if (base::take(_chatPreviewTouchGlobal)) {
			_touchCancelRequests.fire({});
		}
		ClickHandler::unpressed();
		mousePressReleased(QCursor::pos(), Qt::NoButton, Qt::NoModifier);
	} else {
		cancelChatPreview();
		const auto globalPosition = QCursor::pos();
		if (rect().contains(mapFromGlobal(globalPosition))) {
			setMouseTracking(true);
			selectByMouse(globalPosition);
		}
	}
}

bool InnerWidget::scheduleChatPreview(QPoint positionOverride) {
	const auto row = computeChatPreviewRow();
	const auto callback = crl::guard(this, [=](bool shown) {
		chatPreviewShown(shown, row);
	});
	_chatPreviewScheduled = _controller->scheduleChatPreview(
		row,
		callback,
		nullptr,
		positionOverride);
	return _chatPreviewScheduled;
}

void InnerWidget::contextMenuEvent(QContextMenuEvent *e) {
	if (selecting()) {
		const auto position = (e->reason() == QContextMenuEvent::Keyboard)
			? std::nullopt
			: std::optional(e->globalPos());
		_selection->showMenu(position);
		e->accept();
		return;
	}
	_menu = nullptr;

	const auto fromMouse = e->reason() == QContextMenuEvent::Mouse;

	if (fromMouse) {
		if (e->modifiers() & Qt::AltModifier) {
			return;
		}
		selectByMouse(e->globalPos());
	}

	const auto row = [&]() -> RowDescriptor {
		if (_state == WidgetState::Default) {
			if (_selected) {
				return { _selected->key(), FullMsgId() };
			} else if (base::in_range(_collapsedSelected, 0, _collapsedRows.size())) {
				if (const auto folder = _collapsedRows[_collapsedSelected]->folder) {
					return { folder, FullMsgId() };
				}
			} else if (const auto viewable = communityRowAt(_communitySelected)) {
				return { viewable->key(), FullMsgId() };
			}
		} else if (_state == WidgetState::Filtered) {
			if (base::in_range(_filteredSelected, 0, _filterResults.size())) {
				return { _filterResults[_filteredSelected].key(), FullMsgId() };
			} else if (base::in_range(_previewSelected, 0, _previewResults.size())) {
				return {
					_previewResults[_previewSelected]->item()->history(),
					_previewResults[_previewSelected]->item()->fullId()
				};
			} else if (base::in_range(_searchedSelected, 0, _searchResults.size())) {
				return {
					_searchResults[_searchedSelected]->item()->history(),
					_searchResults[_searchedSelected]->item()->fullId()
				};
			}
		}
		return RowDescriptor();
	}();
	if (!row.key) {
		return;
	}

	_menuRow = row;
	if (_pressButton != Qt::LeftButton) {
		const auto button = (_pressButton == Qt::MiddleButton)
			? Qt::NoButton
			: _pressButton;
		mousePressReleased(e->globalPos(), button, e->modifiers());
	}

	const auto supportMenu = row.fullId && session().supportMode();
	const auto resultMenu = row.fullId
		&& !supportMenu
		&& _searchResultsOnlyTitle;
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		(supportMenu
			? st::defaultPopupMenu
			: resultMenu
			? st::popupMenuWithIcons
			: st::popupMenuExpandedSeparator));
	if (supportMenu) {
		fillSupportSearchMenu(_menu.get());
	} else if (resultMenu) {
		fillSearchResultMenu(_menu.get(), row.fullId);
	} else if (row.fullId) {
		fillFoundMessageMenu(_menu.get(), row.fullId);
	} else {
		const auto history = row.key.history();
		auto select = Fn<void()>();
		if (canSelectChat(history)) {
			select = [=] {
				if (canSelectChat(history)) {
					_selection->toggle(_shownList, history);
				}
			};
		}
		Window::FillDialogsEntryMenu(
			_controller,
			Dialogs::EntryState{
				.key = row.key,
				.section = Dialogs::EntryState::Section::ContextMenu,
				.filterId = _filterId,
			},
			Ui::Menu::CreateAddActionCallback(_menu),
			nullptr,
			std::move(select));
	}
	QObject::connect(_menu.get(), &QObject::destroyed, [=] {
		if (_menuRow.key) {
			updateDialogRow(base::take(_menuRow));
		}
		if (!fromMouse) {
			return;
		}
		const auto globalPosition = QCursor::pos();
		if (rect().contains(mapFromGlobal(globalPosition))) {
			setMouseTracking(true);
			selectByMouse(globalPosition);
		}
	});
	const auto close = [=] { closeMenuForRemovedRow(); };
	if (const auto topic = row.key.topic()) {
		topic->destroyed() | rpl::on_next(close, _menu->lifetime());
	} else if (const auto sublist = row.key.sublist()) {
		sublist->destroyed() | rpl::on_next(close, _menu->lifetime());
	}
	if (_menu->empty()) {
		_menu = nullptr;
	} else {
		_menu->popup(e->globalPos());
		e->accept();
	}
}

void InnerWidget::showSponsoredMenu(int peerSearchIndex, QPoint globalPos) {
	_menu = nullptr;

	const auto count = int(_peerSearchResults.size());
	const auto entry = (peerSearchIndex >= 0 && peerSearchIndex < count)
		? _peerSearchResults[peerSearchIndex].get()
		: nullptr;
	if (!entry || !entry->sponsored) {
		return;
	}

	_peerSearchMenu = peerSearchIndex;
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuExpandedSeparator);
	const auto peer = entry->peer;
	const auto remove = crl::guard(this, [=] {
		_sponsoredRemoved.emplace(peer);
		if (_pressedRightButtonData) {
			for (const auto &result : _peerSearchResults) {
				if (result->peer == peer
					&& result->sponsored
					&& _pressedRightButtonData
						== &result->sponsored->button) {
					_pressedRightButtonData = nullptr;
					_pressedRightButton = false;
					break;
				}
			}
		}
		_peerSearchResults.erase(
			ranges::remove(
				_peerSearchResults,
				peer,
				&PeerSearchResult::peer),
			end(_peerSearchResults));
		refresh();
	});
	Menu::FillSponsored(
		Ui::Menu::CreateAddActionCallback(_menu),
		_controller->uiShow(),
		Menu::SponsoredPhrases::Search,
		session().sponsoredMessages().lookupDetails(entry->sponsored->data),
		session().sponsoredMessages().createReportCallback(
			entry->sponsored->data.randomId,
			remove));
	QObject::connect(_menu.get(), &QObject::destroyed, [=] {
		if (_peerSearchMenu >= 0
			&& _peerSearchMenu < _peerSearchResults.size()) {
			const auto index = std::exchange(_peerSearchMenu, -1);
			updateSearchResult(_peerSearchResults[index]->peer);
		}
		const auto globalPosition = QCursor::pos();
		if (rect().contains(mapFromGlobal(globalPosition))) {
			setMouseTracking(true);
			selectByMouse(globalPosition);
		}
	});
	if (_menu->empty()) {
		_menu = nullptr;
	} else {
		_menu->popup(globalPos);
	}
}

void InnerWidget::closeMenuForRemovedRow() {
	if (base::take(_menuRow).key && _menu) {
		InvokeQueued(_menu.get(), [=] { _menu = nullptr; });
	}
}

void InnerWidget::showEvent(QShowEvent *e) {
	refreshListViews();
}

void InnerWidget::hideEvent(QHideEvent *e) {
	if (canDragSelect()) {
		clearPressed();
	}
	_listViews->setShown(false);
}

void InnerWidget::checkActivation() {
	refreshListViews();
}

void InnerWidget::parentGeometryChanged() {
	const auto globalPosition = QCursor::pos();
	if (rect().contains(mapFromGlobal(globalPosition))) {
		setMouseTracking(true);
		if (_mouseSelection) {
			selectByMouse(globalPosition);
		}
	}
}

bool InnerWidget::processTouchEvent(not_null<QTouchEvent*> e) {
	const auto point = e->touchPoints().empty()
		? std::optional<QPoint>()
		: e->touchPoints().front().screenPos().toPoint();
	switch (e->type()) {
	case QEvent::TouchBegin: {
		if (!point || selecting()) {
			return false;
		}
		selectByMouse(*point);
		if (isUserpicPressOnWide() && scheduleChatPreview(*point)) {
			_chatPreviewTouchGlobal = point;
		} else if (!_dragging) {
			_touchDragStartGlobal = point;
			_touchDragPinnedTimer.callOnce(QApplication::startDragTime());
		}
	} break;

	case QEvent::TouchUpdate: {
		if (!point) {
			return false;
		}
		if (_chatPreviewTouchGlobal) {
			const auto delta = (*_chatPreviewTouchGlobal - *point);
			if (delta.manhattanLength() >= QApplication::startDragDistance()) {
				cancelChatPreview();
			}
		}
		if (_touchDragStartGlobal && _dragging) {
			updateReorderPinned(mapFromGlobal(*point));
			return _dragging != nullptr;
		} else if (_touchDragStartGlobal) {
			const auto delta = (*_touchDragStartGlobal - *point);
			if (delta.manhattanLength() >= QApplication::startDragDistance()) {
				if (_touchDragPinnedTimer.isActive()) {
					_touchDragPinnedTimer.cancel();
					_touchDragStartGlobal = {};
					_touchDragNowGlobal = {};
				} else {
					dragPinnedFromTouch();
				}
			} else {
				_touchDragNowGlobal = point;
			}
		}
	} break;

	case QEvent::TouchEnd:
	case QEvent::TouchCancel: {
		if (_chatPreviewTouchGlobal) {
			cancelChatPreview();
		}
		if (_touchDragStartGlobal) {
			_touchDragStartGlobal = {};
			return finishReorderOnRelease();
		}
	} break;
	}
	return false;
}

void InnerWidget::dragPinnedFromTouch() {
	Expects(_touchDragStartGlobal.has_value());

	const auto global = *_touchDragStartGlobal;
	_touchDragPinnedTimer.cancel();
	selectByMouse(global);
	if (!_selected || _dragging || _state != WidgetState::Default) {
		return;
	}
	_dragStart = mapFromGlobal(global);
	unfreezeShownList(true);
	_dragging = _selected;
	const auto now = mapFromGlobal(_touchDragNowGlobal.value_or(global));
	startReorderPinned(now);
	updateReorderPinned(now);
}

bool InnerWidget::needCollapsedRowsRefresh() const {
	const auto archive = !_shownList->empty()
		? _shownList->begin()->get()->folder()
		: nullptr;
	const auto collapsedHasArchive = !_collapsedRows.empty()
		&& (_collapsedRows.back()->folder != nullptr);
	const auto archiveIsCollapsed = (archive != nullptr)
		&& session().settings().archiveCollapsed();
	const auto archiveIsInMainMenu = (archive != nullptr)
		&& isArchiveInMainMenu(&session());
	return archiveIsInMainMenu
		? (collapsedHasArchive || !_skipTopDialog)
		: archiveIsCollapsed
			? (!collapsedHasArchive || !_skipTopDialog)
			: (collapsedHasArchive || _skipTopDialog);
}

void InnerWidget::editOpenedFilter() {
	if (_filterId > 0) {
		EditExistingFilter(_controller, _filterId);
	}
}

void InnerWidget::refresh(bool toTop) {
	_rowsScrollCache.clear();
	_cachedRows.clear();
	_activeSubItemsRow = nullptr;
	if (!_geometryInited) {
		return;
	} else if (needCollapsedRowsRefresh()) {
		return refreshWithCollapsedRows(toTop);
	}
	refreshEmpty();
	if (_searchTags) {
		_searchTagsLeft = st::dialogsFilterSkip
			+ st::dialogsFilterPadding.x();
		_searchTags->resizeToWidth(width() - 2 * _searchTagsLeft);
	}
	auto h = 0;
	if (_state == WidgetState::Default) {
		if (communityModeShown()) {
			const auto requestableShown = _communityRequestableList
				&& (_communityRequestableCount > 0);
			if (_shownList->empty()
				&& _communityViewable.empty()
				&& !requestableShown) {
				h = st::dialogsEmptyHeight;
			} else {
				h = communitySectionsBottom();
			}
		} else if (_shownList->empty()) {
			h = st::dialogsEmptyHeight;
		} else {
			h = dialogsOffset() + _shownList->height();
		}
	} else if (_state == WidgetState::Filtered) {
		if (_searchEmpty && !_searchEmpty->isHidden()) {
			_searchEmpty->setMinimalHeight(st::recentPeersEmptyHeightMin);
			_searchEmpty->move(0, searchedOffset());
			h = searchedOffset() + _searchEmpty->height();
		} else if (_loadingAnimation) {
			h = searchedOffset() + _loadingAnimation->height();
		} else {
			h = searchedOffset() + (_searchResults.size() * _st->height);
		}
	}
	resize(width(), h);
	if (toTop) {
		stopReorderPinned();
		jumpToTop();
		preloadRowsData();
	}
	updateCommunityRequestableGeometry();
	update();
}

void InnerWidget::refreshEmpty() {
	if (_state == WidgetState::Filtered) {
		const auto empty = _filterResults.empty()
			&& _idSearchResults.empty()
			&& _searchResults.empty()
			&& _peerSearchResults.empty()
			&& _hashtagResults.empty();
		if (_searchLoading || _searchWaiting || !empty) {
			if (_searchEmpty) {
				_searchEmpty->hide();
			}
		} else if (_searchEmptyState != _searchState) {
			_searchEmptyState = _searchState;
			_searchEmpty = MakeSearchEmpty(this, _searchState, [=] {
				_resetSearchRestrictionsRequests.fire({});
			});
		} else if (_searchEmpty) {
			_searchEmpty->show();
		}

		if ((!_searchLoading && !_searchWaiting) || !empty) {
			_loadingAnimation.destroy();
		} else if (!_loadingAnimation) {
			_loadingAnimation = Ui::Skeleton::CreateDialogRowWidget(
				this,
				*_st,
				2);
			_loadingAnimation->resizeToWidth(width());
			_loadingAnimation->move(0, searchedOffset());
			_loadingAnimation->show();
		}
	} else {
		_searchEmpty.destroy();
		_loadingAnimation.destroy();
		_searchEmptyState = {};
	}

	const auto data = &session().data();
	const auto cachedDialogs = !_openedFolder
		&& session().conversationCache().hasDialogsSnapshot();
	const auto state = !_shownList->empty()
		? EmptyState::None
		: waitingForChatsFilter()
		? EmptyState::Loading
		: _savedSublists
		? (_savedSublists->chatsList()->loaded()
			? EmptyState::EmptySavedSublists
			: EmptyState::Loading)
		: _openedForum
		? (_openedForum->topicsList()->loaded()
			? EmptyState::EmptyForum
			: EmptyState::Loading)
		: _openedCommunity
		? ((_communityViewable.empty() && !_communityRequestableCount)
			? EmptyState::Loading
			: EmptyState::None)
		: (!_filterId && _openedFolder && _openedFolder->storiesCount() > 0)
		? EmptyState::None
		: (!_filterId && (data->contactsLoaded().current() || cachedDialogs))
		? EmptyState::NoContacts
		: (_filterId > 0) && (data->chatsList()->loaded() || cachedDialogs)
		? EmptyState::EmptyFolder
		: EmptyState::Loading;
	if (state == EmptyState::None) {
		_emptyState = state;
		_empty.destroy();
		_emptyList.destroy();
		_emptyButton.destroy();
		return;
	} else if (_emptyState == state) {
		const auto isEmptyVisible = (_state == WidgetState::Default)
			&& !_openedFolder;
		_empty->setVisible(isEmptyVisible);
		if (_emptyList) {
			_emptyList->setVisible(isEmptyVisible);
			_empty->setVisible(false);
		}
		if (_emptyButton) {
			_emptyButton->setVisible(isEmptyVisible);
		}
		return;
	}
	_emptyState = state;
	auto phrase = (state == EmptyState::NoContacts)
		? tr::lng_no_chats()
		: (state == EmptyState::EmptyFolder)
		? tr::lng_no_chats_filter()
		: (state == EmptyState::EmptyForum)
		? tr::lng_forum_no_topics()
		: (state == EmptyState::EmptySavedSublists)
		? tr::lng_no_saved_sublists()
		: tr::lng_contacts_loading();
	auto link = (state == EmptyState::NoContacts)
		? tr::lng_add_contact_button()
		: (state == EmptyState::EmptyFolder)
		? tr::lng_filters_context_edit()
		: (state == EmptyState::EmptyForum)
		? tr::lng_forum_create_topic()
		: rpl::single(QString());
	auto full = rpl::combine(
		std::move(phrase),
		std::move(link)
	) | rpl::map([](const QString &phrase, const QString &link) {
		auto result = tr::marked(phrase);
		if (!link.isEmpty()) {
			result.append("\n\n").append(tr::link(link));
		}
		return result;
	});
	_empty.create(this, std::move(full), st::dialogsEmptyLabel);
	_empty->overrideLinkClickHandler([=] {
		if (_emptyState == EmptyState::NoContacts) {
			_controller->showAddContact();
		} else if (_emptyState == EmptyState::EmptyFolder) {
			editOpenedFilter();
		} else if (_emptyState == EmptyState::EmptyForum) {
			_controller->show(
				Box(NewForumTopicBox, _controller, _openedForum->history()));
		}
	});
	_empty->setVisible(_state == WidgetState::Default);

	if (state == EmptyState::NoContacts) {
		const auto isListVisible = (_state == WidgetState::Default)
			&& !_openedFolder;
		if (_openedFolder) {
			crl::on_main(this, [=] {
				if (_openedFolder) {
					_controller->closeFolder();
				}
			});
		}
		_emptyList.create(this);
		_emptyList->setVisible(isListVisible);

		_emptyList->add(ExtrasUi::createEmptyStateIcon(
			_emptyList,
			ExtrasUi::EmptyStateIcon::Chats,
			st::normalBoxLottieSize), style::al_top);
		Ui::AddSkip(_emptyList);
		_emptyList->add(
			object_ptr<Ui::FlatLabel>(
				_emptyList,
				tr::lng_no_conversations(),
				st::dialogEmptyButtonLabel),
			style::al_top);
		_emptyButton.create(
			this,
			tr::lng_no_conversations_button(),
			st::dialogEmptyButton);
		_emptyButton->setVisible(isListVisible);
		_emptyButton->setClickedCallback([=, window = _controller] {
			window->show(PrepareContactsBox(window));
		});
		geometryValue() | rpl::on_next([=](const QRect &r) {
			const auto top = r.height()
				- _emptyButton->height()
				- st::dialogEmptyButtonSkip;
			_emptyButton->moveToLeft(st::dialogEmptyButtonSkip, top);
		}, _emptyButton->lifetime());
		geometryValue() | rpl::on_next([=](const QRect &r) {
			const auto bottom = _emptyButton
				? (_emptyButton->height() + st::dialogEmptyButtonSkip)
				: 0;
			_emptyList->moveToLeft(
				0,
				((r.height() - bottom) - _emptyList->height()) / 2);
		}, _emptyList->lifetime());

		_empty->setVisible(!_emptyList->isVisible());
	}

	resizeEmpty();
}

void InnerWidget::resizeEmpty() {
	if (_empty) {
		const auto skip = st::dialogsEmptySkip;
		_empty->resizeToWidth(width() - 2 * skip);
		_empty->move(skip, (st::dialogsEmptyHeight - _empty->height()) / 2);
	}
	if (_emptyList) {
		_emptyList->resizeToWidth(width());
	}
	if (_emptyButton) {
		const auto skip = st::dialogEmptyButtonSkip;
		_emptyButton->resizeToWidth(width() - 2 * skip);
	}
	if (_searchEmpty) {
		_searchEmpty->resizeToWidth(width());
		_searchEmpty->move(0, searchedOffset());
		if (_geometryInited
			&& _state == WidgetState::Filtered
			&& !_searchEmpty->isHidden()) {
			const auto full = searchedOffset() + _searchEmpty->height();
			if (height() != full) {
				resize(width(), full);
			}
		}
	}
	if (_loadingAnimation) {
		_loadingAnimation->resizeToWidth(width());
		_loadingAnimation->move(0, searchedOffset());
	}
}

void InnerWidget::updateCommunityRequestableGeometry() {
	if (!_communityRequestableList) {
		return;
	}
	const auto shown = communityModeShown()
		&& (_state == WidgetState::Default)
		&& (_communityRequestableCount > 0);
	_communityRequestableList->setVisible(shown);
	if (shown) {
		_communityRequestableList->resizeToWidth(width());
		_communityRequestableList->moveToLeft(
			0,
			communityRequestableTop() + st::communityBarHeight);
	}
}

void InnerWidget::clearMouseSelection(bool clearSelection) {
	_mouseSelection = false;
	_lastMousePosition = std::nullopt;
	_lastRowLocalMouseX = -1;
	if (clearSelection) {
		if (_state == WidgetState::Default) {
			_collapsedSelected = -1;
			_selected = nullptr;
			_communitySelected = -1;
		} else if (_state == WidgetState::Filtered) {
			_filteredSelected
				= _peerSearchSelected
				= _previewSelected
				= _searchedSelected
				= _hashtagSelected = -1;
		}
		setCursor(style::cur_default);
	}
}

WidgetState InnerWidget::state() const {
	return _state;
}

bool InnerWidget::hasFilteredResults() const {
	return !_filterResults.empty() && _hashtagResults.empty();
}

bool InnerWidget::searchResultsDropped() const {
	return _searchResultsDropped;
}

auto InnerWidget::searchTagsChanges() const
-> rpl::producer<std::vector<Data::ReactionId>> {
	return _searchTags
		? _searchTags->selectedChanges()
		: rpl::never<std::vector<Data::ReactionId>>();
}

bool InnerWidget::archiveSearchActive() const {
	return _openedFolder
		&& ((_searchState.tab == ChatSearchTab::Archive)
			|| !QStringView(_searchState.query).trimmed().isEmpty());
}

bool InnerWidget::communitySearchActive() const {
	return (communityModeShown() || _searchState.community)
		&& ((_searchState.tab == ChatSearchTab::ThisCommunity)
			|| !QStringView(_searchState.query).trimmed().isEmpty());
}

void InnerWidget::updateSearchIn() {
	if (_searchResultsOnlyTitle
		|| (!_searchState.inChat
			&& !_openedForum
			&& _searchHashOrCashtag == HashOrCashtag::None
			&& !archiveSearchActive()
			&& !communitySearchActive())) {
		_searchIn = nullptr;
		return;
	} else if (!_searchIn) {
		_searchIn = std::make_unique<ChatSearchIn>(this);
		_searchIn->setObjectName(u"search.scope"_q);
		_searchIn->show();
		_searchIn->changeFromRequests() | rpl::start_to_stream(
			_changeSearchFromRequests,
			_searchIn->lifetime());
		_searchIn->cancelFromRequests() | rpl::start_to_stream(
			_cancelSearchFromRequests,
			_searchIn->lifetime());
		_searchIn->cancelInRequests() | rpl::start_to_stream(
			_cancelSearchRequests,
			_searchIn->lifetime());
		_searchIn->tabChanges() | rpl::start_to_stream(
			_changeSearchTabRequests,
			_searchIn->lifetime());
		_searchIn->cancelTypeRequests() | rpl::start_to_stream(
			_cancelSearchTypeRequests,
			_searchIn->lifetime());
		_searchIn->typeChanges() | rpl::start_to_stream(
			_changeSearchTypeRequests,
			_searchIn->lifetime());
	}

	const auto sublist = _searchState.inChat.sublist();
	const auto topic = _searchState.inChat.topic();
	const auto peer = _searchState.inChat.owningHistory()
		? _searchState.inChat.owningHistory()->peer.get()
		: _openedForum
		? _openedForum->peer().get()
		: nullptr;
	const auto paused = [window = _controller] {
		return window->isGifPausedAtLeastFor(Window::GifPauseReason::Any);
	};
	const auto textFg = [] {
		return st::windowSubTextFg->c;
	};
	const auto topicIcon = !topic
		? nullptr
		: topic->iconId()
		? Ui::MakeEmojiThumbnail(
			&topic->owner(),
			Data::SerializeCustomEmojiId(topic->iconId()),
			paused,
			textFg)
		: Ui::MakeEmojiThumbnail(
			&topic->owner(),
			Data::TopicIconEmojiEntity({
				.title = (topic->isGeneral()
					? Data::ForumGeneralIconTitle()
					: topic->title()),
				.colorId = (topic->isGeneral()
					? Data::ForumGeneralIconColor(st::windowSubTextFg->c)
					: topic->colorId()),
			}),
			paused,
			textFg);
	const auto peerIcon = peer
		? Ui::MakeUserpicThumbnail(peer)
		: sublist
		? Ui::MakeUserpicThumbnail(sublist->sublistPeer())
		: nullptr;
	const auto myIcon = Ui::MakeIconThumbnail(st::menuIconChats);
	const auto archiveIcon = (_openedFolder && !_searchState.inChat)
		? Ui::MakeIconThumbnail(st::menuIconArchive)
		: nullptr;
	const auto communityChannel = _searchState.community
		? _searchState.community
		: communityModeShown()
		? _openedCommunity->channel().get()
		: nullptr;
	const auto communityIcon = (communityChannel && !_searchState.inChat)
		? Ui::MakeUserpicThumbnail(communityChannel)
		: nullptr;
	const auto publicIcon = (_searchHashOrCashtag != HashOrCashtag::None)
		? Ui::MakeIconThumbnail(st::menuIconChannel)
		: nullptr;
	const auto peerTabType = (peer && peer->isBroadcast())
		? ChatSearchPeerTabType::Channel
		: (peer && (peer->isChat() || peer->isMegagroup()))
		? ChatSearchPeerTabType::Group
		: ChatSearchPeerTabType::Chat;
	const auto fromImage = _searchFromShown
		? Ui::MakeUserpicThumbnail(_searchFromShown)
		: nullptr;
	const auto fromName = _searchFromShown
		? _searchFromShown->shortName()
		: QString();
	_searchIn->apply({
		{ ChatSearchTab::ThisTopic, topicIcon },
		{ ChatSearchTab::ThisPeer, peerIcon },
		{ ChatSearchTab::ThisCommunity, communityIcon },
		{ ChatSearchTab::Archive, archiveIcon },
		{ ChatSearchTab::MyMessages, myIcon },
		{ ChatSearchTab::PublicPosts, publicIcon },
	}, _searchState.tab, peerTabType, fromImage, fromName);

	const auto typeIcon = Ui::MakeIconThumbnail(
		SearchFilterIcon(_searchState.typeFilter));
	_searchIn->updateType(
		_searchState.typeFilter,
		typeIcon,
		SearchFilterName(_searchState.typeFilter));
}

void InnerWidget::repaintSearchResult(FakeRow *row, bool preview) {
	const auto index = details::FindSearchResult(
		preview ? _previewResults : _searchResults,
		row);
	if (index < 0) {
		return;
	}
	const auto top = preview ? previewOffset() : searchedOffset();
	rtlupdate(0, top + index * _st->height, width(), _st->height);
}

bool InnerWidget::computeSearchWithPostsPreview() const {
	return 	(_searchHashOrCashtag != HashOrCashtag::None)
		&& (_searchState.tab == ChatSearchTab::MyMessages)
		&& !_searchState.inChat;
}

void InnerWidget::clearFilter() {
	if (_state == WidgetState::Filtered
		|| _searchState.inChat
		|| _searchState.typeFilter != Api::SearchFilter::NoFilter
		|| archiveSearchActive()
		|| communitySearchActive()) {
		if (_searchState.inChat
			|| _searchState.typeFilter != Api::SearchFilter::NoFilter
			|| archiveSearchActive()
			|| communitySearchActive()) {
			setState(WidgetState::Filtered);
		} else {
			setState(WidgetState::Default);
		}
		_hashtagResults.clear();
		_filterResults.clear();
		_filterResultsGlobal.clear();
		clearPeerSearchResults();
		_searchResults.clear();
		_searchResultsDropped = true;
		_previewResults.clear();
		_trackedHistories.clear();
		_trackedLifetime.destroy();
		_filter = QString();
		refresh(true);
	}
}

void InnerWidget::setState(WidgetState state) {
	if (state != WidgetState::Default) {
		clearChatSelection();
	}
	_state = state;
	updateCommunityRequestableGeometry();
	refreshListViews();
}

void InnerWidget::selectSkip(int32 direction) {
	clearMouseSelection();
	if (_state == WidgetState::Default) {
		const auto skip = _skipTopDialog ? 1 : 0;
		if (_collapsedRows.empty() && _shownList->size() <= skip) {
			return;
		}
		if (_collapsedSelected < 0 && !_selected) {
			if (!_collapsedRows.empty()) {
				_collapsedSelected = 0;
			} else {
				_selected = (_shownList->cbegin() + skip)->get();
			}
		} else {
			auto cur = (_collapsedSelected >= 0)
				? _collapsedSelected
				: int(_collapsedRows.size()
					+ (_shownList->cfind(_selected)
						- _shownList->cbegin()
						- skip));
			cur = std::clamp(
				cur + direction,
				0,
				static_cast<int>(_collapsedRows.size()
					+ _shownList->size()
					- skip
					- 1));
			if (cur < _collapsedRows.size()) {
				_collapsedSelected = cur;
				_selected = nullptr;
			} else {
				_collapsedSelected = -1;
				_selected = *(_shownList->cbegin() + skip + cur - _collapsedRows.size());
			}
		}
		scrollToDefaultSelected();
	} else if (_state == WidgetState::Filtered) {
		clearSecondaryMouseState();
		if (_hashtagResults.empty()
			&& _filterResults.empty()
			&& _idSearchResults.empty()
			&& _peerSearchResults.empty()
			&& _previewResults.empty()
			&& _searchResults.empty()) {
			return;
		}
		if ((_hashtagSelected < 0 || _hashtagSelected >= _hashtagResults.size())
			&& (_filteredSelected < 0 || _filteredSelected >= _filterResults.size())
			&& (_idSearchSelected < 0 || _idSearchSelected >= _idSearchResults.size())
			&& (_peerSearchSelected < 0 || _peerSearchSelected >= _peerSearchResults.size())
			&& (_previewSelected < 0 || _previewSelected >= _previewResults.size())
			&& (_searchedSelected < 0 || _searchedSelected >= _searchResults.size())) {
			if (_hashtagResults.empty() && _filterResults.empty() && _idSearchResults.empty() && _peerSearchResults.empty() && _previewResults.empty()) {
				_searchedSelected = 0;
			} else if (_hashtagResults.empty() && _filterResults.empty() && _idSearchResults.empty() && _peerSearchResults.empty()) {
				_previewSelected = 0;
			} else if (_hashtagResults.empty() && _filterResults.empty() && _idSearchResults.empty()) {
				_peerSearchSelected = 0;
			} else if (_hashtagResults.empty() && _filterResults.empty()) {
				_idSearchSelected = 0;
			} else if (_hashtagResults.empty()) {
				_filteredSelected = 0;
			} else {
				_hashtagSelected = 0;
			}
		} else {
			int32 cur = base::in_range(_hashtagSelected, 0, _hashtagResults.size())
				? _hashtagSelected
				: base::in_range(_filteredSelected, 0, _filterResults.size())
				? (_hashtagResults.size() + _filteredSelected)
				: base::in_range(_idSearchSelected, 0, _idSearchResults.size())
				? (_idSearchSelected + _filterResults.size() + _hashtagResults.size())
				: base::in_range(_peerSearchSelected, 0, _peerSearchResults.size())
				? (_peerSearchSelected + _idSearchResults.size() + _filterResults.size() + _hashtagResults.size())
				: base::in_range(_previewSelected, 0, _previewResults.size())
				? (_previewSelected + _peerSearchResults.size() + _idSearchResults.size() + _filterResults.size() + _hashtagResults.size())
				: (_searchedSelected + _previewResults.size() + _peerSearchResults.size() + _idSearchResults.size() + _filterResults.size() + _hashtagResults.size());
			if (_deselectOnTopUp && !cur && direction < 0) {
				deselectAllRows();
				return;
			}
			cur = std::clamp(
				cur + direction,
				0,
				static_cast<int>(_hashtagResults.size()
					+ _filterResults.size()
					+ _idSearchResults.size()
					+ _peerSearchResults.size()
					+ _previewResults.size()
					+ _searchResults.size()) - 1);
			if (cur < _hashtagResults.size()) {
				_hashtagSelected = cur;
				_filteredSelected = _idSearchSelected = _peerSearchSelected = _previewSelected = _searchedSelected = -1;
			} else if (cur < _hashtagResults.size() + _filterResults.size()) {
				_filteredSelected = cur - _hashtagResults.size();
				_hashtagSelected = _idSearchSelected = _peerSearchSelected = _previewSelected = _searchedSelected = -1;
			} else if (cur < _hashtagResults.size() + _filterResults.size() + _idSearchResults.size()) {
				_idSearchSelected = cur - _hashtagResults.size() - _filterResults.size();
				_hashtagSelected = _filteredSelected = _peerSearchSelected = _previewSelected = _searchedSelected = -1;
			} else if (cur < _hashtagResults.size() + _filterResults.size() + _idSearchResults.size() + _peerSearchResults.size()) {
				_peerSearchSelected = cur - _hashtagResults.size() - _filterResults.size() - _idSearchResults.size();
				_hashtagSelected = _filteredSelected = _idSearchSelected = _previewSelected = _searchedSelected = -1;
			} else if (cur < _hashtagResults.size() + _filterResults.size() + _idSearchResults.size() + _peerSearchResults.size() + _previewResults.size()) {
				_previewSelected = cur - _hashtagResults.size() - _filterResults.size() - _idSearchResults.size() - _peerSearchResults.size();
				_hashtagSelected = _filteredSelected = _idSearchSelected = _peerSearchSelected = _searchedSelected = -1;
			} else {
				_searchedSelected = cur - _hashtagResults.size() - _filterResults.size() - _idSearchResults.size() - _peerSearchResults.size() - _previewResults.size();
				_hashtagSelected = _filteredSelected = _idSearchSelected = _peerSearchSelected = _previewSelected = -1;
			}
		}
		scrollToFilteredSelected();
	}
	update();
}

void InnerWidget::scrollToFilteredSelected() {
	if (base::in_range(_hashtagSelected, 0, _hashtagResults.size())) {
		const auto from = _hashtagSelected * st::mentionHeight;
		scrollToItem(from, st::mentionHeight);
	} else if (base::in_range(_filteredSelected, 0, _filterResults.size())) {
		const auto &result = _filterResults[_filteredSelected];
		const auto from = filteredOffset() + result.top;
		scrollToItem(from, result.row->height());
	} else if (base::in_range(_idSearchSelected, 0, _idSearchResults.size())) {
		const auto from = idSearchOffset()
			+ _idSearchSelected * st::dialogsRowHeight
			+ (_idSearchSelected ? 0 : -st::searchedBarHeight);
		const auto height = st::dialogsRowHeight
			+ (_idSearchSelected ? 0 : st::searchedBarHeight);
		scrollToItem(from, height);
	} else if (base::in_range(_peerSearchSelected, 0, _peerSearchResults.size())) {
		const auto from = peerSearchOffset()
			+ _peerSearchSelected * st::dialogsRowHeight
			+ (_peerSearchSelected ? 0 : -st::searchedBarHeight);
		const auto height = st::dialogsRowHeight
			+ (_peerSearchSelected ? 0 : st::searchedBarHeight);
		scrollToItem(from, height);
	} else if (base::in_range(_previewSelected, 0, _previewResults.size())) {
		const auto from = previewOffset()
			+ _previewSelected * _st->height
			+ (_previewSelected ? 0 : -st::searchedBarHeight);
		const auto height = _st->height
			+ (_previewSelected ? 0 : st::searchedBarHeight);
		scrollToItem(from, height);
	} else if (base::in_range(_searchedSelected, 0, _searchResults.size())) {
		const auto from = searchedOffset()
			+ _searchedSelected * _st->height
			+ (_searchedSelected ? 0 : -st::searchedBarHeight);
		const auto height = _st->height
			+ (_searchedSelected ? 0 : st::searchedBarHeight);
		scrollToItem(from, height);
	}
}

void InnerWidget::scrollToEntry(const RowDescriptor &entry) {
	if (_state == WidgetState::Default) {
		if (auto row = _shownList->getRow(entry.key)) {
			scrollToItem(dialogsOffset() + row->top(), row->height());
		}
	} else if (_state == WidgetState::Filtered) {
		for (auto i = 0, c = int(_previewResults.size()); i != c; ++i) {
			if (isSearchResultActive(_previewResults[i].get(), entry)) {
				const auto from = previewOffset() + i * _st->height;
				scrollToItem(from, _st->height);
				return;
			}
		}
		for (auto i = 0, c = int(_searchResults.size()); i != c; ++i) {
			if (isSearchResultActive(_searchResults[i].get(), entry)) {
				const auto from = searchedOffset() + i * _st->height;
				scrollToItem(from, _st->height);
				return;
			}
		}
		for (auto i = 0, c = int(_filterResults.size()); i != c; ++i) {
			const auto &result = _filterResults[i];
			if (result.key() == entry.key) {
				const auto from = filteredOffset() + result.top;
				scrollToItem(from, result.row->height());
				return;
			}
		}
	}
}

void InnerWidget::selectSkipPage(int32 pixels, int32 direction) {
	clearMouseSelection();
	int toSkip = pixels / _st->height;
	if (_state != WidgetState::Default) {
		selectSkip(direction * toSkip);
		return;
	}
	const auto skip = _skipTopDialog ? 1 : 0;
	if (!_selected) {
		if (direction > 0 && _shownList->size() > skip) {
			_selected = (_shownList->cbegin() + skip)->get();
			_collapsedSelected = -1;
		} else {
			return;
		}
	}
	if (direction > 0) {
		for (auto i = _shownList->cfind(_selected), end = _shownList->cend()
			; i != end && (toSkip--)
			; ++i) {
			_selected = *i;
		}
	} else {
		for (auto i = _shownList->cfind(_selected), b = _shownList->cbegin()
			; i != b && (*i)->index() > skip && (toSkip--)
			;) {
			_selected = *(--i);
		}
		if (toSkip && !_collapsedRows.empty()) {
			_collapsedSelected = std::max(int(_collapsedRows.size()) - toSkip, 0);
			_selected = nullptr;
		}
	}
	scrollToDefaultSelected();
	update();
}

void InnerWidget::scrollToItem(int top, int height) {
	_mustScrollTo.fire({ top, top + height });
}

void InnerWidget::scrollToDefaultSelected() {
	Expects(_state == WidgetState::Default);

	if (_collapsedSelected >= 0) {
		const auto from = _collapsedSelected * st::dialogsImportantBarHeight;
		scrollToItem(from, st::dialogsImportantBarHeight);
	} else if (_selected) {
		const auto from = dialogsOffset() + _selected->top();
		scrollToItem(from, _selected->height());
	}
}

void InnerWidget::preloadRowsData() {
	if (!parentWidget()) {
		return;
	}
	auto histories = std::vector<History*>();
	if (_state == WidgetState::Default) {
		const auto offset = dialogsOffset();
		for (auto i = _shownList->findByY(std::max(0, _visibleTop - offset));
			i != _shownList->cend() && (*i)->top() < _visibleBottom - offset;
			++i) {
			if (const auto history = (*i)->history()) {
				histories.push_back(history);
				if (histories.size() == 10) {
					break;
				}
			}
		}
	}
	session().conversationCache().preloadHistories(histories);

	auto yFrom = _visibleTop;
	auto yTo = _visibleTop + (_visibleBottom - _visibleTop) * (PreloadHeightsCount + 1);
	if (_state == WidgetState::Default) {
		auto otherStart = _shownList->size() * _st->height;
		if (yFrom < otherStart) {
			for (auto i = _shownList->findByY(yFrom), end = _shownList->cend()
				; i != end
				; ++i) {
				if (((*i)->index() * _st->height) >= yTo) {
					break;
				}
				(*i)->entry()->chatListPreloadData();
			}
			yFrom = 0;
		} else {
			yFrom -= otherStart;
		}
		yTo -= otherStart;
	} else if (_state == WidgetState::Filtered) {
		auto from = (yFrom - filteredOffset()) / _st->height;
		if (from < 0) from = 0;
		if (from < _filterResults.size()) {
			const auto to = std::min(
				((yTo - filteredOffset()) / _st->height) + 1,
				int(_filterResults.size()));
			for (; from < to; ++from) {
				_filterResults[from].key().entry()->chatListPreloadData();
			}
		}

		from = (yFrom - peerSearchOffset()) / st::dialogsRowHeight;
		if (from < 0) from = 0;
		if (from < _peerSearchResults.size()) {
			const auto to = std::min(
				((yTo - peerSearchOffset()) / st::dialogsRowHeight) + 1,
				int(_peerSearchResults.size()));
			for (; from < to; ++from) {
				_peerSearchResults[from]->peer->loadUserpic();
			}
		}

		from = (yFrom - previewOffset()) / _st->height;
		if (from < 0) from = 0;
		if (from < _previewResults.size()) {
			const auto to = std::min(
				((yTo - previewOffset()) / _st->height) + 1,
				int(_previewResults.size()));
			for (; from < to; ++from) {
				_previewResults[from]->item()->history()->peer->loadUserpic();
			}
		}

		from = (yFrom - searchedOffset()) / _st->height;
		if (from < 0) from = 0;
		if (from < _searchResults.size()) {
			const auto to = std::min(
				((yTo - searchedOffset()) / _st->height) + 1,
				int(_searchResults.size()));
			for (; from < to; ++from) {
				_searchResults[from]->item()->history()->peer->loadUserpic();
			}
		}
	}
}

std::vector<FullMsgId> InnerWidget::listViewRows() const {
	auto result = std::vector<FullMsgId>();
	const auto skip = dialogsOffset();
	const auto top = _visibleTop - skip;
	const auto bottom = _visibleBottom - skip;
	const auto &list = _shownList->all();
	for (auto i = list.findByY(top), e = list.cend(); i != e; ++i) {
		const auto row = (*i).get();
		if (row->top() + row->height() > bottom) {
			break;
		}
		const auto history = row->history();
		const auto item = history ? history->chatListMessage() : nullptr;
		if (row->top() >= top
			&& item
			&& item->isRegular()
			&& !item->isService()
			&& history->peer->isBroadcast()
			&& history->unreadCount() > 0) {
			const auto group = history->owner().groups().find(item);
			result.push_back(group
				? group->items.front()->fullId()
				: item->fullId());
		}
	}
	return result;
}

void InnerWidget::refreshListViews() {
	_listViews->setShown(isVisible()
		&& (_state == WidgetState::Default)
		&& !_narrowRatio
		&& !_controller->activeChatCurrent()
		&& _controller->widget()->countingReads());
}

void InnerWidget::switchToFilter(FilterId filterId) {
	if (_controller->windowId().type != Window::SeparateType::Primary
		|| _openedFolder) {
		return;
	}
	const auto &list = session().data().chatsFilters().list();
	const auto filterIt = filterId
		? ranges::find(list, filterId, &Data::ChatFilter::id)
		: end(list);
	const auto found = (filterIt != end(list));
	if (!found) {
		filterId = 0;
	}
	if (_filterId == filterId) {
		jumpToTop();
		return;
	}
	saveChatsFilterScrollState(_filterId);
	clearSelection();
	stopReorderPinned();
	_filterId = filterId;
	refreshShownList();
	refreshWithCollapsedRows(true);
	refreshEmpty();
	{
		const auto skip = found
			// Don't save a scroll state for very flexible chat filters.
			&& (filterIt->flags() & (Data::ChatFilter::Flag::NoRead));
		if (skip || !restoreChatsFilterScrollState(filterId)) {
			jumpToTop();
		}
	}
}

void InnerWidget::jumpToTop() {
	_mustScrollTo.fire({ 0, -1 });
}

void InnerWidget::saveChatsFilterScrollState(FilterId filterId) {
	_chatsFilterScrollStates[filterId] = _visibleTop;
}

bool InnerWidget::restoreChatsFilterScrollState(FilterId filterId) {
	const auto it = _chatsFilterScrollStates.find(filterId);
	if (it == end(_chatsFilterScrollStates)) {
		return false;
	}
	_mustScrollTo.fire({ std::max(it->second, 0), -1 });
	return true;
}

QImage *InnerWidget::cacheChatsFilterTag(
		const Data::ChatFilter &filter,
		uint8 more,
		bool active) {
	if (!filter.id() && !more) {
		return nullptr;
	}
	const auto key = SerializeFilterTagsKey(filter.id(), more, active);
	auto &entry = _chatsFilterTags[key];
	if (!entry.frame.isNull()) {
		if (!entry.context.loading) {
			return &entry.frame;
		}
		for (const auto &[k, emoji] : entry.context.emoji) {
			if (!emoji->ready()) {
				return &entry.frame; // Still waiting for emoji.
			}
		}
	}
	auto roundedText = TextWithEntities();
	auto colorIndex = -1;
	if (filter.id()) {
		roundedText = filter.title().text;
		roundedText.text = Ui::Text::Upper(roundedText.text);
		if (filter.colorIndex()) {
			colorIndex = *(filter.colorIndex());
		}
	} else if (more > 0) {
		roundedText.text = QChar('+') + QString::number(more);
		colorIndex = st::colorIndexBlue;
	}
	if (roundedText.empty() || colorIndex < 0) {
		return nullptr;
	}
	const auto color = Ui::EmptyUserpic::UserpicColor(colorIndex).color2;
	entry.context.color = color->c;
	entry.context.active = active;
	entry.context.textContext = Core::TextContext({ .session = &session() });
	entry.frame = Ui::ChatsFilterTag(roundedText, entry.context);
	return &entry.frame;
}

bool InnerWidget::chooseHashtag() {
	if (_state != WidgetState::Filtered) {
		return false;
	} else if ((_hashtagSelected < 0)
		|| (_hashtagSelected >= _hashtagResults.size())) {
		return false;
	}
	const auto &hashtag = _hashtagResults[_hashtagSelected];
	if (_hashtagDeleteSelected) {
		session().local().removeRecentSearchHashtag(hashtag->tag);
		_refreshHashtagsRequests.fire({});
		selectByMouse(QCursor::pos());
	} else {
		session().local().saveRecentSearchHashtags('#' + hashtag->tag);
		_completeHashtagRequests.fire_copy(hashtag->tag);
	}
	return true;
}

ChosenRow InnerWidget::computeChosenRow() const {
	if (_state == WidgetState::Default) {
		if ((_collapsedSelected >= 0)
			&& (_collapsedSelected < _collapsedRows.size())) {
			const auto &row = _collapsedRows[_collapsedSelected];
			Assert(row->folder != nullptr);
			return {
				.key = row->folder,
				.message = Data::UnreadMessagePosition,
			};
		} else if (_selected) {
			return {
				.key = _selected->key(),
				.message = Data::UnreadMessagePosition,
			};
		} else if (_communitySelected >= 0) {
			if (const auto row = communityRowAt(_communitySelected)) {
				return {
					.key = row->key(),
					.message = Data::UnreadMessagePosition,
				};
			}
		}
	} else if (_state == WidgetState::Filtered) {
		if (base::in_range(_filteredSelected, 0, _filterResults.size())) {
			return {
				.key = _filterResults[_filteredSelected].key(),
				.message = Data::UnreadMessagePosition,
				.filteredRow = true,
			};
		} else if (base::in_range(_idSearchSelected, 0, _idSearchResults.size())) {
			const auto row = _idSearchResults[_idSearchSelected].get();
			return {
				.key = session().data().history(row->peer),
				.message = Data::UnreadMessagePosition,
			};
		} else if (base::in_range(_peerSearchSelected, 0, _peerSearchResults.size())) {
			const auto row = _peerSearchResults[_peerSearchSelected].get();
			return {
				.key = session().data().history(row->peer),
				.message = Data::UnreadMessagePosition,
				.sponsoredRandomId = (row->sponsored
					? row->sponsored->data.randomId
					: QByteArray()),
			};
		} else if (base::in_range(_previewSelected, 0, _previewResults.size())) {
			const auto result = _previewResults[_previewSelected].get();
			const auto topic = result->topic();
			const auto item = result->item();
			return {
				.key = (topic ? (Entry*)topic : (Entry*)item->history()),
				.message = item->position()
			};
		} else if (base::in_range(_searchedSelected, 0, _searchResults.size())) {
			const auto result = _searchResults[_searchedSelected].get();
			const auto topic = result->topic();
			const auto item = result->item();
			return {
				.key = (topic ? (Entry*)topic : (Entry*)item->history()),
				.message = item->position()
			};
		}
	}
	return ChosenRow();
}

bool InnerWidget::isUserpicPress() const {
	return (_lastRowLocalMouseX >= 0)
		&& (_lastRowLocalMouseX < _st->nameLeft)
		&& (_collapsedSelected < 0
			|| _collapsedSelected >= _collapsedRows.size());
}

bool InnerWidget::isUserpicPressOnWide() const {
	return isUserpicPress() && (width() > _narrowWidth);
}

bool InnerWidget::isCommunityBadgePressOnNarrow() const {
	if (!_selected || !_lastMousePosition || (width() > _narrowWidth)) {
		return false;
	}
	const auto local = mapFromGlobal(*_lastMousePosition);
	return _selected->lookupIsInCommunityBadge(
		local.x(),
		local.y() - dialogsOffset() - _selected->top(),
		*_st);
}

bool InnerWidget::chooseRow(
		Qt::KeyboardModifiers modifiers,
		MsgId pressedTopicRootId,
		PeerId pressedSublistPeerId) {
	if (selecting()) {
		if (_selected) {
			_selection->toggle(_shownList, _selected->history(), modifiers);
		}
		return true;
	}
	if (chooseHashtag()) {
		return true;
	} else if (_selectedMorePosts) {
		if (_searchHashOrCashtag != HashOrCashtag::None) {
			_changeSearchTabRequests.fire(ChatSearchTab::PublicPosts);
		}
		return true;
	} else if (_selectedChatTypeFilter) {
		_menu = base::make_unique_q<Ui::PopupMenu>(
			this,
			st::popupMenuWithIcons);
		_menu->addAction(tr::lng_search_filter_from_archive(tr::now), [=] {
			_changeSearchFromArchiveRequests.fire_copy(
				!_searchState.fromArchive);
		}, _searchState.fromArchive ? &st::mediaPlayerMenuCheck : nullptr);
		for (const auto tab : {
			ChatTypeFilter::All,
			ChatTypeFilter::Private,
			ChatTypeFilter::Groups,
			ChatTypeFilter::Channels,
		}) {
			_menu->addAction(details::ChatTypeFilterLabel(tab), [=] {
				_changeSearchFilterRequests.fire_copy(tab);
			}, (tab == _searchState.filter)
				? &st::mediaPlayerMenuCheck
				: nullptr);
		}
		_menu->popup(QCursor::pos());
		return true;
	}
	const auto modifyChosenRow = [&](
			ChosenRow row,
			Qt::KeyboardModifiers modifiers) {
		row.newWindow = (modifiers & Qt::ControlModifier);
		row.userpicClick = isUserpicPressOnWide();
		row.communityBadgeClick = isCommunityBadgePressOnNarrow();
		return row;
	};
	auto chosen = modifyChosenRow(computeChosenRow(), modifiers);
	if (chosen.key) {
		if (IsServerMsgId(chosen.message.fullId.msg)) {
			session().local().saveRecentSearchHashtags(_searchState.query);
		}
		if (!chosen.message.fullId) {
			if (const auto history = chosen.key.history()) {
				if (history->peer->forum()) {
					chosen.topicJumpRootId = pressedTopicRootId;
				} else if (history->peer->amMonoforumAdmin()) {
					chosen.sublistJumpPeerId = pressedSublistPeerId;
				}
			}
		}
		_chosenRow.fire_copy(chosen);
		return true;
	}
	return false;
}

RowDescriptor InnerWidget::chatListEntryBefore(
		const RowDescriptor &which) const {
	if (!which.key) {
		return RowDescriptor();
	}
	if (_state == WidgetState::Default) {
		if (const auto row = _shownList->getRow(which.key)) {
			const auto i = _shownList->cfind(row);
			if (i != _shownList->cbegin()) {
				return RowDescriptor(
					(*(i - 1))->key(),
					FullMsgId(PeerId(), ShowAtUnreadMsgId));
			}
		}
		return RowDescriptor();
	}

	const auto whichThread = which.key.thread();
	if (!whichThread) {
		return RowDescriptor();
	}
	if (!_searchResults.empty()) {
		for (auto b = _searchResults.cbegin(), i = b + 1, e = _searchResults.cend(); i != e; ++i) {
			if (isSearchResultActive(i->get(), which)) {
				const auto j = i - 1;
				return RowDescriptor(
					(*j)->item()->history(),
					(*j)->item()->fullId());
			}
		}
		if (isSearchResultActive(_searchResults[0].get(), which)) {
			if (_peerSearchResults.empty()) {
				if (_filterResults.empty()) {
					return RowDescriptor();
				}
				return RowDescriptor(
					_filterResults.back().key(),
					FullMsgId(PeerId(), ShowAtUnreadMsgId));
			}
			return RowDescriptor(
				session().data().history(_peerSearchResults.back()->peer),
				FullMsgId(PeerId(), ShowAtUnreadMsgId));
		}
	}
	if (const auto history = whichThread->asHistory()) {
		if (!_peerSearchResults.empty()
			&& _peerSearchResults[0]->peer == history->peer) {
			if (_filterResults.empty()) {
				return RowDescriptor();
			}
			return RowDescriptor(
				_filterResults.back().key(),
				FullMsgId(PeerId(), ShowAtUnreadMsgId));
		}
		if (!_peerSearchResults.empty()) {
			for (auto b = _peerSearchResults.cbegin(), i = b + 1, e = _peerSearchResults.cend(); i != e; ++i) {
				if ((*i)->peer == history->peer) {
					return RowDescriptor(
						session().data().history((*(i - 1))->peer),
						FullMsgId(PeerId(), ShowAtUnreadMsgId));
				}
			}
		}
	}
	if (_filterResults.empty() || _filterResults[0].key() == which.key) {
		return RowDescriptor();
	}

	for (auto b = _filterResults.cbegin(), i = b + 1, e = _filterResults.cend(); i != e; ++i) {
		if (i->key() == which.key) {
			return RowDescriptor(
				(i - 1)->key(),
				FullMsgId(PeerId(), ShowAtUnreadMsgId));
		}
	}
	return RowDescriptor();
}

RowDescriptor InnerWidget::chatListEntryAfter(
		const RowDescriptor &which) const {
	if (!which.key) {
		return RowDescriptor();
	}
	if (_state == WidgetState::Default) {
		if (const auto row = _shownList->getRow(which.key)) {
			const auto i = _shownList->cfind(row) + 1;
			if (i != _shownList->cend()) {
				return RowDescriptor(
					(*i)->key(),
					FullMsgId(PeerId(), ShowAtUnreadMsgId));
			}
		}
		return RowDescriptor();
	}

	const auto whichThread = which.key.thread();
	if (!whichThread) {
		return RowDescriptor();
	}
	for (auto i = _searchResults.cbegin(), e = _searchResults.cend(); i != e; ++i) {
		if (isSearchResultActive(i->get(), which)) {
			if (++i != e) {
				return RowDescriptor(
					(*i)->item()->history(),
					(*i)->item()->fullId());
			}
			return RowDescriptor();
		}
	}
	if (const auto history = whichThread->asHistory()) {
		for (auto i = _peerSearchResults.cbegin(), e = _peerSearchResults.cend(); i != e; ++i) {
			if ((*i)->peer == history->peer) {
				++i;
				if (i != e) {
					return RowDescriptor(
						session().data().history((*i)->peer),
						FullMsgId(PeerId(), ShowAtUnreadMsgId));
				} else if (!_searchResults.empty()) {
					return RowDescriptor(
						_searchResults.front()->item()->history(),
						_searchResults.front()->item()->fullId());
				}
				return RowDescriptor();
			}
		}
	}
	for (auto i = _filterResults.cbegin(), e = _filterResults.cend(); i != e; ++i) {
		if ((*i).key() == which.key) {
			++i;
			if (i != e) {
				return RowDescriptor(
					(*i).key(),
					FullMsgId(PeerId(), ShowAtUnreadMsgId));
			} else if (!_peerSearchResults.empty()) {
				return RowDescriptor(
					session().data().history(_peerSearchResults.front()->peer),
					FullMsgId(PeerId(), ShowAtUnreadMsgId));
			} else if (!_searchResults.empty()) {
				return RowDescriptor(
					_searchResults.front()->item()->history(),
					_searchResults.front()->item()->fullId());
			}
			return RowDescriptor();
		}
	}
	return RowDescriptor();
}

RowDescriptor InnerWidget::chatListEntryFirst() const {
	if (_state == WidgetState::Default) {
		const auto i = _shownList->cbegin();
		if (i != _shownList->cend()) {
			return RowDescriptor(
				(*i)->key(),
				FullMsgId(PeerId(), ShowAtUnreadMsgId));
		}
		return RowDescriptor();
	} else if (!_filterResults.empty()) {
		return RowDescriptor(
			_filterResults.front().key(),
			FullMsgId(PeerId(), ShowAtUnreadMsgId));
	} else if (!_peerSearchResults.empty()) {
		return RowDescriptor(
			session().data().history(_peerSearchResults.front()->peer),
			FullMsgId(PeerId(), ShowAtUnreadMsgId));
	} else if (!_searchResults.empty()) {
		return RowDescriptor(
			_searchResults.front()->item()->history(),
			_searchResults.front()->item()->fullId());
	}
	return RowDescriptor();
}

RowDescriptor InnerWidget::chatListEntryLast() const {
	if (_state == WidgetState::Default) {
		const auto i = _shownList->cend();
		if (i != _shownList->cbegin()) {
			return RowDescriptor(
				(*(i - 1))->key(),
				FullMsgId(PeerId(), ShowAtUnreadMsgId));
		}
		return RowDescriptor();
	} else if (!_searchResults.empty()) {
		return RowDescriptor(
			_searchResults.back()->item()->history(),
			_searchResults.back()->item()->fullId());
	} else if (!_peerSearchResults.empty()) {
		return RowDescriptor(
			session().data().history(_peerSearchResults.back()->peer),
			FullMsgId(PeerId(), ShowAtUnreadMsgId));
	} else if (!_filterResults.empty()) {
		return RowDescriptor(
			_filterResults.back().key(),
			FullMsgId(PeerId(), ShowAtUnreadMsgId));
	}
	return RowDescriptor();
}

void InnerWidget::setupOnlineStatusCheck() {
	session().changes().peerUpdates(
		Data::PeerUpdate::Flag::OnlineStatus
		| Data::PeerUpdate::Flag::GroupCall
		| Data::PeerUpdate::Flag::MessagesTTL
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto &peer = update.peer;
		if (const auto user = peer->asUser()) {
			if (user->isSelf()) {
				return;
			}
			if (const auto history = session().data().historyLoaded(user)) {
				updateRowCornerStatusShown(history);
			}
		} else if (const auto group = peer->asMegagroup()) {
			if (const auto history = session().data().historyLoaded(group)) {
				updateRowCornerStatusShown(history);
			}
		} else if (peer->messagesTTL()) {
			if (const auto history = session().data().historyLoaded(peer)) {
				updateRowCornerStatusShown(history);
			}
		}
	}, lifetime());
}

void InnerWidget::repaintDialogRowCornerStatus(not_null<History*> history) {
	invalidateCachedRow(details::RowsCacheKey(history));
	const auto user = history->peer->isUser();
	const auto size = user
		? st::dialogsOnlineBadgeSize
		: st::dialogsCallBadgeSize;
	const auto stroke = st::dialogsOnlineBadgeStroke;
	const auto updateRect = ExtrasUserpic::OnlineBadgeRect(
		_st->photoSize,
		size,
		stroke
	).marginsAdded(
		{ stroke, stroke, stroke, stroke }
	).translated(
		st::defaultDialogRow.padding.left(),
		st::defaultDialogRow.padding.top()
	);
	const auto ttlUpdateRect = !history->peer->messagesTTL()
		? QRect()
		: Dialogs::CornerBadgeTTLRect(
			_st->photoSize
		).translated(
			st::defaultDialogRow.padding.left(),
			st::defaultDialogRow.padding.top()
		);
	updateDialogRow(
		RowDescriptor(
			history,
			FullMsgId()),
		updateRect.united(ttlUpdateRect),
		UpdateRowSection::Default | UpdateRowSection::Filtered);
}

void InnerWidget::updateRowCornerStatusShown(not_null<History*> history) {
	const auto repaint = [=] {
		repaintDialogRowCornerStatus(history);
	};
	repaint();

	const auto findRow = [&](not_null<History*> history)
		-> std::pair<Row*, int> {
		if (state() == WidgetState::Default) {
			const auto row = _shownList->getRow({ history });
			return { row, row ? defaultRowTop(row) : 0 };
		}
		const auto i = ranges::find(
			_filterResults,
			Key(history),
			&FilterResult::key);
		const auto index = (i - begin(_filterResults));
		const auto row = (i == end(_filterResults)) ? nullptr : i->row.get();
		return { row, filteredOffset() + index * _st->height };
	};
	if (const auto &[row, top] = findRow(history); row != nullptr) {
		const auto visible = (top < _visibleBottom)
			&& (top + _st->height > _visibleTop);
		row->updateCornerBadgeShown(
			history->peer,
			visible ? Fn<void()>(crl::guard(this, repaint)) : nullptr);
	}
}

RowDescriptor InnerWidget::resolveChatNext(RowDescriptor from) const {
	const auto row = from.key ? from : _controller->activeChatEntryCurrent();
	return row.key
		? computeJump(
			chatListEntryAfter(row),
			JumpSkip::NextOrEnd)
		: row;
}

RowDescriptor InnerWidget::resolveChatPrevious(RowDescriptor from) const {
	const auto row = from.key ? from : _controller->activeChatEntryCurrent();
	return row.key
		? computeJump(
			chatListEntryBefore(row),
			JumpSkip::PreviousOrBegin)
		: row;
}

void InnerWidget::setupShortcuts() {
	if (_controller->windowId().type == Window::SeparateType::News) {
		return;
	}
	Shortcuts::Requests(
	) | rpl::filter([=] {
		return isActiveWindow()
			&& !_controller->isLayerShown()
			&& !_controller->window().locked()
			&& !_childListShown.current().shown
			&& !_chatPreviewRow.key;
	}) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
		using Command = Shortcuts::Command;

		const auto row = _controller->activeChatEntryCurrent();
		// Those should be computed before the call to request->handle.
		const auto previous = row.key
			? computeJump(
				chatListEntryBefore(row),
				JumpSkip::PreviousOrBegin)
			: row;
		const auto next = row.key
			? computeJump(
				chatListEntryAfter(row),
				JumpSkip::NextOrEnd)
			: row;
		const auto first = [&] {
			const auto to = chatListEntryFirst();
			const auto jump = computeJump(to, JumpSkip::NextOrOriginal);
			return (to == row || jump == row || to == previous) ? to : jump;
		}();
		const auto last = [&] {
			const auto to = chatListEntryLast();
			const auto jump = computeJump(to, JumpSkip::PreviousOrOriginal);
			return (to == row || jump == row || to == next) ? to : jump;
		}();
		if (row.key) {
			request->check(Command::ChatPrevious) && request->handle([=] {
				return jumpToDialogRow(previous);
			});
			request->check(Command::ChatNext) && request->handle([=] {
				return jumpToDialogRow(next);
			});
		} else if (_state == WidgetState::Default
			? !_shownList->empty()
			: !_filterResults.empty()) {
			request->check(Command::ChatNext) && request->handle([=] {
				return jumpToDialogRow(first);
			});
		}
		request->check(Command::ChatFirst) && request->handle([=] {
			return jumpToDialogRow(first);
		});
		request->check(Command::ChatLast) && request->handle([=] {
			return jumpToDialogRow(last);
		});
		request->check(Command::ChatSelf) && request->handle([=] {
			_controller->showThread(
				session().data().history(session().user()),
				ShowAtUnreadMsgId,
				Window::SectionShow::Way::ClearStack);
			return true;
		});
		request->check(Command::ShowArchive) && request->handle([=] {
			const auto folder = session().data().folderLoaded(
				Data::Folder::kId);
			if (folder && folder->shouldBeInChatList()) {
				const auto controller = _controller;
				controller->openFolder(folder);

				// Calling openFolder() could've destroyed this widget.
				controller->window().hideSettingsAndLayer();
				return true;
			}
			return false;
		});

		if (session().data().chatsFilters().has()) {
			const auto filters = &session().data().chatsFilters();
			const auto filtersCount = int(filters->list().size());
			auto &&folders = ranges::views::zip(
				Shortcuts::kShowFolder,
				ranges::views::ints(0, ranges::unreachable));
			for (const auto &[command, index] : folders) {
				const auto select = (command == Command::ShowFolderLast)
					? (filtersCount - 1)
					: std::clamp(index, 0, filtersCount - 1);
				request->check(command) && request->handle([=] {
					const auto id = filters->lookupId(select);
					const auto &list = filters->list();
					const auto position = int(ranges::find(
						list,
						id,
						&Data::ChatFilter::id
					) - begin(list));
					const auto limits = Data::PremiumLimits(&session());
					if (!id || position <= limits.dialogFiltersCurrent()) {
						_controller->setActiveChatsFilter(id);
					}
					return true;
				});
			}
		}

		static const auto kPinned = {
			Command::ChatPinned1,
			Command::ChatPinned2,
			Command::ChatPinned3,
			Command::ChatPinned4,
			Command::ChatPinned5,
			Command::ChatPinned6,
			Command::ChatPinned7,
			Command::ChatPinned8,
		};
		auto &&pinned = ranges::views::zip(
			kPinned,
			ranges::views::ints(0, ranges::unreachable));
		for (const auto &[command, index] : pinned) {
			request->check(command) && request->handle([=, index = index] {
				const auto list = (_filterId
					? session().data().chatsFilters().chatsList(_filterId)
					: session().data().chatsList()
				)->indexed();
				const auto count = Dialogs::PinnedDialogsCount(
					_filterId,
					list);
				if (index >= count) {
					return false;
				}
				const auto skip = Dialogs::FixedOnTopDialogsCount(list);
				const auto row = *(list->cbegin() + skip + index);
				return jumpToDialogRow({ row->key(), FullMsgId() });
			});
		}

		request->check(Command::FolderNext) && request->handle([=] {
			using namespace Window;
			return CheckAndJumpToNearChatsFilter(_controller, true, true);
		});

		request->check(Command::FolderPrevious) && request->handle([=] {
			using namespace Window;
			return CheckAndJumpToNearChatsFilter(_controller, false, true);
		});

		request->check(Command::ReadChat) && request->handle([=] {
			const auto thread = _selected ? _selected->thread() : nullptr;
			if (!thread) {
				return false;
			}
			if (MarkAsReadMenu::IsUnreadThread(thread)) {
				MarkAsReadMenu::MarkAsReadThread(thread);
			}
			return true;
		});

		(!_openedForum)
			&& request->check(Command::ArchiveChat)
			&& request->handle([=] {
				const auto thread = _selected ? _selected->thread() : nullptr;
				if (!thread) {
					return false;
				}
				const auto history = thread->owningHistory();
				const auto isArchived = history->folder()
					&& (history->folder()->id() == Data::Folder::kId);

				Window::ToggleHistoryArchived(
					_controller->uiShow(),
					history,
					!isArchived);
				return true;
			});

		request->check(Command::ShowContacts) && request->handle([=] {
			_controller->show(PrepareContactsBox(_controller));
			return true;
		});

		if (session().supportMode() && row.key.history()) {
			request->check(
				Command::SupportScrollToCurrent
			) && request->handle([=] {
				scrollToEntry(row);
				return true;
			});
		}
	}, lifetime());
}

RowDescriptor InnerWidget::computeJump(
		const RowDescriptor &to,
		JumpSkip skip) const {
	auto result = to;
	if (result.key) {
		const auto down = (skip == JumpSkip::NextOrEnd)
			|| (skip == JumpSkip::NextOrOriginal);
		const auto needSkip = [&] {
			return (result.key.folder() != nullptr)
				|| (session().supportMode()
					&& !result.key.entry()->chatListBadgesState().unread);
		};
		while (needSkip()) {
			const auto next = down
				? chatListEntryAfter(result)
				: chatListEntryBefore(result);
			if (next.key) {
				result = next;
			} else {
				if (skip == JumpSkip::PreviousOrOriginal
					|| skip == JumpSkip::NextOrOriginal) {
					result = to;
				}
				break;
			}
		}
	}
	return result;
}

bool InnerWidget::jumpToDialogRow(RowDescriptor to) {
	if (to == chatListEntryLast()) {
		_listBottomReached.fire({});
	}
	if (uniqueSearchResults()) {
		to.fullId = FullMsgId();
	}
	return _controller->jumpToChatListEntry(to);
}

rpl::producer<UserId> InnerWidget::openBotMainAppRequests() const {
	return _openBotMainAppRequests.events();
}

void InnerWidget::setSwipeContextData(
		int64 key,
		std::optional<Ui::Controls::SwipeContextData> data) {
	if (!key) {
		return;
	}
	if (!data) {
		if (const auto active = _activeQuickAction.get()) {
			if ((active->trigger == Ui::QuickActionTrigger::Swipe)
				&& (active->data.msgBareId == key)) {
				_activeQuickAction = nullptr;
			}
		}
		return;
	}
	const auto context = ensureQuickAction(
		key,
		Ui::QuickActionTrigger::Swipe);
	if (!context->icon) {
		prepareQuickAction(key, Core::App().settings().quickDialogAction());
	}

	context->data = base::take(*data);
	if (context->data.msgBareId) {
		constexpr auto kStartAnimateThreshold = 0.32;
		constexpr auto kResetAnimateThreshold = 0.24;
		if (context->data.ratio > kStartAnimateThreshold) {
			if (context->icon
				&& !context->icon->frameIndex()
				&& !context->icon->animating()) {
				context->icon->animate(
					[=] { updateQuickActionRow(key); },
					0,
					context->icon->framesCount());
			}
		} else if (context->data.ratio < kResetAnimateThreshold) {
			if (context->icon
				&& context->icon->frameIndex()) {
				context->icon->jumpTo(
					0,
					[=] { updateQuickActionRow(key); });
			}
		}
		updateQuickActionRow(key);
	}
}

not_null<Ui::QuickActionContext*> InnerWidget::ensureQuickAction(
		int64 key,
		Ui::QuickActionTrigger trigger) {
	Expects(key != 0);

	if (_activeQuickAction) {
		if (_activeQuickAction->data.msgBareId == key
			&& _activeQuickAction->trigger == trigger) {
			return _activeQuickAction.get();
		} else {
			deactivateQuickAction();
		}
	}
	_activeQuickAction = std::make_unique<Ui::QuickActionContext>();
	_activeQuickAction->data.msgBareId = key;
	_activeQuickAction->trigger = trigger;
	return _activeQuickAction.get();
}

int64 InnerWidget::calcSwipeKey(int top) {
	top -= dialogsOffset();
	if (top < 0 || _state != WidgetState::Default) {
		return 0;
	}
	for (auto it = _shownList->begin(); it != _shownList->end(); ++it) {
		const auto row = it->get();
		const auto from = row->top();
		const auto to = from + row->height();
		if (top >= from && top < to) {
			if (const auto history = row->key().history()) {
				return history->peer->id.value;
			}
			return 0;
		}
	}
	return 0;
}

bool InnerWidget::prepareQuickAction(
		int64 key,
		Dialogs::Ui::QuickDialogAction action) {
	Expects(key != 0);

	const auto type = ResolveQuickDialogLabel(
		session().data().history(PeerId(key)),
		action,
		_filterId);
	if (type == Dialogs::Ui::QuickDialogActionLabel::Disabled) {
		return false;
	}
	const auto context = ensureQuickAction(
		key,
		Ui::QuickActionTrigger::Swipe);
	context->icon = Lottie::MakeIcon({
		.name = ResolveQuickDialogLottieIconName(type),
		.sizeOverride = Size(st::dialogsQuickActionSize),
	});
	context->action = action;
	context->label = type;
	return true;
}

void InnerWidget::clearQuickActions() {
	_inactiveQuickActions.clear();
}

Ui::QuickActionContext *InnerWidget::activeMiddleQuickAction() const {
	const auto active = _activeQuickAction.get();
	return (active
		&& active->trigger == Ui::QuickActionTrigger::MiddleButton)
		? active
		: nullptr;
}

void InnerWidget::deactivateQuickAction() {
	if (_activeQuickAction) {
		auto context = std::move(_activeQuickAction);
		const auto key = context->data.msgBareId;
		if (context->ripple) {
			context->ripple->lastStop();
		}
		if (context->rippleFg) {
			context->rippleFg->lastStop();
		}
		if (!context->staticFeedback) {
			context->finishedAt = crl::now();
			_inactiveQuickActions.push_back(std::move(context));
		}
		updateQuickActionRow(key);
	}
}

void InnerWidget::updateQuickActionRow(int64 key) {
	if (const auto history = session().data().historyLoaded(PeerId(key))) {
		repaintDialogRow({ history, FullMsgId() });
	}
}

} // namespace Dialogs

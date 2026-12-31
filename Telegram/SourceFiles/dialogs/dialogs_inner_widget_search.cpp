/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_inner_widget_internal.h"

#include "api/api_feed_events.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/ui_integration.h"
#include "data/components/sponsored_messages.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_filters.h"
#include "data/data_community.h"
#include "data/data_drafts.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_peer_values.h"
#include "data/data_message_reactions.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_list_views.h"
#include "dialogs/dialogs_search_tags.h"
#include "dialogs/dialogs_selection.h"
#include "dialogs/dialogs_widget.h"
#include "dialogs/ui/chat_search_in.h"
#include "dialogs/ui/dialogs_layout.h"
#include "dialogs/ui/dialogs_message_view.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/media/history_view_save_document_action.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "storage/storage_account.h"
#include "styles/style_dialogs.h"
#include "styles/style_widgets.h"
#include "ui/effects/ripple_animation.h"
#include "ui/painter.h"
#include "ui/text/text_options.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/scroll_area.h"
#include "window/window_session_controller.h"

namespace Dialogs {
namespace {

constexpr auto kHashtagResultsLimit = 5;
constexpr auto kPreviewPostsLimit = 3;

template <typename Predicate>
int RemoveSearchResults(
		std::vector<std::unique_ptr<FakeRow>> &results,
		Predicate removing,
		int &selected,
		int &pressed) {
	const auto survivorAt = [&](int index) {
		return (base::in_range(index, 0, results.size())
			&& !removing(results[index]))
			? results[index].get()
			: nullptr;
	};
	const auto selectedRow = survivorAt(selected);
	const auto pressedRow = survivorAt(pressed);
	const auto wasCount = int(results.size());
	results.erase(ranges::remove_if(results, removing), end(results));
	const auto removed = wasCount - int(results.size());
	if (removed > 0) {
		selected = details::FindSearchResult(results, selectedRow);

		// 行位移后取消按压，避免打开另一个搜索结果。
		const auto index = details::FindSearchResult(results, pressedRow);
		if (index != pressed) {
			pressed = -1;
		}
	}
	return removed;
}

} // namespace

bool InnerWidget::hasChatTypeFilter() const {
	return !_searchResults.empty()
		&& (_searchState.tab == ChatSearchTab::MyMessages);
}

void InnerWidget::searchRequested(bool loading) {
	_searchWaiting = false;
	_searchLoading = loading;
	if (loading) {
		clearSearchResults(true);
		clearPreviewResults();
	}
	refresh(true);
}

void InnerWidget::applySearchState(SearchState state) {
	if (_searchState == state) {
		return;
	}
	auto withSameQuery = state;
	withSameQuery.query = _searchState.query;
	const auto otherChanged = (_searchState != withSameQuery);

	const auto ignoreInChat = (state.tab == ChatSearchTab::MyMessages)
		|| (state.tab == ChatSearchTab::PublicPosts)
		|| (state.tab == ChatSearchTab::Archive)
		|| (state.tab == ChatSearchTab::ThisCommunity);
	const auto sublist = ignoreInChat ? nullptr : state.inChat.sublist();
	const auto peer = ignoreInChat ? nullptr : state.inChat.peer();
	if (const auto migrateFrom = peer ? peer->migrateFrom() : nullptr) {
		_searchInMigrated = peer->owner().history(migrateFrom);
	} else {
		_searchInMigrated = nullptr;
	}
	if (peer && peer->isSelf()) {
		const auto reactions = &peer->owner().reactions();
		_searchTags = std::make_unique<SearchTags>(
			&peer->owner(),
			reactions->myTagsValue(sublist),
			state.tags);

		_searchTags->repaintRequests() | rpl::on_next([=] {
			const auto height = _searchTags->height();
			update(0, 0, width(), height);
		}, _searchTags->lifetime());

		_searchTags->menuRequests(
		) | rpl::on_next([=](Data::ReactionId id) {
			HistoryView::ShowTagInListMenu(
				&_menu,
				_lastMousePosition.value_or(QCursor::pos()),
				this,
				id,
				_controller);
		}, _searchTags->lifetime());

		_searchTags->heightValue() | rpl::skip(
			1
		) | rpl::on_next([=] {
			refresh();
			moveSearchIn();
			if (_loadingAnimation) {
				_loadingAnimation->move(0, searchedOffset());
			}
		}, _searchTags->lifetime());
	} else {
		_searchTags = nullptr;
		state.tags.clear();
	}
	_searchFromShown = ignoreInChat
		? nullptr
		: sublist
		? sublist->sublistPeer().get()
		: state.fromPeer;
	if (state.inChat) {
		onHashtagFilterUpdate(QStringView());
	}
	if (state.filter != _searchState.filter
		|| state.fromArchive != _searchState.fromArchive) {
		_chatTypeFilterWidth = 0;
		update();
	}
	_searchState = std::move(state);
	_searchHashOrCashtag = IsHashOrCashtagSearchQuery(_searchState.query);
	_searchWithPostsPreview = computeSearchWithPostsPreview();

	updateSearchIn();
	moveSearchIn();

	auto newFilter = _searchState.query;
	const auto mentionsSearch = (newFilter == u"@"_q);
	const auto words = mentionsSearch
		? QStringList(newFilter)
		: TextUtilities::PrepareSearchWords(newFilter);
	newFilter = words.isEmpty() ? QString() : words.join(' ');
	if (newFilter != _filter || otherChanged) {
		_filter = newFilter;
		if (_filter.isEmpty()
			&& !_searchState.fromPeer
			&& _searchState.tags.empty()
			&& _searchState.tab != ChatSearchTab::PublicPosts) {
			clearFilter();
		} else {
			setState(WidgetState::Filtered);
			_filterResultsGlobal.clear();
			refreshFilterResults();
		}
		clearMouseSelection(true);
	}
	if (_state != WidgetState::Default) {
		_searchWaiting = true;
		_searchRequests.fire(otherChanged
			? SearchRequestDelay::Instant
			: SearchRequestDelay::Delayed);
		if (_searchWaiting) {
			refresh(true);
		}
	}
}

void InnerWidget::onHashtagFilterUpdate(QStringView newFilter) {
	if (newFilter.isEmpty()
		|| newFilter.at(0) != '#'
		|| _searchState.inChat) {
		_hashtagFilter = QString();
		if (!_hashtagResults.empty()) {
			_hashtagResults.clear();
			refresh(true);
			clearMouseSelection(true);
		}
		return;
	}
	_hashtagFilter = newFilter.toString();
	const auto &recent = session().local().recentSearchHashtags();
	_hashtagResults.clear();
	if (!recent.isEmpty()) {
		_hashtagResults.reserve(
			std::min(int(recent.size()), kHashtagResultsLimit));
		for (const auto &tag : recent) {
			if (tag.first.startsWith(base::StringViewMid(_hashtagFilter, 1), Qt::CaseInsensitive)
				&& tag.first.size() + 1 != newFilter.size()) {
				_hashtagResults.push_back(std::make_unique<HashtagResult>(tag.first));
				if (_hashtagResults.size() == kHashtagResultsLimit) break;
			}
		}
	}
	refresh(true);
	clearMouseSelection(true);
}

void InnerWidget::refreshFilterResults() {
	const auto mentionsSearch = (_filter == u"@"_q);
	const auto words = mentionsSearch
		? QStringList(_filter)
		: TextUtilities::PrepareSearchWords(_filter);
	_filterResults.clear();
	const auto append = [&](not_null<IndexedList*> list) {
		const auto results = list->filtered(words);
		auto top = filteredHeight();
		auto i = _filterResults.insert(
			end(_filterResults),
			begin(results),
			end(results));
		for (const auto e = end(_filterResults); i != e; ++i) {
			i->top = top;
			i->row->recountHeight(_narrowRatio, _filterId);
			top += i->row->height();
		}
	};
	if (_searchState.filterChatsList() && !words.isEmpty()) {
		if (_savedSublists) {
			append(_savedSublists->chatsList()->indexed());
		} else if (_openedForum) {
			append(_openedForum->topicsList()->indexed());
		} else {
			const auto owner = &session().data();
			append(owner->chatsList()->indexed());
			const auto id = Data::Folder::kId;
			if (const auto add = owner->folderLoaded(id)) {
				append(add->chatsList()->indexed());
			}
			append(owner->contactsNoChatsList());
		}
	}
	for (const auto &[key, row] : _filterResultsGlobal) {
		if (!key.entry()->pendingRemoval()
			&& !ranges::contains(_filterResults, key, &FilterResult::key)) {
			const auto height = filteredHeight();
			_filterResults.emplace_back(row.get());
			_filterResults.back().top = height;
			_filterResults.back().row->recountHeight(_narrowRatio, _filterId);
		}
	}
}

void InnerWidget::appendToFiltered(Key key) {
	for (const auto &row : _filterResults) {
		if (row.key() == key) {
			return;
		}
	}
	auto row = std::make_unique<Row>(key, 0, 0);
	row->recountHeight(_narrowRatio, _filterId);
	const auto &[i, ok] = _filterResultsGlobal.emplace(key, std::move(row));
	trackResultsHistory(key.owningHistory());
	if (key.entry()->pendingRemoval()) {
		return;
	}
	const auto height = filteredHeight();
	_filterResults.emplace_back(i->second.get());
	_filterResults.back().top = height;
}

void InnerWidget::clearSearchResults(bool alsoPeerSearchResults) {
	if (alsoPeerSearchResults) {
		clearPeerSearchResults();
		_idSearchResults.clear();
	}
	_searchResults.clear();
	_searchResultsDropped = false;
	_searchedSelected = _searchedPressed = -1;
	_searchedCount = _searchedMigratedCount = 0;
}

void InnerWidget::clearPeerSearchResults() {
	if (_pressedRightButtonData) {
		for (const auto &result : _peerSearchResults) {
			if (result->sponsored
				&& _pressedRightButtonData == &result->sponsored->button) {
				_pressedRightButtonData = nullptr;
				_pressedRightButton = false;
				break;
			}
		}
	}
	_peerSearchResults.clear();
	_peerSearchSelected = _peerSearchPressed = -1;
}

void InnerWidget::clearPreviewResults() {
	_previewResults.clear();
	_previewSelected = _previewPressed = -1;
	_previewCount = 0;
}

void InnerWidget::trackResultsHistory(not_null<History*> history) {
	if (!_trackedHistories.emplace(history).second) {
		return;
	}
	const auto peer = history->peer;
	if (!peer->isBot() && !peer->isMegagroup()) {
		return;
	}
	auto changes = peer->isBot()
		? peer->asBot()->flagsValue() | rpl::skip(
			1
		) | rpl::filter([=](const UserData::Flags::Change &change) {
			return change.diff & UserDataFlag::Forum;
		}) | rpl::to_empty | rpl::type_erased
		: peer->asChannel()->flagsValue() | rpl::skip(
			1
		) | rpl::filter([=](const ChannelData::Flags::Change &change) {
			return (change.diff & ChannelDataFlag::Forum);
		}) | rpl::to_empty | rpl::type_erased;
	std::move(changes) | rpl::on_next([=] {
		for (const auto &row : _searchResults) {
			if (row->item()->history()->peer == peer) {
				row->invalidateTopic();
			}
		}
		auto removed = false;
		for (auto i = begin(_filterResultsGlobal)
			; i != end(_filterResultsGlobal);) {
			if (const auto topic = i->first.topic()) {
				if (topic->peer() == peer) {
					removed = true;
					_filterResults.erase(
						ranges::remove(
							_filterResults,
							i->first,
							&FilterResult::key),
						end(_filterResults));
					i = _filterResultsGlobal.erase(i);
					continue;
				}
			}
			++i;
		}
		if (removed) {
			refresh();
			clearMouseSelection(true);
		}
		update();
	}, _trackedLifetime);

	if (const auto forum = peer->forum()) {
		forum->topicDestroyed(
		) | rpl::on_next([=](not_null<Data::ForumTopic*> topic) {
			const auto searchedRemoved = RemoveSearchResults(
				_searchResults,
				[&](const std::unique_ptr<FakeRow> &row) {
					return row->topic() == topic;
				},
				_searchedSelected,
				_searchedPressed);
			auto removed = (searchedRemoved > 0);
			const auto i = ranges::find(
				_filterResults,
				Key(topic),
				&FilterResult::key);
			if (i != end(_filterResults)) {
				replaceFilterResult(i, nullptr);
				removed = true;
			}
			_filterResultsGlobal.erase(Key(topic));
			if (removed) {
				refresh();
				clearMouseSelection(true);
			}
			if (_chatPreviewRow.key.topic() == topic) {
				_chatPreviewRow = {};
			}
		}, _trackedLifetime);
	}
}

Data::Thread *InnerWidget::updateFromParentDrag(QPoint globalPosition) {
	if (!_freezeTimer.isActive()) {
		_shownList->freeze();
	}
	_freezeTimer.callOnce(details::kFreezeTimeout);
	selectByMouse(globalPosition);

	const auto fromRow = [](Row *row) {
		return row ? row->thread() : nullptr;
	};
	if (_state == WidgetState::Default) {
		return fromRow(_selected);
	} else if (_state == WidgetState::Filtered) {
		if (base::in_range(_filteredSelected, 0, _filterResults.size())) {
			return fromRow(_filterResults[_filteredSelected].row);
		} else if (base::in_range(_peerSearchSelected, 0, _peerSearchResults.size())) {
			return session().data().history(
				_peerSearchResults[_peerSearchSelected]->peer);
		} else if (base::in_range(_previewSelected, 0, _previewResults.size())) {
			if (const auto item = _previewResults[_previewSelected]->item()) {
				if (const auto topic = item->topic()) {
					return topic;
				}
				return item->history();
			}
		} else if (base::in_range(_searchedSelected, 0, _searchResults.size())) {
			if (const auto item = _searchResults[_searchedSelected]->item()) {
				if (const auto topic = item->topic()) {
					return topic;
				}
				return item->history();
			}
		}
	}
	return nullptr;
}

void InnerWidget::setLoadMoreCallback(Fn<void()> callback) {
	_loadMoreCallback = std::move(callback);
}

void InnerWidget::setLoadMoreFilteredCallback(Fn<void()> callback) {
	_loadMoreFilteredCallback = std::move(callback);
}

void InnerWidget::setSearchResultsOnly(Fn<QString(int count)> title) {
	_searchResultsOnlyTitle = std::move(title);
	_deselectOnTopUp = true;
	updateSearchIn();
	refresh();
}

void InnerWidget::setDeselectOnTopUp(bool value) {
	_deselectOnTopUp = value;
}

auto InnerWidget::chosenRow() const -> rpl::producer<ChosenRow> {
	return _chosenRow.events();
}

rpl::producer<> InnerWidget::updated() const {
	return _updated.events();
}

rpl::producer<int> InnerWidget::scrollByDeltaRequests() const {
	return _draggingScroll.scrolls();
}

rpl::producer<> InnerWidget::listBottomReached() const {
	return _listBottomReached.events();
}

rpl::producer<ChatSearchTab> InnerWidget::changeSearchTabRequests() const {
	return _changeSearchTabRequests.events();
}

auto InnerWidget::changeSearchFilterRequests() const
-> rpl::producer<ChatTypeFilter>{
	return _changeSearchFilterRequests.events();
}

rpl::producer<bool> InnerWidget::changeSearchFromArchiveRequests() const {
	return _changeSearchFromArchiveRequests.events();
}

rpl::producer<> InnerWidget::resetSearchRestrictionsRequests() const {
	return _resetSearchRestrictionsRequests.events();
}

rpl::producer<> InnerWidget::cancelSearchRequests() const {
	return _cancelSearchRequests.events();
}

rpl::producer<> InnerWidget::cancelSearchFromRequests() const {
	return _cancelSearchFromRequests.events();
}

rpl::producer<> InnerWidget::changeSearchFromRequests() const {
	return _changeSearchFromRequests.events();
}

rpl::producer<> InnerWidget::cancelSearchTypeRequests() const {
	return _cancelSearchTypeRequests.events();
}

rpl::producer<Api::SearchFilter> InnerWidget::changeSearchTypeRequests() const {
	return _changeSearchTypeRequests.events();
}

rpl::producer<Ui::ScrollToRequest> InnerWidget::mustScrollTo() const {
	return _mustScrollTo.events();
}

rpl::producer<Ui::ScrollToRequest> InnerWidget::dialogMoved() const {
	return _dialogMoved.events();
}

rpl::producer<SearchRequestDelay> InnerWidget::searchRequests() const {
	return _searchRequests.events();
}

rpl::producer<QString> InnerWidget::completeHashtagRequests() const {
	return _completeHashtagRequests.events();
}

rpl::producer<> InnerWidget::refreshHashtagsRequests() const {
	return _refreshHashtagsRequests.events();
}

void InnerWidget::visibleTopBottomUpdated(
		int visibleTop,
		int visibleBottom) {
	if (_visibleTop != visibleTop || _visibleBottom != visibleBottom) {
		if (_state == WidgetState::Default) {
			_rowsScrollCache.markScrolling();
		}
		_listViews->moved();
	}
	_visibleTop = visibleTop;
	_visibleBottom = visibleBottom;
	if (canDragSelect() && _lastMousePosition) {
		updateDragSelection(*_lastMousePosition);
	}
	preloadRowsData();
	const auto loadTill = _visibleTop
		+ PreloadHeightsCount * (_visibleBottom - _visibleTop);
	if (_state == WidgetState::Filtered && loadTill >= peerSearchOffset()) {
		if (_loadMoreFilteredCallback) {
			_loadMoreFilteredCallback();
		}
	}
	if (loadTill >= height()) {
		if (_loadMoreCallback) {
			_loadMoreCallback();
		}
	}
}

void InnerWidget::itemRemoved(not_null<const HistoryItem*> item) {
	const auto removing = [&](const std::unique_ptr<FakeRow> &row) {
		return row->item() == item;
	};
	const auto previewRemoved = RemoveSearchResults(
		_previewResults,
		removing,
		_previewSelected,
		_previewPressed);
	const auto searchedRemoved = RemoveSearchResults(
		_searchResults,
		removing,
		_searchedSelected,
		_searchedPressed);
	if (searchedRemoved > 0) {
		auto &count = (item->history() == _searchInMigrated)
			? _searchedMigratedCount
			: _searchedCount;
		count = std::max(count - searchedRemoved, 0);
	}
	if (previewRemoved > 0 || searchedRemoved > 0) {
		refresh();
	}
}

bool InnerWidget::uniqueSearchResults() const {
	return _controller->uniqueChatsInSearchResults(_searchState);
}

bool InnerWidget::hasHistoryInResults(not_null<History*> history) const {
	using Result = std::unique_ptr<FakeRow>;
	const auto inSearchResults = ranges::find(
		_searchResults,
		history,
		[](const Result &result) { return result->item()->history(); }
	) != end(_searchResults);
	if (inSearchResults) {
		return true;
	}
	const auto inFilteredResults = ranges::find(
		_filterResults,
		Key(history),
		&FilterResult::key
	) != end(_filterResults);
	if (inFilteredResults) {
		return true;
	}
	const auto inPeerSearchResults = ranges::find(
		_peerSearchResults,
		history->peer,
		[](const auto &result) { return result->peer; }
	) != end(_peerSearchResults);
	if (inPeerSearchResults) {
		return true;
	}
	return false;
}

void InnerWidget::searchReceived(
		std::vector<not_null<HistoryItem*>> messages,
		HistoryItem *inject,
		SearchRequestType type,
		int fullCount) {
	_searchWaiting = false;
	_searchLoading = false;

	const auto uniquePeers = uniqueSearchResults();
	const auto withPreview = _searchWithPostsPreview;
	const auto toPreview = withPreview && type.posts;
	if (type.start && !type.migrated && (!withPreview || !type.posts)) {
		clearSearchResults(false);
	}
	if (!withPreview || toPreview) {
		clearPreviewResults();
	}

	const auto globalSearch = (_searchState.tab == ChatSearchTab::MyMessages)
		|| (_searchState.tab == ChatSearchTab::PublicPosts)
		|| (_searchState.tab == ChatSearchTab::Archive)
		|| (_searchState.tab == ChatSearchTab::ThisCommunity);
	const auto key = globalSearch
		? Key()
		: (!_openedForum || _searchState.inChat.topic())
		? _searchState.inChat
		: Key(_openedForum->history());
	const auto append = [&](not_null<HistoryItem*> item, bool preview) {
		auto &results = preview ? _previewResults : _searchResults;
		const auto shared = std::make_shared<FakeRow*>(nullptr);
		auto row = std::make_unique<FakeRow>(key, item, [=] {
			repaintSearchResult(*shared, preview);
		});
		*shared = row.get();
		results.push_back(std::move(row));
	};
	if (inject
		&& (globalSearch
			|| !_searchState.inChat
			|| inject->history() == _searchState.inChat.history())) {
		Assert(_searchResults.empty());
		Assert(!toPreview);
		append(inject, false);
		trackResultsHistory(inject->history());
		++fullCount;
	}
	for (const auto &item : messages) {
		const auto history = item->history();
		if (toPreview || !uniquePeers || !hasHistoryInResults(history)) {
			append(item, toPreview);
			trackResultsHistory(history);
			if (!toPreview && uniquePeers && !history->unreadCountKnown()) {
				history->owner().histories().requestDialogEntry(history);
			} else if (toPreview
				&& _previewResults.size() >= kPreviewPostsLimit) {
				break;
			}
		}
	}
	if (type.migrated) {
		_searchedMigratedCount = fullCount;
	} else if (!withPreview || !toPreview) {
		_searchedCount = fullCount;
	} else {
		_previewCount = fullCount;
	}

	refresh();
}

void InnerWidget::searchCountUpdated(int fullCount) {
	_searchedCount = fullCount;
	refresh();
}

void InnerWidget::peerSearchReceived(Api::PeerSearchResult result) {
	if (_state != WidgetState::Filtered) {
		return;
	}

	_peerSearchQuery = result.query.toLower().trimmed();
	clearPeerSearchResults();
	_peerSearchResults.reserve(result.peers.size()
		+ result.sponsored.size());
	for	(const auto &peer : result.my) {
		appendToFiltered(peer->owner().history(peer));
	}
	const auto inlist = [&](not_null<PeerData*> peer) {
		if (const auto history = peer->owner().historyLoaded(peer)) {
			// Skip existing chats.
			return history->inChatList();
		}
		return false;
	};
	auto added = base::flat_set<not_null<PeerData*>>();
	for (const auto &sponsored : result.sponsored) {
		const auto peer = sponsored.peer;
		if (inlist(peer) || _sponsoredRemoved.contains(peer)) {
			continue;
		}
		_peerSearchResults.push_back(
			std::make_unique<PeerSearchResult>(peer));
		_peerSearchResults.back()->sponsored
			= std::make_unique<SponsoredSearchResult>(SponsoredSearchResult{
				.data = sponsored,
			});
		added.emplace(peer);
	}
	for (const auto &peer : result.peers) {
		if (added.contains(peer) || inlist(peer)) {
			continue;
		}
		_peerSearchResults.push_back(
			std::make_unique<PeerSearchResult>(peer));
	}
	refresh();
}

void InnerWidget::idSearchReceived(
		const std::vector<not_null<PeerData*>> &results) {
	if (results.empty()) {
		if (!_idSearchResults.empty()) {
			_idSearchResults.clear();
			refresh();
		}
		return;
	}

	if (_state != WidgetState::Filtered) {
		return;
	}

	_idSearchResults.clear();
	for (const auto &peer : results) {
		_idSearchResults.push_back(
			std::make_unique<PeerSearchResult>(peer));
	}
	refresh();
}

Data::Folder *InnerWidget::shownFolder() const {
	return _openedFolder;
}

Data::Forum *InnerWidget::shownForum() const {
	return _openedForum;
}

} // namespace Dialogs

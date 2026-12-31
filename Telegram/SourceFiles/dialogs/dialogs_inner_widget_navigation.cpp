/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_inner_widget_internal.h"

#include "base/qt/qt_common_adapters.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/shortcuts.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_filters.h"
#include "data/data_community.h"
#include "data/data_drafts.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_stories.h"
#include "dialogs/dialogs_community_requestable_list.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_inner_widget_accessibility.h"
#include "dialogs/dialogs_search_tags.h"
#include "dialogs/dialogs_selection.h"
#include "dialogs/dialogs_widget.h"
#include "dialogs/ui/chat_search_empty.h"
#include "dialogs/ui/chat_search_in.h"
#include "dialogs/ui/dialogs_layout.h"
#include "dialogs/ui/dialogs_message_view.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_widgets.h"
#include "ui/delayed_activation.h"
#include "ui/effects/ripple_animation.h"
#include "ui/painter.h"
#include "ui/screen_reader_mode.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "window/window_session_controller.h"

#include <QtWidgets/QApplication>
#include <QtGui/QKeyEvent>

namespace Dialogs {

void InnerWidget::focusInEvent(QFocusEvent *e) {
	RpWidget::focusInEvent(e);

	if (_state == WidgetState::Default) {
		if (!_selected && !_shownList->empty()) {
			_selected = _shownList->cbegin()->get();
		}
	} else if (_state == WidgetState::Filtered) {
		const auto noneSelected
			= !base::in_range(
				_hashtagSelected, 0, int(_hashtagResults.size()))
			&& !base::in_range(
				_filteredSelected, 0, int(_filterResults.size()))
			&& !base::in_range(
				_peerSearchSelected, 0, int(_peerSearchResults.size()))
			&& !base::in_range(
				_previewSelected, 0, int(_previewResults.size()))
			&& !base::in_range(
				_searchedSelected, 0, int(_searchResults.size()));
		if (noneSelected && filteredChildCount() > 0) {
			selectSkip(1);
		}
	}
	InvokeQueued(this, [=] {
		if (hasFocus()) {
			announceSelectedFocus();
		}
	});
}

bool InnerWidget::processKeyDispatch(QKeyEvent *e) {
	if (e->key() == Qt::Key_Space
		&& (selecting() || e->modifiers() == Qt::ShiftModifier)) {
		return e->isAutoRepeat() || toggleChatByKey(e->modifiers());
	}
	struct Snapshot {
		Row *selected = nullptr;
		int hashtag = -1;
		int filtered = -1;
		int peerSearch = -1;
		int preview = -1;
		int searched = -1;
	};
	const auto snap = Snapshot{
		_selected,
		_hashtagSelected,
		_filteredSelected,
		_peerSearchSelected,
		_previewSelected,
		_searchedSelected,
	};
	if (e->key() == Qt::Key_Up) {
		selectSkip(-1);
	} else if (e->key() == Qt::Key_Down) {
		selectSkip(1);
	} else if (e->key() == Qt::Key_PageUp) {
		selectSkipPage(_visibleBottom - _visibleTop, -1);
	} else if (e->key() == Qt::Key_PageDown) {
		selectSkipPage(_visibleBottom - _visibleTop, 1);
	} else if (e->key() == Qt::Key_Home || e->key() == Qt::Key_End) {
		// Jump to the first/last row. selectSkip() clamps the target, so
		// skipping by more than the total row count lands on the edge in both
		// the default and the filtered (search) list.
		const auto rows = int(_collapsedRows.size())
			+ _shownList->size()
			+ int(_hashtagResults.size())
			+ int(_filterResults.size())
			+ int(_peerSearchResults.size())
			+ int(_previewResults.size())
			+ int(_searchResults.size());
		selectSkip((e->key() == Qt::Key_End) ? rows : -rows);
	} else {
		return false;
	}
	const auto changed = (_selected != snap.selected)
		|| (_hashtagSelected != snap.hashtag)
		|| (_filteredSelected != snap.filtered)
		|| (_peerSearchSelected != snap.peerSearch)
		|| (_previewSelected != snap.preview)
		|| (_searchedSelected != snap.searched);
	if (changed) {
		announceSelectedFocus();
	}
	return true;
}

void InnerWidget::keyPressEvent(QKeyEvent *e) {
	if (processKeyDispatch(e)) {
		return;
	} else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
		chooseRow();
		return;
	}
	// Leave unhandled keys (e.g. typed characters) for the parent
	// Dialogs::Widget, whose keyPressEvent redirects them to search.
	RpWidget::keyPressEvent(e);
}

void InnerWidget::announceSelectedFocus() {
	if (_state == WidgetState::Default) {
		const auto index = defaultChildIndexOfSelected();
		if (index >= 0) {
			accessibilityChildNameChanged(index);
			accessibilityChildFocused(index);
		}
	} else if (_state == WidgetState::Filtered) {
		const auto h = int(_hashtagResults.size());
		const auto f = int(_filterResults.size());
		const auto p = int(_peerSearchResults.size());
		const auto v = int(_previewResults.size());
		auto index = -1;
		if (base::in_range(_hashtagSelected, 0, h)) {
			index = _hashtagSelected;
		} else if (base::in_range(_filteredSelected, 0, f)) {
			index = h + _filteredSelected;
		} else if (base::in_range(_peerSearchSelected, 0, p)) {
			index = h + f + _peerSearchSelected;
		} else if (base::in_range(_previewSelected, 0, v)) {
			index = h + f + p + _previewSelected;
		} else if (base::in_range(
				_searchedSelected,
				0,
				int(_searchResults.size()))) {
			index = h + f + p + v + _searchedSelected;
		}
		if (index >= 0) {
			accessibilityChildNameChanged(index);
			accessibilityChildFocused(index);
		}
	}
}

void InnerWidget::clearSecondaryMouseState() {
	// clearMouseSelection() only resets the row selection and cursor; these
	// secondary hit-test flags survive and are read by chooseRow() /
	// chooseHashtag(). Without clearing them an accessibility activation could
	// delete a recent hashtag, switch the search tab or open the chat-type
	// filter menu instead of opening the selected row.
	_hashtagDeleteSelected = false;
	_selectedMorePosts = false;
	_selectedChatTypeFilter = false;
	_selectedTopicJump = false;
	_selectedRightButton = false;
}

bool InnerWidget::selectChildByIndex(int index) {
	clearMouseSelection();
	clearSecondaryMouseState();
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(index);
		if (!ref) {
			return false;
		} else if (ref->collapsed >= 0) {
			_collapsedSelected = ref->collapsed;
			_selected = nullptr;
		} else {
			_collapsedSelected = -1;
			_selected = ref->row;
		}
		scrollToDefaultSelected();
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(index);
		if (!ref) {
			return false;
		}
		_hashtagSelected = _filteredSelected = _peerSearchSelected
			= _previewSelected = _searchedSelected = -1;
		switch (ref->cohort) {
		case AccessibilityCohort::Hashtag:
			_hashtagSelected = ref->local;
			break;
		case AccessibilityCohort::Filtered:
			_filteredSelected = ref->local;
			break;
		case AccessibilityCohort::PeerSearch:
			_peerSearchSelected = ref->local;
			break;
		case AccessibilityCohort::Preview:
			_previewSelected = ref->local;
			break;
		case AccessibilityCohort::Searched:
			_searchedSelected = ref->local;
			break;
		}
		scrollToFilteredSelected();
	} else {
		return false;
	}
	update();
	return true;
}

void InnerWidget::accessibilityChildSetFocus(quintptr identity) {
	// UIA invokes provider actions (SetFocus) on a background thread, so hop
	// to the main thread before touching any widget state. Resolve the stable
	// identity to its current index here (not on the background thread) so a
	// reorder does not move focus to a replacement row.
	crl::on_main(this, [=] {
		// An explicit accessibility SetFocus is itself sufficient
		// authorization, so we do not gate it on the screen-reader-mode
		// detector: the UIA provider already reported success to the caller,
		// and the detector may still be false during startup or for valid
		// clients that are not on its allowlist.
		const auto index = accessibilityChildIndexByIdentity(identity);
		// The rows are virtual (no real QWidget), so the screen reader's
		// SetFocus can't move real keyboard focus to a row. Translate it
		// into our internal selection, then either grab keyboard focus
		// (focusInEvent announces the row) or announce it directly.
		if (index < 0 || !selectChildByIndex(index)) {
			return;
		}
		if (hasFocus()) {
			announceSelectedFocus();
		} else {
			setFocus();
		}
	});
}

void InnerWidget::accessibilityChildActivate(quintptr identity) {
	// UIA invokes the press action on a background thread too; resolve the
	// identity, move the selection and open the chat on the main thread.
	crl::on_main(this, [=] {
		const auto index = accessibilityChildIndexByIdentity(identity);
		if (index >= 0 && selectChildByIndex(index)) {
			chooseRow();
		}
	});
}

Ui::AccessibilityState InnerWidget::accessibilityState() const {
	// Mark the List container as non-focusable so screen readers
	// drill down to the focusable child items (ListItem rows).
	return {};
}

int InnerWidget::filteredChildCount() const {
	return int(_hashtagResults.size()
		+ _filterResults.size()
		+ _peerSearchResults.size()
		+ _previewResults.size()
		+ _searchResults.size());
}

auto InnerWidget::filteredChildAt(int index) const
-> std::optional<FilteredChildRef> {
	if (index < 0) {
		return std::nullopt;
	}
	const auto h = int(_hashtagResults.size());
	const auto f = int(_filterResults.size());
	const auto p = int(_peerSearchResults.size());
	const auto v = int(_previewResults.size());
	const auto s = int(_searchResults.size());
	if (index < h) {
		return FilteredChildRef{
			AccessibilityCohort::Hashtag,
			index,
		};
	} else if (index < h + f) {
		return FilteredChildRef{
			AccessibilityCohort::Filtered,
			index - h,
		};
	} else if (index < h + f + p) {
		return FilteredChildRef{
			AccessibilityCohort::PeerSearch,
			index - h - f,
		};
	} else if (index < h + f + p + v) {
		return FilteredChildRef{
			AccessibilityCohort::Preview,
			index - h - f - p,
		};
	} else if (index < h + f + p + v + s) {
		return FilteredChildRef{
			AccessibilityCohort::Searched,
			index - h - f - p - v,
		};
	}
	return std::nullopt;
}

int InnerWidget::defaultChildCount() const {
	const auto skip = _skipTopDialog ? 1 : 0;
	const auto shown = std::max(int(_shownList->size()) - skip, 0);
	return int(_collapsedRows.size()) + shown;
}

auto InnerWidget::defaultChildAt(int index) const
-> std::optional<DefaultChildRef> {
	if (index < 0) {
		return std::nullopt;
	}
	const auto collapsed = int(_collapsedRows.size());
	if (index < collapsed) {
		return DefaultChildRef{ .collapsed = index };
	}
	const auto skip = _skipTopDialog ? 1 : 0;
	const auto shownIndex = skip + (index - collapsed);
	if (shownIndex >= int(_shownList->size())) {
		return std::nullopt;
	}
	return DefaultChildRef{
		.row = (_shownList->cbegin() + shownIndex)->get(),
	};
}

int InnerWidget::defaultChildIndexOfSelected() const {
	const auto collapsed = int(_collapsedRows.size());
	if (_collapsedSelected >= 0) {
		return (_collapsedSelected < collapsed)
			? _collapsedSelected
			: -1;
	} else if (!_selected) {
		return -1;
	}
	const auto i = _shownList->cfind(_selected);
	if (i == _shownList->cend()) {
		return -1;
	}
	const auto skip = _skipTopDialog ? 1 : 0;
	const auto shownIndex = int(i - _shownList->cbegin());
	if (shownIndex < skip) {
		return -1;
	}
	return collapsed + (shownIndex - skip);
}

int InnerWidget::accessibilityChildCount() const {
	if (_state == WidgetState::Default) {
		return defaultChildCount();
	} else if (_state == WidgetState::Filtered) {
		return filteredChildCount();
	}
	return 0;
}

QString InnerWidget::accessibilityChildName(int index) const {
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(index);
		if (!ref) {
			return {};
		} else if (ref->collapsed >= 0) {
			const auto folder = _collapsedRows[ref->collapsed]->folder;
			return folder ? CollapsedRowAccessibilityName(folder) : QString();
		}
		return RowAccessibilityName(ref->row, _filterId);
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(index);
		if (!ref) {
			return {};
		}
		switch (ref->cohort) {
		case AccessibilityCohort::Hashtag:
			return HashtagAccessibilityName(
				_hashtagResults[ref->local]->tag);
		case AccessibilityCohort::Filtered:
			return RowAccessibilityName(
				_filterResults[ref->local].row,
				_filterId);
		case AccessibilityCohort::PeerSearch: {
			const auto &r = _peerSearchResults[ref->local];
			return PeerSearchResultAccessibilityName(
				r->peer,
				r->sponsored != nullptr);
		}
		case AccessibilityCohort::Preview:
			return SearchedMessageAccessibilityName(
				_previewResults[ref->local].get());
		case AccessibilityCohort::Searched:
			return SearchedMessageAccessibilityName(
				_searchResults[ref->local].get());
		}
	}
	return {};
}

QAccessible::State InnerWidget::accessibilityChildState(int index) const {
	auto state = QAccessible::State();
	state.selectable = true;
	if (Ui::ScreenReaderModeActive()) {
		state.focusable = true;
	}
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(index);
		if (!ref) {
			return state;
		}
		const auto active = (ref->collapsed >= 0)
			? (ref->collapsed == _collapsedSelected)
			: (ref->row && ref->row == _selected);
		state.selected = selecting()
			? (ref->row && _selection->contains(ref->row->history()))
			: active;
		if (active) {
			state.active = true;
			if (Ui::ScreenReaderModeActive()) {
				state.focused = true;
			}
		}
		return state;
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(index);
		if (!ref) {
			return state;
		}
		const auto active = [&] {
			switch (ref->cohort) {
			case AccessibilityCohort::Hashtag:
				return ref->local == _hashtagSelected;
			case AccessibilityCohort::Filtered:
				return ref->local == _filteredSelected;
			case AccessibilityCohort::PeerSearch:
				return ref->local == _peerSearchSelected;
			case AccessibilityCohort::Preview:
				return ref->local == _previewSelected;
			case AccessibilityCohort::Searched:
				return ref->local == _searchedSelected;
			}
			return false;
		}();
		if (active) {
			state.selected = true;
			state.active = true;
			if (Ui::ScreenReaderModeActive()) {
				state.focused = true;
			}
		}
		return state;
	}
	return state;
}

QAccessible::Role InnerWidget::accessibilityChildRole() const {
	return QAccessible::Role::ListItem;
}

QRect InnerWidget::accessibilityChildRect(int index) const {
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(index);
		if (!ref) {
			return QRect();
		} else if (ref->collapsed >= 0) {
			return QRect(
				0,
				collapsedRowsOffset()
					+ ref->collapsed * st::dialogsImportantBarHeight,
				width(),
				st::dialogsImportantBarHeight);
		}
		// row->top() is measured from the raw shown list (which includes the
		// skipped top dialog); dialogsOffset() shifts it to the painted
		// position past the collapsed rows.
		return QRect(
			0,
			ref->row->top() + dialogsOffset(),
			width(),
			ref->row->height());
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(index);
		if (!ref) {
			return QRect();
		}
		switch (ref->cohort) {
		case AccessibilityCohort::Hashtag:
			return QRect(
				0,
				hashtagsOffset() + ref->local * st::mentionHeight,
				width(),
				st::mentionHeight);
		case AccessibilityCohort::Filtered: {
			const auto &r = _filterResults[ref->local];
			return QRect(
				0,
				filteredOffset() + r.top,
				width(),
				r.row->height());
		}
		case AccessibilityCohort::PeerSearch:
			return QRect(
				0,
				peerSearchOffset() + ref->local * st::dialogsRowHeight,
				width(),
				st::dialogsRowHeight);
		case AccessibilityCohort::Preview:
			return QRect(
				0,
				previewOffset() + ref->local * _st->height,
				width(),
				_st->height);
		case AccessibilityCohort::Searched:
			return QRect(
				0,
				searchedOffset() + ref->local * _st->height,
				width(),
				_st->height);
		}
		return QRect();
	}
	return QRect();
}

int InnerWidget::accessibilityChildColumnCount(int row) const {
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(row);
		if (!ref || !ref->row) {
			return 0;
		}
		return int(activeSubItems(ref->row).size());
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(row);
		if (!ref || ref->cohort != AccessibilityCohort::Filtered) {
			return 0;
		}
		return int(activeSubItems(_filterResults[ref->local].row).size());
	}
	return 0;
}

const std::vector<SubItem> &InnerWidget::activeSubItems(
		not_null<const Row*> row) const {
	if (row.get() != _activeSubItemsRow) {
		_activeSubItems = ActiveSubItems(row, _filterId);
		_activeSubItemsRow = row.get();
	}
	return _activeSubItems;
}

QAccessible::Role InnerWidget::accessibilityChildSubItemRole() const {
	return QAccessible::Cell;
}

std::optional<SubItem> InnerWidget::accessibilitySubItemAt(
		int row,
		int column) const {
	const auto subItem = [&](const Row *chat) -> std::optional<SubItem> {
		if (!chat) {
			return std::nullopt;
		}
		const auto &active = activeSubItems(chat);
		if (column < 0 || column >= int(active.size())) {
			return std::nullopt;
		}
		return active[column];
	};
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(row);
		return ref ? subItem(ref->row) : std::nullopt;
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(row);
		if (!ref || ref->cohort != AccessibilityCohort::Filtered) {
			return std::nullopt;
		}
		return subItem(_filterResults[ref->local].row);
	}
	return std::nullopt;
}

QString InnerWidget::accessibilityChildSubItemDescription(
		int row,
		int column) const {
	const auto item = accessibilitySubItemAt(row, column);
	return item ? SubItemLabel(*item) : QString();
}

QString InnerWidget::accessibilityChildSubItemIdentifier(
		int row,
		int column) const {
	const auto item = accessibilitySubItemAt(row, column);
	return item ? SubItemIdentifier(*item) : QString();
}

QString InnerWidget::accessibilityChildSubItemName(
		int row,
		int column) const {
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(row);
		if (!ref || !ref->row) {
			return {};
		}
		const auto rowPtr = ref->row;
		const auto &active = activeSubItems(rowPtr);
		if (column < 0 || column >= int(active.size())) {
			return {};
		}
		return SubItemValue(rowPtr, _filterId, active[column]);
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(row);
		if (!ref || ref->cohort != AccessibilityCohort::Filtered) {
			return {};
		}
		const auto rowPtr = _filterResults[ref->local].row;
		const auto &active = activeSubItems(rowPtr);
		if (column < 0 || column >= int(active.size())) {
			return {};
		}
		return SubItemValue(rowPtr, _filterId, active[column]);
	}
	return {};
}

bool InnerWidget::accessibilityChildSupportsActions(int index) const {
	// Every enumerated row (chats, collapsed Archive, search results) can be
	// focused and activated, and each has a stable identity below. Tying the
	// opt-in to a valid identity keeps the action interface off invalid
	// indices.
	return accessibilityChildIdentity(index) != 0;
}

quintptr InnerWidget::accessibilityChildIdentity(int index) const {
	// Build the token from a session-owned object (Entry / PeerData /
	// HistoryItem) or a semantic value, never from a transient wrapper row
	// (FilterResult, FakeRow, ...), so allocator address reuse can't bind a
	// stale provider to a new object. The low bits tag the kind so tokens
	// from different cohorts can't alias.
	enum class Kind : quintptr {
		Chat = 1,
		Hashtag = 2,
		Peer = 3,
		Message = 4,
	};
	const auto fromPointer = [](Kind kind, const void *pointer) {
		// Heap-allocated session objects are at least 8-byte aligned, so the
		// low 3 bits are free for the kind tag. Masking instead of shifting
		// keeps the high bits, which a shift would drop on 32-bit builds.
		const auto value = reinterpret_cast<quintptr>(pointer);
		return value ? ((value & ~quintptr(7)) | quintptr(kind)) : quintptr(0);
	};
	const auto fromHash = [](Kind kind, quintptr value) {
		// A hash is not a true stable identity - collisions are possible but
		// acceptable for this cohort. Shift instead of masking so that small
		// hash values keep their distinguishing low bits; the lost high bits
		// only reduce hash quality, they carry no pointer semantics.
		return value ? ((value << 3) | quintptr(kind)) : quintptr(0);
	};
	if (_state == WidgetState::Default) {
		const auto ref = defaultChildAt(index);
		if (!ref) {
			return 0;
		} else if (ref->collapsed >= 0) {
			return fromPointer(
				Kind::Chat,
				_collapsedRows[ref->collapsed]->folder);
		}
		return fromPointer(Kind::Chat, ref->row->entry().get());
	} else if (_state == WidgetState::Filtered) {
		const auto ref = filteredChildAt(index);
		if (!ref) {
			return 0;
		}
		switch (ref->cohort) {
		case AccessibilityCohort::Hashtag:
			return fromHash(
				Kind::Hashtag,
				qHash(_hashtagResults[ref->local]->tag));
		case AccessibilityCohort::Filtered:
			return fromPointer(
				Kind::Chat,
				_filterResults[ref->local].key().entry().get());
		case AccessibilityCohort::PeerSearch:
			return fromPointer(
				Kind::Peer,
				_peerSearchResults[ref->local]->peer.get());
		case AccessibilityCohort::Preview:
			return fromPointer(
				Kind::Message,
				_previewResults[ref->local]->item().get());
		case AccessibilityCohort::Searched:
			return fromPointer(
				Kind::Message,
				_searchResults[ref->local]->item().get());
		}
	}
	return 0;
}

int InnerWidget::accessibilityChildIndexByIdentity(quintptr identity) const {
	if (!identity) {
		return -1;
	}
	const auto count = accessibilityChildCount();
	for (auto i = 0; i != count; ++i) {
		if (accessibilityChildIdentity(i) == identity) {
			return i;
		}
	}
	return -1;
}

} // namespace Dialogs

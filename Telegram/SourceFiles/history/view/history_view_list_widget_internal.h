/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "history/view/history_view_list_widget.h"
#include "history/view/history_view_item_animation.h"
#include "history/history_item.h"
#include "base/algorithm.h"
#include "ui/effects/thanos_effect_controller.h"
#include "styles/style_chat.h"

#include <cmath>

namespace HistoryView {

template <ListWidget::EnumItemsDirection direction, typename Method>
void ListWidget::enumerateItems(Method method, int visibleTop, int extraBottom) {
	constexpr auto TopToBottom = (direction == EnumItemsDirection::TopToBottom);
	const auto visibleBottom = _visibleBottom + extraBottom;

	// No displayed messages in this history.
	if (_items.empty()) {
		return;
	}
	if (visibleBottom <= _itemsTop || _itemsTop + _itemsHeight <= visibleTop) {
		return;
	}

	auto collapseGapTotal = 0;
	for (const auto &gap : collapseGaps()) {
		collapseGapTotal += gap.height;
	}

	const auto beginning = begin(_items);
	const auto ending = end(_items);
	auto from = TopToBottom
		? std::lower_bound(
			beginning,
			ending,
			visibleTop - collapseGapTotal,
			[this](auto &elem, int top) {
				return this->itemTop(elem) + elem->height() <= top;
			})
		: std::upper_bound(
			beginning,
			ending,
			visibleBottom,
			[this](int bottom, auto &elem) {
				return this->itemTop(elem) + elem->height() >= bottom;
			});
	auto wasEnd = (from == ending);
	if (wasEnd) {
		--from;
	}

	const auto gapCount = int(collapseGaps().size());
	auto nextGapIndex = 0;
	auto collapseShift = 0;
	if (TopToBottom) {
		const auto firstTop = itemTop(from->get());
		for (; nextGapIndex < gapCount; ++nextGapIndex) {
			if (firstTop < collapseGaps()[nextGapIndex].absY) break;
			collapseShift += collapseGaps()[nextGapIndex].height;
		}
	} else {
		collapseShift = collapseGapTotal;
		nextGapIndex = gapCount;
	}

	while (true) {
		auto view = from->get();
		auto logicalTop = itemTop(view);

		if (TopToBottom) {
			while (nextGapIndex < gapCount) {
				const auto &gap = collapseGaps()[nextGapIndex];
				if (logicalTop < gap.absY) break;
				collapseShift += gap.height;
				++nextGapIndex;
			}
		} else {
			while (nextGapIndex > 0) {
				const auto &gap = collapseGaps()[nextGapIndex - 1];
				if (logicalTop >= gap.absY) break;
				collapseShift -= gap.height;
				--nextGapIndex;
			}
		}

		auto itemtop = logicalTop + collapseShift;
		auto itembottom = itemtop + view->height();

		if (TopToBottom) {
			if (itembottom <= visibleTop) {
				if (++from == ending) {
					break;
				}
				continue;
			}
		} else {
			if (itemtop >= visibleBottom) {
				if (from == beginning) {
					break;
				}
				--from;
				continue;
			}
		}

		if (!method(view, itemtop, itembottom)) {
			return;
		}

		// Skip all the items that are below / above the visible area.
		if (TopToBottom) {
			if (itembottom >= visibleBottom) {
				return;
			}
		} else {
			if (itemtop <= visibleTop) {
				return;
			}
		}

		if (TopToBottom) {
			if (++from == ending) {
				break;
			}
		} else {
			if (from == beginning) {
				break;
			}
			--from;
		}
	}
}

template <typename Method>
void ListWidget::enumerateUserpics(Method method, int visibleTop, bool painting) {
	// Find and remember the top of an attached messages pack
	// -1 means we didn't find an attached to next message yet.
	int lowestAttachedItemTop = -1;

	auto userpicCallback = [&](not_null<Element*> view, int itemtop, int itembottom) {
		// Skip all service messages.
		if (view->data()->isService()) {
			return true;
		}
		const auto reveal = painting ? itemRevealState(view) : ItemRevealState();
		const auto shift = int(std::round(reveal.shift));
		itemtop += shift;
		itembottom += shift;

		if (view->bubbleless()) {
			return !view->hasPlainNameLine()
				|| method(
					view,
					view->plainUserpicGeometry().translated(0, itemtop));
		}

		if (lowestAttachedItemTop < 0 && view->isAttachedToNext()) {
			lowestAttachedItemTop = itemtop + view->marginTop();
		}

		// Call method on a userpic for all messages that have it and for those who are not showing it
		// because of their attachment to the next message if they are bottom-most visible.
		if (view->displayFromPhoto()
			|| (view->hasFromPhoto()
				&& view->isAttachedToNext()
				&& itembottom >= _visibleBottom)) {
			if (lowestAttachedItemTop < 0) {
				lowestAttachedItemTop = itemtop + view->marginTop();
			}
			// Attach userpic to the bottom of the visible area with the same margin as the last message.
			auto userpicMinBottomSkip = st::historyPaddingBottom + st::msgMargin.bottom();
			auto userpicBottom = std::min(
				itembottom - view->marginBottom(),
				_visibleBottom - userpicMinBottomSkip);

			// Do not let the userpic go above the attached messages pack top line.
			userpicBottom = std::max(
				userpicBottom,
				lowestAttachedItemTop + st::msgPhotoSize);

			// Call the template callback function that was passed
			// and return if it finished everything it needed.
			const auto userpicTop = (reveal.progress < 1.)
				? itembottom - view->marginBottom() - st::msgPhotoSize
				: userpicBottom - st::msgPhotoSize;
			const auto geometry = QRect(
				st::historyPhotoLeft,
				userpicTop,
				st::msgPhotoSize,
				st::msgPhotoSize);
			if (!method(view, geometry)) {
				return false;
			}
		}

		// Forget the found top of the pack, search for the next one from scratch.
		if (!view->isAttachedToNext()) {
			lowestAttachedItemTop = -1;
		}

		return true;
	};

	const auto clip = QRect(0, visibleTop, width(), _visibleBottom - visibleTop);
	const auto expanded = painting ? itemAnimationClip(clip) : clip;
	enumerateItems<EnumItemsDirection::TopToBottom>(
		userpicCallback, expanded.top(), expanded.bottom() + 1 - _visibleBottom);
}

template <typename Method>
void ListWidget::enumerateDates(Method method) {
	// Find and remember the bottom of an single-day messages pack
	// -1 means we didn't find a same-day with previous message yet.
	auto lowestInOneDayItemBottom = -1;

	auto dateCallback = [&](not_null<Element*> view, int itemtop, int itembottom) {
		const auto item = view->data();
		if (lowestInOneDayItemBottom < 0 && view->isInOneDayWithPrevious()) {
			lowestInOneDayItemBottom = itembottom - view->marginBottom();
		}

		// Call method on a date for all messages that have it and for those who are not showing it
		// because they are in a one day together with the previous message if they are top-most visible.
		if (view->displayDate() || (!item->isEmpty() && itemtop <= _visibleTop)) {
			if (lowestInOneDayItemBottom < 0) {
				lowestInOneDayItemBottom = itembottom - view->marginBottom();
			}
			const auto collapsed = Ui::CollapseDateShift(
				collapseGaps(),
				itemtop);

			// Attach date to the top of the visible area with the same margin as it has in service message.
			auto dateTop = std::max(itemtop - collapsed, _visibleTop)
				+ st::msgServiceMargin.top();

			// Do not let the date go below the single-day messages pack bottom line.
			auto dateHeight = st::msgServicePadding.bottom() + st::msgServiceFont->height + st::msgServicePadding.top();
			dateTop = std::min(
				dateTop,
				lowestInOneDayItemBottom - dateHeight);

			// Call the template callback function that was passed
			// and return if it finished everything it needed.
			if (!method(view, itemtop, dateTop)) {
				return false;
			}
		}

		// Forget the found bottom of the pack, search for the next one from scratch.
		if (!view->isInOneDayWithPrevious()) {
			lowestInOneDayItemBottom = -1;
		}

		return true;
	};

	enumerateItems<EnumItemsDirection::BottomToTop>(
		dateCallback, _visibleTop);
}

template <typename Method>
void ListWidget::enumerateForumThreadBars(Method method) {
	if (!_delegate->listShowForumThreadBars()) {
		return;
	}

	const auto skip = (_scrollDateOpacity.animating() || _scrollDateShown)
		? int(base::SafeRound(
			(_scrollDateOpacity.value(_scrollDateShown ? 1. : 0.)
				* (st::msgServicePadding.bottom()
					+ st::msgServiceFont->height
					+ st::msgServicePadding.top()
					+ st::msgServiceMargin.top()))))
		: 0;

	// Find and remember the bottom of an single-day messages pack
	// -1 means we didn't find a same-day with previous message yet.
	auto lowestInOneBunchItemBottom = -1;

	auto barCallback = [&](not_null<Element*> view, int itemtop, int itembottom) {
		const auto item = view->data();
		if (lowestInOneBunchItemBottom < 0 && view->isInOneBunchWithPrevious()) {
			lowestInOneBunchItemBottom = itembottom - view->marginBottom();
		}

		// Call method on a bar for all messages that have it and for those who are not showing it
		// because they are in a one day together with the previous message if they are top-most visible.
		if (view->displayForumThreadBar() || (!item->isEmpty() && itemtop <= _visibleTop)) {
			if (lowestInOneBunchItemBottom < 0) {
				lowestInOneBunchItemBottom = itembottom - view->marginBottom();
			}
			// Attach bar to the top of the visible area with the same margin as it has in service message.
			int barTop = std::max(
				itemtop + view->displayedDateHeight(),
				_visibleTop + skip)
				+ st::msgServiceMargin.top();

			// Do not let the bar go below the single-bar messages pack bottom line.
			int barHeight = st::msgServicePadding.bottom() + st::msgServiceFont->height + st::msgServicePadding.top();
			barTop = std::min(barTop, lowestInOneBunchItemBottom - barHeight);

			// Call the template callback function that was passed
			// and return if it finished everything it needed.
			if (!method(view, itemtop, barTop)) {
				return false;
			}
		}

		// Forget the found bottom of the pack, search for the next one from scratch.
		if (!view->isInOneBunchWithPrevious()) {
			lowestInOneBunchItemBottom = -1;
		}

		return true;
	};

	enumerateItems<EnumItemsDirection::BottomToTop>(
		barCallback, _visibleTop);
}

} // namespace HistoryView

/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/history_view_plain_run.h"

#include "history/history_item.h"
#include "history/view/history_view_bottom_info.h"
#include "history/view/history_view_element.h"

#include <cstdlib>

namespace HistoryView {
namespace {

constexpr auto kPlainRunBreakMinutes = 2;
constexpr auto kPlainRunLimitMinutes = 5;

} // namespace

PlainRun::PlainRun(bool enabled, not_null<const Element*> first)
: _enabled(enabled)
, _startMinute(enabled ? BottomInfoMinuteFromView(first) : 0)
, _lastMinute(_startMinute) {
}

void PlainRun::attach(not_null<Element*> previous, not_null<Element*> next) {
	auto attached = next->computeIsAttachToPrevious(previous);
	if (_enabled) {
		const auto out = next->hasOutLayout();
		const auto minute = BottomInfoMinuteFromView(next);
		const auto inTime = !next->data()->isPost()
			&& (std::abs(minute - _lastMinute) < kPlainRunBreakMinutes)
			&& (std::abs(minute - _startMinute) < kPlainRunLimitMinutes);
		attached = attached
			&& (previous->hasOutLayout() == out)
			&& (out || (inTime
				&& !previous->hasPlainReply()
				&& !next->hasPlainReply()));
		if (!attached) {
			_startMinute = minute;
		}
		_lastMinute = minute;
		_mayMove = attached || next->isAttachedToPrevious();
	}
	next->setAttachToPrevious(attached, previous);
	previous->setAttachToNext(attached, next);
}

} // namespace HistoryView

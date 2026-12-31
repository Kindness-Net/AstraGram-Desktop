/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

namespace HistoryView {

class Element;

class PlainRun final {
public:
	PlainRun(bool enabled, not_null<const Element*> first);

	void attach(not_null<Element*> previous, not_null<Element*> next);
	[[nodiscard]] bool mayMove() const {
		return _mayMove;
	}

private:
	const bool _enabled;
	int64 _startMinute = 0;
	int64 _lastMinute = 0;
	bool _mayMove = false;

};

} // namespace HistoryView

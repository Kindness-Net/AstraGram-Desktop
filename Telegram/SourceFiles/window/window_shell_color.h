/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "styles/palette.h"

#include <QtWidgets/QWidget>

namespace Window {

[[nodiscard]] inline QColor ShellBackgroundColor(
		[[maybe_unused]] const QWidget *widget) {
	return st::windowBg->c;
}

} // namespace Window

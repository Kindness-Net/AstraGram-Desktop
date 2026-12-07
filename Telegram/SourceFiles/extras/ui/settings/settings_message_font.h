#pragma once

#include "base/basic_types.h"

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Settings {

void buildMessageFontSize(
	Builder::SectionBuilder &builder,
	Fn<void(int)> preview);

} // namespace Settings

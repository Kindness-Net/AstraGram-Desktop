#pragma once

#include <QtCore/QtGlobal>

#ifdef Q_OS_WIN
namespace Settings {
namespace Builder {
class SectionBuilder;
} // namespace Builder

void buildFontRendering(Builder::SectionBuilder &builder);

} // namespace Settings
#endif // Q_OS_WIN

/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/const_string.h"

#define TDESKTOP_REQUESTED_ALPHA_VERSION (0ULL)

#ifdef TDESKTOP_ALLOW_CLOSED_ALPHA
#define TDESKTOP_ALPHA_VERSION TDESKTOP_REQUESTED_ALPHA_VERSION
#else // TDESKTOP_ALLOW_CLOSED_ALPHA
#define TDESKTOP_ALPHA_VERSION (0ULL)
#endif // TDESKTOP_ALLOW_CLOSED_ALPHA

// used in Updater.cpp and Setup.iss for Windows
constexpr auto AppId = "{53F49750-6209-4FBF-9CA8-7A333C87D666}"_cs;
constexpr auto AppNameOld = "AyuGram for Windows"_cs;
constexpr auto AppName = "AstraGram"_cs;
constexpr auto AppFile = "AstraGram"_cs;
constexpr auto AppAlphaVersion = TDESKTOP_ALPHA_VERSION;

// 版本数值在 core/version.cpp 定义，避免修改版本号触发大量源文件重编。
extern const int AppVersion;
extern const int AppUpdateVersion;
extern const int AppStorageReadVersion;
extern const char * const AppVersionStr;
extern const bool AppBetaVersion;

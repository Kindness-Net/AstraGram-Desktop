/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "core/version.h"

// 唯一包含配置期生成版本号的 C++ 单元，发版仅重编本文件。
#include "extras_app_version.h"

constinit const int AppVersion = EXTRAS_APP_VERSION;
constinit const int AppUpdateVersion = EXTRAS_APP_UPDATE_VERSION;
constinit const int AppStorageReadVersion = EXTRAS_APP_STORAGE_READ_VERSION;
constinit const char * const AppVersionStr = EXTRAS_APP_VERSION_STR;
constinit const bool AppBetaVersion = EXTRAS_APP_BETA_VERSION;

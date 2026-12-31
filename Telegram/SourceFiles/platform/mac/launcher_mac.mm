/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mac/launcher_mac.h"

#include "core/crash_reports.h"
#include "core/update_checker.h"
#include "base/base_file_utilities.h"
#include "base/platform/base_platform_file_utilities.h"
#include "base/platform/mac/base_utilities_mac.h"

#ifdef _DEBUG
#include "extras/debug/window_focus.h"
#endif

#include <Cocoa/Cocoa.h>
#include <CoreFoundation/CFURL.h>
#include <sys/sysctl.h>

namespace Platform {

Launcher::Launcher(int argc, char *argv[])
: Core::Launcher(argc, argv) {
}

void Launcher::initHook() {
	base::RegisterBundledResources(u"Telegram.rcc"_q);
}

bool Launcher::launchUpdater(UpdaterLaunch action) {
	if (cExeName().isEmpty()) {
		return false;
	}
	// 退出后的安装入口统一验证保留更新包，失败时重新启动现有版本。
	if (action == UpdaterLaunch::PerformUpdate
		&& Core::prepareReadyUpdate() != Core::ReadyUpdateInstall::Unpacked) {
		action = UpdaterLaunch::JustRelaunch;
	}
	@autoreleasepool {
		const auto relaunch = (action == UpdaterLaunch::JustRelaunch);
#ifdef OS_MAC_STORE
		const auto updaterDisabled = true;
#else
		const auto updaterDisabled = Core::UpdaterDisabled();
#endif
		const auto direct = relaunch && updaterDisabled;
		const auto target = direct
			? Core::Cli::RestartTarget::Application
			: Core::Cli::RestartTarget::MacUpdater;
		const auto args = [NSMutableArray array];
		for (const auto &argument : restartArguments(target, relaunch)) {
			[args addObject:Q2NSString(argument)];
		}
		if (direct) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
			auto options = NSWorkspaceLaunchAsync | NSWorkspaceLaunchNewInstance;
#ifdef _DEBUG
			if (ExtrasDebug::WindowFocus::noFocus()) {
				options |= NSWorkspaceLaunchWithoutActivation;
			}
#endif
			NSDictionary *conf = @{
				NSWorkspaceLaunchConfigurationArguments: args,
			};
			const auto launched = [[NSWorkspace sharedWorkspace]
				launchApplicationAtURL:[NSURL fileURLWithPath:Q2NSString(cExeDir() + cExeName())]
				options:options
				configuration:conf
				error:nullptr];
#pragma clang diagnostic pop
			return launched != nil;
		}
		NSString *path = @"";
		@try {
			path = [[NSBundle mainBundle] bundlePath];
			if (!path) {
				LOG(("Could not get bundle path."));
				return false;
			}
			path = [path stringByAppendingString:@"/Contents/Frameworks/Updater"];
			base::Platform::RemoveQuarantine(QFile::decodeName([path fileSystemRepresentation]));
			[args addObject:@"-workpath"];
			[args addObject:Q2NSString(cWorkingDir())];
			[args addObject:@"-procid"];
			[args addObject:[NSString stringWithFormat:@"%d",
				[[NSProcessInfo processInfo] processIdentifier]]];
			DEBUG_LOG(("Application Info: executing %1").arg(NS2QString(path)));
			Logs::closeMain();
			CrashReports::Finish();
			if (![NSTask launchedTaskWithLaunchPath:path arguments:args]) {
				DEBUG_LOG(("Task not launched: %1").arg(NS2QString(path)));
				return false;
			}
		}
		@catch (NSException *exception) {
			LOG(("Exception caught while executing %1").arg(NS2QString(path)));
			return false;
		}
	}
	return true;
}

} // namespace Platform

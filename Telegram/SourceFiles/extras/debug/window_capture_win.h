#pragma once

#if defined _DEBUG && defined Q_OS_WIN

#include <QtCore/QString>
#include <QtGui/QImage>
#include <Windows.h>

#include <optional>

namespace ExtrasDebug::WindowCapture {

// 虚拟桌面物理像素边界，分别记录窗口外框与 DWM 扩展外框。
struct Bounds {
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;

	bool operator==(const Bounds &) const = default;
};

// 单次 WGC 新会话取得的系统合成帧，保留材质、边框与透明边缘。
struct CapturedWindow {
	QImage image;
	double capturedAt = 0.;
	int64 systemRelativeTime100ns = 0;
	Bounds nativeBounds;
	Bounds frameBounds;
	bool cursorCaptureEnabled = true;
	bool captureExcluded = false;
};

struct CaptureOutcome {
	std::optional<CapturedWindow> frame;
	QString error;
};

[[nodiscard]] bool isSupported();
[[nodiscard]] QString validateWindow(HWND hwnd);
// 须在后台线程调用，独立初始化 MTA 并等待新的系统合成帧。
[[nodiscard]] CaptureOutcome captureWindow(HWND hwnd);

} // namespace ExtrasDebug::WindowCapture

#endif // _DEBUG && Q_OS_WIN

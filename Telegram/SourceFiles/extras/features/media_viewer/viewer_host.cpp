#include "extras/features/media_viewer/viewer_host.h"

#include "ui/effects/layer_backdrop.h"

#include "base/event_filter.h"
#include "base/debug_log.h"
#include "base/platform/base_platform_info.h"
#include "extras/extras_settings.h"
#include "extras/features/window_material/platform/window_material_platform.h"
#include "extras/features/streamer_mode/streamer_mode.h"
#include "ui/image/image_prepare.h"
#include "ui/layers/layer_widget.h"
#include "ui/rp_widget.h"
#include "ui/widgets/rp_window.h"
#include "ui/platform/ui_platform_window_title.h"
#include "ui/ui_utility.h"
#include "styles/style_basic.h"

#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QCoreApplication>
#include <QtGui/QBackingStore>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>

#include <cmath>
#include <cstring>
#include <utility>

#ifdef Q_OS_WIN
#include <Windows.h>
#include <dwmapi.h>
#endif

namespace ExtrasFeatures::MediaViewer {
namespace {

void startWindowMove(QWidget *window) {
	if (!window) {
		return;
	}
	if (const auto handle = window->windowHandle()) {
		handle->startSystemMove();
	}
}

// 先缩小再模糊，等效于大半径模糊，放大回原尺寸时顺带柔化。
constexpr auto kBackdropDownscale = 8;
constexpr auto kBackdropBlurRadius = 3;

#ifdef Q_OS_WIN
constexpr auto kNonRudeWindowProp = L"NonRudeHWND";

void refreshFullScreenTaskbar(HWND handle) {
	if (!handle
		|| !IsWindowVisible(handle)
		|| GetForegroundWindow() != handle) {
		return;
	}
	auto cloaked = DWORD();
	if (SUCCEEDED(DwmGetWindowAttribute(
			handle,
			DWMWA_CLOAKED,
			&cloaked,
			sizeof(cloaked)))
		&& cloaked) {
		return;
	}
	// 1 像素往返位置变化触发 Shell 重新评估全屏任务栏，避免隐藏再显示造成闪帧。
	auto rect = RECT();
	if (!GetWindowRect(handle, &rect)) {
		return;
	}
	constexpr auto kFlags = SWP_NOSIZE
		| SWP_NOZORDER
		| SWP_NOACTIVATE
		| SWP_NOOWNERZORDER;
	SetWindowPos(handle, nullptr, rect.left + 1, rect.top, 0, 0, kFlags);
	SetWindowPos(handle, nullptr, rect.left, rect.top, 0, 0, kFlags);
}

// 保留查看器的全屏合成余量，窗口内时同步跟随宿主移动，激活期间宿主保持激活外观。
class ViewerWindowFilter final : public QAbstractNativeEventFilter {
public:
	ViewerWindowFilter(
		not_null<QWidget*> viewer,
		not_null<QWidget*> host,
		Fn<bool()> fullScreenMode,
		Fn<void()> syncHost,
		Fn<void()> activated)
	: _viewer(viewer)
	, _host(host.get())
	, _fullScreenMode(std::move(fullScreenMode))
	, _syncHost(std::move(syncHost))
	, _activated(std::move(activated)) {
	}

	bool nativeEventFilter(
			const QByteArray &eventType,
			void *message,
			native_event_filter_result *result) override {
		if (eventType != "windows_generic_MSG" || !_host) {
			return false;
		}
		const auto msg = static_cast<MSG*>(message);
		const auto host = reinterpret_cast<HWND>(_host->internalWinId());
		if (host && msg->hwnd == host) {
			if ((msg->message == WM_WINDOWPOSCHANGED
					|| msg->message == WM_EXITSIZEMOVE)
				&& !_fullScreenMode()
				&& _viewer->isVisible()) {
				_syncHost();
			}
			return false;
		}
		const auto viewer = reinterpret_cast<HWND>(_viewer->internalWinId());
		if (!viewer || msg->hwnd != viewer) {
			return false;
		}
		if (msg->message == WM_WINDOWPOSCHANGING) {
			if (_fullScreenMode()) {
				preserveFullScreenBorder(
					reinterpret_cast<WINDOWPOS*>(msg->lParam));
			}
			return false;
		}
		if (msg->message == WM_NCACTIVATE) {
			if (msg->wParam && host) {
				SendMessage(host, WM_NCACTIVATE, TRUE, 0);
				if (_activated) {
					_activated();
				}
			}
		} else if (msg->message == WM_ACTIVATE
			&& LOWORD(msg->wParam) == WA_INACTIVE
			&& host
			&& reinterpret_cast<HWND>(msg->lParam) != host) {
			// 激活转给宿主时由系统重新激活宿主，转给其他窗口时宿主随查看器失活。
			SendMessage(host, WM_NCACTIVATE, FALSE, 0);
		}
		return false;
	}

private:
	void preserveFullScreenBorder(not_null<WINDOWPOS*> position) const {
		if (position->flags & SWP_NOSIZE) {
			return;
		}
		auto rect = RECT{
			position->x,
			position->y,
			position->x + position->cx,
			position->y + position->cy,
		};
		if (position->flags & SWP_NOMOVE) {
			if (!GetWindowRect(position->hwnd, &rect)) {
				return;
			}
			rect.right = rect.left + position->cx;
			rect.bottom = rect.top + position->cy;
		}
		auto info = MONITORINFO{ .cbSize = sizeof(MONITORINFO) };
		const auto monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTONULL);
		if (!GetMonitorInfo(monitor, &info) || !EqualRect(&rect, &info.rcMonitor)) {
			return;
		}
		// 系统重排窗口也须保留 Qt 的 1 像素余量，避免 OpenGL 窗口占用整屏输出。
		++position->cx;
#ifdef _DEBUG
		LOG(("MediaViewer: Preserved fullscreen border at %1,%2 %3x%4.")
			.arg(rect.left).arg(rect.top).arg(position->cx).arg(position->cy));
#endif
	}

	const not_null<QWidget*> _viewer;
	const QPointer<QWidget> _host;
	Fn<bool()> _fullScreenMode;
	Fn<void()> _syncHost;
	Fn<void()> _activated;

};
#endif // Q_OS_WIN

QImage grabHostDownscaled(not_null<QWidget*> widget, QSize target) {
	auto downscaled = QImage();
	// 优先直接采样主窗口现有后备缓冲，跳过整棵控件树重绘与 CPU 放大。
	if (const auto backing = widget->backingStore()) {
		if (const auto device = backing->paintDevice();
			device && device->devType() == QInternal::Image) {
			const auto surface = static_cast<const QImage*>(device);
			const auto ratio = surface->devicePixelRatio();
			const auto expected = QSize(
				int(std::lround(widget->width() * ratio)),
				int(std::lround(widget->height() * ratio)));
			if (!surface->isNull()
				&& expected.width() > 0
				&& expected.height() > 0
				&& surface->width() >= expected.width()
				&& surface->height() >= expected.height()) {
				const auto view = (surface->size() == expected)
					? *surface
					: QImage(
						surface->constBits(),
						expected.width(),
						expected.height(),
						surface->bytesPerLine(),
						surface->format());
				downscaled = view.scaled(
					target,
					Qt::IgnoreAspectRatio,
					Qt::SmoothTransformation);
			}
		}
	}
	if (downscaled.isNull()) {
		const auto full = Ui::GrabWidgetToImage(widget, QRect(), Qt::transparent);
		downscaled = full.scaled(
			target,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
	}
	if (downscaled.format() != QImage::Format_ARGB32_Premultiplied) {
		downscaled = std::move(downscaled).convertToFormat(
			QImage::Format_ARGB32_Premultiplied);
	}
	{
		auto p = QPainter(&downscaled);
		p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
		p.fillRect(downscaled.rect(), st::windowBg);
	}
	return downscaled;
}

QImage grabBackdropFast(not_null<QWidget*> widget) {
	const auto target = QSize(
		std::max(1, widget->width() / kBackdropDownscale),
		std::max(1, widget->height() / kBackdropDownscale));
	auto downscaled = grabHostDownscaled(widget, target);
	downscaled = Images::BlurLargeImage(
		std::move(downscaled),
		kBackdropBlurRadius);
	QPainter(&downscaled).fillRect(downscaled.rect(), backdropTint());
	downscaled.setDevicePixelRatio(1.);
	return downscaled;
}

} // namespace

QColor backdropTint() {
	return QColor(10, 12, 16, 189);
}

QImage grabOpaque(not_null<QWidget*> widget, QRect rect) {
	// 开启材质时绘制会把底色清成透明，只能渲染完再垫到下层。
	auto image = Ui::GrabWidgetToImage(widget, rect, Qt::transparent);
	auto p = QPainter(&image);
	p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
	p.fillRect(image.rect(), st::windowBg);
	p.end();
	return image;
}

QImage grabUnderLayer(not_null<Ui::LayerWidget*> layer) {
	auto image = Ui::CaptureUnderLayer(layer);
	if (image.isNull()) {
		return image;
	}
	auto p = QPainter(&image);
	p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
	p.fillRect(QRect(QPoint(), image.size() / image.devicePixelRatio()), st::windowBg);
	p.end();
	return image;
}

QImage prepareBackdrop(const QImage &image) {
	const auto size = image.size();
	auto downscaled = image.scaled(
		size / kBackdropDownscale,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	downscaled = Images::BlurLargeImage(std::move(downscaled), kBackdropBlurRadius);
	auto result = downscaled.scaled(
		size,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	QPainter(&result).fillRect(result.rect(), backdropTint());
	result.setDevicePixelRatio(image.devicePixelRatio());
	return result;
}

bool inWindowEnabled() {
	return Platform::IsWindows()
		&& ExtrasSettings::getInstance().mediaViewerInWindow();
}

ViewerHost::ViewerHost(
	not_null<QWidget*> viewer,
	not_null<QWidget*> host,
	Fn<void()> geometryChanged,
	Fn<void()> hostHidden)
: _viewer(viewer)
, _host(host.get()) {
	viewer->createWinId();
	host->createWinId();
	// 只在显示时生效，所以必须在查看器显示前设置。
	viewer->windowHandle()->setTransientParent(host->windowHandle());
	updateCorners();
#ifdef Q_OS_WIN
	// 窗口内显示时虽占用全屏原生窗口，但不应触发任务栏全屏避让。
	SetProp(
		reinterpret_cast<HWND>(viewer->winId()),
		kNonRudeWindowProp,
		HANDLE(1));
	// 首次显示前建立常驻 DWM 透明玻璃框架，全屏开关不再切换 WS_EX_LAYERED。
	_backdropBackend = WindowMaterial::Platform::create(_viewer);
	_backdropBackend->keepTransparentSurface(true);
	_windowFilter = std::make_unique<ViewerWindowFilter>(
		viewer,
		host,
		[=] { return _fullScreenMode; },
		[=] { syncToHostWindow(); },
		[=] { refreshFullScreenBackdrop(); });
	QCoreApplication::instance()->installNativeEventFilter(
		_windowFilter.get());
#endif // Q_OS_WIN

	_filter.reset(base::install_event_filter(host, [=](not_null<QEvent*> e) {
		switch (e->type()) {
		case QEvent::Move:
			if (_host && _host->screen() != _viewer->screen()) {
				updateCorners();
			}
			geometryChanged();
			break;
		case QEvent::Resize:
		case QEvent::WindowStateChange:
			updateCorners();
			geometryChanged();
			break;
		case QEvent::Hide:
			// 最小化也会收到 Hide，此时系统会连同查看器一起隐藏。
			if (_host && _host->isHidden()) {
				hostHidden();
			}
			break;
		default:
			break;
		}
		return base::EventFilterResult::Continue;
	}).get());
	ExtrasSettings::getInstance().windowMaterialChanges() | rpl::on_next([=] {
		if (_fullScreenBackdrop) {
			setFullScreenBackdrop(true);
			Ui::ForceFullRepaint(_viewer);
		}
	}, _materialLifetime);
}

ViewerHost::~ViewerHost() {
	if (_backdropBackend) {
		_backdropBackend->release();
	}
	_nativeBackdrop = false;
	_fullScreenBackdrop = false;
#ifdef Q_OS_WIN
	clearWindowMask();
	if (const auto id = _viewer->internalWinId()) {
		RemoveProp(reinterpret_cast<HWND>(id), kNonRudeWindowProp);
	}
#endif // Q_OS_WIN
	if (const auto handle = _viewer->windowHandle()) {
		handle->setTransientParent(nullptr);
	}
}

QRect ViewerHost::geometry() const {
	return _host ? _host->geometry() : QRect();
}

QScreen *ViewerHost::screen() const {
	return _host ? _host->screen() : nullptr;
}

float64 ViewerHost::cornerRadius() const {
	return _cornerRadius;
}

QMarginsF ViewerHost::cornerMargins() const {
	return _cornerMargins;
}

void ViewerHost::updateCorners() {
	_cornerRadius = 0.;
	_cornerMargins = QMarginsF();
#ifdef Q_OS_WIN
	const auto squared = Qt::WindowMaximized | Qt::WindowFullScreen;
	if (!_host
		|| !Platform::IsWindows11OrGreater()
		|| (_host->windowState() & squared)) {
		return;
	}
	const auto handle = reinterpret_cast<HWND>(_host->winId());
	auto frame = RECT();
	auto border = UINT();
	auto client = RECT();
	auto origin = POINT();
	if (FAILED(DwmGetWindowAttribute(handle, DWMWA_EXTENDED_FRAME_BOUNDS,
			&frame, sizeof(frame)))
		|| FAILED(DwmGetWindowAttribute(
			handle,
			DWMWA_VISIBLE_FRAME_BORDER_THICKNESS,
			&border,
			sizeof(border)))
		|| !GetClientRect(handle, &client)
		|| !ClientToScreen(handle, &origin)) {
		return;
	}
	// 系统圆角围绕可见外框，边框画在外框内侧；沿边框内沿裁切才不会盖住边框。
	const auto ratio = _host->devicePixelRatioF();
	static const auto dpiForWindow = reinterpret_cast<UINT (WINAPI *)(HWND)>(
		GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
	Expects(dpiForWindow != nullptr);
	const auto inner = int(border);
	_cornerMargins = QMarginsF(
		(origin.x - frame.left - inner) / ratio,
		(origin.y - frame.top - inner) / ratio,
		(frame.right - origin.x - client.right - inner) / ratio,
		(frame.bottom - origin.y - client.bottom - inner) / ratio);
	_cornerRadius = (8. * dpiForWindow(handle) / 96. - inner) / ratio;
#endif
}

QImage ViewerHost::grabBackdrop() const {
	if (!_host) {
		return {};
	}
	return grabBackdropFast(_host);
}

QImage ViewerHost::grabFullScreenBackdrop() const {
	if (!_host) {
		return {};
	}
	const auto targetScreen = screen();
	if (!targetScreen) {
		return {};
	}
	const auto screenGeo = targetScreen->geometry();
	if (screenGeo.isEmpty()) {
		return {};
	}
	const auto grabbed = targetScreen->grabWindow(
		0,
		0,
		0,
		screenGeo.width(),
		screenGeo.height()).toImage();
	if (grabbed.isNull()) {
		return {};
	}
	const auto target = QSize(
		std::max(1, screenGeo.width() / kBackdropDownscale),
		std::max(1, screenGeo.height() / kBackdropDownscale));
	auto downscaled = grabbed.scaled(
		target,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	if (downscaled.format() != QImage::Format_ARGB32_Premultiplied) {
		downscaled = std::move(downscaled).convertToFormat(
			QImage::Format_ARGB32_Premultiplied);
	}
	// 屏幕截图中宿主区域被查看器盖住，先替换为宿主原图再整体模糊，消除边界接缝。
	const auto hostGeo = _host->geometry().translated(-screenGeo.topLeft());
	const auto scaleX = double(target.width()) / screenGeo.width();
	const auto scaleY = double(target.height()) / screenGeo.height();
	const auto hostTarget = QRect(
		int(std::lround(hostGeo.x() * scaleX)),
		int(std::lround(hostGeo.y() * scaleY)),
		std::max(1, int(std::lround(hostGeo.width() * scaleX))),
		std::max(1, int(std::lround(hostGeo.height() * scaleY))));
	if (const auto hostRaw = grabHostDownscaled(_host, hostTarget.size());
		!hostRaw.isNull()) {
		auto p = QPainter(&downscaled);
		p.setCompositionMode(QPainter::CompositionMode_Source);
		p.drawImage(hostTarget, hostRaw);
	}
	downscaled = Images::BlurLargeImage(
		std::move(downscaled),
		kBackdropBlurRadius);
	QPainter(&downscaled).fillRect(downscaled.rect(), backdropTint());
	downscaled.setDevicePixelRatio(1.);
	return downscaled;
}

void ViewerHost::setFullScreenBackdrop(bool enabled) {
	_fullScreenBackdrop = enabled;
	const auto configured = ExtrasSettings::getInstance().windowMaterial();
	// 窗口内查看器本身带磨砂背景，展开全屏时未开启全局材质也沿用亚克力模糊。
	const auto mode = !enabled
		? ::WindowMaterial::Off
		: (configured == ::WindowMaterial::Off)
		? ::WindowMaterial::Acrylic
		: configured;
	if (mode == ::WindowMaterial::Off) {
		if (_backdropBackend) {
			[[maybe_unused]] const auto applied = _backdropBackend->apply(
				::WindowMaterial::Off,
				true);
		}
		_nativeBackdrop = false;
		_viewer->setProperty("ExtrasWindowMaterialEffectiveMode", int(mode));
		_viewer->setProperty("ExtrasWindowMaterialActive", false);
		return;
	}
	if (!_backdropBackend) {
		_backdropBackend = WindowMaterial::Platform::create(_viewer);
		_backdropBackend->keepTransparentSurface(true);
	}
	_nativeBackdrop = _backdropBackend->apply(mode, true);
	if (!_nativeBackdrop) {
		[[maybe_unused]] const auto applied = _backdropBackend->apply(
			::WindowMaterial::Off,
			true);
	}
	_viewer->setProperty("ExtrasWindowMaterialEffectiveMode", int(
		_nativeBackdrop ? mode : ::WindowMaterial::Off));
	_viewer->setProperty("ExtrasWindowMaterialActive", _nativeBackdrop);
	if (_nativeBackdrop) {
		refreshFullScreenBackdrop();
	}
}

void ViewerHost::refreshFullScreenBackdrop() {
	if (!_nativeBackdrop || !_backdropBackend || _refreshingBackdrop) {
		return;
	}
	_refreshingBackdrop = true;
	_backdropBackend->activatePopupBackdrop();
	_refreshingBackdrop = false;
}

void ViewerHost::setFullScreenState(bool fullscreen, bool refreshNow) {
	const auto changed = (_fullScreenTaskbar != fullscreen);
	if (!changed && (!refreshNow || !_taskbarSyncPending)) {
		return;
	}
	_fullScreenTaskbar = fullscreen;
#ifdef Q_OS_WIN
	const auto id = _viewer->internalWinId();
	if (!id) {
		return;
	}
	const auto handle = reinterpret_cast<HWND>(id);
	if (changed) {
		if (fullscreen) {
			RemoveProp(handle, kNonRudeWindowProp);
		} else {
			SetProp(handle, kNonRudeWindowProp, HANDLE(1));
		}
		_taskbarSyncPending = true;
	}
	if (refreshNow && _taskbarSyncPending) {
		_taskbarSyncPending = false;
		refreshFullScreenTaskbar(handle);
	}
#endif // Q_OS_WIN
}

void ViewerHost::setFullScreenMode(bool fullscreen) {
	_fullScreenMode = fullscreen;
}

bool ViewerHost::fullScreenMode() const {
#ifdef Q_OS_WIN
	return _fullScreenMode;
#else // Q_OS_WIN
	return true;
#endif // Q_OS_WIN
}

bool ViewerHost::nativeBackdrop() const {
	return _nativeBackdrop;
}

#ifdef Q_OS_WIN
ViewerHost::ResizeBridge::ResizeBridge(
	not_null<QWidget*> viewer,
	not_null<QWidget*> host,
	const QImage &snapshot) {
	const auto viewerHandle = reinterpret_cast<HWND>(viewer->internalWinId());
	const auto hostHandle = reinterpret_cast<HWND>(host->internalWinId());
	if (!viewerHandle || !hostHandle || snapshot.isNull() || IsIconic(hostHandle)) {
		return;
	}
	auto hostClient = RECT();
	auto hostOrigin = POINT();
	if (!GetClientRect(hostHandle, &hostClient)
		|| !ClientToScreen(hostHandle, &hostOrigin)
		|| hostClient.right <= 0
		|| hostClient.bottom <= 0) {
		return;
	}
	const auto width = int(hostClient.right);
	const auto height = int(hostClient.bottom);
	auto image = (snapshot.format() == QImage::Format_ARGB32_Premultiplied)
		? snapshot
		: snapshot.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	if (image.width() != width || image.height() != height) {
		image = image.scaled(
			width,
			height,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
	}
	const auto bridge = CreateWindowExW(
		WS_EX_LAYERED
			| WS_EX_TOOLWINDOW
			| WS_EX_NOACTIVATE
			| WS_EX_TRANSPARENT,
		L"STATIC",
		nullptr,
		WS_POPUP,
		hostOrigin.x,
		hostOrigin.y,
		width,
		height,
		hostHandle,
		nullptr,
		GetModuleHandleW(nullptr),
		nullptr);
	if (!bridge) {
		return;
	}
	const auto screenDc = GetDC(nullptr);
	const auto memDc = screenDc ? CreateCompatibleDC(screenDc) : nullptr;
	auto info = BITMAPINFO{};
	info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	info.bmiHeader.biWidth = width;
	info.bmiHeader.biHeight = -height;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	const auto dib = memDc
		? CreateDIBSection(memDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0)
		: nullptr;
	auto updated = false;
	if (dib && bits) {
		const auto dstStride = size_t(width) * 4;
		auto *dst = static_cast<uchar*>(bits);
		for (auto y = 0; y != height; ++y) {
			std::memcpy(
				dst + size_t(y) * dstStride,
				image.constScanLine(y),
				dstStride);
		}
		const auto oldBitmap = SelectObject(memDc, dib);
		auto dstPos = POINT{ hostOrigin.x, hostOrigin.y };
		auto dstSize = SIZE{ width, height };
		auto srcPos = POINT{ 0, 0 };
		auto blend = BLENDFUNCTION{
			.BlendOp = AC_SRC_OVER,
			.BlendFlags = 0,
			.SourceConstantAlpha = 255,
			.AlphaFormat = AC_SRC_ALPHA,
		};
		updated = UpdateLayeredWindow(
			bridge,
			screenDc,
			&dstPos,
			&dstSize,
			memDc,
			&srcPos,
			0,
			&blend,
			ULW_ALPHA) != FALSE;
		SelectObject(memDc, oldBitmap);
	}
	if (dib) {
		DeleteObject(dib);
	}
	if (memDc) {
		DeleteDC(memDc);
	}
	if (screenDc) {
		ReleaseDC(nullptr, screenDc);
	}
	if (!updated) {
		DestroyWindow(bridge);
		return;
	}
	const auto prev = GetWindow(viewerHandle, GW_HWNDPREV);
	SetWindowPos(
		bridge,
		prev ? prev : HWND_TOP,
		hostOrigin.x,
		hostOrigin.y,
		width,
		height,
		SWP_NOACTIVATE | SWP_SHOWWINDOW);
	// 等桥接层确认上屏后再隐藏查看器，避免原位闪出宿主画面。
	DwmFlush();
	auto cloak = BOOL(TRUE);
	if (SUCCEEDED(DwmSetWindowAttribute(
			viewerHandle,
			DWMWA_CLOAK,
			&cloak,
			sizeof(cloak)))) {
		_cloaked = true;
	}
	_viewerHandle = viewerHandle;
	_bridgeHandle = bridge;
}

ViewerHost::ResizeBridge::ResizeBridge(ResizeBridge &&other) noexcept
: _viewerHandle(std::exchange(other._viewerHandle, nullptr))
, _bridgeHandle(std::exchange(other._bridgeHandle, nullptr))
, _cloaked(std::exchange(other._cloaked, false)) {
}

ViewerHost::ResizeBridge &ViewerHost::ResizeBridge::operator=(
		ResizeBridge &&other) noexcept {
	if (this != &other) {
		finish();
		_viewerHandle = std::exchange(other._viewerHandle, nullptr);
		_bridgeHandle = std::exchange(other._bridgeHandle, nullptr);
		_cloaked = std::exchange(other._cloaked, false);
	}
	return *this;
}

ViewerHost::ResizeBridge::~ResizeBridge() {
	finish();
}

void ViewerHost::ResizeBridge::finish() {
	if (!_viewerHandle && !_bridgeHandle) {
		return;
	}
	const auto viewer = reinterpret_cast<HWND>(
		std::exchange(_viewerHandle, nullptr));
	const auto bridge = reinterpret_cast<HWND>(
		std::exchange(_bridgeHandle, nullptr));
	const auto cloaked = std::exchange(_cloaked, false);
	if (cloaked && viewer) {
		// 等新尺寸交换链完成 GPU 渲染并被 DWM 采纳后再显现，避免旧交换链错位闪烁。
		DwmFlush();
		DwmFlush();
		auto uncloak = BOOL(FALSE);
		DwmSetWindowAttribute(
			viewer,
			DWMWA_CLOAK,
			&uncloak,
			sizeof(uncloak));
		if (bridge) {
			// 等查看器解除隐藏并合成上屏后再销毁桥接层，避免瞬间漏出宿主画面。
			DwmFlush();
		}
	}
	if (bridge) {
		DestroyWindow(bridge);
	}
}

ViewerHost::ResizeBridge ViewerHost::createResizeBridge(
		const QImage &snapshot) const {
	if (!_host) {
		return {};
	}
	return ResizeBridge(_viewer, _host, snapshot);
}

bool ViewerHost::syncToHostWindow() const {
	if (!_host || _fullScreenMode) {
		return false;
	}
	const auto hostHandle = reinterpret_cast<HWND>(_host->internalWinId());
	const auto viewerHandle = reinterpret_cast<HWND>(_viewer->internalWinId());
	if (!hostHandle || !viewerHandle || IsIconic(hostHandle)) {
		return false;
	}
	auto hostClient = RECT();
	auto hostOrigin = POINT();
	auto viewerRect = RECT();
	if (!GetClientRect(hostHandle, &hostClient)
		|| !ClientToScreen(hostHandle, &hostOrigin)
		|| hostClient.right <= 0
		|| hostClient.bottom <= 0
		|| !GetWindowRect(viewerHandle, &viewerRect)) {
		return false;
	}
	const auto width = int(hostClient.right);
	const auto height = int(hostClient.bottom);
	const auto viewerWidth = int(viewerRect.right - viewerRect.left);
	const auto viewerHeight = int(viewerRect.bottom - viewerRect.top);
	if (int(viewerRect.left) == int(hostOrigin.x)
		&& int(viewerRect.top) == int(hostOrigin.y)
		&& viewerWidth == width
		&& viewerHeight == height) {
		return false;
	}
	auto flags = UINT(
		SWP_NOZORDER
		| SWP_NOACTIVATE
		| SWP_NOOWNERZORDER);
	if (viewerWidth == width && viewerHeight == height) {
		flags |= SWP_NOSIZE;
	} else {
		// 尺寸变化时丢弃旧位图，避免缩放瞬间把旧画面错位贴到新尺寸左上角。
		flags |= SWP_NOCOPYBITS;
	}
	const auto moved = SetWindowPos(
		viewerHandle,
		nullptr,
		int(hostOrigin.x),
		int(hostOrigin.y),
		width,
		height,
		flags) != FALSE;
	if (moved) {
		_taskbarSyncPending = false;
	}
	return moved;
}

bool ViewerHost::expandToScreen() const {
	if (!_host || !_fullScreenMode) {
		return false;
	}
	const auto hostHandle = reinterpret_cast<HWND>(_host->internalWinId());
	const auto viewerHandle = reinterpret_cast<HWND>(_viewer->internalWinId());
	if (!hostHandle || !viewerHandle) {
		return false;
	}
	const auto monitor = MonitorFromWindow(hostHandle, MONITOR_DEFAULTTONEAREST);
	auto info = MONITORINFO{ .cbSize = sizeof(MONITORINFO) };
	auto viewerRect = RECT();
	if (!monitor
		|| !GetMonitorInfo(monitor, &info)
		|| !GetWindowRect(viewerHandle, &viewerRect)) {
		return false;
	}
	const auto left = int(info.rcMonitor.left);
	const auto top = int(info.rcMonitor.top);
	// 保留 1 像素合成余量，与 preserveFullScreenBorder 一致。
	const auto width = int(info.rcMonitor.right - info.rcMonitor.left) + 1;
	const auto height = int(info.rcMonitor.bottom - info.rcMonitor.top);
	if (int(viewerRect.left) == left
		&& int(viewerRect.top) == top
		&& int(viewerRect.right - viewerRect.left) == width
		&& int(viewerRect.bottom - viewerRect.top) == height) {
		return true;
	}
	constexpr auto kFlags = UINT(
		SWP_NOZORDER
		| SWP_NOACTIVATE
		| SWP_NOOWNERZORDER
		| SWP_NOCOPYBITS);
	const auto expanded = SetWindowPos(
		viewerHandle,
		nullptr,
		left,
		top,
		width,
		height,
		kFlags) != FALSE;
	if (expanded) {
		_taskbarSyncPending = false;
	}
	return expanded;
}

void ViewerHost::clearWindowMask() const {
	const auto viewerHandle = reinterpret_cast<HWND>(_viewer->internalWinId());
	if (!viewerHandle) {
		return;
	}
	const auto current = CreateRectRgn(0, 0, 0, 0);
	const auto type = GetWindowRgn(viewerHandle, current);
	DeleteObject(current);
	if (type != ERROR) {
		SetWindowRgn(viewerHandle, nullptr, TRUE);
	}
}
#endif // Q_OS_WIN

bool ViewerHost::hosts(not_null<QWidget*> window) const {
	return _host == window.get();
}

void ViewerHost::minimizeHost() const {
	if (_host) {
		_host->setWindowState(_host->windowState() | Qt::WindowMinimized);
	}
}

void ViewerHost::startMove() const {
	startWindowMove(_host);
}

EmbeddedViewerHost::EmbeddedViewerHost(
		not_null<QWidget*> viewer,
		not_null<Ui::RpWidget*> host,
		Fn<void()> geometryChanged,
		Fn<void()> hostHidden,
		Fn<void()> hostDestroyed)
: _viewer(viewer)
, _host(host.get())
, _window(dynamic_cast<Ui::RpWindow*>(host->window()))
, _originalParent(viewer->parentWidget())
, _previousFocus(QApplication::focusWidget())
, _previousScreenshotProtected(
	host->window()->property("ExtrasContentScreenshotProtected").toBool()) {
	Expects(_window != nullptr);
	viewer->setObjectName(u"iv.mediaViewer"_q);
	// 媒体覆盖整个文章窗口，标题栏也进入遮罩范围。
	viewer->setParent(_window);
	viewer->setGeometry(_window->rect());
	_window->hitTestRequests() | rpl::on_next([=](
			not_null<Ui::Platform::HitTestRequest*> request) {
		if (_viewer->isVisible()) {
			request->result = Ui::Platform::HitTestResult::Client;
		}
	}, _lifetime);
	_filter.reset(base::install_event_filter(
		viewer,
		_window,
		[=](not_null<QEvent*> event) {
			if (event->type() == QEvent::Resize) {
				geometryChanged();
			} else if (event->type() == QEvent::Hide) {
				hostHidden();
			}
			return base::EventFilterResult::Continue;
		}).get());
	host->lifetime().add([weak = base::make_weak(this), hostDestroyed] {
		const auto strong = weak.get();
		if (!strong) {
			return;
		}
		// 界面控件的生命周期先于 QWidget 析构结束，此时子控件仍完整。
		strong->_hostClosing = true;
		strong->_viewer->hide();
		strong->_viewer->setParent(strong->_originalParent);
		hostDestroyed();
	});
}

EmbeddedViewerHost::~EmbeddedViewerHost() {
	_viewer->hide();
	_viewer->setParent(_originalParent);
	_viewer->setObjectName(QString());
	restoreScreenshotProtection();
}

void EmbeddedViewerHost::restoreScreenshotProtection() const {
	if (_host && !_hostClosing) {
		_host->window()->setProperty(
			"ExtrasContentScreenshotProtected",
			_previousScreenshotProtected);
		StreamerMode::refreshWidgetWindow(_host);
	}
}

QRect EmbeddedViewerHost::geometry() const {
	return _window ? _window->rect() : QRect();
}

QImage EmbeddedViewerHost::grabBackdrop() const {
	Expects(_window != nullptr);
	const auto shown = !_viewer->isHidden();
	const auto focused = shown && Ui::InFocusChain(_viewer);
	if (shown) _viewer->hide();
	auto result = grabBackdropFast(_window);
	if (shown) {
		_viewer->show();
		_viewer->raise();
		if (focused) _viewer->setFocus();
	}
	return result;
}

bool EmbeddedViewerHost::hosts(not_null<QWidget*> window) const {
	return _host && _host->window() == window.get();
}

void EmbeddedViewerHost::activate() const {
	if (_host) {
		_viewer->raise();
		_host->window()->activateWindow();
	}
}

void EmbeddedViewerHost::minimizeHost() const {
	if (_host) {
		const auto window = _host->window();
		window->setWindowState(window->windowState() | Qt::WindowMinimized);
	}
}

void EmbeddedViewerHost::startMove() const {
	startWindowMove(_window);
}

void EmbeddedViewerHost::restoreFocus() const {
	restoreScreenshotProtection();
	if (!_hostClosing && _previousFocus && _previousFocus->isVisible()) {
		_previousFocus->setFocus();
	}
}

void EmbeddedViewerHost::setContentScreenshotProtected(
		bool protectedContent) const {
	Expects(_host != nullptr);
	_host->window()->setProperty(
		"ExtrasContentScreenshotProtected",
		protectedContent || _previousScreenshotProtected);
	StreamerMode::refreshWidgetWindow(_host);
}

} // namespace ExtrasFeatures::MediaViewer

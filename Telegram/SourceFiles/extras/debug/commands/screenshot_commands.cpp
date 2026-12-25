#ifdef _DEBUG
#include "extras/debug/commands/commands_internal.h"

#include "ui/effects/animation_value.h"
#include "ui/widgets/popup_menu.h"
#include "core/application.h"
#include "core/core_screenshot_protection.h"

#include <QBackingStore>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QOpenGLWidget>
#include <QPixmap>
#include <QPointer>
#include <QRhiWidget>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtWidgets/QApplication>
#include <qpa/qwindowsysteminterface.h>

#include <chrono>
#include <cmath>
#include <optional>

#ifdef Q_OS_WIN
#include "extras/debug/window_capture_win.h"
#include <Windows.h>
#endif // Q_OS_WIN

namespace ExtrasDebug::Commands {
namespace {

using json = nlohmann::json;

[[nodiscard]] double unixSecondsNow() {
	const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
	return std::chrono::duration<double>(sinceEpoch).count();
}

[[nodiscard]] Result saveScreenshot(
		const QImage &image,
		const QString &path,
		json result = json::object()) {
	const auto file = QFileInfo(path);
	const auto format = file.suffix().toLower();
	if (format != u"webp"_q && format != u"png"_q) {
		return Result::Err(u"screenshot path must end in .webp or .png"_q);
	}
	const auto target = file.absoluteFilePath();
	QDir().mkpath(file.absolutePath());
	auto writer = QImageWriter(target, format.toLatin1());
	const auto lossless = (format == u"png"_q);
	if (lossless) {
		// Qt 以 0 至 100 表示压缩力度，最大无损压缩保留全部像素。
		writer.setCompression(100);
	} else {
		writer.setQuality(40);
	}
	if (!writer.write(image)) {
		return Result::Err(u"cannot write "_q + target);
	}
	result["path"] = target.toStdString();
	result["format"] = format.toStdString();
	result["width"] = image.width();
	result["height"] = image.height();
	result["high_quality"] = lossless;
	result["lossless"] = lossless;
	result["quality"] = lossless ? json("lossless") : json(40);
	return Result::Ok(Compact(result));
}

#ifdef Q_OS_WIN
[[nodiscard]] json boundsJson(const WindowCapture::Bounds &bounds) {
	return json{
		{ "x", bounds.x },
		{ "y", bounds.y },
		{ "width", bounds.width },
		{ "height", bounds.height },
	};
}

// 中心与四角内侧共五个点，任一点命中其他顶层窗口即视为被遮挡。
[[nodiscard]] bool screenCovered(not_null<QWidget*> window) {
	const auto handle = reinterpret_cast<HWND>(window->winId());
	auto bounds = RECT();
	if (!GetWindowRect(handle, &bounds)) {
		return true;
	}
	const auto dx = (bounds.right - bounds.left) / 8;
	const auto dy = (bounds.bottom - bounds.top) / 8;
	const auto points = {
		POINT{ (bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2 },
		POINT{ bounds.left + dx, bounds.top + dy },
		POINT{ bounds.right - dx, bounds.top + dy },
		POINT{ bounds.left + dx, bounds.bottom - dy },
		POINT{ bounds.right - dx, bounds.bottom - dy },
	};
	for (const auto &point : points) {
		const auto hit = WindowFromPoint(point);
		if (!hit || GetAncestor(hit, GA_ROOT) != handle) {
			return true;
		}
	}
	return false;
}

void presentWindowForCapture(not_null<QWidget*> root) {
	QCoreApplication::sendPostedEvents();
	QWindowSystemInterface::flushWindowSystemEvents(
		QEventLoop::ExcludeUserInputEvents);
	root->repaint();
	for (const auto child : root->findChildren<QOpenGLWidget*>()) {
		if (child->isVisible()) {
			child->repaint();
		}
	}
	for (const auto child : root->findChildren<QRhiWidget*>()) {
		if (child->isVisible()) {
			child->repaint();
		}
	}
}

[[nodiscard]] std::optional<QRect> embeddedPopupCropRect(
		not_null<QWidget*> root,
		not_null<QWidget*> popup,
		HWND hwnd) {
	auto origin = POINT{ 0, 0 };
	auto nativeRect = RECT();
	if (!ClientToScreen(hwnd, &origin) || !GetWindowRect(hwnd, &nativeRect)) {
		return std::nullopt;
	}
	const auto ratio = root->devicePixelRatioF();
	const auto local = QRect(popup->mapTo(root, QPoint()), popup->size());
	const auto x = int(std::lround(origin.x - nativeRect.left + local.x() * ratio));
	const auto y = int(std::lround(origin.y - nativeRect.top + local.y() * ratio));
	const auto width = std::max(1, int(std::lround(local.width() * ratio)));
	const auto height = std::max(1, int(std::lround(local.height() * ratio)));
	return QRect(x, y, width, height);
}

// 在后台线程通过 WGC 捕获系统合成窗口，保留云母、亚克力与 GPU 画面且不抢焦点。
[[nodiscard]] Result screenshotWindowWgc(
		not_null<QWidget*> root,
		not_null<QWidget*> widget,
		const QString &path) {
	const auto file = QFileInfo(path);
	const auto format = file.suffix().toLower();
	if (format != u"webp"_q && format != u"png"_q) {
		return Result::Err(u"screenshot path must end in .webp or .png"_q);
	}
	const auto id = root->internalWinId() ? root->internalWinId() : root->winId();
	const auto hwnd = reinterpret_cast<HWND>(id);
	if (const auto error = WindowCapture::validateWindow(hwnd); !error.isEmpty()) {
		return Result::Err(error);
	}
	presentWindowForCapture(root);
	if (const auto error = WindowCapture::validateWindow(hwnd); !error.isEmpty()) {
		return Result::Err(error);
	}
	const auto renderedAt = unixSecondsNow();
	const auto active = root->isActiveWindow();
	const auto animationSpeed = 1. / anim::DurationMultiplier();
	const auto windowId = (u"0x"_q
		+ QString::number(qulonglong(reinterpret_cast<quintptr>(hwnd)), 16).toUpper())
		.toStdString();
	const auto targetName = root->objectName().isEmpty()
		? windowId
		: root->objectName().toStdString();
	const auto cropped = (widget.get() != root.get());
	const auto cropRect = cropped
		? embeddedPopupCropRect(root, widget, hwnd)
		: std::nullopt;
	if (cropped && !cropRect) {
		return Result::Err(u"cannot map embedded popup coordinates for capture"_q);
	}
	const auto weakRoot = QPointer<QWidget>(root.get());
	return Result::Async([=](Fn<void(Result)> done) {
		crl::async([=, done = std::move(done)]() mutable {
			auto outcome = WindowCapture::captureWindow(hwnd);
			if (!outcome.frame) {
				done(Result::Err(outcome.error));
				return;
			}
			auto captured = std::move(*outcome.frame);
			auto outputImage = captured.image;
			const auto contentWidth = outputImage.width();
			const auto contentHeight = outputImage.height();
			if (cropRect) {
				const auto clipped = cropRect->intersected(outputImage.rect());
				if (clipped.isEmpty()) {
					done(Result::Err(u"embedded popup is outside captured window bounds"_q));
					return;
				}
				outputImage = outputImage.copy(clipped);
			}
			auto meta = json{
				{ "target", targetName },
				{ "window_id", windowId },
				{ "active", active },
				{ "captured_at", captured.capturedAt },
				{ "system_relative_time_100ns", captured.systemRelativeTime100ns },
				{ "render_ready", true },
				{ "rendered_at", renderedAt },
				{ "readiness_source", "application-render-before-capture" },
				{ "animation_speed", animationSpeed },
				{ "source", "system-window" },
				{ "capture_api", "windows-graphics-capture" },
				{ "content_size", json{ { "width", contentWidth }, { "height", contentHeight } } },
				{ "cropped", cropped },
				{ "native_bounds", boundsJson(captured.nativeBounds) },
				{ "frame_bounds", boundsJson(captured.frameBounds) },
				{ "bounds_coordinate_space", "physical-screen" },
				{ "pixel_coordinate_space", "capture-item" },
				{ "cursor_capture_enabled", captured.cursorCaptureEnabled },
				{ "captureExcluded", captured.captureExcluded },
			};
			auto saved = saveScreenshot(outputImage, path, std::move(meta));
			crl::on_main([weakRoot, hwnd, saved = std::move(saved), done = std::move(done)]() mutable {
				if (!saved.ok) {
					done(std::move(saved));
					return;
				}
				if (!weakRoot) {
					done(Result::Err(u"Target window closed during screenshot capture"_q));
					return;
				}
				if (const auto error = WindowCapture::validateWindow(hwnd); !error.isEmpty()) {
					done(Result::Err(error));
					return;
				}
				done(std::move(saved));
			});
		});
	});
}
#endif // Q_OS_WIN

// 自绘通知是独立的透明顶层窗口，按屏幕位置合成到底色上，便于查看透明与阴影。
[[nodiscard]] Result screenshotNotifications(
		const QString &path,
		const QString &color) {
	const auto background = QColor(color);
	if (!background.isValid()) {
		return Result::Err(u"invalid color: "_q + color);
	}
	const auto shown = notificationWindows();
	if (shown.empty()) {
		return Result::Err(u"no notification windows"_q);
	}
	auto bounds = QRect();
	for (const auto widget : shown) {
		bounds |= widget->geometry();
	}
	const auto ratio = shown.front()->devicePixelRatioF();
	auto image = QImage(
		bounds.size() * ratio,
		QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(ratio);
	image.fill(background);
	{
		auto p = QPainter(&image);
		for (const auto widget : shown) {
			p.drawPixmap(
				widget->geometry().topLeft() - bounds.topLeft(),
				widget->grab());
		}
	}
	return saveScreenshot(image, path, json{
		{ "count", int(shown.size()) },
		{ "source", "notification-composite" },
	});
}

// 从屏幕拷贝选定窗口的区域，包含系统材质等合成效果；窗口须可见且未被遮挡。
[[nodiscard]] Result screenshotScreen(const QString &path) {
	const auto window = controlWindow();
	if (!window || !window->isVisible()) {
		return Result::Err(u"no visible window"_q);
	}
	const auto screen = window->screen();
	if (!screen) {
		return Result::Err(u"window has no screen"_q);
	}
	const auto area = window->frameGeometry().translated(
		-screen->geometry().topLeft());
	const auto image = screen->grabWindow(
		0,
		area.x(),
		area.y(),
		area.width(),
		area.height());
	if (image.isNull()) {
		return Result::Err(u"screen grab returned an empty image"_q);
	}
	auto result = json{
		{ "active", window->isActiveWindow() },
		{ "source", "desktop-screen" },
	};
#ifdef Q_OS_WIN
	result["covered"] = screenCovered(window);
#endif // Q_OS_WIN
	return saveScreenshot(image.toImage(), path, std::move(result));
}

[[nodiscard]] Result screenshotTake(const QStringList &args) {
	if (args.size() == 2 && args[1] == u"buffer"_q) {
		const auto window = controlWindow();
		const auto store = window ? window->backingStore() : nullptr;
		const auto buffer = store ? dynamic_cast<const QImage*>(store->paintDevice()) : nullptr;
		if (!buffer) {
			return Result::Err(u"window has no readable raster backing store"_q);
		}
		return saveScreenshot(*buffer, args[0], json{ { "source", "raster-buffer" } });
	}
	if (args.size() == 2 && args[1] == u"animation"_q) {
		const auto window = controlWindow();
		if (!window || !window->isVisible()) {
			return Result::Err(u"no visible window"_q);
		}
		const auto image = Core::App().screenshotProtection().grabForAnimation(window);
		return saveScreenshot(image.toImage(), args[0], json{
			{ "protected", Core::App().screenshotProtection().active(window) },
			{ "source", "animation-snapshot" },
		});
	}
	if (args.size() == 2 && args[1] == u"screen"_q) {
		return screenshotScreen(args[0]);
	}
	if (args.size() >= 2 && args[1] == u"notification"_q) {
		if (args.size() > 3) {
			return Result::Err(u"usage: screenshot.take <path> notification [#rrggbb]"_q);
		}
		return screenshotNotifications(args[0], args.value(2, u"#5b6b7f"_q));
	}
	if (args.size() != 1
		&& (args.size() != 2 || args[1] != u"popup"_q)) {
		return Result::Err(u"usage: screenshot.take <path.webp|path.png> [popup|screen|buffer|animation|notification [#rrggbb]]"_q);
	}
	const auto popup = (args.size() == 2);
	const auto window = controlWindow();
	const auto menu = Ui::PopupMenu::Active();
	const auto widget = popup
		? menu ? menu : QApplication::activePopupWidget()
		: window;
	if (!widget) {
		return Result::Err(popup ? u"no active popup"_q : u"no active window"_q);
	}
	const auto root = widget->window();
#ifdef Q_OS_WIN
	if (WindowCapture::isSupported()) {
		return screenshotWindowWgc(root, widget, args.front());
	}
#endif // Q_OS_WIN
	const auto image = (root == widget)
		? widget->grab()
		: root->grab(QRect(widget->mapTo(root, QPoint()), widget->size()));
	if (image.isNull()) {
		return Result::Err(u"grab returned an empty image"_q);
	}
	return saveScreenshot(image.toImage(), args.front(), json{ { "source", "qt-widget" } });
}

} // namespace

std::vector<not_null<QWidget*>> notificationWindows() {
	auto result = std::vector<not_null<QWidget*>>();
	for (const auto widget : QApplication::topLevelWidgets()) {
		if (widget->isVisible()
			&& widget->objectName() == u"notification"_q) {
			result.push_back(widget);
		}
	}
	return result;
}

const HandlerMap &ScreenshotHandlers() {
	static const auto result = HandlerMap{
		{ u"screenshot.take"_q, &screenshotTake },
	};
	return result;
}

} // namespace ExtrasDebug::Commands
#endif // _DEBUG

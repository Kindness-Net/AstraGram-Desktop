#include "extras/features/window_material/platform/window_material_platform.h"

#include "extras/extras_settings.h"
#include "extras/features/window_material/platform/linux/window_blur_linux.h"
#include "ui/widgets/rp_window.h"

#include <QtCore/QApplicationStatic>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFutureWatcher>
#include <QtCore/QPromise>
#include <QtCore/QStandardPaths>
#include <QtCore/QThreadPool>
#include <QtCore/QUrl>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtGui/QStyleHints>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>
#include <gio/gio.h>

namespace ExtrasFeatures::WindowMaterial::Platform {
namespace {

[[nodiscard]] QString localPath(const QString &value) {
	return value.startsWith(u'/') ? value : QUrl(value).toLocalFile();
}

[[nodiscard]] QString gnomeWallpaper(bool dark) {
	const auto source = g_settings_schema_source_get_default();
	if (!source) {
		return {};
	}
	g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(
		source, "org.gnome.desktop.background", true);
	if (!schema) {
		return {};
	}
	g_autoptr(GSettings) settings = g_settings_new_full(schema, nullptr, nullptr);
	const auto read = [&](const char *key) {
		g_autofree auto uri = g_settings_get_string(settings, key);
		return localPath(QString::fromUtf8(uri));
	};
	if (dark && g_settings_schema_has_key(schema, "picture-uri-dark")) {
		return read("picture-uri-dark");
	}
	return read("picture-uri");
}

[[nodiscard]] QString plasmaWallpaper(bool dark) {
	QFile config(QStandardPaths::locate(
		QStandardPaths::GenericConfigLocation,
		u"plasma-org.kde.plasma.desktop-appletsrc"_q));
	if (!config.open(QIODevice::ReadOnly)) {
		return {};
	}
	auto wallpaper = false;
	while (!config.atEnd()) {
		const auto line = config.readLine().trimmed();
		if (line.startsWith('[')) {
			wallpaper = line.startsWith("[Containments][")
				&& line.endsWith("][Wallpaper][org.kde.image][General]");
			continue;
		}
		if (!wallpaper || (!line.startsWith("Image=") && !line.startsWith("Image[$e]="))) {
			continue;
		}
		const auto value = QString::fromUtf8(line.sliced(line.indexOf('=') + 1));
		const auto path = localPath(value);
		if (path.isEmpty() || !QFileInfo(path).isDir()) {
			return path;
		}
		// Plasma 壁纸包内有多套分辨率，取最小的一张即可。
		const auto image = [&](const QString &variant) {
			const auto images = QDir(path + u"/contents/"_q + variant);
			const auto files = images.entryList(
				{ u"*.jpg"_q, u"*.jpeg"_q, u"*.png"_q, u"*.webp"_q },
				QDir::Files | QDir::Readable,
				QDir::Size | QDir::Reversed);
			return files.isEmpty() ? QString() : images.filePath(files.front());
		};
		const auto night = dark ? image(u"images_dark"_q) : QString();
		return night.isEmpty() ? image(u"images"_q) : night;
	}
	return {};
}

[[nodiscard]] QString desktopWallpaper() {
	const auto desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':');
	const auto dark = qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark;
	if (desktop.contains(u"KDE"_q, Qt::CaseInsensitive)) {
		return plasmaWallpaper(dark);
	}
	if (desktop.contains(u"GNOME"_q, Qt::CaseInsensitive)) {
		return gnomeWallpaper(dark);
	}
	return {};
}

class Wallpaper {
public:
	[[nodiscard]] bool available() {
		// 多窗口共用刷新周期，不在每次调整窗口大小时读取桌面配置。
		if (!_checked.isValid() || _checked.hasExpired(1000)) {
			_checked.start();
			const auto file = QFileInfo(desktopWallpaper());
			const auto path = file.isFile() && file.isReadable() ? file.filePath() : QString();
			const auto modified = file.lastModified();
			if (path != _path || modified != _modified) {
				_path = path;
				_modified = modified;
				_sample = {};
			}
		}
		return !_path.isEmpty()
			&& (!_sample.isValid() || !_sample.isFinished() || !_sample.result().isNull());
	}

	[[nodiscard]] QFuture<QImage> sample() {
		if (_sample.isValid()) {
			return _sample;
		}
		auto promise = QPromise<QImage>();
		promise.start();
		_sample = promise.future();
		QThreadPool::globalInstance()->start([path = _path, promise = std::move(promise)]() mutable {
			// 只保留低频色块，解码与缩小原图都在后台完成。
			QImageReader reader(path);
			reader.setScaledSize(QSize(64, 40));
			const auto image = reader.read();
			promise.addResult(image.isNull() ? QImage() : image.scaled(
				5, 3, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
			promise.finish();
		});
		return _sample;
	}

private:
	QElapsedTimer _checked;
	QString _path;
	QDateTime _modified;
	QFuture<QImage> _sample;
};

Q_APPLICATION_STATIC(Wallpaper, wallpaper)

class LinuxBackend final : public Backend {
public:
	LinuxBackend(not_null<QWidget*> widget, QWidget *body, QWidget *title)
	: _widget(widget)
	, _body(body)
	, _title(title) {
		QObject::connect(&_sample, &QFutureWatcher<QImage>::finished, _widget, [widget] {
			widget->update();
		});
	}

	bool apply(::WindowMaterial mode, bool dark) override {
		if (mode == ::WindowMaterial::Mica && wallpaper->available()) {
			_blur.reset();
			_dark = dark;
			_sample.setFuture(wallpaper->sample());
			return true;
		}
		const auto window = _widget->windowHandle();
		if (mode != ::WindowMaterial::Acrylic
			|| !window
			|| !window->handle()
			|| !blurSupported()) {
			release();
			return false;
		}
		clearSample();
		if (!_blur) {
			_blur = createBlur();
		}
		// 客户端绘制的半透明阴影不属于模糊区域。
		auto area = _body ? _body->geometry() : _widget->rect();
		if (_title && !_title->isHidden()) {
			area |= _title->geometry();
		}
		if (_blur && !area.isEmpty() && _blur->apply(window, area)) {
			return true;
		}
		_blur.reset();
		return false;
	}

	void release() override {
		_blur.reset();
		clearSample();
	}

	bool paintBackground(QPainter &painter) override {
		if (!_sample.future().isValid()) {
			return false;
		}
		const auto rect = _widget->rect();
		const auto tint = _dark ? QColor(27, 27, 27) : QColor(250, 250, 250);
		painter.fillRect(rect, tint);
		if (_widget->isActiveWindow() && _sample.isFinished()) {
			painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
			painter.setRenderHint(QPainter::SmoothPixmapTransform);
			painter.setOpacity(_dark ? 0.16 : 0.22);
			painter.drawImage(rect, _sample.result());
		}
		return true;
	}

private:
	void clearSample() {
		if (_sample.future().isValid()) {
			_sample.setFuture({});
		}
	}

	const not_null<QWidget*> _widget;
	QWidget *const _body;
	QWidget *const _title;
	std::unique_ptr<WindowBlur> _blur;
	QFutureWatcher<QImage> _sample;
	bool _dark = false;
};

} // namespace

std::unique_ptr<Backend> create(not_null<QWidget*> window) {
	const auto root = dynamic_cast<Ui::RpWindow*>(window.get());
	return std::make_unique<LinuxBackend>(
		window,
		root ? root->body().get() : nullptr,
		root ? root->titleWidget() : nullptr);
}

std::vector<::WindowMaterial> availableModes() {
	auto result = std::vector{ ::WindowMaterial::Off };
	if (wallpaper->available()) {
		result.push_back(::WindowMaterial::Mica);
	}
	if (blurSupported()) {
		result.push_back(::WindowMaterial::Acrylic);
	}
	return result;
}

} // namespace ExtrasFeatures::WindowMaterial::Platform

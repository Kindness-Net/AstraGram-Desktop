#include "extras/features/window_material/platform/linux/window_blur_linux.h"

#include "base/platform/linux/base_linux_library.h"
#include "base/platform/linux/base_linux_xcb_utilities.h"

#include <QtCore/QApplicationStatic>
#include <QtCore/QElapsedTimer>
#include <QtCore/QRect>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>

#if !defined DESKTOP_APP_DISABLE_PRIVATE_QT_API \
	&& defined QT_FEATURE_wayland && QT_CONFIG(wayland) \
	&& __has_include(<wayland-client.h>)
#include <qpa/qplatformwindow_p.h>
#include <wayland-client.h>
#define ASTRAGRAM_WAYLAND_BLUR
#endif

namespace ExtrasFeatures::WindowMaterial::Platform {
namespace {

namespace Xcb = base::Platform::XCB;
using namespace Xcb::Library;

[[nodiscard]] xcb_atom_t blurAtom(xcb_connection_t *connection) {
	static const auto atom = Xcb::GetAtom(connection, u"_KDE_NET_WM_BLUR_BEHIND_REGION"_q);
	return atom;
}

[[nodiscard]] bool x11BlurSupported(xcb_connection_t *connection) {
	// KWin 在根窗口发布属性，关闭模糊后属性会消失，但原子仍然存在。
	const auto atom = blurAtom(connection);
	const auto cookie = xcb_get_property(
		connection,
		false,
		Xcb::GetRootWindow(connection),
		atom,
		XCB_ATOM_ANY,
		0,
		0);
	const auto reply = Xcb::MakeReplyPointer(xcb_get_property_reply(connection, cookie, nullptr));
	return reply && reply->type != XCB_ATOM_NONE;
}

class X11Blur final : public WindowBlur {
public:
	explicit X11Blur(xcb_connection_t *connection) : _connection(connection) {
	}

	~X11Blur() override {
		clear();
	}

	bool apply(QWindow *window, QRect area) override {
		const auto id = xcb_window_t(window->winId());
		const auto ratio = window->devicePixelRatio();
		const auto pixels = QRect(area.topLeft() * ratio, area.size() * ratio);
		if (_id == id && _area == pixels) {
			return true;
		}
		if (_id != id) {
			clear();
		}
		const int region[] = { pixels.x(), pixels.y(), pixels.width(), pixels.height() };
		const auto cookie = xcb_change_property_checked(
			_connection,
			XCB_PROP_MODE_REPLACE,
			id,
			blurAtom(_connection),
			XCB_ATOM_CARDINAL,
			32,
			4,
			region);
		if (Xcb::MakeErrorPointer(xcb_request_check(_connection, cookie))) {
			return false;
		}
		_id = id;
		_area = pixels;
		return true;
	}

private:
	void clear() {
		if (!_id) {
			return;
		}
		static const auto remove = LoadSymbol<
			xcb_void_cookie_t(xcb_connection_t*, xcb_window_t, xcb_atom_t)>(
				"xcb_delete_property_checked");
		const auto cookie = remove(_connection, _id, blurAtom(_connection));
		free(xcb_request_check(_connection, cookie));
		_id = XCB_NONE;
	}

	xcb_connection_t *const _connection;
	xcb_window_t _id = XCB_NONE;
	QRect _area;
};

#ifdef ASTRAGRAM_WAYLAND_BLUR

using QNativeInterface::QWaylandApplication;
using QNativeInterface::Private::QWaylandWindow;

constexpr auto kDestroy = uint32_t(1);
constexpr auto kBlurCapability = uint32_t(1);
const wl_interface *regionTypes[] = { nullptr };
const wl_interface *surfaceTypes[] = { nullptr };
const wl_interface *capabilityTypes[] = { nullptr };

// 两种协议均在同一 wl_surface 上设置区域，但对象创建、提交和释放次序不同。
constexpr wl_message kEffectRequests[] = {
	{ "destroy", "", nullptr },
	{ "set_blur_region", "?o", regionTypes },
};
constexpr wl_interface kEffect = {
	"ext_background_effect_surface_v1", 1, 2, kEffectRequests, 0, nullptr,
};
const wl_interface *effectTypes[] = { &kEffect, nullptr };
constexpr wl_message kManagerRequests[] = {
	{ "destroy", "", nullptr },
	{ "get_background_effect", "no", effectTypes },
};
constexpr wl_message kManagerEvents[] = {
	{ "capabilities", "u", capabilityTypes },
};
constexpr wl_interface kManager = {
	"ext_background_effect_manager_v1", 1, 2, kManagerRequests, 1, kManagerEvents,
};
constexpr wl_message kKdeBlurRequests[] = {
	{ "commit", "", nullptr },
	{ "set_region", "?o", regionTypes },
	{ "release", "", nullptr },
};
constexpr wl_interface kKdeBlur = {
	"org_kde_kwin_blur", 1, 3, kKdeBlurRequests, 0, nullptr,
};
const wl_interface *kdeBlurTypes[] = { &kKdeBlur, nullptr };
constexpr wl_message kKdeManagerRequests[] = {
	{ "create", "no", kdeBlurTypes },
	{ "unset", "o", surfaceTypes },
};
constexpr wl_interface kKdeManager = {
	"org_kde_kwin_blur_manager", 1, 2, kKdeManagerRequests, 0, nullptr,
};

class WaylandBlurManager {
public:
	WaylandBlurManager() {
		const auto native = qGuiApp->nativeInterface<QWaylandApplication>();
		if (!native || !native->compositor()) {
			return;
		}
		// 发行包的导入库只转发函数，协议描述符需要从 Qt 使用的客户端库获取。
		const auto lib = base::Platform::LoadLibrary("libwayland-client.so.0", RTLD_NODELETE);
		const wl_interface *registry = nullptr;
		decltype(&wl_display_create_queue) createQueue = nullptr;
		decltype(&wl_display_roundtrip_queue) roundtrip = nullptr;
		decltype(&wl_event_queue_destroy) destroyQueue = nullptr;
		decltype(&wl_proxy_set_queue) setQueue = nullptr;
		decltype(&wl_proxy_create_wrapper) wrap = nullptr;
		decltype(&wl_proxy_wrapper_destroy) unwrap = nullptr;
		using base::Platform::LoadSymbol;
		if (!lib
			|| !LoadSymbol(lib, "wl_proxy_marshal_flags", marshal)
			|| !LoadSymbol(lib, "wl_proxy_add_listener", _addListener)
			|| !LoadSymbol(lib, "wl_proxy_destroy", _destroy)
			|| !LoadSymbol(lib, "wl_display_create_queue", createQueue)
			|| !LoadSymbol(lib, "wl_display_roundtrip_queue", roundtrip)
			|| !LoadSymbol(lib, "wl_event_queue_destroy", destroyQueue)
			|| !LoadSymbol(lib, "wl_proxy_set_queue", setQueue)
			|| !LoadSymbol(lib, "wl_proxy_create_wrapper", wrap)
			|| !LoadSymbol(lib, "wl_proxy_wrapper_destroy", unwrap)
			|| !LoadSymbol(lib, "wl_registry_interface", registry)
			|| !LoadSymbol(lib, "wl_region_interface", regionTypes[0])
			|| !LoadSymbol(lib, "wl_surface_interface", surfaceTypes[0])) {
			return;
		}
		effectTypes[1] = kdeBlurTypes[1] = surfaceTypes[0];
		const auto display = native->display();
		// 单独接收两轮初始化消息，避免构造主窗口时重入 Qt 的事件队列。
		const auto queue = createQueue(display);
		const auto wrapper = static_cast<wl_proxy*>(wrap(display));
		setQueue(wrapper, queue);
		_registry = marshal(wrapper, WL_DISPLAY_GET_REGISTRY, registry, 1, 0, nullptr);
		unwrap(wrapper);
		static auto listener = wl_registry_listener{ &global, &removed };
		_addListener(_registry, reinterpret_cast<void(**)()>(&listener), this);
		roundtrip(display, queue);
		if (_manager) {
			roundtrip(display, queue);
		}
		for (const auto proxy : { _registry, _manager, _kde }) {
			if (proxy) {
				setQueue(proxy, nullptr);
			}
		}
		destroyQueue(queue);
		QObject::connect(qGuiApp, &QCoreApplication::aboutToQuit, qGuiApp, [this] {
			clearManager();
			if (_kde) {
				_destroy(_kde);
				_kde = nullptr;
			}
			_destroy(_registry);
		}, Qt::SingleShotConnection);
	}

	wl_proxy *(*marshal)(wl_proxy*, uint32_t, const wl_interface*, uint32_t, uint32_t, ...) = nullptr;

	[[nodiscard]] wl_proxy *region() const {
		const auto native = qGuiApp->nativeInterface<QWaylandApplication>();
		return marshal(
			reinterpret_cast<wl_proxy*>(native->compositor()),
			WL_COMPOSITOR_CREATE_REGION,
			regionTypes[0],
			1, 0, nullptr);
	}

	[[nodiscard]] wl_proxy *manager() const {
		return _manager ? (_blur ? _manager : nullptr) : _kde;
	}

	[[nodiscard]] bool kde() const {
		return !_manager;
	}

private:
	static void capabilities(void *data, wl_proxy *, uint32_t flags) {
		static_cast<WaylandBlurManager*>(data)->_blur = (flags & kBlurCapability);
	}

	static void global(
			void *data,
			wl_registry *,
			uint32_t name,
			const char *interface,
			uint32_t) {
		const auto self = static_cast<WaylandBlurManager*>(data);
		const auto bind = [&](const wl_interface &type) {
			return self->marshal(self->_registry, WL_REGISTRY_BIND, &type,
				1, 0, name, type.name, 1U, nullptr);
		};
		if (!strcmp(interface, kManager.name)) {
			self->_name = name;
			self->_manager = bind(kManager);
			static auto listener = &capabilities;
			self->_addListener(self->_manager, reinterpret_cast<void(**)()>(&listener), self);
		} else if (!strcmp(interface, kKdeManager.name)) {
			self->_kdeName = name;
			self->_kde = bind(kKdeManager);
		}
	}

	static void removed(void *data, wl_registry *, uint32_t name) {
		const auto self = static_cast<WaylandBlurManager*>(data);
		if (name == self->_name) {
			self->clearManager();
		} else if (name == self->_kdeName) {
			self->_destroy(self->_kde);
			self->_kde = nullptr;
			self->_kdeName = 0;
		}
	}

	void clearManager() {
		if (_manager) {
			marshal(_manager, 0, nullptr, 1, kDestroy);
			_manager = nullptr;
			_name = 0;
			_blur = false;
		}
	}

	decltype(&wl_proxy_add_listener) _addListener = nullptr;
	decltype(&wl_proxy_destroy) _destroy = nullptr;
	wl_proxy *_registry = nullptr;
	wl_proxy *_manager = nullptr;
	wl_proxy *_kde = nullptr;
	uint32_t _name = 0;
	uint32_t _kdeName = 0;
	bool _blur = false;
};

Q_APPLICATION_STATIC(WaylandBlurManager, wayland)

class WaylandBlur final : public WindowBlur {
public:
	~WaylandBlur() override {
		clear();
	}

	bool apply(QWindow *window, QRect area) override {
		const auto native = window->nativeInterface<QWaylandWindow>();
		const auto surface = native ? native->surface() : nullptr;
		const auto manager = wayland->manager();
		if (!surface || !manager) {
			return false;
		}
		if (_surface != surface || _manager != manager) {
			clear();
			_kde = wayland->kde();
			_manager = manager;
			_surface = surface;
			_effect = wayland->marshal(
				manager,
				_kde ? 0 : 1,
				_kde ? &kKdeBlur : &kEffect,
				1, 0, nullptr, surface);
			_destroyed = QObject::connect(native, &QWaylandWindow::surfaceDestroyed, [this] {
				_surface = nullptr;
				clear();
			});
		}
		if (!_effect) {
			return false;
		}
		if (_area != area) {
			_area = area;
			const auto region = wayland->region();
			wayland->marshal(region, WL_REGION_ADD, nullptr, 1, 0,
				area.x(), area.y(), area.width(), area.height());
			wayland->marshal(_effect, 1, nullptr, 1, 0, region);
			wayland->marshal(region, WL_REGION_DESTROY, nullptr, 1, kDestroy);
			if (_kde) {
				wayland->marshal(_effect, 0, nullptr, 1, 0);
			}
			window->requestUpdate();
		}
		return true;
	}

private:
	void clear() {
		QObject::disconnect(_destroyed);
		if (!_effect) {
			return;
		}
		if (_kde && _surface && _manager == wayland->manager()) {
			wayland->marshal(_manager, 1, nullptr, 1, 0, _surface);
		}
		wayland->marshal(_effect, _kde ? 2 : 0, nullptr, 1, kDestroy);
		_effect = nullptr;
		_surface = nullptr;
		_area = {};
	}

	QMetaObject::Connection _destroyed;
	wl_proxy *_manager = nullptr;
	wl_surface *_surface = nullptr;
	wl_proxy *_effect = nullptr;
	QRect _area;
	bool _kde = false;
};

#endif // ASTRAGRAM_WAYLAND_BLUR

} // namespace

bool blurSupported() {
	if (const auto connection = Xcb::GetConnectionFromQt()) {
		static auto checked = QElapsedTimer();
		static auto supported = false;
		if (!checked.isValid() || checked.hasExpired(1000)) {
			supported = x11BlurSupported(connection);
			checked.start();
		}
		return supported;
	}
#ifdef ASTRAGRAM_WAYLAND_BLUR
	return wayland->manager() != nullptr;
#else
	return false;
#endif
}

std::unique_ptr<WindowBlur> createBlur() {
	if (const auto connection = Xcb::GetConnectionFromQt()) {
		return std::make_unique<X11Blur>(connection);
	}
#ifdef ASTRAGRAM_WAYLAND_BLUR
	return std::make_unique<WaylandBlur>();
#else
	return nullptr;
#endif
}

} // namespace ExtrasFeatures::WindowMaterial::Platform

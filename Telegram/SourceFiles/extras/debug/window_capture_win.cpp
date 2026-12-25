#if defined _DEBUG && defined Q_OS_WIN
#include "extras/debug/window_capture_win.h"

#include "base/debug_log.h"
#include "base/platform/win/base_windows_safe_library.h"
#include "base/platform/win/base_windows_winrt.h"

#include <Windows.h>
#include <d3d11.h>
#include <d3d11_4.h>
#include <dwmapi.h>
#include <dxgi.h>
#include <inspectable.h>
#include <roapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#pragma warning(push)
#pragma warning(disable:4265)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#pragma warning(pop)

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>

namespace ExtrasDebug::WindowCapture {
namespace {

using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

constexpr auto kFrameTimeout = std::chrono::seconds(5);
constexpr auto kPollSlice = std::chrono::milliseconds(50);

struct NativeApis {
	HRESULT(__stdcall *roInitialize)(RO_INIT_TYPE initType) = nullptr;
	void(__stdcall *roUninitialize)() = nullptr;
	HRESULT(__stdcall *d3d11CreateDevice)(
		IDXGIAdapter *adapter,
		D3D_DRIVER_TYPE driverType,
		HMODULE software,
		UINT flags,
		const D3D_FEATURE_LEVEL *featureLevels,
		UINT levels,
		UINT sdkVersion,
		ID3D11Device **device,
		D3D_FEATURE_LEVEL *featureLevel,
		ID3D11DeviceContext **context) = nullptr;
	HRESULT(__stdcall *createDirect3D11Device)(
		IDXGIDevice *dxgiDevice,
		::IInspectable **graphicsDevice) = nullptr;
	bool ready = false;
};

[[nodiscard]] const NativeApis &resolveApis() {
	static const auto apis = [] {
		auto result = NativeApis();
		const auto combase = base::Platform::SafeLoadLibrary(L"combase.dll");
		const auto d3d11 = base::Platform::SafeLoadLibrary(L"d3d11.dll");
		if (!combase || !d3d11) {
			return result;
		}
		const auto ok = base::Platform::LoadMethod(
				combase, "RoInitialize", result.roInitialize)
			&& base::Platform::LoadMethod(
				combase, "RoUninitialize", result.roUninitialize)
			&& base::Platform::LoadMethod(
				d3d11, "D3D11CreateDevice", result.d3d11CreateDevice)
			&& base::Platform::LoadMethod(
				d3d11,
				"CreateDirect3D11DeviceFromDXGIDevice",
				result.createDirect3D11Device);
		result.ready = ok;
		return result;
	}();
	return apis;
}

[[nodiscard]] QString formatHResult(const char *operation, HRESULT hr) {
	return u"%1 (HRESULT=0x%2)"_q
		.arg(QLatin1String(operation))
		.arg(QString::number(qulonglong(uint32_t(hr)), 16)
			.rightJustified(8, QChar('0'))
			.toUpper());
}

[[nodiscard]] CaptureOutcome fail(const char *operation, HRESULT hr) {
	return { std::nullopt, formatHResult(operation, hr) };
}

[[nodiscard]] CaptureOutcome failMessage(QString message) {
	return { std::nullopt, std::move(message) };
}

[[nodiscard]] Bounds boundsFromRect(const RECT &rect) {
	return Bounds{
		.x = int(rect.left),
		.y = int(rect.top),
		.width = int(rect.right - rect.left),
		.height = int(rect.bottom - rect.top),
	};
}

[[nodiscard]] bool readNativeBounds(HWND hwnd, Bounds *out, QString *error) {
	auto rect = RECT();
	if (!GetWindowRect(hwnd, &rect)) {
		*error = formatHResult(
			"Read capture native window bounds",
			HRESULT_FROM_WIN32(GetLastError()));
		return false;
	}
	*out = boundsFromRect(rect);
	return true;
}

[[nodiscard]] bool readFrameBounds(HWND hwnd, Bounds *out, QString *error) {
	auto rect = RECT();
	const auto hr = DwmGetWindowAttribute(
		hwnd,
		DWMWA_EXTENDED_FRAME_BOUNDS,
		&rect,
		sizeof(rect));
	if (FAILED(hr)) {
		*error = formatHResult("Read capture DWM frame bounds", hr);
		return false;
	}
	*out = boundsFromRect(rect);
	return true;
}

[[nodiscard]] bool readClock(int64 *relative100ns, double *unixSeconds, QString *error) {
	auto frequency = LARGE_INTEGER();
	if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) {
		*error = formatHResult(
			"Read capture clock frequency",
			HRESULT_FROM_WIN32(GetLastError()));
		return false;
	}
	auto counter = LARGE_INTEGER();
	if (!QueryPerformanceCounter(&counter)) {
		*error = formatHResult(
			"Read capture clock",
			HRESULT_FROM_WIN32(GetLastError()));
		return false;
	}
	constexpr auto kTicksPerSecond = int64(10'000'000);
	const auto whole = counter.QuadPart / frequency.QuadPart;
	const auto remainder = counter.QuadPart % frequency.QuadPart;
	*relative100ns = whole * kTicksPerSecond
		+ (remainder * kTicksPerSecond) / frequency.QuadPart;
	const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
	*unixSeconds = std::chrono::duration<double>(sinceEpoch).count();
	return true;
}

class MtaApartment final {
public:
	explicit MtaApartment(const NativeApis &apis) : _apis(apis) {
	}
	~MtaApartment() {
		if (_initialized) {
			_apis.roUninitialize();
		}
	}

	MtaApartment(const MtaApartment &) = delete;
	MtaApartment &operator=(const MtaApartment &) = delete;

	[[nodiscard]] HRESULT init() {
		const auto hr = _apis.roInitialize(RO_INIT_MULTITHREADED);
		if (SUCCEEDED(hr)) {
			_initialized = true;
		}
		return hr;
	}

private:
	const NativeApis &_apis;
	bool _initialized = false;

};

class CaptureDevice final {
public:
	CaptureDevice() = default;
	~CaptureDevice() {
		if (_runtime) {
			try {
				_runtime.Close();
			} catch (...) {
			}
		}
	}

	CaptureDevice(const CaptureDevice &) = delete;
	CaptureDevice &operator=(const CaptureDevice &) = delete;

	[[nodiscard]] QString init(const NativeApis &apis) {
		auto hr = apis.d3d11CreateDevice(
			nullptr,
			D3D_DRIVER_TYPE_HARDWARE,
			nullptr,
			D3D11_CREATE_DEVICE_BGRA_SUPPORT,
			nullptr,
			0,
			D3D11_SDK_VERSION,
			_device.put(),
			nullptr,
			_context.put());
		if (FAILED(hr) || !_device || !_context) {
			return formatHResult(
				"Create capture D3D11 device",
				FAILED(hr) ? hr : E_POINTER);
		}
		auto multithread = winrt::com_ptr<ID3D11Multithread>();
		hr = _context->QueryInterface(IID_PPV_ARGS(multithread.put()));
		if (FAILED(hr) || !multithread) {
			return formatHResult(
				"Get capture D3D11 multithread control",
				FAILED(hr) ? hr : E_NOINTERFACE);
		}
		// WGC 回调与读回共享同一设备上下文，先启用多线程保护。
		multithread->SetMultithreadProtected(TRUE);
		auto dxgi = winrt::com_ptr<IDXGIDevice>();
		hr = _device->QueryInterface(IID_PPV_ARGS(dxgi.put()));
		if (FAILED(hr) || !dxgi) {
			return formatHResult(
				"Get capture DXGI device",
				FAILED(hr) ? hr : E_NOINTERFACE);
		}
		auto inspectable = winrt::com_ptr<::IInspectable>();
		hr = apis.createDirect3D11Device(dxgi.get(), inspectable.put());
		if (FAILED(hr) || !inspectable) {
			return formatHResult(
				"Create capture WinRT D3D11 device",
				FAILED(hr) ? hr : E_POINTER);
		}
		try {
			_runtime = inspectable.as<IDirect3DDevice>();
		} catch (const winrt::hresult_error &e) {
			return formatHResult("Query capture WinRT D3D11 device", e.code());
		}
		return {};
	}

	[[nodiscard]] const IDirect3DDevice &runtime() const {
		return _runtime;
	}

	[[nodiscard]] QString readFrame(
			const Direct3D11CaptureFrame &frame,
			SizeInt32 size,
			QImage *out) const {
		auto texture = winrt::com_ptr<ID3D11Texture2D>();
		try {
			const auto surface = frame.Surface();
			const auto access = surface.as<
				::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
			const auto hr = access->GetInterface(IID_PPV_ARGS(texture.put()));
			if (FAILED(hr) || !texture) {
				return formatHResult(
					"Get captured D3D11 texture",
					FAILED(hr) ? hr : E_POINTER);
			}
		} catch (const winrt::hresult_error &e) {
			return formatHResult("Read captured surface", e.code());
		}
		auto desc = D3D11_TEXTURE2D_DESC();
		texture->GetDesc(&desc);
		if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM
			|| int(desc.Width) < size.Width
			|| int(desc.Height) < size.Height) {
			return formatHResult(
				"Captured texture does not contain the complete BGRA window frame",
				E_FAIL);
		}
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		desc.MiscFlags = 0;
		auto staging = winrt::com_ptr<ID3D11Texture2D>();
		auto hr = _device->CreateTexture2D(&desc, nullptr, staging.put());
		if (FAILED(hr) || !staging) {
			return formatHResult(
				"Create capture readback texture",
				FAILED(hr) ? hr : E_POINTER);
		}
		_context->CopyResource(staging.get(), texture.get());
		auto mapped = D3D11_MAPPED_SUBRESOURCE();
		hr = _context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped);
		if (FAILED(hr)) {
			return formatHResult("Map captured window pixels", hr);
		}
		const auto unmap = gsl::finally([&] {
			_context->Unmap(staging.get(), 0);
		});
		const auto rowBytes = size_t(size.Width) * 4;
		if (!mapped.pData || mapped.RowPitch < rowBytes) {
			return formatHResult("Captured window pixel mapping is invalid", E_POINTER);
		}
		// WGC 预乘 BGRA 与小端 Qt Format_ARGB32_Premultiplied 内存布局一致。
		auto image = QImage(
			size.Width,
			size.Height,
			QImage::Format_ARGB32_Premultiplied);
		if (image.isNull()) {
			return u"Failed to allocate captured screenshot image"_q;
		}
		const auto source = static_cast<const std::byte*>(mapped.pData);
		for (auto y = 0; y != size.Height; ++y) {
			std::memcpy(
				image.scanLine(y),
				source + size_t(y) * mapped.RowPitch,
				rowBytes);
		}
		*out = std::move(image);
		return {};
	}

private:
	winrt::com_ptr<ID3D11Device> _device;
	winrt::com_ptr<ID3D11DeviceContext> _context;
	IDirect3DDevice _runtime = nullptr;

};

class CaptureSessionGuard final {
public:
	CaptureSessionGuard() = default;
	~CaptureSessionGuard() {
		if (_pool && _arrivedToken) {
			try {
				_pool.FrameArrived(_arrivedToken);
			} catch (...) {
			}
		}
		if (_item && _closedToken) {
			try {
				_item.Closed(_closedToken);
			} catch (...) {
			}
		}
		if (_session) {
			try {
				_session.Close();
			} catch (...) {
			}
		}
		if (_pool) {
			try {
				_pool.Close();
			} catch (...) {
			}
		}
	}

	CaptureSessionGuard(const CaptureSessionGuard &) = delete;
	CaptureSessionGuard &operator=(const CaptureSessionGuard &) = delete;

	[[nodiscard]] QString init(
			GraphicsCaptureItem item,
			const IDirect3DDevice &device,
			SizeInt32 size) {
		_item = std::move(item);
		try {
			_pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
				device,
				DirectXPixelFormat::B8G8R8A8UIntNormalized,
				2,
				size);
			_session = _pool.CreateCaptureSession(_item);
			_arrivedToken = _pool.FrameArrived(
				[state = _state](auto &&, auto &&) {
					{
						auto lock = std::lock_guard(state->mutex);
						state->notified = true;
					}
					state->cv.notify_one();
				});
			_closedToken = _item.Closed(
				[state = _state](auto &&, auto &&) {
					state->closed.store(true, std::memory_order_release);
					{
						auto lock = std::lock_guard(state->mutex);
						state->notified = true;
					}
					state->cv.notify_one();
				});
			if (const auto s2 = _session.try_as<IGraphicsCaptureSession2>()) {
				s2.IsCursorCaptureEnabled(false);
				_cursorCaptureEnabled = false;
			}
			// Windows 11 桌面进程支持关闭黄色捕获边框，旧版或受限环境自动跳过。
			if (const auto s3 = _session.try_as<IGraphicsCaptureSession3>()) {
				try {
					s3.IsBorderRequired(false);
				} catch (...) {
				}
			}
		} catch (const winrt::hresult_error &e) {
			return formatHResult("Initialize window capture session", e.code());
		}
		return {};
	}

	[[nodiscard]] QString start() const {
		try {
			_session.StartCapture();
		} catch (const winrt::hresult_error &e) {
			return formatHResult("Start window capture", e.code());
		}
		return {};
	}

	[[nodiscard]] QString validate(HWND hwnd) const {
		if (_state->closed.load(std::memory_order_acquire)) {
			return formatHResult("Window capture item closed", E_ABORT);
		}
		return validateWindow(hwnd);
	}

	[[nodiscard]] QString nextFrame(
			HWND hwnd,
			int64 after100ns,
			Direct3D11CaptureFrame *out) const {
		const auto deadline = std::chrono::steady_clock::now() + kFrameTimeout;
		while (true) {
			if (const auto error = validate(hwnd); !error.isEmpty()) {
				return error;
			}
			const auto now = std::chrono::steady_clock::now();
			if (now >= deadline) {
				return formatHResult(
					"Timed out waiting for a new system window frame",
					HRESULT_FROM_WIN32(ERROR_TIMEOUT));
			}
			const auto wait = std::min(
				std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now),
				kPollSlice);
			{
				auto lock = std::unique_lock(_state->mutex);
				_state->cv.wait_for(lock, wait, [&] { return _state->notified; });
				_state->notified = false;
			}
			if (const auto error = validate(hwnd); !error.isEmpty()) {
				return error;
			}
			try {
				while (auto frame = _pool.TryGetNextFrame()) {
					const auto closeOnSkip = gsl::finally([&] {
						if (frame) {
							try {
								frame.Close();
							} catch (...) {
							}
						}
					});
					const auto time = frame.SystemRelativeTime().count();
					if (time >= after100ns) {
						*out = std::move(frame);
						frame = nullptr;
						return {};
					}
				}
			} catch (const winrt::hresult_error &e) {
				return formatHResult("Read next system window frame", e.code());
			}
		}
	}

	[[nodiscard]] bool cursorCaptureEnabled() const {
		return _cursorCaptureEnabled;
	}

private:
	struct SignalState {
		std::mutex mutex;
		std::condition_variable cv;
		bool notified = false;
		std::atomic<bool> closed = false;
	};

	std::shared_ptr<SignalState> _state = std::make_shared<SignalState>();
	GraphicsCaptureItem _item = nullptr;
	Direct3D11CaptureFramePool _pool = nullptr;
	GraphicsCaptureSession _session = nullptr;
	winrt::event_token _arrivedToken{};
	winrt::event_token _closedToken{};
	bool _cursorCaptureEnabled = true;

};

} // namespace

bool isSupported() {
	if (!base::WinRT::Supported() || !resolveApis().ready) {
		return false;
	}
	return base::WinRT::Try([] {
		return GraphicsCaptureSession::IsSupported();
	}).value_or(false);
}

QString validateWindow(HWND hwnd) {
	if (!hwnd || !IsWindow(hwnd)) {
		return formatHResult(
			"Capture target window closed",
			HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE));
	}
	auto pid = DWORD(0);
	if (!GetWindowThreadProcessId(hwnd, &pid)) {
		return formatHResult(
			"Read capture target process",
			HRESULT_FROM_WIN32(GetLastError()));
	}
	if (pid != GetCurrentProcessId()) {
		return formatHResult(
			"Capture target belongs to another process",
			E_ACCESSDENIED);
	}
	if (!IsWindowVisible(hwnd)) {
		return formatHResult("Cannot capture a hidden window", E_ILLEGAL_METHOD_CALL);
	}
	if (IsIconic(hwnd)) {
		return formatHResult("Cannot capture a minimized window", E_ILLEGAL_METHOD_CALL);
	}
	auto cloaked = DWORD(0);
	const auto hr = DwmGetWindowAttribute(
		hwnd,
		DWMWA_CLOAKED,
		&cloaked,
		sizeof(cloaked));
	if (FAILED(hr)) {
		return formatHResult("Read capture target cloaking state", hr);
	}
	if (cloaked != 0) {
		return formatHResult("Cannot capture a DWM-cloaked window", E_ILLEGAL_METHOD_CALL);
	}
	return {};
}

CaptureOutcome captureWindow(HWND hwnd) {
	const auto &apis = resolveApis();
	if (!base::WinRT::Supported() || !apis.ready) {
		return fail("Windows Graphics Capture is unavailable", E_NOTIMPL);
	}
	auto apartment = MtaApartment(apis);
	if (const auto hr = apartment.init(); FAILED(hr)) {
		return fail("Initialize capture WinRT apartment", hr);
	}
	if (const auto error = validateWindow(hwnd); !error.isEmpty()) {
		return failMessage(error);
	}
	auto item = GraphicsCaptureItem(nullptr);
	auto size = SizeInt32{};
	try {
		if (!GraphicsCaptureSession::IsSupported()) {
			return fail("Windows Graphics Capture is unavailable", E_NOTIMPL);
		}
		const auto interop = winrt::get_activation_factory<
			GraphicsCaptureItem,
			IGraphicsCaptureItemInterop>();
		const auto hr = interop->CreateForWindow(
			hwnd,
			winrt::guid_of<IGraphicsCaptureItem>(),
			winrt::put_abi(item));
		if (FAILED(hr) || !item) {
			return fail("Create window capture item", FAILED(hr) ? hr : E_FAIL);
		}
		size = item.Size();
	} catch (const winrt::hresult_error &e) {
		return fail("Create window capture item", e.code());
	}
	if (size.Width <= 0 || size.Height <= 0) {
		return fail("Window capture content is empty", E_FAIL);
	}

	auto device = CaptureDevice();
	if (const auto error = device.init(apis); !error.isEmpty()) {
		return failMessage(error);
	}
	auto session = CaptureSessionGuard();
	if (const auto error = session.init(item, device.runtime(), size);
		!error.isEmpty()) {
		return failMessage(error);
	}
	auto nativeBounds = Bounds();
	auto frameBounds = Bounds();
	auto error = QString();
	if (!readNativeBounds(hwnd, &nativeBounds, &error)
		|| !readFrameBounds(hwnd, &frameBounds, &error)) {
		return failMessage(error);
	}
	if (const auto hr = DwmFlush(); FAILED(hr)) {
		return fail("Flush window composition before capture", hr);
	}
	auto startRelative100ns = int64(0);
	auto startUnixSeconds = 0.;
	if (!readClock(&startRelative100ns, &startUnixSeconds, &error)) {
		return failMessage(error);
	}
	if (const auto startError = session.start(); !startError.isEmpty()) {
		return failMessage(startError);
	}
	auto frame = Direct3D11CaptureFrame(nullptr);
	if (const auto frameError = session.nextFrame(hwnd, startRelative100ns, &frame);
		!frameError.isEmpty()) {
		return failMessage(frameError);
	}
	const auto closeFrame = gsl::finally([&] {
		if (frame) {
			try {
				frame.Close();
			} catch (...) {
			}
		}
	});
	auto contentSize = SizeInt32{};
	auto relative100ns = int64(0);
	try {
		contentSize = frame.ContentSize();
		relative100ns = frame.SystemRelativeTime().count();
	} catch (const winrt::hresult_error &e) {
		return fail("Read captured frame metadata", e.code());
	}
	if (contentSize.Width != size.Width || contentSize.Height != size.Height) {
		return fail(
			"Window resized during capture; request a new screenshot",
			E_ABORT);
	}
	auto image = QImage();
	if (const auto readError = device.readFrame(frame, contentSize, &image);
		!readError.isEmpty()) {
		return failMessage(readError);
	}
	if (const auto postError = session.validate(hwnd); !postError.isEmpty()) {
		return failMessage(postError);
	}
	auto afterNative = Bounds();
	auto afterFrame = Bounds();
	if (!readNativeBounds(hwnd, &afterNative, &error)
		|| !readFrameBounds(hwnd, &afterFrame, &error)) {
		return failMessage(error);
	}
	if (afterNative != nativeBounds || afterFrame != frameBounds) {
		return fail(
			"Window bounds changed during capture; request a new screenshot",
			E_ABORT);
	}
	auto affinity = DWORD(WDA_NONE);
	const auto captureExcluded = GetWindowDisplayAffinity(hwnd, &affinity)
		&& (affinity != WDA_NONE);
	return {
		CapturedWindow{
			.image = std::move(image),
			.capturedAt = startUnixSeconds
				+ double(relative100ns - startRelative100ns) / 10'000'000.,
			.systemRelativeTime100ns = relative100ns,
			.nativeBounds = nativeBounds,
			.frameBounds = frameBounds,
			.cursorCaptureEnabled = session.cursorCaptureEnabled(),
			.captureExcluded = captureExcluded,
		},
		{},
	};
}

} // namespace ExtrasDebug::WindowCapture
#endif // _DEBUG && Q_OS_WIN

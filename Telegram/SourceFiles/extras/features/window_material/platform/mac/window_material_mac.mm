#include "extras/features/window_material/platform/window_material_platform.h"
#include "extras/extras_settings.h"

#include <QtWidgets/QWidget>
#include <Cocoa/Cocoa.h>
#include <objc/message.h>

namespace ExtrasFeatures::WindowMaterial::Platform {
namespace {

[[nodiscard]] bool liquidGlassSupported() {
#if defined(__MAC_26_0)
	if (@available(macOS 26.0, *)) {
		return [NSGlassEffectView class] != nil;
	}
#endif
	return false;
}

[[nodiscard]] bool accessibilityTransparencyBlocked() {
	const auto workspace = NSWorkspace.sharedWorkspace;
	return workspace.accessibilityDisplayShouldReduceTransparency
		|| workspace.accessibilityDisplayShouldIncreaseContrast;
}

#if defined(__MAC_26_0)
constexpr auto kDefaultWindowCornerRadius = CGFloat(16.);

[[nodiscard]] CGFloat resolveCornerRadius(NSWindow *window, NSView *parent) {
	const auto mask = window.styleMask;
	if ((mask & NSWindowStyleMaskFullScreen) != 0
		|| (mask & NSWindowStyleMaskTitled) == 0
		|| !window.hasShadow) {
		return 0.;
	}
	if ([parent respondsToSelector:@selector(cornerRadius)]) {
		const auto radius = ((CGFloat(*)(id, SEL))objc_msgSend)(
			parent,
			@selector(cornerRadius));
		if (radius >= 0.) {
			return radius;
		}
	}
	return kDefaultWindowCornerRadius;
}
#endif

class MacBackend final : public Backend {
public:
	explicit MacBackend(not_null<QWidget*> widget) : _widget(widget) {
	}

	~MacBackend() override {
		clear();
	}

	bool apply(::WindowMaterial mode, bool dark) override {
		if (mode != ::WindowMaterial::LiquidGlass
			|| !liquidGlassSupported()
			|| accessibilityTransparencyBlocked()) {
			clear();
			return false;
		}
#if defined(__MAC_26_0)
		if (@available(macOS 26.0, *)) {
			const auto view = reinterpret_cast<NSView*>(_widget->winId());
			const auto window = view ? view.window : nil;
			const auto parent = view ? view.superview : nil;
			if (!window || !parent) {
				clear();
				return false;
			}
			const auto wasActive = _active;
			if (_window != window || _nativeView != view || _effect.superview != parent) {
				clear();
				_window = window;
				_nativeView = view;
				_opaque = window.opaque;
				_background = [window.backgroundColor retain];
				// 先设为透明窗口，让系统移除默认背板后再挂入玻璃视图。
				window.opaque = NO;
				window.backgroundColor = NSColor.clearColor;
				auto *glass = [[NSGlassEffectView alloc] initWithFrame:view.frame];
				glass.wantsLayer = YES;
				glass.style = NSGlassEffectViewStyleRegular;
				glass.tintColor = nil;
				glass.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
				// 放在 Qt 内容视图下方，保留消息渲染与系统标题栏控件的层级顺序。
				[parent addSubview:glass positioned:NSWindowBelow relativeTo:view];
				_effect = glass;
			}
			const auto radius = resolveCornerRadius(window, parent);
			const auto ordered = [parent.subviews indexOfObject:_effect]
				< [parent.subviews indexOfObject:view];
			if (NSEqualRects(_effect.frame, view.frame)
				&& _active
				&& _dark == dark
				&& _cornerRadius == radius
				&& ordered
				&& !_effect.hidden
				&& !window.opaque
				&& window.backgroundColor.alphaComponent == 0.) {
				return true;
			}
			if (!ordered) {
				[parent addSubview:_effect positioned:NSWindowBelow relativeTo:view];
			}
			auto *glass = static_cast<NSGlassEffectView*>(_effect);
			glass.hidden = NO;
			glass.frame = view.frame;
			glass.style = NSGlassEffectViewStyleRegular;
			glass.tintColor = nil;
			glass.cornerRadius = radius;
			glass.appearance = [NSAppearance appearanceNamed:(dark
				? NSAppearanceNameDarkAqua
				: NSAppearanceNameAqua)];
			window.opaque = NO;
			window.backgroundColor = NSColor.clearColor;
			_active = (_effect.superview == parent);
			_dark = dark;
			_cornerRadius = radius;
			if (!wasActive && _active) {
				[window invalidateShadow];
			}
			return _active;
		}
#endif
		clear();
		return false;
	}

	void release() override {
		clear();
	}

private:
	void clear() {
		const auto wasActive = _active;
		NSWindow * const window = _window;
		_active = false;
		_dark = false;
		_cornerRadius = -1.;
		[_effect removeFromSuperview];
		[_effect release];
		_effect = nil;
		if (window) {
			window.opaque = _opaque;
			window.backgroundColor = _background;
			if (wasActive) {
				[window invalidateShadow];
			}
		}
		_window = nil;
		_nativeView = nil;
		[_background release];
		_background = nil;
	}

	const not_null<QWidget*> _widget;
	NSWindow * __weak _window = nil;
	NSView * __weak _nativeView = nil;
	NSView * _effect = nil;
	NSColor * _background = nil;
	CGFloat _cornerRadius = -1.;
	BOOL _opaque = YES;
	bool _active = false;
	bool _dark = false;
};

} // namespace

std::unique_ptr<Backend> create(not_null<QWidget*> window) {
	return std::make_unique<MacBackend>(window);
}

std::vector<::WindowMaterial> availableModes() {
	return liquidGlassSupported()
		? std::vector{ ::WindowMaterial::Off, ::WindowMaterial::LiquidGlass }
		: std::vector{ ::WindowMaterial::Off };
}

} // namespace ExtrasFeatures::WindowMaterial::Platform

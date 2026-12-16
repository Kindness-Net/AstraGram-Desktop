#include "extras/features/window_material/platform/window_material_platform.h"
#include "extras/extras_settings.h"

#include <QtWidgets/QWidget>
#include <Cocoa/Cocoa.h>

namespace ExtrasFeatures::WindowMaterial::Platform {
namespace {

[[nodiscard]] bool accessibilityTransparencyBlocked() {
	const auto workspace = NSWorkspace.sharedWorkspace;
	return workspace.accessibilityDisplayShouldReduceTransparency
		|| workspace.accessibilityDisplayShouldIncreaseContrast;
}

class MacBackend final : public Backend {
public:
	explicit MacBackend(not_null<QWidget*> widget) : _widget(widget) {
	}

	~MacBackend() override {
		release();
	}

	bool apply(::WindowMaterial mode, bool dark) override {
		if (@available(macOS 10.14, *)) {
			if (mode != ::WindowMaterial::Off && !accessibilityTransparencyBlocked()) {
				// 普通窗口背景是实色，云母使用能透出窗口后方颜色的材质。
				return applyEffect(
					mode == ::WindowMaterial::Mica
						? NSVisualEffectMaterialUnderWindowBackground
						: NSVisualEffectMaterialSidebar,
					dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua);
			}
		}
		release();
		return false;
	}

	void release() override {
		if (!_effect) {
			return;
		}
		[_effect removeFromSuperview];
		[_effect release];
		_effect = nil;
		if (NSWindow *window = _window) {
			window.opaque = _opaque;
			window.backgroundColor = _background;
			[window invalidateShadow];
		}
		_window = nil;
		_nativeView = nil;
		[_background release];
		_background = nil;
	}

private:
	bool applyEffect(NSVisualEffectMaterial material, NSAppearanceName appearance) {
		const auto view = reinterpret_cast<NSView*>(_widget->winId());
		const auto window = view.window;
		const auto parent = view.superview;
		if (!window || !parent) {
			release();
			return false;
		}
		const auto attach = (_window != window)
			|| (_nativeView != view)
			|| (_effect.superview != parent);
		if (attach) {
			release();
			_window = window;
			_nativeView = view;
			_opaque = window.opaque;
			_background = [window.backgroundColor retain];
			_effect = [[NSVisualEffectView alloc] initWithFrame:view.frame];
			_effect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
			_effect.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
		}
		const auto ordered = !attach && [parent.subviews indexOfObject:_effect]
			< [parent.subviews indexOfObject:view];
		if (ordered && !_effect.hidden
			&& NSEqualRects(_effect.frame, view.frame)
			&& _effect.material == material
			&& [_effect.appearance.name isEqualToString:appearance]
			&& !window.opaque
			&& window.backgroundColor.alphaComponent == 0.) {
			return true;
		}
		window.opaque = NO;
		window.backgroundColor = NSColor.clearColor;
		_effect.hidden = NO;
		_effect.frame = view.frame;
		_effect.material = material;
		_effect.appearance = [NSAppearance appearanceNamed:appearance];
		if (!ordered) {
			// 材质始终位于 Qt 内容下方，切换模式时复用同一视图。
			[parent addSubview:_effect positioned:NSWindowBelow relativeTo:view];
			[window invalidateShadow];
		}
		return _effect.superview == parent;
	}

	const not_null<QWidget*> _widget;
	NSWindow * __weak _window = nil;
	NSView * __weak _nativeView = nil;
	NSVisualEffectView *_effect = nil;
	NSColor *_background = nil;
	BOOL _opaque = YES;
};

} // namespace

std::unique_ptr<Backend> create(not_null<QWidget*> window) {
	return std::make_unique<MacBackend>(window);
}

std::vector<::WindowMaterial> availableModes() {
	if (@available(macOS 10.14, *)) {
		return { ::WindowMaterial::Off, ::WindowMaterial::Mica, ::WindowMaterial::Acrylic };
	}
	return { ::WindowMaterial::Off };
}

} // namespace ExtrasFeatures::WindowMaterial::Platform

#pragma once

#include "base/basic_types.h"
#include <memory>
#include <vector>

class QPainter;
class QWidget;
enum class WindowMaterial;

namespace ExtrasFeatures::WindowMaterial::Platform {

class Backend {
public:
	virtual ~Backend() = default;
	[[nodiscard]] virtual bool apply(::WindowMaterial mode, bool dark) = 0;
	// 客户端绘制的材质直接铺在窗口底层，原生材质沿用系统背景和遮罩。
	[[nodiscard]] virtual bool paintBackground(QPainter &painter) {
		return false;
	}

	// 以下供独立面板和菜单使用，平台不支持时保持原样。
	[[nodiscard]] virtual bool panelSupported(::WindowMaterial mode) {
		return false;
	}
	[[nodiscard]] virtual bool setRoundedCorners(bool rounded) {
		return false;
	}
	virtual void activatePopupBackdrop() {
	}
	// 关闭原生材质时仍保留 DWM 透明玻璃框架，避免切换 WS_EX_LAYERED 闪烁。
	virtual void keepTransparentSurface(bool keep) {
	}
	// 撤销全部原生设置，窗口恢复原有的透明绘制方式。
	virtual void release() {
	}
};

[[nodiscard]] std::unique_ptr<Backend> create(not_null<QWidget*> window);
[[nodiscard]] std::vector<::WindowMaterial> availableModes();

} // namespace ExtrasFeatures::WindowMaterial::Platform

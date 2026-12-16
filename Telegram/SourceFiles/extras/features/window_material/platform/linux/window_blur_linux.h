#pragma once

#include <memory>

class QRect;
class QWindow;

namespace ExtrasFeatures::WindowMaterial::Platform {

class WindowBlur {
public:
	virtual ~WindowBlur() = default;
	[[nodiscard]] virtual bool apply(QWindow *window, QRect area) = 0;
};

[[nodiscard]] bool blurSupported();
[[nodiscard]] std::unique_ptr<WindowBlur> createBlur();

} // namespace ExtrasFeatures::WindowMaterial::Platform

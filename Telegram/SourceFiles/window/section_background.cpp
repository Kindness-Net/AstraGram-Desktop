#include "window/section_background.h"

#include "extras/features/window_material/window_material.h"
#include "mainwidget.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme_readability.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"

#include <QtGui/QPainter>

namespace Window {

void PaintSectionBackground(
		not_null<AbstractSectionWidget*> section,
		not_null<Ui::ChatTheme*> theme,
		not_null<QWidget*> target,
		QRect clip) {
	if (ExtrasFeatures::WindowMaterial::isActive(section.get())) {
		return;
	}
	SectionWidget::PaintBackground(section->controller(), theme, target, clip);
}

void PaintChatBackground(
		not_null<AbstractSectionWidget*> section,
		not_null<Ui::ChatTheme*> theme,
		not_null<QWidget*> target,
		QRect clip) {
	const auto style = section->controller()->chatStyle();
	if (style->surface() != Ui::ChatSurface::Page) {
		PaintSectionBackground(section, theme, target, clip);
	} else if (!ExtrasFeatures::WindowMaterial::isActive(section.get())) {
		QPainter(target.get()).fillRect(clip, Ui::PageSurfaceColor(*style));
	}
}

void PaintChatBackdrop(
		QPainter &p,
		not_null<AbstractSectionWidget*> section,
		not_null<Ui::ChatTheme*> theme,
		QRect area) {
	const auto controller = section->controller();
	const auto style = controller->chatStyle();
	if (style->surface() == Ui::ChatSurface::Page) {
		p.fillRect(area, Ui::PageSurfaceColor(*style));
		return;
	}
	const auto content = controller->content();
	const auto fromY = content->backgroundFromY();
	p.save();
	p.translate(0, fromY);
	SectionWidget::PaintBackground(
		p,
		theme,
		QSize(section->width(), content->height()),
		area.translated(0, -fromY),
		controller->isGifPausedAtLeastFor(GifPauseReason::Any));
	p.restore();
}

} // namespace Window

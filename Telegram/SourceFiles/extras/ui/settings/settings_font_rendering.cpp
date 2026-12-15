#include "extras/ui/settings/settings_font_rendering.h"

#ifdef Q_OS_WIN
#include "base/options.h"
#include "core/launcher.h"
#include "extras/extras_font_rendering.h"
#include "extras/ui/settings/settings_extras_utils.h"
#include "lang/lang_keys.h"
#include "settings/settings_builder.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/option_list.h"
#include "ui/wrap/padding_wrap.h"
#include "window/window_session_controller.h"

#include <QtCore/QFile>
#include <QtGui/QPainter>
#include <QtGui/QTextLayout>
#include <private/qfontengine_p.h>
#include <private/qfreetypefontdatabase_p.h>
#include <private/qrawfont_p.h>
#include <private/qwindowsfontdatabase_p.h>
#include <dwrite.h>

namespace Settings {
namespace {

using ExtrasUiSettings::FontRendering;
using ExtrasUiSettings::OptionFontRendering;

QString renderingLabel(FontRendering mode) {
	switch (mode) {
	case FontRendering::Default: return tr::extras_FontDefault(tr::now);
	case FontRendering::Grayscale: return tr::extras_FontRenderingGray(tr::now);
	case FontRendering::Unhinted: return tr::extras_FontRenderingUnhinted(tr::now);
	case FontRendering::Vertical: return tr::extras_FontRenderingVertical(tr::now);
	case FontRendering::Enhanced: return tr::extras_FontRenderingEnhanced(tr::now);
	}
	Unexpected("Invalid font rendering mode");
}

// 只为样张替换字形引擎，保留当前字体回退、排版位置和全局字体缓存。
QRawFont previewFont(const QRawFont &source, bool freeType) {
	const auto engine = QRawFontPrivate::get(source)->fontEngine;
	if (!engine || (engine->type() == QFontEngine::Freetype) == freeType) {
		return source;
	}
	auto result = QRawFont();
	const auto target = QRawFontPrivate::get(result);
	if (freeType) {
		const auto face = engine->faceId();
		auto path = QFile::decodeName(face.filename);
		if (path.isEmpty() && source.familyName() == u"Open Sans"_q) {
			path = u":/gui/fonts/OpenSans-Regular.ttf"_q;
		}
		if (path.isEmpty()) {
			return source;
		}
		// DirectWrite 的 FaceId 只记录路径，字体合集还要从原生字面读取索引。
		const auto index = (engine->type() == QFontEngine::DirectWrite)
			? int(static_cast<IDWriteFontFace*>(engine->handle())->GetIndex())
			: face.index;
		auto file = FontFile{ path, index, face.instanceIndex, {} };
		target->setFontEngine(QFreeTypeFontDatabase().fontEngine(engine->fontDef, &file));
	} else {
		target->setFontEngine(QWindowsFontDatabase::createEngine(
			engine->fontDef,
			source.familyName(),
			QWindowsFontDatabaseBase::defaultVerticalDPI(),
			QWindowsFontDatabaseBase::data()));
	}
	return (result.isValid() && result.familyName() == source.familyName())
		? result
		: source;
}

void addPreview(
		not_null<Ui::GenericBox*> box,
		rpl::producer<FontRendering> modes) {
	const auto preview = box->addRow(object_ptr<Ui::FixedHeightWidget>(
		box, st::messageTextStyle.font->height + 2 * st::boxRowPadding.left()));
	preview->setObjectName(u"fontRendering/preview"_q);
	struct Sample {
		QList<QGlyphRun> runs;
		QList<QGlyphRun> strokes;
		QSize size;
	};
	const auto sample = preview->lifetime().make_state<Sample>();
	std::move(modes) | rpl::on_next([=](FontRendering mode) {
		auto font = st::messageTextStyle.font->f;
		ExtrasUiSettings::applyFontRendering(font, mode);
		const auto freeType = mode != FontRendering::Default
			|| base::options::value<bool>(Core::kOptionFreeType)
			|| base::options::value<bool>(Core::kOptionHighDpiDownscale);
		const auto text = tr::extras_FontRenderingSample(tr::now);
		auto layout = QTextLayout(text, font);
		layout.beginLayout();
		const auto line = layout.createLine();
		layout.endLayout();
		sample->size = line.naturalTextRect().size().toSize();
		sample->runs = line.glyphRuns(-1, -1, QTextLayout::RetrieveAll);
		sample->strokes.clear();
		for (auto &run : sample->runs) {
			run.setRawFont(previewFont(run.rawFont(), freeType));
			if (mode != FontRendering::Enhanced || font.weight() != QFont::Normal) {
				continue;
			}
			const auto indexes = run.stringIndexes();
			if (ranges::any_of(indexes, [&](qsizetype index) {
				return text.at(index).script() == QChar::Script_Han;
			})) {
				sample->strokes.push_back(run);
			}
		}
		preview->update();
	}, preview->lifetime());
	preview->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(preview);
		p.fillRect(preview->rect(), st::windowBgOver);
		p.setPen(st::windowFg);
		const auto at = QPoint(
			(preview->width() - sample->size.width()) / 2,
			(preview->height() - sample->size.height()) / 2);
		for (const auto &run : sample->runs) {
			p.drawGlyphRun(at, run);
		}
		p.setOpacity(ExtrasUiSettings::kHanStrokeOpacity);
		for (const auto &run : sample->strokes) {
			p.drawGlyphRun(at, run);
		}
	}, preview->lifetime());
}

void setupBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setTitle(tr::extras_FontRendering());
	box->setWidth(st::boxWideWidth);
	box->setObjectName(u"fontRendering/settings"_q);
	const auto group = std::make_shared<Ui::RadioenumGroup<FontRendering>>(
		ExtrasUiSettings::savedFontRendering());
	addPreview(box, group->value());
	const auto list = box->addRow(object_ptr<Ui::OptionList>(box));
	for (const auto &choice : ExtrasUiSettings::kFontRenderingChoices) {
		const auto radio = list->addOption(object_ptr<Ui::Radioenum<FontRendering>>(
			list, group, choice.mode, renderingLabel(choice.mode), st::defaultBoxCheckbox));
		radio->setObjectName(u"fontRendering/"_q + choice.key);
	}
	const auto overridden = ExtrasUiSettings::fontRenderingOverride().has_value();
	box->addRow(object_ptr<Ui::FlatLabel>(box, overridden
		? tr::extras_FontRenderingOverride()
		: tr::extras_FontRenderingPreview(), st::boxLabel));
	box->addButton(tr::lng_settings_save(), [=] {
		const auto selected = group->current();
		const auto changed = selected != ExtrasUiSettings::savedFontRendering();
		if (changed) {
			OptionFontRendering.set(ExtrasUiSettings::fontRenderingKey(selected));
		}
		box->closeBox();
		if (changed && !overridden && selected != ExtrasUiSettings::fontRendering()) {
			ShowRestartPrompt(controller);
		}
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

} // namespace

void buildFontRendering(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addButton({
		.id = u"chat/font-rendering"_q,
		.title = tr::extras_FontRendering(),
		.icon = { &st::menuIconFont },
		.label = rpl::single() | rpl::then(OptionFontRendering.changes()) | rpl::map([] {
			return renderingLabel(ExtrasUiSettings::savedFontRendering());
		}),
		.onClick = [=] { controller->show(Box(setupBox, controller)); },
		.keywords = tr::extras_FontRenderingKeywords(tr::now).split(QChar::Space),
	});
}

} // namespace Settings
#endif // Q_OS_WIN

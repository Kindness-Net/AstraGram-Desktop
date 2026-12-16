#include "extras/ui/settings/settings_window_material.h"

#include "base/algorithm.h"
#include "extras/extras_settings.h"
#include "extras/features/window_material/window_material.h"
#include "extras/ui/settings/extras_builder.h"
#include "lang_auto.h"
#include "settings/settings_builder.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"

namespace Settings {
namespace {

WindowMaterial supportedWindowMaterial(WindowMaterial material) {
	for (const auto mode : ExtrasFeatures::WindowMaterial::availableModes()) {
		if (mode == material) {
			return material;
		}
	}
	return WindowMaterial::Off;
}

QString windowMaterialLabel(WindowMaterial material) {
	switch (material) {
	case WindowMaterial::Off: return tr::extras_WindowMaterialOff(tr::now);
	case WindowMaterial::Mica: return tr::extras_WindowMaterialMica(tr::now);
	case WindowMaterial::Acrylic: return tr::extras_WindowMaterialAcrylic(tr::now);
	}
	Unexpected("Invalid window material");
}

} // namespace

void buildWindowMaterial(Builder::SectionBuilder &builder) {
	const auto modes = ExtrasFeatures::WindowMaterial::availableModes();
	if (modes.size() <= 1) {
		return;
	}
	auto &settings = ExtrasSettings::getInstance();
	const auto controller = builder.controller();
	builder.addButton({
		.id = u"chat/window-material"_q,
		.altIds = { u"extras/windowMaterial"_q },
		.title = tr::extras_WindowMaterial(),
		.icon = { &st::menuIconNewWindow },
		.label = settings.windowMaterialValue()
			| rpl::map(supportedWindowMaterial)
			| rpl::map(windowMaterialLabel),
		.onClick = [=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				auto labels = std::vector<QString>();
				auto selected = 0;
				const auto current = supportedWindowMaterial(
					ExtrasSettings::getInstance().windowMaterial());
				for (const auto mode : modes) {
					if (mode == current) {
						selected = int(labels.size());
					}
					labels.push_back(windowMaterialLabel(mode));
				}
				SingleChoiceBox(box, {
					.title = tr::extras_WindowMaterial(),
					.options = labels,
					.initialSelection = selected,
					.callback = [=](int index) {
						ExtrasSettings::getInstance().setWindowMaterial(modes[index]);
					},
				});
				box->addRow(object_ptr<Ui::FlatLabel>(
					box,
					tr::extras_WindowMaterialDescription(),
					st::boxLabel));
			}));
		},
		.keywords = tr::extras_WindowMaterialSearchKeywords(tr::now).split(' '),
	});
	if (!base::contains(modes, WindowMaterial::Acrylic)) {
		return;
	}
	builder.scope([&] {
		ExtrasBuilder::ExtrasSectionBuilder(builder).addSlider({
			.id = u"extras/acrylicTransparency"_q,
			.title = tr::extras_AcrylicTransparency(),
			.steps = 102,
			.current = settings.acrylicTransparency(),
			.indexToValue = [](int index) { return index - 1; },
			.onChanged = [&settings](int value) {
				settings.previewAcrylicTransparency(value);
			},
			.onFinalChanged = [&settings](int value) {
				settings.setAcrylicTransparency(value);
			},
			.formatLabel = [](int value) {
				return (value < 0)
					? tr::extras_AcrylicTransparencyDefault(tr::now)
					: QString::number(value) + u'%';
			},
		});
	}, settings.windowMaterialValue() | rpl::map([](WindowMaterial mode) {
		return mode == WindowMaterial::Acrylic;
	}));
}

} // namespace Settings

#include "extras/ui/settings/settings_message_font.h"

#include "extras/extras_settings.h"
#include "extras/ui/settings/extras_builder.h"
#include "extras/ui/settings/settings_extras_utils.h"
#include "lang/lang_keys.h"
#include "settings/settings_builder.h"

namespace Settings {

void buildMessageFontSize(
		Builder::SectionBuilder &builder,
		Fn<void(int)> preview) {
	using namespace ExtrasUiSettings;
	const auto controller = builder.controller();
	auto extras = ExtrasBuilder::ExtrasSectionBuilder(builder);
	extras.addSlider({
		.id = u"extras/messageFontSize"_q,
		.title = tr::extras_MessageFontSize(),
		.steps = kMaxMessageFontSize - kMinMessageFontSize + 1,
		.current = ExtrasSettings::getInstance().messageFontSize()
			- kMinMessageFontSize,
		.indexToValue = [](int index) { return index; },
		.onChanged = [=](int index) {
			preview(kMinMessageFontSize + index);
		},
		.onFinalChanged = [=](int index) {
			const auto size = kMinMessageFontSize + index;
			preview(size);
			auto &settings = ExtrasSettings::getInstance();
			if (settings.messageFontSize() == size) {
				return;
			}
			settings.setMessageFontSize(size);
			ShowRestartPrompt(controller);
		},
		.formatLabel = [](int index) {
			return QString::number(kMinMessageFontSize + index);
		},
		.keywords = tr::extras_MessageFontSizeSearchKeywords(tr::now).split(' '),
	});
	builder.addSkip();
	builder.addDividerText(tr::extras_MessageFontSizeDescription());
	builder.addSkip();
}

} // namespace Settings

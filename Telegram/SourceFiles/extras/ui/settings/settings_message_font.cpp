#include "extras/ui/settings/settings_message_font.h"

#include "extras/extras_settings.h"
#include "extras/ui/settings/extras_builder.h"
#include "extras/ui/settings/settings_extras_utils.h"
#include "lang/lang_keys.h"
#include "settings/settings_builder.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/text/text.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtGui/QPaintEvent>

namespace Settings {
namespace {

class FontPreview final : public Ui::RpWidget {
public:
	FontPreview(QWidget *parent, int size)
	: RpWidget(parent)
	, _text(st::msgMinWidth) {
		setObjectName(u"messageFont/preview"_q);
		setFontSize(size);
	}

	void setFontSize(int size) {
		_style.font = style::font(
			style::ConvertScale(size),
			st::normalFont->flags(),
			st::normalFont->family());
		_style.pre.header = style::ConvertScale(
			20 + size - ExtrasUiSettings::kDefaultMessageFontSize);
		_text.setText(_style, tr::extras_MessageFontSizePreview(tr::now));
		resizeToWidth(width());
		update();
	}

protected:
	int resizeGetHeight(int width) override {
		const auto padding = st::msgPadding;
		return padding.top() + _text.countHeight(std::max(
			1, width - padding.left() - padding.right())) + padding.bottom();
	}

	void paintEvent(QPaintEvent *event) override {
		auto p = Painter(this);
		p.setClipRect(event->rect());
		p.setPen(st::historyTextInFg);
		const auto padding = st::msgPadding;
		_text.drawLeft(p, padding.left(), padding.top(),
			width() - padding.left() - padding.right(), width());
	}

private:
	style::TextStyle _style = st::messageTextStyle;
	Ui::Text::String _text;
};

void setupFontSizeBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	using namespace ExtrasUiSettings;
	box->setTitle(tr::extras_MessageFontSize());
	box->setObjectName(u"messageFont/settings"_q);
	box->setWidth(st::boxWideWidth);
	const auto selected = box->lifetime().make_state<int>(
		ExtrasSettings::getInstance().messageFontSize());
	const auto preview = box->addRow(object_ptr<FontPreview>(box, *selected));
	auto builder = Builder::SectionBuilder(Builder::WidgetContext{
		.container = box->verticalLayout(),
		.controller = controller,
		.cardLayout = false,
	});
	auto extras = ExtrasBuilder::ExtrasSectionBuilder(builder);
	const auto change = [=](int index) {
		*selected = kMinMessageFontSize + index;
		preview->setFontSize(*selected);
	};
	extras.addSlider({
		.id = u"messageFont/size"_q,
		.title = tr::extras_MessageFontSize(),
		.steps = kMaxMessageFontSize - kMinMessageFontSize + 1,
		.current = *selected - kMinMessageFontSize,
		.indexToValue = [](int index) { return index; },
		.onChanged = change,
		.onFinalChanged = change,
		.formatLabel = [](int index) {
			return QString::number(kMinMessageFontSize + index);
		},
	});
	builder.addDividerText(tr::extras_MessageFontSizeDescription());
	const auto save = [=](int size) {
		auto &settings = ExtrasSettings::getInstance();
		const auto changed = settings.messageFontSize() != size;
		settings.setMessageFontSize(size);
		box->closeBox();
		if (changed) {
			ShowRestartPrompt(controller);
		}
	};
	box->addButton(tr::lng_settings_save(), [=] { save(*selected); });
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	box->addLeftButton(tr::extras_BoxActionReset(), [=] {
		save(kDefaultMessageFontSize);
	});
}

} // namespace

void buildMessageFontSize(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addButton({
		.id = u"extras/messageFontSize"_q,
		.title = tr::extras_MessageFontSize(),
		.icon = { &st::menuIconFont },
		.label = ExtrasSettings::getInstance().messageFontSizeValue()
			| rpl::map([](int size) { return QString::number(size); }),
		.onClick = [=] {
			controller->show(Box(setupFontSizeBox, controller));
		},
		.keywords = tr::extras_MessageFontSizeSearchKeywords(tr::now).split(' '),
	});
}

} // namespace Settings

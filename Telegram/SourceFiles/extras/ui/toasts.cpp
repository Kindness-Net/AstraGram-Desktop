#include "extras/ui/toasts.h"

#include "base/flat_map.h"
#include "base/timer.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "styles/style_chat.h"
#include "ui/layers/show.h"
#include "ui/widgets/buttons.h"

#include <algorithm>
#include <memory>

namespace Extras::Ui {
namespace {

struct PendingUndoToast {
	base::weak_ptr<::Ui::Toast::Instance> toast;
	Fn<void()> cancel;
};

base::flat_map<Main::Session*, PendingUndoToast> PendingUndoToasts;

struct PendingUndoState {
	rpl::variable<int> seconds = 5;
	base::Timer timer;
	bool pending = true;
};

} // namespace

void ShowToastWithAction(
		::Ui::Toast::Config &&config,
		const QString &buttonText,
		Fn<void()> callback) {
	const auto st = std::make_shared<style::Toast>(*config.st);
	st->padding.setRight(st::historyPremiumViewSet.style.font->width(buttonText)
		- st::historyPremiumViewSet.width);
	config.st = st.get();
	config.acceptinput = true;

	const auto weak = ::Ui::Toast::Show(std::move(config));
	const auto strong = weak.get();
	if (!strong) {
		return;
	}
	const auto widget = strong->widget();
	widget->lifetime().add([st] {});
	const auto hideToast = [weak] {
		if (const auto strong = weak.get()) {
			strong->hideAnimated();
		}
	};

	const auto clickableBackground = ::Ui::CreateChild<::Ui::AbstractButton>(
		widget.get());
	clickableBackground->setPointerCursor(false);
	clickableBackground->setAcceptBoth();
	clickableBackground->show();
	clickableBackground->addClickHandler([=](Qt::MouseButton button) {
		if (button == Qt::RightButton) {
			hideToast();
		}
	});

	const auto button = ::Ui::CreateChild<::Ui::RoundButton>(
		widget.get(),
		rpl::single(buttonText),
		st::historyPremiumViewSet);
	button->show();
	rpl::combine(
		widget->sizeValue(),
		button->sizeValue()
	) | rpl::on_next([=](QSize outer, QSize inner) {
		button->moveToRight(
			0,
			(outer.height() - inner.height()) / 2,
			outer.width());
		clickableBackground->resize(outer);
	}, widget->lifetime());

	button->setClickedCallback([=] {
		callback();
		hideToast();
	});
}

void ShowUndoCountdownToast(UndoCountdownToastArgs &&args) {
	if (!args.show) {
		return;
	}
	const auto session = args.session;
	if (const auto i = PendingUndoToasts.find(session);
			i != end(PendingUndoToasts)) {
		i->second.cancel();
	}

	const auto initialSeconds = std::max(
		1,
		int((args.duration + 999) / 1000));
	const auto &st = st::historyPremiumToast;
	const auto undoText = tr::extras_DeleteOwnMessagesUndo(
		tr::now,
		lt_seconds,
		QString::number(initialSeconds));
	const auto buttonWidth = st::historyPremiumViewSet.style.font->width(undoText)
		- st::historyPremiumViewSet.width;
	const auto toast = args.show->showToast({
		.text = std::move(args.text),
		.padding = rpl::single(QMargins(0, 0, buttonWidth - st.padding.right(), 0)),
		.st = &st,
		.attach = RectPart::Bottom,
		.acceptinput = true,
		.infinite = true,
	});
	const auto strong = toast.get();
	if (!strong) {
		return;
	}
	const auto widget = strong->widget();
	if (!args.toastObjectName.isEmpty()) {
		widget->setObjectName(args.toastObjectName);
	}
	widget->lifetime().add([=] {
		const auto i = PendingUndoToasts.find(session);
		if (i != end(PendingUndoToasts) && i->second.toast.get() == toast.get()) {
			PendingUndoToasts.erase(i);
		}
	});
	const auto state = widget->lifetime().make_state<PendingUndoState>();
	state->seconds = initialSeconds;
	const auto finish = crl::now() + args.duration;
	const auto hide = [=] {
		state->pending = false;
		state->timer.cancel();
		if (const auto strong = toast.get()) {
			strong->hideAnimated();
		}
	};
	PendingUndoToasts[session] = { toast, hide };
	const auto button = ::Ui::CreateChild<::Ui::RoundButton>(
		widget,
		tr::extras_DeleteOwnMessagesUndo(
			lt_seconds,
			state->seconds.value() | rpl::map([](int seconds) {
				return QString::number(seconds);
			})),
		st::historyPremiumViewSet);
	if (!args.buttonObjectName.isEmpty()) {
		button->setObjectName(args.buttonObjectName);
	}
	button->setClickedCallback(hide);
	button->show();
	rpl::combine(widget->sizeValue(), button->sizeValue())
		| rpl::on_next([=](QSize outer, QSize inner) {
			button->moveToRight(
				0,
				(outer.height() - inner.height()) / 2,
				outer.width());
		}, widget->lifetime());

	const auto weakSession = base::make_weak(session);
	auto onTimeout = std::move(args.onTimeout);
	state->timer.setCallback([=, onTimeout = std::move(onTimeout)] {
		const auto left = finish - crl::now();
		if (left > 0) {
			state->seconds = int((left + 999) / 1000);
			state->timer.callOnce((left - 1) % 1000 + 1, Qt::PreciseTimer);
			return;
		}
		if (!state->pending) {
			return;
		}
		hide();
		button->setDisabled(true);
		if (!weakSession) {
			return;
		}
		if (onTimeout) {
			onTimeout();
		}
	});
	state->timer.callOnce(1000, Qt::PreciseTimer);
}

}

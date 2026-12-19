#pragma once

#include "ui/toast/toast.h"

#include <memory>

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class Show;
} // namespace Ui

namespace Extras::Ui {

struct UndoCountdownToastArgs {
	std::shared_ptr<::Ui::Show> show;
	not_null<Main::Session*> session;
	TextWithEntities text;
	QString toastObjectName;
	QString buttonObjectName;
	Fn<void()> onTimeout;
	crl::time duration = crl::time(5000);
};

void ShowToastWithAction(
	::Ui::Toast::Config &&config,
	const QString &buttonText,
	Fn<void()> callback);

// 倒计时结束才执行回调；撤销、新提示覆盖或提示条销毁会取消等待。
void ShowUndoCountdownToast(UndoCountdownToastArgs &&args);

}

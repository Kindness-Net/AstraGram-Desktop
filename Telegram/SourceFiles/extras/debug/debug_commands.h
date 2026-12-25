#pragma once

#include <QString>
#include <QStringList>

namespace ExtrasDebug {

struct Result {
	bool ok = false;
	QString payload;
	Fn<void()> afterReply;
	// 非空时由调用方保持串行占位，后台完成后切回主线程回写同一条响应。
	Fn<void(Fn<void(Result)>)> asyncRun;

	[[nodiscard]] static Result Ok(QString payload = {}, Fn<void()> afterReply = {}) {
		return { true, std::move(payload), std::move(afterReply), {} };
	}
	[[nodiscard]] static Result Err(QString reason) {
		return { false, std::move(reason), {}, {} };
	}
	[[nodiscard]] static Result Async(Fn<void(Fn<void(Result)>)> runner) {
		return { true, {}, {}, std::move(runner) };
	}
};

// 在主线程同步执行一条指令。未知指令返回 Err，不抛异常。
[[nodiscard]] Result Execute(const QString &command, const QStringList &args);

// 所有已注册指令的名字，供 help 使用。
[[nodiscard]] QStringList CommandNames();

} // namespace ExtrasDebug

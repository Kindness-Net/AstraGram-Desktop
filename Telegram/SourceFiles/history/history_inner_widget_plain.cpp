/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/history_inner_widget.h"

#include "base/qt/qt_key_modifiers.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_widget.h"
#include "history/view/history_view_about_view.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_element_overlay.h"
#include "history/view/history_view_item_animation.h"
#include "history/view/history_view_plain_run.h"
#include "history/view/history_view_reply_button.h"
#include "history/view/reactions/history_view_reactions_button.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "window/section_widget.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"

#include "styles/style_basic.h"
#include "styles/style_chat.h"

void HistoryMainElementDelegateMixin::setPlainMode(
		not_null<History*> history,
		bool plain) {
	if (std::exchange(_plain, plain) == plain) {
		return;
	}
	// 主视图随历史保留，切换样式时也要更新尚未滚入视口的消息。
	for (const auto &block : history->blocks) {
		for (const auto &view : block->messages) {
			view->refreshBubbleless();
			view->setPendingResize();
		}
	}
	_attachmentsFrom = 0;
}

void HistoryMainElementDelegateMixin::invalidateAttachments(
		not_null<const HistoryView::Element*> view) {
	const auto index = view->block()->indexInHistory();
	if (!_attachmentsFrom || *_attachmentsFrom > index) {
		_attachmentsFrom = index;
	}
	view->history()->setHasPendingResizedItems();
}

void HistoryMainElementDelegateMixin::refreshAttachments(
		not_null<History*> history) {
	const auto from = base::take(_attachmentsFrom);
	if (!from || *from >= int(history->blocks.size())) {
		return;
	}
	// 插入完成后索引才稳定。从受影响块之前的组首开始，不跨迁移边界。
	auto first = history->blocks[*from]->messages.front().get();
	if (const auto previous = first->previousInBlocks()) {
		first = previous;
		while (first->isHidden() || first->data()->isEmpty()
				|| first->isAttachedToPrevious()) {
			const auto before = first->previousInBlocks();
			if (!before) {
				break;
			}
			first = before;
		}
	}
	while (first && (first->isHidden() || first->data()->isEmpty())) {
		first = first->nextInBlocks();
	}
	if (!first) {
		return;
	}
	first->setAttachToPrevious(false);
	auto run = HistoryView::PlainRun(_plain.value_or(false), first);
	auto previous = first;
	while (const auto next = previous->nextDisplayedInBlocks()) {
		run.attach(previous, next);
		previous = next;
	}
	previous->setAttachToNext(false);
}

void HistoryInner::setupChatStyle() {
	rpl::combine(
		_controller->adaptive().chatWideValue(),
		Core::App().settings().plainModeValue()
	) | rpl::on_next([=](bool wide, bool plain) {
		_isChatWide = wide && !plain;
		if (_overlayHost) {
			_overlayHost->hide();
		}
		const auto changed = _elementDelegate->elementBubblelessIncoming() != plain;
		_history->delegateMixin()->setPlainMode(_history, plain);
		if (_migrated) {
			_migrated->delegateMixin()->setPlainMode(_migrated, plain);
		}
		if (!changed || !_theme || _widget->_list != this) {
			return;
		}
		if (!_widget->isHidden()) {
			applyChatStyle();
		}
		if (_aboutView && _aboutView->view()) {
			_aboutView->view()->setPendingResize();
		}
		_reactionsManager->updateButton({});
		_replyButtonManager->updateButton({});
		markReadMetricsStale();
		_widget->resetFrostedBackground();
		_widget->updateHistoryGeometry();
		_widget->update();
		update();
		mouseActionUpdate();
	}, lifetime());

	Window::ChatThemeValueFromPeer(
		_controller,
		_peer
	) | rpl::on_next([=](std::shared_ptr<Ui::ChatTheme> &&theme) {
		const auto initial = !_theme;
		_theme = std::move(theme);
		if (initial || !_widget->isHidden()) {
			applyChatStyle();
		}
	}, lifetime());
	Assert(_theme != nullptr);
	_widget->shownValue() | rpl::skip(1) | rpl::on_next([=](bool shown) {
		if (shown) {
			applyChatStyle();
		}
	}, lifetime());
}

void HistoryInner::applyChatStyle() {
	_controller->setChatStyleTheme(
		_theme,
		_elementDelegate->elementBubblelessIncoming()
			? Ui::ChatSurface::Page
			: Ui::ChatSurface::Wallpaper);
}

int HistoryInner::itemVisualTop(not_null<const Element*> view) const {
	const auto top = itemTop(view);
	if (top < 0 || !view->block()) {
		return top;
	}
	auto result = top;
	for (const auto &gap : collapseGaps()) {
		if (top >= gap.absY) {
			result += gap.height;
		}
	}
	return result + int(std::round(itemRevealState(view->data()).shift));
}

auto HistoryInner::lookupItemByVisualPoint(QPoint point) const -> Element* {
	adjustCurrent(point.y());
	const auto row = _curHistory
		? _curHistory->blocks[_curBlock]->messages[_curItem].get()
		: nullptr;
	if (!row) {
		return nullptr;
	}
	const auto contains = [&](not_null<Element*> view) {
		if (view->isHidden() || (view->history() == _history
				&& point.y() < historyDrawTop())) {
			return false;
		}
		const auto y = point.y() - itemVisualTop(view);
		return (y >= 0 && y < view->height())
			&& itemRevealOpacity(view->data()) > 0.;
	};
	if (_widget->_itemRevealAnimations.empty()) {
		return contains(row) ? row : nullptr;
	}
	// 只有入场项会离开原行。重叠时先按内容命中，再按绘制顺序选最上层。
	auto result = (Element*)nullptr;
	auto inside = false;
	const auto consider = [&](Element *view) {
		if (!view || !contains(view)) {
			return;
		}
		const auto local = mapPointToItem(point, view);
		const auto hit = view->pointState(local) != PointState::Outside
			|| (view->hasPlainNameLine() && view->plainUserpicGeometry().contains(local));
		if (!result || (hit != inside ? hit : itemTop(view) > itemTop(result))) {
			result = view;
			inside = hit;
		}
	};
	consider(row);
	for (const auto &[item, animation] : _widget->_itemRevealAnimations) {
		if (item->mainView() != row) {
			consider(item->mainView());
		}
	}
	return result;
}

bool HistoryInner::textUnderReactionButton(Element *view, QPoint point) const {
	if (!view || !view->bubbleless() || !_useCornerReaction
		|| _reactionsManager->overExpandedButton(point)) {
		return false;
	}
	const auto local = mapPointToItem(point, view);
	const auto params = reactionButtonParameters(view, local, TextState());
	auto button = QRect(QPoint(), st::reactionCornerSize);
	button.moveCenter(params.center);
	if (!params.context || !button.contains(params.pointer)) {
		return false;
	}
	auto request = StateRequest();
	const auto alt = base::IsAltPressed();
	if (alt) {
		request.flags &= ~Ui::Text::StateRequest::Flag::LookupLink;
	}
	const auto state = view->textState(local, request);
	return state.overMessageText && (state.link || alt);
}

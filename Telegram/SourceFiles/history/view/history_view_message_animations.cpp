/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/history_view_message.h"
#include "history/view/history_view_message_internal.h"
#include "history/view/media/history_view_media_unwrapped.h"

#include "extras/features/message_locate/message_locate.h"

#include "ui/chat/message_bubble.h"

#include "api/api_suggest_post.h"
#include "api/api_transcribes.h"
#include "base/qt/qt_key_modifiers.h"
#include "base/options.h"
#include "boxes/premium_preview_box.h"
#include "boxes/share_box.h"
#include "core/application.h"
#include "core/click_handler_types.h" // ClickHandlerContext
#include "core/ui_integration.h"
#include "core/update_checker.h"
#include "history/view/media/history_view_media_generic.h"
#include "history/view/media/history_view_suggest_decision.h"
#include "history/view/media/history_view_web_page.h"
#include "history/view/reactions/history_view_reactions.h"
#include "history/view/reactions/history_view_reactions_button.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_group_call_bar.h" // UserpicInRow.
#include "history/view/history_view_name_line.h"
#include "history/view/history_view_plain_lines.h"
#include "history/view/history_view_reply.h"
#include "history/view/history_view_reply_button.h"
#include "history/view/history_view_rich_quote.h"
#include "history/view/history_view_summary_header.h"
#include "history/view/history_view_transcribe_button.h"
#include "history/view/history_view_view_button.h" // ViewButton.
#include "history/view/history_view_visit_actions.h"
#include "history/history.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "iv/markdown/iv_markdown_article_text.h"
#include "iv/markdown/iv_markdown_prepare_links.h"
#include "iv/iv_instance.h"
#include "iv/iv_rich_page.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/chat/torn_edge.h"
#include "ui/effects/reaction_fly_animation.h"
#include "ui/effects/ripple_animation.h"
#include "ui/text/text_custom_emoji.h"
#include "ui/text/text_extended_data.h"
#include "ui/text/text_utilities.h"
#include "ui/power_saving.h"
#include "ui/item_text_options.h"
#include "ui/rect.h"
//#include "ui/round_rect.h"
#include "api/api_rich_tasks.h"
#include "apiwrap.h"
#include "data/components/factchecks.h"
#include "data/components/sponsored_messages.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_forum_topic.h"
#include "data/data_message_reactions.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "settings/sections/settings_premium.h"
#include "ui/text/text_options.h"
#include "ui/painter.h"
#include "ui/unread_badge.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_chat_style.h"
#include "styles/style_dialogs.h"
#include "styles/style_iv.h"
#include "styles/style_polls.h"
#include "styles/style_widgets.h"

// AyuGram includes
#include "extras/extras_settings.h"
#include "extras/ui/components/bubble_transition.h"
#include "extras/features/filters/filters_controller.h"
#include "extras/features/message_shot/message_shot.h"
#include "styles/style_extras_icons.h"


namespace HistoryView {
namespace {

constexpr auto kFullLineAppearDuration = crl::time(300);
constexpr auto kFullLineAppearFinalDuration = crl::time(120);
constexpr auto kLineHeightAppearDuration = crl::time(100);
constexpr auto kLineHeightAppearFinalDuration = crl::time(60);
constexpr auto kMinWidthAppearDuration = crl::time(160);

[[nodiscard]] int RevealLineRight(const Ui::Text::LineLayoutInfo &line) {
	return line.left + line.width;
}

void MergeTrailingSkipOnlyLine(
		std::vector<Ui::Text::LineLayoutInfo> &lines,
		int skipWidth,
		int skipHeight) {
	if (lines.size() < 2) {
		return;
	}
	const auto &last = lines.back();
	const auto &prev = lines[lines.size() - 2];
	if (last.width == skipWidth && last.bottom - prev.bottom == skipHeight) {
		const auto bottom = last.bottom;
		lines.pop_back();
		lines.back().bottom = bottom;
	}
}

} // namespace

bool Message::textAppearValidate() {
	while (true) {
		if (!textAppearCheckLine()) {
			return false;
		}
		// textAppearCheckLine() may have reallocated the composer block.
		const auto appearing = Get<TextAppearing>();
		if (!appearing) {
			return false;
		} else if (!appearing->use
			|| appearing->widthAnimation.animating()
			|| appearing->heightAnimation.animating()) {
			return true;
		}
		++appearing->shownLine;
		appearing->revealedLineWidth = 0;
		appearing->startLineWidth = 0;
		appearing->targetLineWidth = 0;
	}
}

bool Message::textAppearCheckLine() {
	auto appearing = Get<TextAppearing>();
	if (!appearing) {
		return false;
	}
	const auto recount = !appearing->geometryValid;
	if (recount) {
		appearing->geometryValid = true;

		// validateText() can add or remove runtime components, which
		// reallocates the composer data block and frees the old one, so
		// every TextAppearing pointer taken before it is dangling after.
		validateText();
		appearing = Get<TextAppearing>();
		if (!appearing) {
			return false;
		}
		if (const auto rich = richpage()) {
			const auto articleWidth = richPageWidthFor(appearing->textWidth);
			appearing->lines = rich->article.countRevealLinesGeometry(
				articleWidth);
			if (appearing->lines.empty()) {
				// textHeightFor() calls validateText() as well.
				const auto height = textHeightFor(appearing->textWidth);
				const auto width = std::max(textRealWidth(), 1);
				appearing = Get<TextAppearing>();
				if (!appearing) {
					return false;
				}
				if (height > 0) {
					appearing->lines.push_back({
						.left = 0,
						.width = width,
						.bottom = height,
						.rtl = false,
						.baseline = height,
					});
				}
			} else {
				// Reveal heights are text-area based, article lines are not.
				const auto skips = rich->edgeSkips();
				for (auto &line : appearing->lines) {
					line.bottom += skips.top();
				}
				if (rich->article.hasSkipBlock()) {
					MergeTrailingSkipOnlyLine(
						appearing->lines,
						skipBlockWidth(),
						skipBlockHeight());
				}
				auto &last = appearing->lines.back();
				last.bottom = std::max(
					last.bottom,
					(skips.top()
						+ rich->article.resizeGetHeight(articleWidth)
						+ skips.bottom()));
			}
		} else {
			appearing->lines = text().countLinesGeometry(
				appearing->textWidth);
			if (text().hasSkipBlock()) {
				MergeTrailingSkipOnlyLine(
					appearing->lines,
					skipBlockWidth(),
					skipBlockHeight());
			}
		}
	}
	if (recount && appearing->finishOnRecount && !appearing->lines.empty()) {
		const auto &last = appearing->lines.back();
		appearing->finishOnRecount = false;
		appearing->shownLine = int(appearing->lines.size()) - 1;
		appearing->revealedLineWidth = appearing->targetLineWidth = last.width;
		appearing->shownWidth = textRealWidth();
		appearing->shownHeight = appearing->targetHeight = last.bottom
			+ (richPageInfoRow() ? skipBlockHeight() : 0);
		appearing->widthAnimation.stop();
		appearing->heightAnimation.stop();
	}
	const auto lines = int(appearing->lines.size());
	const auto shown = appearing->shownLine;
	const auto line = (shown < lines) ? &appearing->lines[shown] : nullptr;
	const auto finalLineHeight = line
		? (richPageInfoRow() && (shown + 1 == lines)
			? line->bottom + skipBlockHeight()
			: line->bottom)
		: 0;
	const auto use = appearing->use = !anim::Disabled()
		&& line
		&& ((shown + 1 < lines)
			|| (shown + 1 == lines
				&& ((appearing->revealedLineWidth < line->width)
					|| (appearing->shownHeight < finalLineHeight))));
	if (!use) {
		if (!line) {
			// 已到最后一行，宽度计算不能继续访问后续行。
			appearing->widthAnimation.stop();
			appearing->heightAnimation.stop();
		}
		if (data()->isRegular()) {
			// We are inside these animations' tick, can't destroy them now.
			crl::on_main(this, [=] {
				if (Has<TextAppearing>() && !Get<TextAppearing>()->use) {
					RemoveComponents(TextAppearing::Bit());
				}
			});
			return false;
		} else if (recount && lines) {
			appearing->shownLine = lines - 1;
			const auto &line = appearing->lines.back();
			appearing->revealedLineWidth = line.width;
			appearing->shownWidth = textRealWidth();
			appearing->shownHeight = line.bottom
				+ (richPageInfoRow() ? skipBlockHeight() : 0);
			appearing->widthAnimation.stop();
			appearing->heightAnimation.stop();
		}
		return true;
	}
	if (appearing->targetLineWidth != line->width) {
		if (appearing->revealedLineWidth >= line->width) {
			appearing->widthAnimation.stop();
			appearing->revealedLineWidth
				= appearing->targetLineWidth
				= line->width;
		} else {
			textAppearStartWidthAnimation(appearing);
		}
	}
	const auto targetHeight = textAppearTargetHeight(appearing);
	if (appearing->targetHeight != targetHeight) {
		if (!shown) {
			appearing->shownHeight = appearing->lines.front().bottom
				+ (appearing->lines.size() > 1 ? skipBlockHeight() : 0);
		}
		if (appearing->shownHeight >= targetHeight) {
			appearing->heightAnimation.stop();
			appearing->shownHeight = appearing->targetHeight = targetHeight;
		} else {
			const auto widthStart = appearing->startLineWidth;
			const auto widthTarget = appearing->targetLineWidth;
			const auto width = appearing->revealedLineWidth;
			const auto progress = (width >= widthTarget)
				? 1.
				: (width - widthStart) / float64(widthTarget - widthStart);
			const auto left = (1. - progress) * appearing->widthDuration;
			const auto duration = appearing->finalizing
				? kLineHeightAppearFinalDuration
				: kLineHeightAppearDuration;
			if (appearing->heightAnimation.animating()
				|| !appearing->widthAnimation.animating()
				|| left <= duration) {
				textAppearStartHeightAnimation(appearing, targetHeight);
			}
		}
	}
	return true;
}

void Message::textAppearStartWidthAnimation(
		not_null<TextAppearing*> appearing) {
	Expects(appearing->use);

	const auto shown = appearing->shownLine;
	const auto lines = int(appearing->lines.size());
	const auto lineWidth = appearing->lines[shown].width;
	const auto lineDuration = appearing->finalizing
		? kFullLineAppearFinalDuration
		: kFullLineAppearDuration;
	const auto computed = (shown + 1 == lines)
		? lineDuration
		: std::max(
			lineDuration * lineWidth / st::msgMaxWidth,
			crl::time(10));
	const auto duration = std::exchange(appearing->startedForText, true)
		? computed
		: std::max(computed, kMinWidthAppearDuration);
	appearing->widthDuration = duration;
	const auto from
		= appearing->startLineWidth
		= appearing->revealedLineWidth;
	const auto to = appearing->targetLineWidth = lineWidth;

	Assert(from < to);
	appearing->widthAnimation.start([=] {
		textAppearWidthCallback();
	}, from, to, duration, anim::linear);
}

void Message::textAppearStartHeightAnimation(
		not_null<TextAppearing*> appearing,
		int targetHeight) {
	Expects(appearing->use);

	const auto from = appearing->shownHeight;
	const auto to = appearing->targetHeight = targetHeight;
	const auto duration = appearing->finalizing
		? kLineHeightAppearFinalDuration
		: kLineHeightAppearDuration;
	appearing->heightAnimation.start([=] {
		textAppearHeightCallback();
	}, from, to, duration, anim::easeOutCubic);
}

int Message::textAppearTargetHeight(
		not_null<TextAppearing*> appearing) const {
	const auto next = appearing->shownLine + 1;
	const auto lines = int(appearing->lines.size());
	if (next + 1 >= lines) {
		return appearing->lines.back().bottom
			+ (richPageInfoRow() ? skipBlockHeight() : 0);
	}
	const auto &line = appearing->lines[next];
	const auto bottom = line.bottom;
	const auto rich = hasRichPage();
	const auto nextWidth = rich ? RevealLineRight(line) : line.width;
	const auto available = std::max(
		(rich
			? RevealLineRight(appearing->lines[appearing->shownLine])
			: appearing->lines[appearing->shownLine].width),
		appearing->shownWidth);
	if (nextWidth + skipBlockWidth() <= available && !line.rtl) {
		return bottom;
	}
	return bottom + skipBlockHeight();
}

void Message::textAppearWidthCallback() {
	const auto appearing = Get<TextAppearing>();
	if (!appearing) {
		return;
	}
	const auto now = int(base::SafeRound(
		appearing->widthAnimation.value(appearing->targetLineWidth)));
	if (now != appearing->revealedLineWidth) {
		appearing->revealedLineWidth = now;
		const auto &line = appearing->lines[appearing->shownLine];
		if (line.rtl) {
			appearing->shownWidth = textRealWidth();
		} else {
			const auto shownWidth = hasRichPage()
				? line.left + now + skipBlockWidth()
				: now + skipBlockWidth();
			appearing->shownWidth = std::min(
				std::max(
					appearing->shownWidth,
					shownWidth),
				textRealWidth());
		}
		repaint();
	}
	textAppearValidate();
}

void Message::textAppearHeightCallback() {
	const auto appearing = Get<TextAppearing>();
	if (!appearing) {
		return;
	}
	const auto now = int(base::SafeRound(
		appearing->heightAnimation.value(appearing->targetHeight)));
	if (const auto delta = now - appearing->shownHeight) {
		appearing->shownHeight = now;
		adjustHeight(delta);
		history()->viewHeightAdjusted(this, delta);
		repaint();
	}
	textAppearValidate();
}

bool Message::bubbleTransitionAllowed() const {
	const auto media = this->media();
	return !isHidden()
		&& !bubbleless()
		&& drawBubble()
		&& (!(media && media->isDisplayed())
			|| (_bubbleTransition && _bubbleTransition->includesContent()))
		&& !hasRichPage()
		&& !Has<TextAppearing>();
}

void Message::prepareBubbleTransition(Ui::Text::String &&previous) {
	// 尚未开始的过渡保留最早的旧状态，连续刷新时旧文字已被清空。
	if ((_bubbleTransition && !_bubbleTransition->started())
		|| anim::Disabled()
		|| width() < st::msgMinWidth
		|| !bubbleTransitionAllowed()) {
		return;
	}
	const auto geometry = countGeometry();
	const auto includesContent = _bubbleTransition
		&& _bubbleTransition->includesContent();
	const auto movesReactions = _bubbleTransition
		&& _bubbleTransition->movesReactions();
	if (includesContent
		&& (previous.isEmpty() || previous.toString() == data()->translatedText().text)) {
		return;
	}
	_bubbleTransition = std::make_unique<ExtrasUi::BubbleTransition>(
		height(),
		geometry.width(),
		std::move(previous),
		geometry.width() - st::msgPadding.left() - st::msgPadding.right());
	if (includesContent) {
		_bubbleTransition->includeContent(movesReactions);
	}
}

void Message::initBubbleTransition(not_null<Message*> was) {
	_lastPaintedBubbleWidth = was->_lastPaintedBubbleWidth;
	_lastPaintedHeight = was->_lastPaintedHeight;
	_lastPaintedViewWidth = was->_lastPaintedViewWidth;
	_lastWebPageSize = was->_lastWebPageSize;
	_lastReactionsSize = was->_lastReactionsSize;
	if (anim::Disabled() || !was->bubbleTransitionAllowed()) {
		return;
	}
	const auto pending = was->_bubbleTransition.get();
	if (dynamic_cast<WebPage*>(media())
		|| dynamic_cast<WebPage*>(was->media())
		|| (pending && pending->includesContent())) {
		prepareBubbleSizeTransition(pending && pending->movesReactions());
		return;
	}
	if (!pending
		&& (was->pendingResize() || was->width() < st::msgMinWidth)) {
		return;
	}
	// 旧视图可能已原地开始过渡，接手当前更显眼的那份文字。
	const auto previous = (pending && pending->progress() < 0.5)
		? pending->oldText()
		: &was->text();
	const auto prepared = pending && !pending->started();
	const auto fromHeight = prepared ? pending->fromHeight() : was->height();
	const auto fromWidth = prepared
		? pending->fromWidth()
		: was->countGeometry().width();
	auto text = Ui::Text::String(st::msgMinWidth);
	if (previous && !previous->isEmpty()) {
		// 旧文字绑定到新视图重建，旧视图销毁后自定义表情仍能安全重绘。
		text.setMarkedText(
			st::messageTextStyle,
			previous->toTextWithEntities(),
			Ui::ItemTextOptions(data()),
			Core::TextContext({
				.session = &history()->session(),
				.repaint = [=] { customEmojiRepaint(); },
			}));
		if (previous->hasSkipBlock()) {
			text.updateSkipBlock(
				was->skipBlockWidth(),
				was->skipBlockHeight());
		}
	}
	_bubbleTransition = std::make_unique<ExtrasUi::BubbleTransition>(
		fromHeight,
		fromWidth,
		std::move(text),
		fromWidth - st::msgPadding.left() - st::msgPadding.right());
}

void Message::prepareBubbleSizeTransition(bool moveReactions) {
	if (anim::Disabled() || !_lastPaintedHeight
		|| isHidden() || bubbleless() || !drawBubble()
		|| hasRichPage() || Has<TextAppearing>()) {
		return;
	}
	moveReactions = _reactions && (moveReactions
		|| (_bubbleTransition && _bubbleTransition->movesReactions()));
	if (_bubbleTransition) {
		_bubbleTransition->includeContent(moveReactions);
		return;
	}
	_bubbleTransition = std::make_unique<ExtrasUi::BubbleTransition>(
		_lastPaintedHeight, _lastPaintedBubbleWidth);
	_bubbleTransition->includeContent(moveReactions);
}

int Message::bubbleContentHeightDelta() const {
	return (_bubbleTransition && _bubbleTransition->started()
		&& _bubbleTransition->includesContent())
		? _bubbleTransition->finalHeight() - height()
		: 0;
}

int Message::bubbleReactionsShift() const {
	return (_bubbleTransition && _bubbleTransition->movesReactions())
		? bubbleContentHeightDelta()
		: 0;
}

int Message::bubbleTransitionHeight(int newWidth, int finalHeight) {
	const auto transition = _bubbleTransition.get();
	if (!transition) {
		return finalHeight;
	}
	const auto keep = bubbleTransitionAllowed() && transition->update(
		newWidth,
		finalHeight,
		countGeometry(true, newWidth).width(),
		text(),
		[=] {
			bubbleTransitionCallback();
		});
	if (!keep) {
		_bubbleTransition = nullptr;
		return finalHeight;
	}
	return transition->height();
}

void Message::bubbleTransitionCallback() {
	const auto transition = _bubbleTransition.get();
	const auto finished = (transition->progress() >= 1.);
	if (const auto delta = transition->height() - height()) {
		adjustHeight(delta);
		history()->viewHeightAdjusted(this, delta);
	}
	repaint();
	if (finished) {
		// 正处于过渡动画的回调中，延后释放。
		crl::on_main(this, [=] {
			if (_bubbleTransition && !_bubbleTransition->animating()) {
				_bubbleTransition = nullptr;
			}
		});
	}
}

} // namespace HistoryView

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
namespace details {

void ApplyRevealGradient(
		not_null<const TextAppearing*> appearing,
		QImage &cache,
		int availableWidth) {
	const auto ratio = style::DevicePixelRatio();
	const auto maskWidth = int(st::textRevealGradient) * ratio;
	if (appearing->gradientMask.width() != maskWidth) {
		auto mask = QImage(
			QSize(maskWidth, 1),
			QImage::Format_ARGB32_Premultiplied);
		mask.setDevicePixelRatio(ratio);
		mask.fill(Qt::transparent);
		{
			const auto logicalWidth = int(st::textRevealGradient);
			auto p = QPainter(&mask);
			auto gradient = QLinearGradient(0, 0, logicalWidth, 0);
			gradient.setStops({
				{ 0., QColor(255, 255, 255, 255) },
				{ 1., QColor(255, 255, 255, 0) },
			});
			p.fillRect(0, 0, logicalWidth, 1, gradient);
		}
		appearing->gradientMask = std::move(mask);
	}

	const auto cacheW = int(cache.width() / cache.devicePixelRatio());
	const auto cacheH = int(cache.height() / cache.devicePixelRatio());
	const auto revealedWidth = appearing->revealedLineWidth;
	const auto gradientWidth = std::min(
		int(st::textRevealGradient),
		revealedWidth);
	const auto lineRtl = appearing->lines[appearing->shownLine].rtl;

	auto p = QPainter(&cache);
	p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
	if (lineRtl) {
		const auto clampedAvailableWidth = std::min(
			std::max(availableWidth, 0),
			cacheW);
		const auto rightEdge = clampedAvailableWidth - revealedWidth;
		p.fillRect(
			QRect(0, 0, rightEdge, cacheH),
			Qt::transparent);
		p.save();
		p.translate(rightEdge + gradientWidth, 0);
		p.scale(-1, 1);
		p.drawImage(
			QRect(0, 0, gradientWidth, cacheH),
			appearing->gradientMask);
		p.restore();
	} else {
		p.fillRect(
			QRect(revealedWidth, 0, cacheW - revealedWidth, cacheH),
			Qt::transparent);
		p.drawImage(
			QRect(revealedWidth - gradientWidth, 0, gradientWidth, cacheH),
			appearing->gradientMask);
	}
}

} // namespace details

void Message::draw(QPainter &p, PaintContext context) const {
	auto g = countGeometry();
	if (g.width() < 1) {
		return;
	}
	_lastPaintedBubbleWidth = g.width();
	_lastPaintedHeight = height();
	_lastPaintedViewWidth = width();

	const auto item = data();
	const auto media = this->media();

	const auto gestureShift = context.gestureHorizontal.visualTranslationFor(
		item->id.bare);
	if (gestureShift) {
		p.translate(gestureShift, 0);
	}
	const auto selectionModeResult = delegate()->elementInSelectionMode(this);
	const auto selectionTranslation = (selectionModeResult.progress > 0)
		? (selectionModeResult.progress
			* AdditionalSpaceForSelectionCheckbox(this, g))
		: 0;
	if (selectionTranslation) {
		p.translate(selectionTranslation, 0);
	}

	if (item->hasUnrequestedFactcheck()
		&& (Message::context() != Context::MediaEditor)) {
		item->history()->session().factchecks().requestFor(item);
	}

	const auto stm = context.messageStyle();
	const auto bubble = drawBubble();

	if (const auto bar = Get<UnreadBar>()) {
		auto unreadbarh = bar->height();
		auto aboveh = 0;
		if (const auto date = Get<DateBadge>()) {
			aboveh += date->height();
		}
		if (const auto bar = Get<ForumThreadBar>()) {
			aboveh += bar->height();
		}
		if (context.clip.intersects(QRect(0, aboveh, width(), unreadbarh))) {
			p.translate(0, aboveh);
			bar->paint(p, context, 0, width(), delegate()->elementChatMode());
			p.translate(0, -aboveh);
		}
	}

	if (const auto service = Get<ServicePreMessage>()) {
		service->paint(
			p,
			context,
			servicePreMessageRect(g),
			delegate()->elementChatMode());
	}

	if (isHidden()) {
		return;
	}

	const auto entry = logEntryOriginal();
	const auto check = factcheckBlock();
	auto mediaDisplayed = media && media->isDisplayed();

	// Entry page is always a bubble bottom.
	auto mediaOnBottom = (mediaDisplayed && media->isBubbleBottom()) || check || (entry/* && entry->isBubbleBottom()*/);
	auto mediaOnTop = (mediaDisplayed && media->isBubbleTop()) || (entry && entry->isBubbleTop());

	const auto displayInfo = needInfoDisplay() && !ExtrasFeatures::MessageShot::ignoreRender(ExtrasFeatures::MessageShot::RenderPart::Date);
	const auto reactionsInBubble = _reactions && embedReactionsInBubble();

	// We need to count geometry without keyboard and reactions
	// for bubble selection intervals counting below.
	auto gForIntervals = g;
	gForIntervals.setHeight(gForIntervals.height() - plainFooterHeight());
	if (_reactions && !reactionsInBubble) {
		const auto reactionsHeight = reactionsSkip() + _reactions->height();
		gForIntervals.setHeight(gForIntervals.height() - reactionsHeight);
	}
	const auto keyboard = inlineReplyKeyboard();
	if (keyboard) {
		const auto keyboardHeight = keyboardSkip() + keyboard->naturalHeight();
		gForIntervals.setHeight(gForIntervals.height() - keyboardHeight);
	}

	auto mediaSelectionIntervals = (!context.selected() && mediaDisplayed)
		? media->getBubbleSelectionIntervals(context.selection)
		: std::vector<Ui::BubbleSelectionInterval>();
	auto localMediaTop = 0;
	const auto customHighlight = mediaDisplayed && media->customHighlight();
	if (!mediaSelectionIntervals.empty() || customHighlight) {
		auto localMediaBottom = gForIntervals.top() + gForIntervals.height();
		if (hasCommentsButton() && !bubbleless()) {
			localMediaBottom -= st::historyCommentsButtonHeight;
		}
		if (_viewButton) {
			localMediaBottom -= st::mediaInBubbleSkip + _viewButton->height();
		}
		if (reactionsInBubble) {
			localMediaBottom -= reactionsSkip() + _reactions->height();
		}
		if (!mediaOnBottom && (!_viewButton || !reactionsInBubble)) {
			localMediaBottom -= bubblePadding().bottom();
			if (mediaDisplayed
				&& (!bubbleless()
					|| !reactionsInBubble
					|| !mediaEndsContent())) {
				localMediaBottom -= st::mediaInBubbleSkip;
			}
		}
		if (check) {
			localMediaBottom -= check->height();
		}
		if (entry) {
			localMediaBottom -= entry->height();
		}
		localMediaTop = localMediaBottom - media->height();
		for (auto &[top, height] : mediaSelectionIntervals) {
			top += localMediaTop;
		}
	}

	auto locateAction = QRect();
	const auto deletedFade = deletedOpacity();
	const auto savedOpacityForDeleted = p.opacity();
	if (deletedFade < 1.) {
		p.setOpacity(savedOpacityForDeleted * deletedFade);
	}

	{
		if (selectionTranslation) {
			p.translate(-selectionTranslation, 0);
		}
		if (bubbleless() && context.selected()) {
			p.fillRect(bubblelessRowRect(), stm->msgBg);
		} else if (bubbleless()) {
			const auto &selected = context.st->messageStyle(
				context.outbg,
				true);
			for (const auto &[top, height] : mediaSelectionIntervals) {
				p.fillRect(0, top, width(), height, selected.msgBg);
			}
		}
		if (selectionTranslation) {
			p.translate(selectionTranslation, 0);
		}
	}

	if (bubbleless()) {
		paintCommentsButton(p, g, context);
	}

	const auto roll = media ? media->bubbleRoll() : Media::BubbleRoll();
	if (roll) {
		const auto center = mediaEffectRect(g).center();
		p.save();
		p.translate(center);
		p.rotate(roll.rotate);
		p.scale(roll.scale, roll.scale);
		p.translate(-center);
	}

	context.textPalette = &stm->textPalette;

	if (_reactions && !reactionsInBubble) {
		const auto reactionsHeight = reactionsSkip() + _reactions->height();
		const auto reactionsLeft = (!bubble && mediaDisplayed)
			? media->contentRectForReactions().x()
			: 0;
		g.setHeight(g.height() - reactionsHeight);
		const auto reactionsPosition = QPoint(reactionsLeft + g.left(), g.top() + g.height() + reactionsSkip());
		p.translate(reactionsPosition);
		prepareCustomEmojiPaint(*_reactions);
		_reactions->paint(p, context, g.width(), context.clip.translated(-reactionsPosition));
		if (context.reactionInfo) {
			context.reactionInfo->position = reactionsPosition;
		}
		p.translate(-reactionsPosition);
	}

	const auto messageRounding = countMessageRounding();
	if (keyboard) {
		const auto keyboardHeight = keyboardSkip() + keyboard->naturalHeight();
		g.setHeight(g.height() - keyboardHeight);

		const auto keyboardPosition = QPoint(g.left(), g.top() + g.height() + keyboardSkip());
		p.translate(keyboardPosition);
		keyboard->paint(
			p,
			context.st,
			countKeyboardRounding(),
			layoutInlineKeyboard(keyboard, g.width()),
			context.clip.translated(-keyboardPosition),
			context.paused);
		p.translate(-keyboardPosition);
	}

	if (context.highlightPathCache) {
		context.highlightInterpolateTo = g;
		context.highlightPathCache->clear();
	}
	if (bubble) {
		const auto from = displayFromName() ? displayFrom() : nullptr;
		if (from && (_fromNameVersion < from->nameVersion())) {
			fromNameUpdated(g.width());
		}
		if (!bubbleless()) {
			const auto simple = Ui::SimpleBubble{
				.st = context.st,
				.geometry = g,
				.pattern = context.bubblesPattern,
				.patternViewport = context.viewport,
				.outerWidth = width(),
				.selected = context.selected(),
				.outbg = context.outbg,
				.rounding = countBubbleRounding(messageRounding),
			};
			const auto rich = const_cast<Message*>(this)->richpage();
			auto richPageGaps = std::vector<Ui::BubbleSelectionInterval>();
			if (rich && rich->hasUnsupportedBlocks) {
				auto richTrect = QRect();
				if (prepareRichPageTextRect(richTrect)) {
					const auto origin = richPageRect(richTrect).topLeft();
					const auto rects = rich->article.unsupportedNoticeRects();
					richPageGaps.reserve(rects.size());
					for (const auto &notice : rects) {
						const auto mapped = notice.translated(origin);
						richPageGaps.push_back({
							mapped.y(),
							mapped.height(),
						});
					}
				}
			}
			if (!richPageGaps.empty()) {
				if (!rich->tornEdges) {
					rich->tornEdges = std::make_unique<Ui::TornEdgeCache>();
				}
				Ui::ValidateTornEdges(*rich->tornEdges, g.width());
				Ui::PaintBubble(
					p,
					Ui::BubbleWithGaps{
						.simple = simple,
						.gaps = richPageGaps,
						.torn = rich->tornEdges.get(),
					});
			} else {
				Ui::PaintBubble(
					p,
					Ui::ComplexBubble{
						.simple = simple,
						.selection = mediaSelectionIntervals,
					});
			}
		}

		const auto contentHeightDelta = bubbleContentHeightDelta();
		const auto reactionsShift = bubbleReactionsShift();
		const auto clipContent = _bubbleTransition
			&& _bubbleTransition->includesContent();
		if (clipContent) {
			p.save();
			p.setClipRect(g, Qt::IntersectClip);
		}
		auto inner = g;
		if (!bubbleless()) {
			paintCommentsButton(p, inner, context);
		}
		// 内容按最终高度排版，气泡扩展时只逐步露出新增区域。
		inner.setHeight(inner.height() + contentHeightDelta);

		auto trect = inner.marginsRemoved(bubblePadding());
		auto mediaClipBottom = inner.top() + inner.height();

		const auto additionalInfoSkip = (mediaDisplayed
			&& !media->additionalInfoString().isEmpty())
			? st::msgDateFont->height
			: 0;
		const auto reactionsTop = (reactionsInBubble && !_viewButton)
			? (additionalInfoSkip + reactionsSkip())
			: additionalInfoSkip;
		const auto reactionsHeight = reactionsInBubble
			? (reactionsTop + _reactions->height())
			: 0;
		if (reactionsInBubble) {
			trect.setHeight(trect.height() - reactionsHeight);
			const auto reactionsPosition = QPoint(trect.left(), trect.top() + trect.height() + reactionsTop - reactionsShift);
			mediaClipBottom = reactionsPosition.y() - reactionsTop;
			p.translate(reactionsPosition);
			prepareCustomEmojiPaint(*_reactions);
			_reactions->paint(p, context, g.width(), context.clip.translated(-reactionsPosition));
			if (context.reactionInfo) {
				context.reactionInfo->position = reactionsPosition;
			}
			p.translate(-reactionsPosition);
		}

		if (_viewButton) {
			const auto belowInfo = _viewButton->belowMessageInfo();
			const auto infoHeight = reactionsInBubble
				? (reactionsHeight
					+ (bubbleless() ? 0 : 2 * st::mediaInBubbleSkip))
				: bottomInfoHeight();
			const auto heightMargins = QMargins(0, 0, 0, infoHeight);
			_viewButton->draw(
				p,
				viewButtonRect(belowInfo ? inner : inner - heightMargins),
				context);
			if (belowInfo) {
				inner.setHeight(inner.height() - _viewButton->height());
			}
			trect.setHeight(trect.height() - _viewButton->height());
			if (reactionsInBubble) {
				trect.setHeight(trect.height() - st::mediaInBubbleSkip + bubblePadding().bottom());
			} else if (mediaDisplayed) {
				trect.setHeight(trect.height() - st::mediaInBubbleSkip);
			}
		}

		if (mediaOnBottom) {
			trect.setHeight(trect.height() + bubblePadding().bottom());
		}
		if (mediaOnTop) {
			trect.setY(trect.y() - bubblePadding().top());
		} else {
			paintFromName(p, trect, context);
			paintEphemeralBadge(p, trect, context);
			paintTopicButton(p, trect, context);
			paintForwardedInfo(p, trect, context);
			paintViaBotIdInfo(p, trect, context);
			paintReplyInfo(p, trect, context);
			paintSummaryHeaderInfo(p, trect, context);
		}
		if (entry) {
			trect.setHeight(trect.height() - entry->height());
		}
		if (check) {
			trect.setHeight(trect.height() - check->height() - st::mediaInBubbleSkip);
		}
		if (displayInfo) {
			trect.setHeight(trect.height()
				- (_bottomInfo.height() - st::msgDateFont->height));
		}
		auto textSelection = context.selection;
		auto highlightRange = context.highlight.range;
		const auto mediaHeight = mediaDisplayed ? media->height() : 0;
		const auto paintMedia = [&](int top) {
			if (!mediaDisplayed) {
				return;
			}
			const auto mediaSelection = _invertMedia
				? context.selection
				: skipTextSelection(context.selection);
			const auto maybeMediaHighlight = context.highlightPathCache
				&& context.highlightPathCache->isEmpty();
			auto mediaPosition = QPoint(inner.left(), top);
			_lastMediaPosition = mediaPosition;
			p.save();
			if (reactionsShift && reactionsInBubble) {
				p.setClipRect(QRect(inner.left(), inner.top(), inner.width(),
					mediaClipBottom - inner.top()), Qt::IntersectClip);
			}
			p.translate(mediaPosition);
			media->draw(p, context.translated(
				-mediaPosition
			).withSelection(mediaSelection));
			if (context.reactionInfo && !displayInfo && !_reactions) {
				const auto add = QPoint(0, mediaHeight);
				context.reactionInfo->position = mediaPosition + add;
				if (context.reactionInfo->effectPaint) {
					context.reactionInfo->effectOffset -= add;
				}
			}
			if (maybeMediaHighlight
				&& !context.highlightPathCache->isEmpty()) {
				context.highlightPathCache->translate(mediaPosition);
			}
			p.restore();
		};
		if (mediaDisplayed && _invertMedia) {
			if (!mediaOnTop) {
				trect.setY(trect.y() + st::mediaInBubbleSkip);
			}
			paintMedia(trect.y());
			trect.setY(trect.y()
				+ mediaHeight
				+ (mediaOnBottom ? 0 : st::mediaInBubbleSkip));
			textSelection = media->skipSelection(textSelection);
			highlightRange = media->skipSelection(highlightRange);
		}
		const auto drawText = context.skipDrawingParts
			!= PaintContext::SkipDrawingParts::Content;
		const auto drawOnlyText = drawText
			&& (context.skipDrawingParts
				!= PaintContext::SkipDrawingParts::None);
		if (drawOnlyText) {
			p.save();
			p.setClipping(false);
		}
		if (drawText) {
			auto copy = context;
			copy.selection = textSelection;
			copy.highlight.range = highlightRange;
			paintText(p, trect, copy);
		}
		if (drawOnlyText) {
			p.restore();
		}
		if (mediaDisplayed && !_invertMedia) {
			paintMedia(trect.y() + trect.height() - mediaHeight);
			if (context.reactionInfo && !displayInfo && !_reactions) {
				context.reactionInfo->position
					= QPoint(inner.left(), trect.y() + trect.height());
				if (context.reactionInfo->effectPaint) {
					context.reactionInfo->effectOffset -= QPoint(0, mediaHeight);
				}
			}
		}
		if (check) {
			auto checkLeft = inner.left();
			auto checkTop = trect.y() + trect.height() + st::mediaInBubbleSkip;
			p.translate(checkLeft, checkTop);
			auto checkContext = context.translated(checkLeft, -checkTop);
			checkContext.selection = skipTextSelection(context.selection);
			if (mediaDisplayed) {
				checkContext.selection = media->skipSelection(
					checkContext.selection);
			}
			check->draw(p, checkContext);
			p.translate(-checkLeft, -checkTop);
		}
		if (entry) {
			auto entryLeft = inner.left();
			auto entryTop = trect.y() + trect.height();
			p.translate(entryLeft, entryTop);
			auto entryContext = context.translated(-entryLeft, -entryTop);
			entryContext.selection = skipTextSelection(context.selection);
			if (mediaDisplayed) {
				entryContext.selection = media->skipSelection(
					entryContext.selection);
			}
			entry->draw(p, entryContext);
			p.translate(-entryLeft, -entryTop);
		}
		if (displayInfo) {
			const auto bottomSelected = context.selected()
				|| (!mediaSelectionIntervals.empty()
					&& (mediaSelectionIntervals.back().top
						+ mediaSelectionIntervals.back().height
						>= inner.y() + inner.height()));
			drawInfo(
				p,
				context.withSelection(
					bottomSelected ? FullSelection : TextSelection()),
				inner.left() + inner.width(),
				inner.top() + inner.height() - contentHeightDelta,
				2 * inner.left() + inner.width(),
				InfoDisplayType::Default);
			if (context.reactionInfo && !_reactions) {
				const auto add = QPoint(0, inner.top() + inner.height());
				context.reactionInfo->position = add;
				if (context.reactionInfo->effectPaint) {
					context.reactionInfo->effectOffset -= add;
				}
			}
			if (_comments) {
				const auto o = p.opacity();
				p.setOpacity(0.3);
				p.fillRect(g.left(), g.top() + g.height() - st::historyCommentsButtonHeight - st::lineWidth, g.width(), st::lineWidth, stm->msgDateFg);
				p.setOpacity(o);
			}
		}
		if (clipContent) {
			p.restore();
		}
		ensureSummarizeButton();
		if (const auto size = rightActionSize(); size || _summarize) {
			const auto rightActionWidth = size
				? size->width()
				: _summarize->size().width();
			const auto fastShareSkip = size
				? std::clamp(
					(g.height() - size->height()) / 2,
					0,
					st::historyFastShareBottom)
				: st::historyFastShareBottom;
			const auto fastShareLeft = hasRightLayout()
				? (g.left()
					- (_summarize ? 0 : rightActionWidth)
					- st::historyFastShareLeft)
				: (g.left() + g.width() + st::historyFastShareLeft);
			const auto fastShareTop = (size && bubbleless())
				? plainActionTop(g, size->height())
				: (g.top() + (data()->isSponsored()
					? fastShareSkip
					: g.height()
						- fastShareSkip
						- (size ? size->height() : 0)));
			if (size) {
				locateAction = QRect(fastShareLeft, fastShareTop, size->width(), size->height());
				const auto o = p.opacity();
				if (selectionModeResult.progress > 0) {
					p.setOpacity(1. - selectionModeResult.progress);
				}
				drawRightAction(
					p,
					context,
					fastShareLeft,
					fastShareTop,
					width());
				if (selectionModeResult.progress > 0) {
					p.setOpacity(o);
				}
			}
			if (_summarize) {
				paintSummarize(
					p,
					fastShareLeft,
					fastShareTop,
					!context.outbg,
					context,
					g);
			}
		}

		if (media) {
			media->paintBubbleFireworks(p, mediaEffectRect(g), context.now);
		}
	} else if (media && media->isDisplayed()) {
		_lastMediaPosition = g.topLeft();
		p.translate(g.topLeft());
		media->draw(p, context.translated(
			-g.topLeft()
		).withSelection(skipTextSelection(context.selection)));
		if (context.reactionInfo && !_reactions) {
			const auto add = QPoint(0, g.height());
			context.reactionInfo->position = g.topLeft() + add;
			if (context.reactionInfo->effectPaint) {
				context.reactionInfo->effectOffset -= add;
			}
		}
		p.translate(-g.topLeft());
	}

	const auto corner = Ui::BubbleCornerRounding::Large;
	const auto locateRounding = bubble ? countBubbleRounding(messageRounding)
		: Ui::BubbleRounding{ corner, corner, corner, corner };
	if (customHighlight) {
		media->drawHighlight(p, context, Ui::SimpleBubble{
			.st = context.st,
			.geometry = g,
			.outerWidth = width(),
			.outbg = context.outbg,
			.rounding = locateRounding,
		}, QPoint(g.x(), localMediaTop), locateAction);
	} else {
		ExtrasFeatures::MessageLocate::paint(
			p, context, g, locateRounding, width(), hasRightLayout(),
			hasFromPhoto() ? g.x() : 0, locateAction);
	}

	if (deletedFade < 1.) {
		p.setOpacity(savedOpacityForDeleted);
	}

	if (context.highlightPathCache
		&& !context.highlightPathCache->isEmpty()) {
		const auto alpha = int(0.25
			* context.highlight.collapsion
			* context.highlight.opacity
			* 255);
		if (alpha > 0) {
			context.highlightPathCache->setFillRule(Qt::WindingFill);
			auto color = context.messageStyle()->textPalette.linkFg->c;
			color.setAlpha(alpha);
			p.fillPath(*context.highlightPathCache, color);
		}
	}

	if (roll) {
		p.restore();
	}

	paintPlainLines(p, context);
	if (hasPlainNameLine()) {
		paintNameLine(p, context);
	}

	if (const auto reply = Get<Reply>()) {
		if (const auto replyData = item->Get<HistoryMessageReply>()) {
			if (reply->isNameUpdated(this, replyData)) {
				const auto view = const_cast<Message*>(this);
				view->setPendingResize();
				if (bubbleless()) {
					crl::on_main(view, [=] {
						if (view->pendingResize()) {
							view->history()->owner().requestViewResize(view);
						}
					});
				}
			}
		}
	}
	if (gestureShift) {
		p.translate(-gestureShift, 0);
		if (context.reactionInfo && context.reactionInfo->effectPaint) {
			context.reactionInfo->effectOffset += QPoint(gestureShift, 0);
		}
		paintSwipeReplyIcon(p, context, g);
	}
	if (selectionTranslation) {
		p.translate(-selectionTranslation, 0);
	}
	if (selectionModeResult.progress) {
		if (!context.skipSelectionCheck) {
			const auto progress = selectionModeResult.progress;
			if (progress <= 1.) {
				if (context.selected()) {
					const auto gray = context.st->grayOutgoing();
					if (!_selectionRoundCheckbox
						|| (_selectionCheckGray != 0) != gray) {
						_selectionCheckGray = gray ? 1 : 0;
						_selectionRoundCheckbox
							= std::make_unique<Ui::RoundCheckbox>(
								(gray
									? st::defaultPeerListCheck
									: st::msgSelectionCheck),
								[this] { repaint(); });
					}
				}
				if (_selectionRoundCheckbox) {
					_selectionRoundCheckbox->setChecked(
						context.selected(),
						anim::type::normal);
				}
				const auto o = ScopedPainterOpacity(p, progress);
				const auto &st = st::msgSelectionCheck;
				const auto right = (delegate()->elementChatMode()
					== ElementChatMode::Wide)
					? std::min(
						int(_bubbleWidthLimit
							+ st::msgPhotoSkip
							+ st::msgSelectionOffset
							+ st::msgPadding.left()
							+ st.size),
						width())
					: width();
				const auto pos = QPoint(
					(right
						- (st::msgSelectionOffset * progress - st.size) / 2
						- st::msgPadding.right() / 2
						- st.size
						- st::historyScroll.deltax),
					rect::bottom(g) - st.size - st::msgSelectionBottomSkip);
				if (bubbleless()) {
					p.save();
					fitPlainSelectionCheck(p, QRect(pos, Size(st.size)));
				}
				{
					p.setPen(QPen(st.border, st.width));
					p.setBrush(context.st->msgServiceBg());
					auto hq = PainterHighQualityEnabler(p);
					p.drawEllipse(QRect(pos, Size(st.size)));
				}
				if (_selectionRoundCheckbox) {
					_selectionRoundCheckbox->paint(
						p,
						pos.x(),
						pos.y(),
						width());
				}
				if (bubbleless()) {
					p.restore();
				}
			} else {
				_selectionRoundCheckbox = nullptr;
			}
		}
	} else if (!context.skipSelectionCheck) {
		_selectionRoundCheckbox = nullptr;
	}
}

void Message::paintCommentsButton(
		QPainter &p,
		QRect &g,
		const PaintContext &context) const {
	if (!hasCommentsButton()) {
		return;
	}
	if (!_comments) {
		_comments = std::make_unique<CommentsButton>();
		history()->owner().registerHeavyViewPart(const_cast<Message*>(this));
	}
	const auto plain = bubbleless();
	const auto top = rect::bottom(g) - st::historyCommentsButtonHeight;
	g.setHeight(g.height()
		- (plain ? plainFooterHeight() : st::historyCommentsButtonHeight));
	if (!media()
		&& !_comments->ripple
		&& context.skipDrawingParts == PaintContext::SkipDrawingParts::None
		&& (context.clip.bottom() < top
			|| context.clip.top() >= top + st::historyCommentsButtonHeight)) {
		return;
	}

	const auto stm = context.messageStyle();
	const auto views = data()->Get<HistoryMessageViews>();
	const auto row = plain ? plainCommentsGeometry() : QRect();
	auto left = g.left();
	auto width = plain ? row.width() : g.width();

	if (_comments->ripple) {
		const auto was = p.opacity(); // for semi-transparent deleted messages
		p.setOpacity(was * st::historyPollRippleOpacity);
		const auto colorOverride = &stm->msgWaveformInactive->c;
		_comments->ripple->paint(
			p,
			left - _comments->rippleShift,
			top,
			width,
			colorOverride);
		if (_comments->ripple->empty()) {
			_comments->ripple.reset();
		}
		p.setOpacity(was);
	}

	if (!plain) {
		left += st::historyCommentsSkipLeft;
		width -= st::historyCommentsSkipLeft
			+ st::historyCommentsSkipRight;
	}

	const auto &open = stm->historyCommentsOpen;
	open.paint(p,
		left + width - open.width(),
		top + (st::historyCommentsButtonHeight - open.height()) / 2,
		width);

	if (!views || views->recentRepliers.empty()) {
		const auto &icon = stm->historyComments;
		icon.paint(
			p,
			left,
			top + (st::historyCommentsButtonHeight - icon.height()) / 2,
			width);
		left += icon.width();
	} else {
		auto &list = _comments->userpics;
		const auto limit = HistoryMessageViews::kMaxRecentRepliers;
		auto filteredRepliers = std::vector<PeerId>();
		filteredRepliers.reserve(std::min(int(views->recentRepliers.size()), limit));
		for (const auto peerId : views->recentRepliers) {
			const auto peer = history()->owner().peer(peerId);
			if (!peer || FiltersController::isBlocked(peer)) {
				continue;
			}
			filteredRepliers.push_back(peerId);
			if (filteredRepliers.size() == limit) {
				break;
			}
		}
		const auto count = int(filteredRepliers.size());
		if (!count) {
			const auto &icon = stm->historyComments;
			icon.paint(
				p,
				left,
				top + (st::historyCommentsButtonHeight - icon.height()) / 2,
				width);
			left += icon.width();
		} else {
		const auto single = st::historyCommentsUserpics.size;
		const auto shift = st::historyCommentsUserpics.shift;
		const auto regenerate = [&] {
			if (list.size() != count) {
				return true;
			}
			for (auto i = 0; i != count; ++i) {
				auto &entry = list[i];
				const auto peer = entry.peer;
				auto &view = entry.view;
				const auto wasView = view.cloud.get();
				if (filteredRepliers[i] != peer->id
					|| peer->userpicUniqueKey(view) != entry.uniqueKey
					|| view.cloud.get() != wasView) {
					return true;
				}
			}
			return false;
		}();
		if (regenerate) {
			for (auto i = 0; i != count; ++i) {
				const auto peerId = filteredRepliers[i];
				if (i == list.size()) {
					list.push_back(UserpicInRow{
						history()->owner().peer(peerId)
					});
				} else if (list[i].peer->id != peerId) {
					list[i].peer = history()->owner().peer(peerId);
				}
			}
			while (list.size() > count) {
				list.pop_back();
			}
			GenerateUserpicsInRow(
				_comments->cachedUserpics,
				list,
				st::historyCommentsUserpics);
		}
		p.drawImage(
			left,
			top + (st::historyCommentsButtonHeight - single) / 2,
			_comments->cachedUserpics);
		left += single + (count - 1) * (single - shift);
		}
	}

	left += st::historyCommentsSkipText;
	p.setPen(stm->msgFileThumbLinkFg);
	p.setFont(st::semiboldFont);

	const auto unread = views && data()->areCommentsUnread();
	auto text = views
		? views->replies.text
		: tr::lng_replies_view_original(tr::now);
	auto textWidth = views ? views->replies.textWidth : -1;
	if (plain) {
		const auto available = rect::right(row)
			- left
			- (unread ? (st::mediaUnreadSkip + st::mediaUnreadSize) : 0)
			- st::historyCommentsSkipRight
			- open.width();
		if (textWidth < 0 || textWidth > available) {
			text = st::semiboldFont->elided(text, available);
			textWidth = st::semiboldFont->width(text);
		}
	}
	const auto textTop = top + (st::historyCommentsButtonHeight - st::semiboldFont->height) / 2;
	Ui::DrawTextLeft(p, left, textTop, width, text, textWidth);

	if (unread) {
		p.setPen(Qt::NoPen);
		p.setBrush(stm->msgFileBg);

		{
			auto hq = PainterHighQualityEnabler(p);
			p.drawEllipse(style::rtlrect(left + textWidth + st::mediaUnreadSkip, textTop + st::mediaUnreadTop, st::mediaUnreadSize, st::mediaUnreadSize, width));
		}
	}
}

void Message::paintFromNameVerification(
		QPainter &p,
		DocumentId iconId,
		QPoint position,
		QColor color,
		crl::time now) const {
	const auto that = const_cast<Message*>(this);
	if (!iconId) {
		if (_fromNameVerification) {
			_fromNameVerification = nullptr;
			that->checkHeavyPart();
		}
		return;
	}
	if (!_fromNameVerification
		|| _fromNameVerification->entityData()
			!= Data::SerializeCustomEmojiId(iconId)) {
		_fromNameVerification = Ui::CreateBotVerifiedEmoji(
			iconId,
			history()->owner().customEmojiManager().factory(
				Data::CustomEmojiSizeTag::Isolated),
			[=] { that->customEmojiRepaint(); });
		history()->owner().registerHeavyViewPart(that);
	}
	clearCustomEmojiRepaint();
	const auto top = (st::msgNameFont->height - st::emojiSize) / 2;
	_fromNameVerification->paint(p, {
		.textColor = color,
		.now = now,
		.position = position + QPoint(0, top),
	});
}

void Message::paintFromName(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	const auto item = data();
	if (!displayFromName()) {
		return;
	}
	const auto badgeWidth = rightBadgeWidth();
	auto availableLeft = trect.left();
	auto availableWidth = trect.width();
	if (badgeWidth) {
		availableWidth -= st::msgPadding.right() + badgeWidth;
	}

	const auto stm = context.messageStyle();
	const auto from = displayFrom();
	const auto verificationId = FromNameVerificationId(from);
	const auto verificationSkip = FromNameVerificationSkip(
		verificationId,
		availableWidth);
	availableLeft += verificationSkip;
	availableWidth -= verificationSkip;
	const auto info = from ? nullptr : item->displayHiddenSenderInfo();
	Assert(from || info);
	const auto nameFg = FromNameFg(
		context,
		colorIndex(),
		colorCollectible());
	const auto nameText = [&] {
		if (from) {
			validateFromNameText(from);
			return static_cast<const Ui::Text::String*>(&_fromName);
		}
		return &info->nameText();
	}();
	const auto &settings = ExtrasSettings::getInstance();
	const auto hidePremiumStatuses = settings.hidePremiumStatuses();
	const auto statusWidth = _fromNameStatus && !hidePremiumStatuses
		? st::dialogsPremiumIcon.icon.width()
		: 0;
	const auto via = item->Get<HistoryMessageVia>();
	const auto viaShown = via && !displayForwardedFrom() && via->width;
	const auto viaSkipWidth = viaShown
		? (via->width + st::msgServiceFont->spacew)
		: 0;
	const auto nameAvailableWidth = std::max(
		((statusWidth && availableWidth > statusWidth)
			? (availableWidth - statusWidth)
			: availableWidth) - viaSkipWidth,
		0);
	if (statusWidth && availableWidth > statusWidth) {
		const auto x = availableLeft
			+ std::min(nameAvailableWidth, nameText->maxWidth());
		paintFromNameStatus(p, context, from, { x, trect.top() }, nameFg);
	}
	p.setFont(st::msgNameFont);
	p.setPen(nameFg);
	const auto nameLinkHandler = fromLink();
	const auto nameWidth = std::min(
		nameText->maxWidth(),
		nameAvailableWidth);
	if (!from) {
		if (const auto tooltip = Get<HiddenSenderTooltip>()) {
			tooltip->linkRect = QRect(
				availableLeft,
				trect.top(),
				nameWidth,
				st::msgNameFont->height);
		}
	}
	paintLinkRipple(
		p,
		nameLinkHandler,
		QRect(
			trect.left(),
			trect.top(),
			verificationSkip + nameWidth,
			st::msgNameFont->height),
		trect.topLeft());
	paintFromNameVerification(
		p,
		verificationSkip ? verificationId : 0,
		trect.topLeft(),
		nameFg,
		context.now);
	if (nameAvailableWidth > 0) {
		nameText->draw(
			p,
			{
				.position = { availableLeft, trect.top() },
				.availableWidth = nameAvailableWidth,
				.elisionLines = 1,
			});
	}
	const auto skipWidth = nameWidth
		+ (_fromNameStatus && !hidePremiumStatuses
			? (st::dialogsPremiumIcon.icon.width()
				+ st::msgServiceFont->spacew)
			: 0)
		+ st::msgServiceFont->spacew;
	availableLeft += skipWidth;
	availableWidth -= skipWidth;

	if (via && !displayForwardedFrom() && availableWidth > 0) {
		p.setPen(stm->msgServiceFg);
		paintLinkRipple(
			p,
			via->link,
			QRect(availableLeft, trect.top(), via->width, st::msgServiceFont->height),
			trect.topLeft());
		p.drawText(availableLeft, trect.top() + st::msgServiceFont->ascent, via->text);
		auto skipWidth = via->width + st::msgServiceFont->spacew;
		availableLeft += skipWidth;
		availableWidth -= skipWidth;
	}
	if (const auto guestChat = item->Get<HistoryMessageGuestChat>()) {
		if (availableWidth > 0) {
			p.setPen(stm->msgServiceFg);
			paintLinkRipple(
				p,
				guestChat->link,
				QRect(availableLeft, trect.top(), guestChat->width, st::msgServiceFont->height),
				trect.topLeft());
			p.drawText(availableLeft, trect.top() + st::msgServiceFont->ascent, guestChat->text);
			auto skipWidth = guestChat->width + st::msgServiceFont->spacew;
			availableLeft += skipWidth;
			availableWidth -= skipWidth;
		}
	}
	if (badgeWidth) {
		p.setPen(stm->msgDateFg);
		if (const auto badge = Get<RightBadge>()) {
			const auto badgeColor = (badge->role == BadgeRole::Creator)
				? st::rankOwnerFg->c
				: (badge->role == BadgeRole::Admin)
				? st::rankAdminFg->c
				: st::rankUserFg->c;
			const auto badgeLeft = trect.left()
				+ trect.width()
				- badgeWidth;
			if (badge->channel
				&& ExtrasSettings::getInstance().replaceBottomInfoWithIcons()) {
				const auto badgeTop = trect.top()
					+ (st::msgNameFont->height
						- stm->channelBadgeIcon.height()) / 2;
				stm->channelBadgeIcon.paint(
					p,
					badgeLeft,
					badgeTop,
					width());
			} else if (badge->role != BadgeRole::User) {
				const auto pill = ComputeBadgePillGeometry(badge);
				const auto badgeTop = trect.top()
					+ (st::msgNameFont->height - pill.height) / 2;
				PaintBadgePill(
					p,
					badge,
					QRect(badgeLeft, badgeTop, pill.width, pill.height),
					pill.textWidth,
					badgeColor,
					0.15,
					width(),
					context.now);
			} else if (!badge->tag.isEmpty()) {
				if (badge->ripple) {
					const auto pill = ComputeBadgePillGeometry(badge);
					const auto &padding = st::msgTagBadgePadding;
					const auto pillLeft = badgeLeft
						- (pill.width - pill.textWidth) / 2;
					const auto pillTop = trect.top() - padding.top();
					auto rippleColor = badgeColor;
					rippleColor.setAlphaF(0.1);
					badge->ripple->paint(
						p,
						pillLeft,
						pillTop,
						width(),
						&rippleColor);
					if (badge->ripple->empty()) {
						badge->ripple.reset();
					}
				}
				p.setPen(st::rankUserFg);
				badge->tag.draw(p, {
					.position = QPoint(badgeLeft, trect.top()),
					.availableWidth = badge->tag.maxWidth(),
					.now = context.now,
				});
			}
			if (!badge->boosts.isEmpty()) {
				const auto boostWidth = badge->boosts.maxWidth();
				p.setPen(badgeColor);
				badge->boosts.draw(p, {
					.position = QPoint(
						trect.left() + trect.width() - boostWidth,
						trect.top()),
					.availableWidth = boostWidth,
					.now = context.now,
				});
			}
		}
	}
	trect.setY(trect.y() + st::msgNameFont->height);
}

void Message::paintEphemeralBadge(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	const auto badge = Get<EphemeralBadge>();
	if (!badge || badge->text.isEmpty()) {
		return;
	}
	const auto stm = context.messageStyle();
	const auto &icon = stm->historyEphemeralIcon;
	const auto iconTop = trect.y()
		+ (st::msgNameStyle.font->height - icon.height()) / 2;
	icon.paint(p, trect.x(), iconTop, width());
	const auto skip = icon.width() + st::historyEphemeralIconSkip;
	p.setPen(stm->msgServiceFg);
	const auto available = trect.width() - skip;
	badge->text.draw(
		p,
		{
			.position = style::rtlpoint(
				trect.x() + skip,
				trect.y(),
				width() - available),
			.availableWidth = available,
			.palette = context.textPalette,
			.paused = context.paused,
			.elisionLines = 1,
		});
	trect.setY(trect.y() + badge->height);
}

void Message::paintTopicButton(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	const auto button = displayedTopicButton();
	if (!button) {
		return;
	}
	trect.setTop(trect.top() + st::topicButtonSkip);
	const auto padding = st::topicButtonPadding;
	const auto availableWidth = trect.width();
	const auto height = padding.top()
		+ st::msgNameFont->height
		+ padding.bottom();
	const auto width = std::max(
		std::min(
			availableWidth,
			(padding.left()
				+ button->name.maxWidth()
				+ st::topicButtonArrowSkip
				+ padding.right())),
		height);
	const auto rect = QRect(trect.x(), trect.y(), width, height);

	const auto stm = context.messageStyle();
	const auto skip = padding.right() + st::topicButtonArrowSkip;
	auto color = stm->msgServiceFg->c;
	color.setAlpha(color.alpha() / 8);
	p.setPen(Qt::NoPen);
	p.setBrush(color);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.drawRoundedRect(rect, height / 2, height / 2);
	}
	if (button->ripple) {
		button->ripple->paint(
			p,
			rect.x(),
			rect.y(),
			this->width(),
			&color);
		if (button->ripple->empty()) {
			button->ripple.reset();
		}
	}
	clearCustomEmojiRepaint();
	p.setPen(stm->msgServiceFg);
	button->name.draw(
		p,
		{
			.position = trect.marginsRemoved(padding).topLeft(),
			.availableWidth = width - padding.left() - skip,
			.palette = &stm->fwdTextPalette,
			.paused = context.paused,
			.elisionLines = 1,
		});

	const auto &icon = st::topicButtonArrow;
	icon.paint(
		p,
		rect.x() + rect.width() - skip + st::topicButtonArrowPosition.x(),
		rect.y() + padding.top() + st::topicButtonArrowPosition.y(),
		this->width(),
		stm->msgServiceFg->c);

	trect.setY(trect.y() + height + st::topicButtonSkip);
}

void Message::paintForwardedInfo(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	if (displayForwardedFrom()) {
		const auto item = data();
		const auto st = context.st;
		const auto stm = context.messageStyle();
		const auto forwarded = item->Get<HistoryMessageForwarded>();

		const auto &serviceFont = st::msgServiceFont;
		const auto skip1 = forwarded->psaType.isEmpty()
			? 0
			: st::historyPsaIconSkip1;
		const auto skip2 = forwarded->psaType.isEmpty()
			? 0
			: st::historyPsaIconSkip2;
		const auto fits = (forwarded->text.maxWidth() + skip1 <= trect.width());
		const auto skip = fits ? skip1 : skip2;
		const auto useWidth = trect.width() - skip;
		const auto countedHeight = forwarded->text.countHeight(useWidth);
		const auto breakEverywhere = (countedHeight > 2 * serviceFont->height);
		p.setPen(!forwarded->psaType.isEmpty()
			? st->boxTextFgGood()
			: stm->msgServiceFg);
		p.setFont(serviceFont);
		const auto &fwdPalette = !forwarded->psaType.isEmpty()
			? st->historyPsaForwardPalette()
			: stm->fwdTextPalette;
		const auto rippleLinkRange = (_linkRipple && _linkRipple->link)
			? forwarded->text.linkRangeFor(_linkRipple->link)
			: TextSelection();
		const auto rippleBelongsHere = !rippleLinkRange.empty();
		if (_linkRipple
			&& _linkRipple->ripple
			&& _linkRipple->cachedWidth != useWidth
			&& rippleBelongsHere) {
			_linkRipple = nullptr;
		}
		if (_linkRipple && _linkRipple->ripple && rippleBelongsHere) {
			auto color = p.pen().color();
			color.setAlphaF(0.1);
			_linkRipple->ripple->paint(
				p,
				trect.x() + _linkRipple->maskOffset.x(),
				trect.y() + _linkRipple->maskOffset.y(),
				width(),
				&color);
			if (_linkRipple->ripple->empty()) {
				_linkRipple = nullptr;
			}
		}
		const auto needRippleMask = _linkRipple
			&& _linkRipple->link
			&& !_linkRipple->ripple
			&& rippleBelongsHere;
		const auto hiddenTooltip = Get<HiddenSenderTooltip>();
		const auto recomputeHidden = hiddenTooltip
			&& (hiddenTooltip->cachedWidth != useWidth);
		const auto hiddenSenderRange = recomputeHidden
			? forwarded->text.linkRangeFor(
				HiddenSenderInfo::ForwardClickHandler())
			: TextSelection();
		auto highlightPath = QPainterPath();
		auto highlightRequest = Ui::Text::HighlightInfoRequest{
			.range = needRippleMask ? rippleLinkRange : hiddenSenderRange,
			.outPath = &highlightPath,
		};
		const auto needHighlight = needRippleMask
			|| !hiddenSenderRange.empty();
		forwarded->text.draw(
			p,
			{
				.position = { trect.x(), trect.y() },
				.availableWidth = useWidth,
				.palette = &fwdPalette,
				.paused = context.paused,
				.highlight = needHighlight ? &highlightRequest : nullptr,
				.elisionLines = 2,
				.elisionBreakEverywhere = breakEverywhere,
			});
		if (recomputeHidden) {
			hiddenTooltip->cachedWidth = useWidth;
			if (!hiddenSenderRange.empty() && !highlightPath.isEmpty()) {
				hiddenTooltip->linkRect
					= highlightPath.boundingRect().toRect();
			}
		}
		if (needRippleMask && !highlightPath.isEmpty()) {
			createLinkRippleMask(
				highlightPath,
				trect.topLeft(),
				useWidth,
				st::nameRipplePadding,
				st::nameRippleRadius);
		} else if (needRippleMask) {
			_linkRipple = nullptr;
		}
		if (!forwarded->psaType.isEmpty()
			&& (Message::context() != Context::MediaEditor)) {
			const auto entry = Get<PsaTooltipState>();
			Assert(entry != nullptr);
			const auto shown = entry->buttonVisibleAnimation.value(
				entry->buttonVisible ? 1. : 0.);
			if (shown > 0) {
				const auto &icon = stm->historyPsaIcon;
				const auto position = fits
					? st::historyPsaIconPosition1
					: st::historyPsaIconPosition2;
				const auto x = trect.x() + trect.width() - position.x() - icon.width();
				const auto y = trect.y() + position.y();
				if (shown == 1) {
					icon.paint(p, x, y, trect.width());
				} else {
					p.save();
					p.translate(x + icon.width() / 2, y + icon.height() / 2);
					p.scale(shown, shown);
					p.setOpacity(shown);
					icon.paint(p, -icon.width() / 2, -icon.height() / 2, width());
					p.restore();
				}
			}
		}

		trect.setY(trect.y() + ((fits ? 1 : 2) * serviceFont->height));
	}
}

void Message::paintReplyInfo(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	if (const auto reply = headerReply()) {
		reply->paint(
			p,
			this,
			context,
			trect.x(),
			trect.y(),
			trect.width(),
			true);
		trect.setY(trect.y() + reply->height());
	}
}

void Message::paintSummaryHeaderInfo(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	if (const auto summaryHeader = Get<SummaryHeader>()) {
		summaryHeader->paint(
			p,
			this,
			context,
			trect.x(),
			trect.y(),
			bubblelessHeaderWidth(
				trect.width(),
				summaryHeader->maxWidth()),
			true);
		trect.setY(trect.y() + summaryHeader->height());
	}
}

void Message::paintViaBotIdInfo(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	const auto item = data();
	if (!displayFromName() && !displayForwardedFrom()) {
		if (auto via = item->Get<HistoryMessageVia>()) {
			const auto stm = context.messageStyle();
			p.setFont(st::msgServiceNameFont);
			p.setPen(stm->msgServiceFg);
			paintLinkRipple(
				p,
				via->link,
				QRect(trect.x(), trect.y(), via->width, st::msgServiceNameFont->height),
				trect.topLeft());
			Ui::DrawTextLeft(
				p,
				trect.left(),
				trect.top(),
				width(),
				via->text);
			trect.setY(trect.y() + st::msgServiceNameFont->height);
		}
	}
}

void Message::paintText(
		QPainter &p,
		QRect &trect,
		const PaintContext &context) const {
	if (!hasVisibleText()) {
		return;
	}
	const auto stm = context.messageStyle();
	p.setPen(stm->historyTextFg);
	p.setFont(st::msgFont);
	if (const auto botTop = Get<FakeBotAboutTop>()) {
		botTop->text.draw(
			p,
			{
				.position = style::rtlrect(trect, width()).topLeft(),
				.availableWidth = trect.width(),
				.palette = context.textPalette,
				.paused = context.paused,
				.elisionLines = 1,
			});
		trect.setY(trect.y() + botTop->height);
	}
	if (const auto rich = const_cast<Message*>(this)->richpage()) {
	    paintRichText(p, rich, richPageRect(trect), context);
		return;
	}

	if (!context.clip.intersects(trect)
		&& context.skipDrawingParts == PaintContext::SkipDrawingParts::None
		&& !context.gestureHorizontal.translation) {
		return;
	}
	prepareCustomEmojiPaint(text());

	const auto rippleLinkRange = (_linkRipple && _linkRipple->link)
		? text().linkRangeFor(_linkRipple->link)
		: TextSelection();
	const auto rippleBelongsHere = !rippleLinkRange.empty();
	if (_linkRipple
		&& _linkRipple->ripple
		&& _linkRipple->cachedWidth != trect.width()
		&& rippleBelongsHere) {
		_linkRipple = nullptr;
	}
	if (_linkRipple && _linkRipple->ripple && rippleBelongsHere) {
		auto color = stm->textPalette.linkFg->c;
		color.setAlphaF(0.1);
		_linkRipple->ripple->paint(
			p,
			trect.x() + _linkRipple->maskOffset.x(),
			trect.y() + _linkRipple->maskOffset.y(),
			width(),
			&color);
		if (_linkRipple->ripple->empty()) {
			_linkRipple = nullptr;
		}
	}
	const auto needRippleMask = _linkRipple
		&& _linkRipple->link
		&& !_linkRipple->ripple
		&& rippleBelongsHere;
	auto ripplePath = QPainterPath();
	auto rippleRequest = Ui::Text::HighlightInfoRequest{
		.range = rippleLinkRange,
		.outPath = &ripplePath,
	};

	const auto appearing = Get<TextAppearing>();
	const auto appearingClip = appearing
		&& appearing->use
		&& (Message::context() != Context::MediaEditor);
	auto linePostprocess = std::optional<Ui::Text::LinePostprocess>();
	if (appearingClip) {
		const auto shown = appearing->shownLine;
		const auto &line = appearing->lines[shown];

		p.save();
		p.setClipRect(QRect(
			trect.x(),
			trect.y(),
			trect.width(),
			line.bottom));

		const auto revealedWidth = appearing->revealedLineWidth;
		const auto lineWidth = line.width;
		const auto availableWidth = std::max(textRealWidth(), trect.width());
		linePostprocess.emplace(Ui::Text::LinePostprocess{
			.method = [=](int lineIndex) -> Fn<void(QImage&)> {
				if (lineIndex != shown || revealedWidth >= lineWidth) {
					return nullptr;
				}
				return [=](QImage &cache) {
					details::ApplyRevealGradient(appearing, cache, availableWidth);
				};
			},
			.cache = &appearing->lineCache,
		});
	}
	const auto historyEntry = (Message::context() == Context::History)
		&& data()->isHistoryEntry();
	const auto useLayoutCache = !linePostprocess
		&& historyEntry
		&& (height() <= context.area.height());
	if (!useLayoutCache) {
		const_cast<Message*>(this)->unloadTextLayout();
	} else if (!_textLayoutCache) {
		_textLayoutCache = std::make_unique<Ui::Text::LayoutCache>();
		history()->owner().registerHeavyViewPart(const_cast<Message*>(this));
	}

	const auto transition = (_bubbleTransition
		&& _bubbleTransition->animating())
		? _bubbleTransition.get()
		: nullptr;
	if (transition) {
		// 过渡期间文字按最终排版绘制，只露出气泡当前尺寸内的部分。
		p.save();
		p.setClipRect(trect, Qt::IntersectClip);
		if (transition->oldText()) {
			paintBubbleTransitionText(p, trect, context);
			p.setOpacity(p.opacity() * transition->progress());
		}
	}
	auto highlightRequest = context.computeHighlightCache();
	const auto highlight = needRippleMask
		? &rippleRequest
		: (highlightRequest ? &*highlightRequest : nullptr);
	const auto clipText = historyEntry
		&& !highlight
		&& (context.skipDrawingParts == PaintContext::SkipDrawingParts::None);
	const auto margin = st::msgFont->height;
	const auto textContext = Ui::Text::PaintContext{
		.position = trect.topLeft(),
		.availableWidth = std::max(textRealWidth(), trect.width()),
		.clip = clipText
			? context.clip.adjusted(0, -margin, 0, margin)
			: QRect(),
		.palette = &stm->textPalette,
		.pre = stm->preCache.get(),
		.blockquote = context.quoteCache(
			contentColorCollectible(),
			contentColorIndex()),
		.colors = context.st->highlightColors(),
		.spoiler = Ui::Text::DefaultSpoilerCache(),
		.now = context.now,
		.pausedEmoji = context.paused || On(PowerSaving::kEmojiChat),
		.pausedSpoiler = context.paused || On(PowerSaving::kChatSpoiler),
		.selection = context.selection,
		.highlight = highlight,
		.useFullWidth = true,
		.linePostprocess = linePostprocess ? &*linePostprocess : nullptr,
		.repaintEmoji = text().hasCustomEmoji()
			? delegate()->elementEmojiRepaint(this, p)
			: nullptr,
		.layoutCache = useLayoutCache ? _textLayoutCache.get() : nullptr,
	};
	text().draw(p, textContext);
	if (needRippleMask && !ripplePath.isEmpty()) {
		createLinkRippleMask(
			ripplePath,
			trect.topLeft(),
			trect.width(),
			st::linkRipplePadding,
			st::linkRippleRadius);
	} else if (needRippleMask) {
		_linkRipple = nullptr;
	}
	if (transition) {
		p.restore();
	}
	if (appearingClip) {
		p.restore();
	}
}

void Message::paintBubbleTransitionText(
		QPainter &p,
		QRect trect,
		const PaintContext &context) const {
	const auto stm = context.messageStyle();
	const auto opacity = p.opacity();
	p.setOpacity(opacity * (1. - _bubbleTransition->progress()));
	_bubbleTransition->oldText()->draw(p, {
		.position = trect.topLeft(),
		.availableWidth = _bubbleTransition->oldTextWidth(),
		.palette = &stm->textPalette,
		.pre = stm->preCache.get(),
		.blockquote = context.quoteCache(
			contentColorCollectible(),
			contentColorIndex()),
		.colors = context.st->highlightColors(),
		.spoiler = Ui::Text::DefaultSpoilerCache(),
		.now = context.now,
		.pausedEmoji = true,
		.pausedSpoiler = true,
		.useFullWidth = true,
	});
	p.setOpacity(opacity);
}

void Message::drawInfo(
		QPainter &p,
		const PaintContext &context,
		int right,
		int bottom,
		int width,
		InfoDisplayType type) const {
	if (hidesBottomInfo()) {
		return;
	}
	p.setFont(st::msgDateFont);

	const auto st = context.st;
	const auto stm = context.messageStyle();
	int32 infoRight = right, infoBottom = bottom;
	switch (type) {
	case InfoDisplayType::Default:
		infoRight -= st::msgPadding.right() - st::msgDateDelta.x();
		infoBottom -= st::msgPadding.bottom() - st::msgDateDelta.y();
		p.setPen(stm->msgDateFg);
	break;
	case InfoDisplayType::Image:
	case InfoDisplayType::ImageLeftToRight:
		infoRight -= st::msgDateImgDelta + st::msgDateImgPadding.x();
		infoBottom -= st::msgDateImgDelta + st::msgDateImgPadding.y();
	break;
	case InfoDisplayType::Background:
		infoRight -= st::msgDateImgPadding.x();
		infoBottom -= st::msgDateImgPadding.y();
	break;
	}

	const auto size = _bottomInfo.currentSize();
	const auto dateX = infoRight - size.width();
	const auto dateY = infoBottom - size.height();
	if (type != InfoDisplayType::Default) {
		const auto &timestamp = st->mediaTimestampStyle();
		p.setPen(timestamp.foreground());
		const auto dateW = size.width() + 2 * st::msgDateImgPadding.x();
		const auto dateH = size.height() + 2 * st::msgDateImgPadding.y();
		timestamp.paintBackground(p, QRect(
			dateX - st::msgDateImgPadding.x(),
			dateY - st::msgDateImgPadding.y(),
			dateW,
			dateH));
	}
	_bottomInfo.paint(
		p,
		{ dateX, dateY },
		width,
		delegate()->elementShownUnread(this),
		type,
		context);
}

void Message::drawRightAction(
		QPainter &p,
		const PaintContext &context,
		int left,
		int top,
		int outerWidth) const {
	ensureRightAction();

	const auto size = rightActionSize();
	const auto st = context.st;

	if (_rightAction->ripple) {
		const auto &stm = context.messageStyle();
		const auto colorOverride = &stm->msgWaveformInactive->c;
		_rightAction->ripple->paint(
			p,
			left,
			top,
			size->width(),
			colorOverride);
		if (_rightAction->ripple->empty()) {
			_rightAction->ripple.reset();
		}
	}
	if (_rightAction->second && _rightAction->second->ripple) {
		const auto &stm = context.messageStyle();
		const auto colorOverride = &stm->msgWaveformInactive->c;
		_rightAction->second->ripple->paint(
			p,
			left,
			top + st::historyFastCloseSize,
			size->width(),
			colorOverride);
		if (_rightAction->second->ripple->empty()) {
			_rightAction->second->ripple.reset();
		}
	}

	p.setPen(Qt::NoPen);
	p.setBrush(st->msgServiceBg());
	{
		auto hq = PainterHighQualityEnabler(p);
		const auto rect = style::rtlrect(
			left,
			top,
			size->width(),
			size->height(),
			outerWidth);
		const auto usual = st::historyFastShareSize;
		if (size->width() == size->height() && size->width() == usual) {
			p.drawEllipse(rect);
		} else {
			p.drawRoundedRect(rect, usual / 2, usual / 2);
		}
	}
	if (displayRightActionComments()) {
		const auto &icon = st->historyFastCommentsIcon();
		icon.paint(
			p,
			left + (size->width() - icon.width()) / 2,
			top + (st::historyFastShareSize - icon.height()) / 2,
			outerWidth);
		const auto views = data()->Get<HistoryMessageViews>();
		Assert(views != nullptr);
		if (views->repliesSmall.textWidth > 0) {
			p.setPen(st->msgServiceFg());
			p.setFont(st::semiboldFont);
			Ui::DrawTextLeft(
				p,
				left + (size->width() - views->repliesSmall.textWidth) / 2,
				top + st::historyFastShareSize,
				outerWidth,
				views->repliesSmall.text,
				views->repliesSmall.textWidth);
		}
	} else if (_rightAction->second) {
		st->historyFastCloseIcon().paintInCenter(
			p,
			QRect(left, top, size->width(), size->width()));
		st->historyFastMoreIcon().paintInCenter(
			p,
			QRect(left, size->width() + top, size->width(), size->width()));
	} else {
		const auto &icon = data()->isSponsored()
			? st->historyFastCloseIcon()
			: (displayFastShare()
				&& !isPinnedContext()
				&& this->context() != Context::SavedSublist)
			? st->historyFastShareIcon()
			: st->historyGoToOriginalIcon();
		icon.paintInCenter(p, Rect(left, top, *size));
	}
}

void Message::paintLinkRipple(
		QPainter &p,
		const ClickHandlerPtr &handler,
		QRect linkRect,
		QPoint textPosition) const {
	const auto raw = _linkRipple.get();
	if (!raw || raw->link != handler) {
		return;
	}
	if (const auto ripple = raw->ripple.get()) {
		auto color = p.pen().color();
		color.setAlpha(25);
		ripple->paint(
			p,
			textPosition.x() + raw->maskOffset.x(),
			textPosition.y() + raw->maskOffset.y(),
			width(),
			&color);
		if (ripple->empty()) {
			_linkRipple = nullptr;
		}
	} else {
		createLinkRippleMask(
			linkRect,
			textPosition,
			st::nameRipplePadding,
			st::nameRippleRadius);
	}
}

void Message::paintSummarize(
		QPainter &p,
		int x,
		int y,
		bool right,
		const PaintContext &context,
		QRect g) const {
	if (!_summarize) {
		return;
	}
	const auto s = _summarize->size();
	const auto bottomY = y - s.height() - st::msgDateImgDelta;
	if (bottomY < g.top()) {
		return;
	}
	const auto topY = g.top();
	const auto buttonY = std::min(
		std::max(topY, context.area.y() + st::msgDateImgDelta),
		bottomY);
	_summarize->paint(
		p,
		x - (right ? 0 : s.width()),
		buttonY,
		context);
}

} // namespace HistoryView

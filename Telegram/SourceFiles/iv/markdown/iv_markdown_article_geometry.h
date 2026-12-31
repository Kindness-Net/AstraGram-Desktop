/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "iv/markdown/iv_markdown_article_selection.h"

namespace Iv::Markdown {

[[nodiscard]] bool IsDisplayMathSegment(const SelectableSegment &segment);
[[nodiscard]] QRect ClipRectToViewport(QRect rect, QRect viewport);
[[nodiscard]] bool ContainsPoint(QRect rect, QPoint point);
[[nodiscard]] bool ButtonRowControlFullyVisible(const LaidOutBlock &block);
[[nodiscard]] std::vector<MarkdownArticleRevealLine> CollectRevealLines(
	const std::vector<LaidOutBlock> &blocks,
	const style::Markdown &st);
[[nodiscard]] QRect LogicalTextRectForSegment(const SelectableSegment &segment);
[[nodiscard]] MarkdownArticleHitTestResult HitTextSegment(
	const SelectableSegment &segment,
	QPoint point,
	Ui::Text::StateRequest::Flags flags);
[[nodiscard]] MarkdownArticleHitTestResult HitCodeBlockHeader(
	const SelectableSegment &segment,
	QPoint point,
	Ui::Text::StateRequest::Flags flags);
[[nodiscard]] MarkdownArticleHitTestResult HitBlockSegment(
	const SelectableSegment &segment,
	QPoint point,
	Ui::Text::StateRequest::Flags flags);
[[nodiscard]] MarkdownArticleHitTestResult HitSegmentFallback(
	const std::vector<SelectableSegment> &segments,
	SegmentSpan span,
	QPoint point);
[[nodiscard]] std::optional<PreparedLink> CollapsibleQuoteToggleAt(
	const std::vector<LaidOutBlock> &blocks,
	QPoint point);
[[nodiscard]] bool ValidBlockPath(const PreparedEditBlockPath &path);
[[nodiscard]] PreparedEditHit EditHitForBlocks(
	const std::vector<LaidOutBlock> &blocks,
	QPoint point);
[[nodiscard]] MarkdownArticleButtonRowButtonHit ButtonRowButtonHitForBlocks(
	const std::vector<LaidOutBlock> &blocks,
	QPoint point);
[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForBlocks(
	const std::vector<LaidOutBlock> &blocks,
	QPoint point);
[[nodiscard]] std::optional<PreparedEditLeafSource> EditableLeafForSegment(
	const SelectableSegment &segment);
[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForBlockContainer(
	const std::vector<LaidOutBlock> &blocks,
	QPoint point,
	std::optional<PreparedEditBlockContainerPath> container,
	QRect containerRect);
[[nodiscard]] MarkdownArticleDropLocation EditStructuralDropTarget(
	const std::vector<LaidOutBlock> &blocks,
	QPoint point,
	const PreparedEditSelection &selection);

} // namespace Iv::Markdown

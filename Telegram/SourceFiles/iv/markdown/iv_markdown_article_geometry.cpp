/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "iv/markdown/iv_markdown_article_geometry.h"

#include "iv/markdown/iv_markdown_article_text.h"
#include "iv/markdown/iv_markdown_button_row.h"
#include "iv/markdown/iv_markdown_prepare_links.h"
#include "ui/basic_click_handlers.h"
#include "ui/text/text_extended_data.h"
#include "styles/style_iv.h"

#include <algorithm>
#include <limits>

namespace Iv::Markdown {
namespace {

void AppendRevealLine(
		std::vector<MarkdownArticleRevealLine> *lines,
		int left,
		int width,
		int bottom,
		int baseline,
		bool rtl) {
	if (width < 0) {
		return;
	}
	const auto previousBottom = lines->empty()
		? std::numeric_limits<int>::lowest()
		: lines->back().bottom;
	if (bottom <= previousBottom) {
		return;
	}
	lines->push_back({
		.left = left,
		.width = width,
		.bottom = bottom,
		.rtl = rtl,
		.baseline = baseline,
	});
}

void AppendGenericRevealBand(
		std::vector<MarkdownArticleRevealLine> *lines,
		QRect rect) {
	if (rect.isEmpty()) {
		return;
	}
	const auto bottom = rect.y() + rect.height();
	AppendRevealLine(
		lines,
		rect.x(),
		rect.width(),
		bottom,
		bottom,
		false);
}

void AppendTextRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const Ui::Text::String &leaf,
		QRect textRect,
		QRect visibleRect,
		int textWidth) {
	if (textRect.isEmpty() || visibleRect.isEmpty() || (textWidth <= 0)) {
		return;
	}
	const auto geometry = leaf.countLinesGeometry(textWidth);
	const auto viewportLeft = visibleRect.x();
	const auto viewportRight = visibleRect.x() + visibleRect.width();
	for (const auto &line : geometry) {
		const auto left = textRect.x() + line.left;
		const auto right = left + line.width;
		const auto visibleLeft = std::clamp(
			left,
			viewportLeft,
			viewportRight);
		const auto visibleRight = std::clamp(
			right,
			viewportLeft,
			viewportRight);
		AppendRevealLine(
			lines,
			visibleLeft,
			visibleRight - visibleLeft,
			textRect.y() + line.bottom,
			textRect.y() + line.baseline,
			line.rtl);
	}
}

void AppendBlocksRevealLines(
		const std::vector<LaidOutBlock> &blocks,
		const style::Markdown &st,
		std::vector<MarkdownArticleRevealLine> *lines);

void AppendTableRowRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const LaidOutBlock &block,
		const style::Markdown &st) {
	if (block.visibleTableRect.isEmpty()) {
		return;
	}
	const auto border = std::max(block.tableBordered ? st.table.border : 0, 0);
	const auto tableBottom = block.visibleTableRect.y()
		+ block.visibleTableRect.height();
	for (const auto &row : block.tableRows) {
		if (row.outer.height() <= 0) {
			continue;
		}
		const auto bottom = std::min(
			row.outer.y() + row.outer.height() + border,
			tableBottom);
		AppendRevealLine(
			lines,
			block.visibleTableRect.x(),
			block.visibleTableRect.width(),
			bottom,
			bottom,
			false);
	}
}

void AppendTableRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const LaidOutBlock &block,
		const style::Markdown &st) {
	AppendTextRevealLines(
		lines,
		block.leaf,
		block.textRect,
		ClipRectToViewport(block.textRect, block.outer),
		block.textWidth);
	AppendTableRowRevealLines(lines, block, st);
}

void AppendMediaRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const LaidOutBlock &block) {
	AppendGenericRevealBand(lines, block.visibleMediaRect);
	AppendTextRevealLines(
		lines,
		block.leaf,
		block.textRect,
		ClipRectToViewport(block.textRect, block.outer),
		block.textWidth);
}

void AppendEmbedPostRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const LaidOutBlock &block,
		const style::Markdown &st) {
	if (!block.headerRect.isEmpty()) {
		const auto bottom = block.headerRect.y() + block.headerRect.height();
		AppendRevealLine(
			lines,
			block.mediaRect.x(),
			block.mediaRect.width(),
			bottom,
			bottom,
			false);
	} else if (block.children.empty()) {
		AppendGenericRevealBand(lines, block.mediaRect);
	}
	AppendBlocksRevealLines(block.children, st, lines);
	AppendTextRevealLines(
		lines,
		block.leaf,
		block.textRect,
		ClipRectToViewport(block.textRect, block.outer),
		block.textWidth);
}

void AppendDetailsRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const LaidOutBlock &block,
		const style::Markdown &st) {
	AppendTextRevealLines(
		lines,
		block.leaf,
		block.textRect,
		ClipRectToViewport(block.textRect, block.headerRect),
		block.textWidth);
	AppendBlocksRevealLines(block.children, st, lines);
}

void AppendBlockRevealLines(
		std::vector<MarkdownArticleRevealLine> *lines,
		const LaidOutBlock &block,
		const style::Markdown &st) {
	switch (block.kind) {
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::CodeBlock:
		AppendTextRevealLines(
			lines,
			block.leaf,
			block.textRect,
			(block.kind == PreparedBlockKind::CodeBlock)
				? ClipRectToViewport(block.textRect, block.contentRect)
				: ClipRectToViewport(block.textRect, block.outer),
			block.textWidth);
		break;
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
		AppendGenericRevealBand(lines, block.outer);
		break;
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
	case PreparedBlockKind::Quote:
		AppendBlocksRevealLines(block.children, st, lines);
		break;
	case PreparedBlockKind::DisplayMath:
		AppendGenericRevealBand(lines, block.visibleFormulaRect);
		break;
	case PreparedBlockKind::Table:
		AppendTableRevealLines(lines, block, st);
		break;
	case PreparedBlockKind::Details:
		AppendDetailsRevealLines(lines, block, st);
		break;
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
	case PreparedBlockKind::Placeholder:
		AppendMediaRevealLines(lines, block);
		break;
	case PreparedBlockKind::RelatedArticle:
		AppendGenericRevealBand(lines, block.visibleMediaRect);
		break;
	case PreparedBlockKind::EmbedPost:
		AppendEmbedPostRevealLines(lines, block, st);
		break;
	}
}

void AppendBlocksRevealLines(
		const std::vector<LaidOutBlock> &blocks,
		const style::Markdown &st,
		std::vector<MarkdownArticleRevealLine> *lines) {
	for (const auto &block : blocks) {
		AppendBlockRevealLines(lines, block, st);
	}
}

[[nodiscard]] Ui::Text::StateResult TextStateAtLeaf(
		const Ui::Text::String &leaf,
		QRect rect,
		int width,
		QPoint point,
		Ui::Text::StateRequest::Flags flags,
		style::align align = style::al_left,
		bool clampToRect = false) {
	if (rect.isEmpty()) {
		return {};
	}
	if (!rect.contains(point)) {
		if (!clampToRect) {
			return {};
		}
		point.setX(std::clamp(point.x(), rect.left(), rect.right()));
		point.setY(std::clamp(point.y(), rect.top(), rect.bottom()));
	}
	auto request = Ui::Text::StateRequest();
	request.align = align;
	request.flags = flags;
	const auto availableWidth = std::max(width, 1);
	return leaf.getState(
		point - rect.topLeft(),
		TextGeometry(availableWidth),
		request);
}

[[nodiscard]] std::optional<PreparedLink> PreparedLinkForMediaActivation(
		const MediaActivation &activation) {
	if (activation.kind != MediaActivationKind::ExternalUrl
		|| activation.url.isEmpty()) {
		return std::nullopt;
	}
	if (const auto prepared = ClassifiedLink(0, activation.url, nullptr);
		prepared.kind == PreparedLinkKind::External) {
		return prepared;
	}
	return PreparedLink{
		.kind = PreparedLinkKind::External,
		.target = activation.url,
		.copyText = UrlClickHandler::EncodeForOpening(activation.url),
		.entityType = EntityType::Url,
		.shown = EntityLinkShown::Full,
	};
}

[[nodiscard]] std::optional<PreparedLink> PreparedLinkForDetailsBlock(
		const SelectableSegment &segment) {
	if (!segment.block
		|| segment.block->kind != PreparedBlockKind::Details
		|| segment.block->anchorId.isEmpty()) {
		return std::nullopt;
	}
	return PreparedLink{
		.kind = PreparedLinkKind::ToggleDetails,
		.target = segment.block->anchorId,
	};
}

[[nodiscard]] MarkdownArticleHitTestResult HitSegmentBoundary(
		const SelectableSegment &segment,
		int offset) {
	auto result = MarkdownArticleHitTestResult();
	result.segmentIndex = segment.index;
	result.forcedOffset = std::clamp(offset, 0, SegmentLength(segment));
	result.state.uponSymbol = true;
	result.state.afterSymbol = (result.forcedOffset > 0);
	return result;
}

[[nodiscard]] PreparedEditBlockSource EditBlockSourceFromPath(
		PreparedEditBlockPath path) {
	return { .path = std::move(path) };
}

[[nodiscard]] PreparedEditTableRowSource EditTableRowSourceFromCell(
		const PreparedEditTableCellSource &source) {
	return {
		.block = source.block,
		.tableRowIndex = source.tableRowIndex,
	};
}

[[nodiscard]] PreparedEditHit WithLeaf(
		PreparedEditHit hit,
		const std::optional<PreparedEditLeafSource> &leaf) {
	if (leaf) {
		hit.leaf = *leaf;
	}
	return hit;
}

[[nodiscard]] PreparedEditHit EditHitFromBlockSource(
		const PreparedEditBlockSource &source,
		const std::optional<PreparedEditLeafSource> &leaf = std::nullopt) {
	if (!ValidBlockPath(source.path)) {
		return {};
	}
	auto result = PreparedEditHit();
	result.kind = PreparedEditHitKind::Block;
	result.block = source;
	return WithLeaf(std::move(result), leaf);
}

[[nodiscard]] PreparedEditHit EditHitFromListItemSource(
		const PreparedEditListItemSource &source,
		const std::optional<PreparedEditLeafSource> &leaf = std::nullopt) {
	if (!ValidBlockPath(source.block) || source.listItemIndex < 0) {
		return {};
	}
	auto result = PreparedEditHit();
	result.kind = PreparedEditHitKind::ListItem;
	result.block = EditBlockSourceFromPath(source.block);
	result.listItem = source;
	return WithLeaf(std::move(result), leaf);
}

[[nodiscard]] PreparedEditHit EditHitFromTableRowSource(
		const PreparedEditTableRowSource &source,
		const std::optional<PreparedEditLeafSource> &leaf = std::nullopt) {
	if (!ValidBlockPath(source.block) || source.tableRowIndex < 0) {
		return {};
	}
	auto result = PreparedEditHit();
	result.kind = PreparedEditHitKind::TableRow;
	result.block = EditBlockSourceFromPath(source.block);
	result.tableRow = source;
	return WithLeaf(std::move(result), leaf);
}

[[nodiscard]] PreparedEditHit EditHitFromTableCellSource(
		const PreparedEditTableCellSource &source,
		const std::optional<PreparedEditLeafSource> &leaf = std::nullopt) {
	if (!ValidBlockPath(source.block)
		|| source.tableRowIndex < 0
		|| source.tableCellIndex < 0) {
		return {};
	}
	auto result = PreparedEditHit();
	result.kind = PreparedEditHitKind::TableCell;
	result.block = EditBlockSourceFromPath(source.block);
	result.tableRow = EditTableRowSourceFromCell(source);
	result.tableCell = source;
	return WithLeaf(std::move(result), leaf);
}

[[nodiscard]] PreparedEditHit EditHitFromLeafSource(
		const PreparedEditLeafSource &source,
		bool preferLeaf) {
	if (!ValidBlockPath(source.block)) {
		return {};
	}
	switch (source.kind) {
	case PreparedEditLeafKind::ListItemText:
		return EditHitFromListItemSource(
			PreparedEditListItemSource{
				.block = source.block,
				.listItemIndex = source.listItemIndex,
			},
			source);
	case PreparedEditLeafKind::TableCellText:
		return EditHitFromTableCellSource(
			PreparedEditTableCellSource{
				.block = source.block,
				.tableRowIndex = source.tableRowIndex,
				.tableCellIndex = source.tableCellIndex,
			},
			source);
	case PreparedEditLeafKind::BlockText:
	case PreparedEditLeafKind::BlockCaption:
	case PreparedEditLeafKind::MathFormula: {
		auto result = PreparedEditHit();
		result.kind = preferLeaf
			? PreparedEditHitKind::Leaf
			: PreparedEditHitKind::Block;
		result.block = EditBlockSourceFromPath(source.block);
		result.leaf = source;
		return result;
	} break;
	}
	return {};
}

[[nodiscard]] PreparedEditHit EditFallbackHitForBlock(
		const LaidOutBlock &block);

[[nodiscard]] PreparedEditHit EditHitForBlock(
		const LaidOutBlock &block,
		QPoint point);

[[nodiscard]] PreparedEditBlockContainerPath ListItemChildContainer(
		const PreparedEditListItemSource &source) {
	auto result = source.block.container;
	result.steps.push_back({
		.kind = PreparedEditBlockContainerKind::ListItemChildren,
		.blockIndex = source.block.index,
		.listItemIndex = source.listItemIndex,
	});
	return result;
}

[[nodiscard]] bool HitHasRealBlockInContainer(
		const PreparedEditHit &hit,
		const PreparedEditBlockContainerPath &container) {
	return hit.block
		&& (hit.block->path.container.steps.size() >= container.steps.size())
		&& std::equal(
			container.steps.begin(),
			container.steps.end(),
			hit.block->path.container.steps.begin());
}

[[nodiscard]] PreparedEditHit EditFallbackHitForBlock(
		const LaidOutBlock &block) {
	if (block.editListItem) {
		return EditHitFromListItemSource(*block.editListItem);
	} else if (block.editBlock) {
		return EditHitFromBlockSource(*block.editBlock);
	} else if (block.editLeaf) {
		return EditHitFromLeafSource(*block.editLeaf, false);
	}
	return {};
}

[[nodiscard]] QRect VisibleTextRectForBlock(const LaidOutBlock &block) {
	switch (block.kind) {
	case PreparedBlockKind::CodeBlock:
		return ClipRectToViewport(block.textRect, block.contentRect);
	case PreparedBlockKind::Details:
		return ClipRectToViewport(block.textRect, block.headerRect);
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::DisplayMath:
	case PreparedBlockKind::Table:
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
	case PreparedBlockKind::RelatedArticle:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Placeholder:
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
	case PreparedBlockKind::Quote:
		return ClipRectToViewport(block.textRect, block.outer);
	}
	return ClipRectToViewport(block.textRect, block.outer);
}

[[nodiscard]] PreparedEditHit EditHitForTableCell(
		const LaidOutTableCell &cell,
		QPoint point) {
	auto leaf = ContainsPoint(ClipRectToViewport(cell.textRect, cell.outer), point)
		? cell.editLeaf
		: std::optional<PreparedEditLeafSource>();
	if (cell.editCell) {
		return EditHitFromTableCellSource(*cell.editCell, leaf);
	} else if (leaf) {
		return EditHitFromLeafSource(*leaf, false);
	}
	return {};
}

[[nodiscard]] PreparedEditHit EditHitForTableBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (ContainsPoint(VisibleTextRectForBlock(block), point) && block.editLeaf) {
		if (block.editBlock) {
			return EditHitFromBlockSource(*block.editBlock, block.editLeaf);
		}
		return EditHitFromLeafSource(*block.editLeaf, false);
	}
	for (const auto &row : block.tableRows) {
		for (const auto &cell : row.cells) {
			if (ContainsPoint(TableCellHitRect(block, cell), point)) {
				if (const auto result = EditHitForTableCell(cell, point);
					result.valid()) {
					return result;
				}
			}
		}
	}
	for (const auto &row : block.tableRows) {
		if (ContainsPoint(row.outer, point)) {
			if (row.editRow) {
				return EditHitFromTableRowSource(*row.editRow);
			}
		}
	}
	return EditFallbackHitForBlock(block);
}

[[nodiscard]] PreparedEditHit EditHitForListBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (!block.children.empty()) {
		if (const auto result = EditHitForBlocks(block.children, point);
			result.valid()) {
			return result;
		}
	}
	return EditFallbackHitForBlock(block);
}

[[nodiscard]] PreparedEditHit EditHitForListItemBlock(
		const LaidOutBlock &block,
		QPoint point) {
	const auto listItemHit = EditFallbackHitForBlock(block);
	if (ContainsPoint(block.contentRect, point) && !block.children.empty()) {
		if (const auto childHit = EditHitForBlocks(block.children, point);
			childHit.valid()) {
			if (block.editListItem
				&& HitHasRealBlockInContainer(
					childHit,
					ListItemChildContainer(*block.editListItem))) {
				return childHit;
			}
			return childHit.leaf
				? WithLeaf(listItemHit, childHit.leaf)
				: listItemHit;
		}
	}
	return listItemHit;
}

[[nodiscard]] PreparedEditHit EditHitForQuoteBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (ContainsPoint(block.contentRect, point) && !block.children.empty()) {
		if (const auto childHit = EditHitForBlocks(block.children, point);
			childHit.valid()) {
			return childHit;
		}
	}
	return EditFallbackHitForBlock(block);
}

[[nodiscard]] PreparedEditHit EditHitForDetailsBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (ContainsPoint(block.headerRect, point)) {
		if (ContainsPoint(VisibleTextRectForBlock(block), point) && block.editLeaf) {
			if (block.editBlock) {
				return EditHitFromBlockSource(*block.editBlock, block.editLeaf);
			}
			return EditHitFromLeafSource(*block.editLeaf, false);
		}
		return EditFallbackHitForBlock(block);
	}
	if (ContainsPoint(block.contentRect, point) && !block.children.empty()) {
		if (const auto childHit = EditHitForBlocks(block.children, point);
			childHit.valid()) {
			return childHit;
		}
	}
	return EditFallbackHitForBlock(block);
}

[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForListItemBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (block.taskState != TaskState::None
		&& block.editListItem
		&& ContainsPoint(block.markerRect, point)) {
		return {
			.kind = MarkdownArticleEditControlHitKind::TaskMarker,
			.listItem = *block.editListItem,
		};
	}
	if (!block.children.empty()) {
		return EditControlHitForBlocks(block.children, point);
	}
	return {};
}

[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForDetailsBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (ContainsPoint(block.headerRect, point) && block.editBlock) {
		const auto textRight = block.textRect.left() + block.textRect.width();
		const auto toggleWidth = std::max(
			block.rtl
				? (block.headerRect.left()
					+ block.headerRect.width()
					- textRight)
				: (block.textRect.left() - block.headerRect.left()),
			0);
		const auto toggleRect = QRect(
			block.rtl ? textRight : block.headerRect.left(),
			block.headerRect.top(),
			toggleWidth,
			block.headerRect.height());
		if (ContainsPoint(toggleRect, point)
			|| (!block.actionRect.isEmpty()
				&& ContainsPoint(block.actionRect, point))) {
			return {
				.kind = MarkdownArticleEditControlHitKind::DetailsToggle,
				.block = *block.editBlock,
			};
		}
		return {};
	}
	if (!block.children.empty()) {
		return EditControlHitForBlocks(block.children, point);
	}
	return {};
}

[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForQuoteBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (block.editBlock
		&& QuoteHasCollapseControl(block)
		&& (block.collapsedAtomic
			|| ContainsPoint(block.collapseControlRect, point))) {
		return {
			.kind = MarkdownArticleEditControlHitKind::QuoteCollapse,
			.block = *block.editBlock,
		};
	}
	if (!block.children.empty()) {
		return EditControlHitForBlocks(block.children, point);
	}
	return {};
}

[[nodiscard]] MarkdownArticleButtonRowButtonHit ButtonRowButtonHitForBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (block.kind != PreparedBlockKind::ButtonRow) {
		if (!block.children.empty()) {
			return ButtonRowButtonHitForBlocks(block.children, point);
		}
		return {};
	} else if (!block.editBlock) {
		return {};
	}
	const auto index = ButtonRowHitIndex(block.buttons, point);
	if (index < 0) {
		return {};
	}
	return {
		.block = *block.editBlock,
		.index = index,
		.disabled = (block.buttons[index].type
			== HistoryMessageMarkupButton::Type::Disabled),
	};
}

[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForButtonRowBlock(
		const LaidOutBlock &block,
		QPoint point) {
	if (!block.editBlock) {
		return {};
	} else if (ButtonRowControlFullyVisible(block)
		&& ContainsPoint(block.buttonRowControlRect, point)) {
		return {
			.kind = MarkdownArticleEditControlHitKind::ButtonRowMenu,
			.block = *block.editBlock,
		};
	}
	const auto hit = ButtonRowButtonHitForBlock(block, point);
	if (!hit.valid() || hit.disabled) {
		return {};
	}
	return {
		.kind = MarkdownArticleEditControlHitKind::ButtonEdit,
		.block = *hit.block,
		.buttonIndex = hit.index,
	};
}

[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForBlock(
		const LaidOutBlock &block,
		QPoint point) {
	switch (block.kind) {
	case PreparedBlockKind::ListItem:
		return EditControlHitForListItemBlock(block, point);
	case PreparedBlockKind::Details:
		return EditControlHitForDetailsBlock(block, point);
	case PreparedBlockKind::Quote:
		return EditControlHitForQuoteBlock(block, point);
	case PreparedBlockKind::ButtonRow:
		return EditControlHitForButtonRowBlock(block, point);
	default:
		if (!block.children.empty()) {
			return EditControlHitForBlocks(block.children, point);
		}
		return {};
	}
}

[[nodiscard]] PreparedEditHit EditHitForBlock(
		const LaidOutBlock &block,
		QPoint point) {
	switch (block.kind) {
	case PreparedBlockKind::List:
		return EditHitForListBlock(block, point);
	case PreparedBlockKind::ListItem:
		return EditHitForListItemBlock(block, point);
	case PreparedBlockKind::Quote:
		return EditHitForQuoteBlock(block, point);
	case PreparedBlockKind::Table:
		return EditHitForTableBlock(block, point);
	case PreparedBlockKind::Details:
		return EditHitForDetailsBlock(block, point);
	case PreparedBlockKind::DisplayMath:
		if (block.editLeaf) {
			return EditHitFromLeafSource(*block.editLeaf, true);
		}
		break;
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::CodeBlock:
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
	case PreparedBlockKind::RelatedArticle:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Placeholder:
		if (ContainsPoint(VisibleTextRectForBlock(block), point)
			&& block.editLeaf) {
			return EditHitFromLeafSource(*block.editLeaf, true);
		}
		break;
	}
	return EditFallbackHitForBlock(block);
}

[[nodiscard]] PreparedEditBlockContainerPath BlockChildContainer(
		const PreparedEditBlockSource &source) {
	auto result = source.path.container;
	result.steps.push_back({
		.kind = PreparedEditBlockContainerKind::BlockChildren,
		.blockIndex = source.path.index,
	});
	return result;
}

[[nodiscard]] std::optional<PreparedEditBlockContainerPath> ContainerPathForChildBlock(
		const LaidOutBlock &block) {
	if (block.editBlock && ValidBlockPath(block.editBlock->path)) {
		return block.editBlock->path.container;
	} else if (block.editListItem && ValidBlockPath(block.editListItem->block)) {
		return block.editListItem->block.container;
	} else if (block.editLeaf && ValidBlockPath(block.editLeaf->block)) {
		return block.editLeaf->block.container;
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<PreparedEditBlockContainerPath> ContainerPathForBlocks(
		const std::vector<LaidOutBlock> &blocks) {
	for (const auto &block : blocks) {
		if (const auto result = ContainerPathForChildBlock(block)) {
			return result;
		}
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<PreparedEditBlockContainerPath> BlockChildrenContainerPath(
		const LaidOutBlock &block) {
	if (block.editBlock && ValidBlockPath(block.editBlock->path)) {
		return BlockChildContainer(*block.editBlock);
	}
	return ContainerPathForBlocks(block.children);
}

[[nodiscard]] std::optional<PreparedEditBlockContainerPath> ListItemChildrenContainerPath(
		const LaidOutBlock &block) {
	if (block.editListItem && ValidBlockPath(block.editListItem->block)) {
		return ListItemChildContainer(*block.editListItem);
	}
	return ContainerPathForBlocks(block.children);
}

[[nodiscard]] std::optional<PreparedEditBlockPath> ListBlockPath(
		const LaidOutBlock &block) {
	if (block.editBlock && ValidBlockPath(block.editBlock->path)) {
		return block.editBlock->path;
	}
	for (const auto &child : block.children) {
		if (child.editListItem && ValidBlockPath(child.editListItem->block)) {
			return child.editListItem->block;
		}
	}
	return std::nullopt;
}

[[nodiscard]] int DistanceToRect(QPoint point, QRect rect) {
	if (rect.isEmpty()) {
		return std::numeric_limits<int>::max();
	}
	auto dx = 0;
	if (point.x() < rect.left()) {
		dx = rect.left() - point.x();
	} else if (point.x() > rect.right()) {
		dx = point.x() - rect.right();
	}
	auto dy = 0;
	if (point.y() < rect.top()) {
		dy = rect.top() - point.y();
	} else if (point.y() > rect.bottom()) {
		dy = point.y() - rect.bottom();
	}
	return dx + dy;
}

[[nodiscard]] int GapIndicatorY(
		QRect before,
		QRect after,
		QRect containerRect) {
	auto result = 0;
	if (!before.isEmpty() && !after.isEmpty()) {
		const auto top = before.y() + before.height();
		const auto bottom = after.y();
		result = (top <= bottom) ? ((top + bottom) / 2) : top;
	} else if (!before.isEmpty()) {
		result = before.y() + before.height();
	} else if (!after.isEmpty()) {
		result = after.y();
	} else if (!containerRect.isEmpty()) {
		result = containerRect.y();
	}
	if (!containerRect.isEmpty()) {
		result = std::clamp(
			result,
			containerRect.y(),
			containerRect.y() + containerRect.height());
	}
	return result;
}

[[nodiscard]] QRect GapIndicatorRect(
		QRect before,
		QRect after,
		QRect containerRect) {
	auto span = QRect();
	if (!before.isEmpty()) {
		span = before;
	}
	if (!after.isEmpty()) {
		span = span.isEmpty() ? after : span.united(after);
	}
	if (span.isEmpty()) {
		span = containerRect;
	}
	if (span.isEmpty()) {
		return QRect();
	}
	auto left = span.x();
	auto right = span.x() + span.width();
	if (!containerRect.isEmpty()) {
		const auto containerLeft = containerRect.x();
		const auto containerRight = containerRect.x() + containerRect.width();
		left = std::clamp(left, containerLeft, containerRight);
		right = std::clamp(right, containerLeft, containerRight);
		if (right <= left) {
			left = containerLeft;
			right = containerRight;
		}
	}
	if (right <= left) {
		return QRect();
	}
	return QRect(
		left,
		GapIndicatorY(before, after, containerRect),
		right - left,
		1);
}

[[nodiscard]] QRect ListItemGapSpanRect(const LaidOutBlock &block) {
	return block.contentRect.isEmpty() ? block.outer : block.contentRect;
}

[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForBlock(
		const LaidOutBlock &block,
		QPoint point);

struct DropGapCandidate {
	MarkdownArticleDropLocation location;
	int distance = std::numeric_limits<int>::max();
};

[[nodiscard]] bool PreparedEditContainerHasPrefix(
		const PreparedEditBlockContainerPath &path,
		const PreparedEditBlockContainerPath &prefix) {
	if (path.steps.size() < prefix.steps.size()) {
		return false;
	}
	return std::equal(
		prefix.steps.begin(),
		prefix.steps.end(),
		path.steps.begin());
}

[[nodiscard]] bool PreparedEditIndexInRange(int index, int from, int till) {
	return (index >= from) && (index < till);
}

[[nodiscard]] bool PreparedEditPathInBlockRange(
		const PreparedEditBlockPath &path,
		const PreparedEditBlockRange &range) {
	if (path.container == range.container) {
		return PreparedEditIndexInRange(path.index, range.from, range.till);
	}
	if (!PreparedEditContainerHasPrefix(path.container, range.container)
		|| (path.container.steps.size() <= range.container.steps.size())) {
		return false;
	}
	const auto &step = path.container.steps[range.container.steps.size()];
	return PreparedEditIndexInRange(step.blockIndex, range.from, range.till);
}

[[nodiscard]] bool PreparedEditPathInListItemRange(
		const PreparedEditBlockPath &path,
		const PreparedEditListItemRange &range) {
	if (!PreparedEditContainerHasPrefix(path.container, range.block.container)
		|| (path.container.steps.size() <= range.block.container.steps.size())) {
		return false;
	}
	const auto &step = path.container.steps[range.block.container.steps.size()];
	return (step.kind == PreparedEditBlockContainerKind::ListItemChildren)
		&& (step.blockIndex == range.block.index)
		&& PreparedEditIndexInRange(step.listItemIndex, range.from, range.till);
}

[[nodiscard]] bool PreparedEditContainerNestedInSelection(
		const PreparedEditBlockContainerPath &container,
		const PreparedEditSelection &selection) {
	const auto marker = PreparedEditBlockPath{
		.container = container,
		.index = 0,
	};
	switch (selection.kind) {
	case PreparedEditSelectionKind::Blocks:
		return (container.steps.size() > selection.blocks.container.steps.size())
			&& PreparedEditPathInBlockRange(marker, selection.blocks);
	case PreparedEditSelectionKind::ListItems:
		return (container.steps.size()
			> selection.listItems.block.container.steps.size())
			&& PreparedEditPathInListItemRange(marker, selection.listItems);
	case PreparedEditSelectionKind::TableRows:
	case PreparedEditSelectionKind::TableCells:
	case PreparedEditSelectionKind::None:
		return false;
	}
	return false;
}

[[nodiscard]] bool PreparedEditBlockPathInSelection(
		const PreparedEditBlockPath &path,
		const PreparedEditSelection &selection) {
	switch (selection.kind) {
	case PreparedEditSelectionKind::Blocks:
		return PreparedEditPathInBlockRange(path, selection.blocks);
	case PreparedEditSelectionKind::ListItems:
		return PreparedEditPathInListItemRange(path, selection.listItems);
	case PreparedEditSelectionKind::TableRows:
	case PreparedEditSelectionKind::TableCells:
	case PreparedEditSelectionKind::None:
		return false;
	}
	return false;
}

[[nodiscard]] bool StructuralDropTargetSupported(
		const PreparedEditBlockDropTarget &target,
		const PreparedEditSelection &selection) {
	if ((selection.kind != PreparedEditSelectionKind::Blocks)
		|| selection.blocks.empty()) {
		return false;
	}
	if ((target.container == selection.blocks.container)
		&& (target.insertIndex >= selection.blocks.from)
		&& (target.insertIndex <= selection.blocks.till)) {
		return false;
	}
	return !PreparedEditContainerNestedInSelection(
		target.container,
		selection);
}

[[nodiscard]] bool StructuralDropTargetSupported(
		const PreparedEditListItemDropTarget &target,
		const PreparedEditSelection &selection) {
	if ((selection.kind != PreparedEditSelectionKind::ListItems)
		|| selection.listItems.empty()) {
		return false;
	}
	if ((target.block == selection.listItems.block)
		&& (target.insertIndex >= selection.listItems.from)
		&& (target.insertIndex <= selection.listItems.till)) {
		return false;
	}
	return !PreparedEditBlockPathInSelection(target.block, selection);
}

void UniteNonEmptyRect(QRect *result, QRect rect) {
	if (!result || rect.isEmpty()) {
		return;
	}
	*result = result->isEmpty() ? rect : result->united(rect);
}

void AddSelectedBlockRects(
		QRect *result,
		const std::vector<LaidOutBlock> &blocks,
		const PreparedEditBlockRange &range) {
	for (const auto &block : blocks) {
		if (block.editBlock
			&& (block.editBlock->path.container == range.container)
			&& PreparedEditIndexInRange(
				block.editBlock->path.index,
				range.from,
				range.till)) {
			UniteNonEmptyRect(result, block.outer);
		}
		AddSelectedBlockRects(result, block.children, range);
	}
}

bool AddSelectedListItemRects(
		QRect *result,
		const std::vector<LaidOutBlock> &blocks,
		const PreparedEditListItemRange &range) {
	for (const auto &block : blocks) {
		if (block.kind == PreparedBlockKind::List) {
			if (const auto listBlock = ListBlockPath(block);
				listBlock && (*listBlock == range.block)) {
				const auto count = int(block.children.size());
				const auto from = std::clamp(range.from, 0, count);
				const auto till = std::clamp(range.till, from, count);
				for (auto i = from; i != till; ++i) {
					UniteNonEmptyRect(
						result,
						ListItemGapSpanRect(block.children[i]));
				}
				return true;
			}
		}
		if (AddSelectedListItemRects(result, block.children, range)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] QRect StructuralSelectionRect(
		const std::vector<LaidOutBlock> &blocks,
		const PreparedEditSelection &selection) {
	auto result = QRect();
	switch (selection.kind) {
	case PreparedEditSelectionKind::Blocks:
		AddSelectedBlockRects(&result, blocks, selection.blocks);
		return result;
	case PreparedEditSelectionKind::ListItems:
		AddSelectedListItemRects(
			&result,
			blocks,
			selection.listItems);
		return result;
	case PreparedEditSelectionKind::TableRows:
	case PreparedEditSelectionKind::TableCells:
	case PreparedEditSelectionKind::None:
		return {};
	}
	return {};
}

[[nodiscard]] bool PointInsideSelectionVerticalSpan(
		QPoint point,
		const std::vector<LaidOutBlock> &blocks,
		const PreparedEditSelection &selection) {
	const auto rect = StructuralSelectionRect(blocks, selection);
	return !rect.isEmpty()
		&& (point.y() >= rect.top())
		&& (point.y() <= rect.bottom());
}

template <typename Target>
void ConsiderGapCandidate(
		DropGapCandidate *best,
		Target target,
		QRect before,
		QRect after,
		QRect containerRect,
		QPoint point,
		const PreparedEditSelection *selection = nullptr) {
	if (!best) {
		return;
	}
	if (selection && !StructuralDropTargetSupported(target, *selection)) {
		return;
	}
	const auto indicatorRect = GapIndicatorRect(before, after, containerRect);
	if (indicatorRect.isEmpty()) {
		return;
	}
	const auto distance = DistanceToRect(point, indicatorRect);
	if (distance >= best->distance) {
		return;
	}
	best->distance = distance;
	best->location.target = PreparedEditDropTarget(std::move(target));
	best->location.indicatorRect = indicatorRect;
}

void ConsiderBlockContainerGapCandidates(
		DropGapCandidate *best,
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		std::optional<PreparedEditBlockContainerPath> container,
		QRect containerRect,
		const PreparedEditSelection *selection = nullptr) {
	if (!container) {
		return;
	}
	const auto count = int(blocks.size());
	for (auto i = 0; i != count + 1; ++i) {
		ConsiderGapCandidate(
			best,
			PreparedEditBlockDropTarget{
				.container = *container,
				.insertIndex = i,
			},
			(i > 0) ? blocks[i - 1].outer : QRect(),
			(i < count) ? blocks[i].outer : QRect(),
			containerRect,
			point,
			selection);
	}
}

void ConsiderListItemGapCandidates(
		DropGapCandidate *best,
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		std::optional<PreparedEditBlockPath> listBlock,
		QRect containerRect,
		const PreparedEditSelection *selection = nullptr) {
	if (!(listBlock && ValidBlockPath(*listBlock))) {
		return;
	}
	const auto count = int(blocks.size());
	for (auto i = 0; i != count + 1; ++i) {
		ConsiderGapCandidate(
			best,
			PreparedEditListItemDropTarget{
				.block = *listBlock,
				.insertIndex = i,
			},
			(i > 0) ? ListItemGapSpanRect(blocks[i - 1]) : QRect(),
			(i < count) ? ListItemGapSpanRect(blocks[i]) : QRect(),
			containerRect,
			point,
			selection);
	}
}

[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForListItems(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		std::optional<PreparedEditBlockPath> listBlock,
		QRect containerRect) {
	for (const auto &block : blocks) {
		if (ContainsPoint(block.outer, point)) {
			if (const auto nested = EditDropLocationForBlock(block, point);
				nested.valid()) {
				return nested;
			}
			break;
		}
	}
	auto best = DropGapCandidate();
	ConsiderListItemGapCandidates(
		&best,
		blocks,
		point,
		std::move(listBlock),
		containerRect);
	return best.location;
}

void ConsiderStructuralBlockDropTargets(
		DropGapCandidate *best,
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		std::optional<PreparedEditBlockContainerPath> container,
		QRect containerRect,
		const PreparedEditSelection &selection) {
	ConsiderBlockContainerGapCandidates(
		best,
		blocks,
		point,
		std::move(container),
		containerRect,
		&selection);
	for (const auto &block : blocks) {
		switch (block.kind) {
		case PreparedBlockKind::List:
			for (const auto &child : block.children) {
				if ((child.kind == PreparedBlockKind::ListItem)
					&& ContainsPoint(child.contentRect, point)) {
					ConsiderStructuralBlockDropTargets(
						best,
						child.children,
						point,
						ListItemChildrenContainerPath(child),
						child.contentRect,
						selection);
				}
			}
			break;
		case PreparedBlockKind::ListItem:
			if (ContainsPoint(block.contentRect, point)) {
				ConsiderStructuralBlockDropTargets(
					best,
					block.children,
					point,
					ListItemChildrenContainerPath(block),
					block.contentRect,
					selection);
			}
			break;
		case PreparedBlockKind::Quote:
			if (block.collapsedAtomic) {
				break;
			}
			[[fallthrough]];
		case PreparedBlockKind::Details:
			if (ContainsPoint(block.contentRect, point)) {
				ConsiderStructuralBlockDropTargets(
					best,
					block.children,
					point,
					BlockChildrenContainerPath(block),
					block.contentRect,
					selection);
			}
			break;
		case PreparedBlockKind::Table:
		case PreparedBlockKind::Paragraph:
		case PreparedBlockKind::Thinking:
		case PreparedBlockKind::Heading:
		case PreparedBlockKind::CodeBlock:
		case PreparedBlockKind::Rule:
		case PreparedBlockKind::ButtonRow:
		case PreparedBlockKind::DisplayMath:
		case PreparedBlockKind::Photo:
		case PreparedBlockKind::Video:
		case PreparedBlockKind::Document:
		case PreparedBlockKind::Map:
		case PreparedBlockKind::Channel:
		case PreparedBlockKind::GroupedMedia:
		case PreparedBlockKind::RelatedArticle:
		case PreparedBlockKind::EmbedPost:
		case PreparedBlockKind::Placeholder:
			break;
		}
	}
}

void ConsiderStructuralListItemDropTargets(
		DropGapCandidate *best,
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		const PreparedEditBlockPath &sourceListBlock,
		const PreparedEditSelection &selection) {
	for (const auto &block : blocks) {
		switch (block.kind) {
		case PreparedBlockKind::List:
			if (const auto listBlock = ListBlockPath(block);
				listBlock && (*listBlock == sourceListBlock)) {
				ConsiderListItemGapCandidates(
					best,
					block.children,
					point,
					sourceListBlock,
					block.contentRect.isEmpty()
						? block.outer
						: block.contentRect,
					&selection);
			}
			for (const auto &child : block.children) {
				if (child.kind == PreparedBlockKind::ListItem) {
					ConsiderStructuralListItemDropTargets(
						best,
						child.children,
						point,
						sourceListBlock,
						selection);
				}
			}
			break;
		case PreparedBlockKind::ListItem:
		case PreparedBlockKind::Quote:
		case PreparedBlockKind::Details:
			ConsiderStructuralListItemDropTargets(
				best,
				block.children,
				point,
				sourceListBlock,
				selection);
			break;
		case PreparedBlockKind::Table:
		case PreparedBlockKind::Paragraph:
		case PreparedBlockKind::Thinking:
		case PreparedBlockKind::Heading:
		case PreparedBlockKind::CodeBlock:
		case PreparedBlockKind::Rule:
		case PreparedBlockKind::ButtonRow:
		case PreparedBlockKind::DisplayMath:
		case PreparedBlockKind::Photo:
		case PreparedBlockKind::Video:
		case PreparedBlockKind::Document:
		case PreparedBlockKind::Map:
		case PreparedBlockKind::Channel:
		case PreparedBlockKind::GroupedMedia:
		case PreparedBlockKind::RelatedArticle:
		case PreparedBlockKind::EmbedPost:
		case PreparedBlockKind::Placeholder:
			break;
		}
	}
}

[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForTableCell(
		const LaidOutTableCell &cell,
		QPoint point) {
	return ContainsPoint(cell.outer, point)
		? MarkdownArticleDropLocation()
		: MarkdownArticleDropLocation();
}

[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForTableRow(
		const LaidOutTableRow &row,
		QPoint point) {
	for (const auto &cell : row.cells) {
		if (ContainsPoint(cell.outer, point)) {
			return EditDropLocationForTableCell(cell, point);
		}
	}
	return ContainsPoint(row.outer, point)
		? MarkdownArticleDropLocation()
		: MarkdownArticleDropLocation();
}

[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForBlock(
		const LaidOutBlock &block,
		QPoint point) {
	switch (block.kind) {
	case PreparedBlockKind::List:
		return EditDropLocationForListItems(
			block.children,
			point,
			ListBlockPath(block),
			block.contentRect.isEmpty() ? block.outer : block.contentRect);
	case PreparedBlockKind::ListItem:
		if (ContainsPoint(block.contentRect, point)) {
			return EditDropLocationForBlockContainer(
				block.children,
				point,
				ListItemChildrenContainerPath(block),
				block.contentRect);
		}
		return {};
	case PreparedBlockKind::Quote:
		if (block.collapsedAtomic) {
			return {};
		}
		[[fallthrough]];
	case PreparedBlockKind::Details:
		if (ContainsPoint(block.contentRect, point)) {
			return EditDropLocationForBlockContainer(
				block.children,
				point,
				BlockChildrenContainerPath(block),
				block.contentRect);
		}
		return {};
	case PreparedBlockKind::Table:
		for (const auto &row : block.tableRows) {
			if (ContainsPoint(row.outer, point)) {
				return EditDropLocationForTableRow(row, point);
			}
		}
		return {};
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::CodeBlock:
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::DisplayMath:
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
	case PreparedBlockKind::RelatedArticle:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Placeholder:
		return {};
	}
	return {};
}

} // namespace

[[nodiscard]] bool IsDisplayMathSegment(const SelectableSegment &segment) {
	return (segment.kind == SelectableSegmentKind::DisplayMath);
}

[[nodiscard]] QRect ClipRectToViewport(QRect rect, QRect viewport) {
	if (rect.isEmpty() || viewport.isEmpty()) {
		return QRect();
	}
	const auto left = std::max(rect.x(), viewport.x());
	const auto right = std::min(
		rect.x() + rect.width(),
		viewport.x() + viewport.width());
	return QRect(
		left,
		rect.y(),
		std::max(right - left, 0),
		rect.height());
}

[[nodiscard]] bool ContainsPoint(QRect rect, QPoint point) {
	return !rect.isEmpty() && rect.contains(point);
}

[[nodiscard]] bool ButtonRowControlFullyVisible(const LaidOutBlock &block) {
	return !block.buttonRowControlRect.isEmpty()
		&& (block.buttonRowControlRect.width()
			== block.logicalGeometry.buttonRowControlRect.width());
}

[[nodiscard]] std::vector<MarkdownArticleRevealLine> CollectRevealLines(
		const std::vector<LaidOutBlock> &blocks,
		const style::Markdown &st) {
	auto result = std::vector<MarkdownArticleRevealLine>();
	AppendBlocksRevealLines(blocks, st, &result);
	return result;
}

[[nodiscard]] QRect LogicalTextRectForSegment(const SelectableSegment &segment) {
	if (segment.cell) {
		return segment.cell->textRect;
	} else if (!segment.block) {
		return segment.textRect;
	} else if (segment.leaf == &segment.block->leaf) {
		return segment.block->textRect;
	} else if (segment.leaf == &segment.block->labelLeaf) {
		return segment.block->labelRect;
	} else if (segment.leaf == &segment.block->subtitleLeaf) {
		return segment.block->subtitleRect;
	} else if (segment.leaf == &segment.block->actionLeaf) {
		return segment.block->actionRect;
	}
	return segment.textRect;
}

[[nodiscard]] MarkdownArticleHitTestResult HitTextSegment(
		const SelectableSegment &segment,
		QPoint point,
		Ui::Text::StateRequest::Flags flags) {
	if (!segment.isTextLeaf() || !segment.outerRect.contains(point)) {
		return {};
	}
	const auto insideText = segment.textRect.contains(point);
	if (!insideText
		&& !(flags & Ui::Text::StateRequest::Flag::LookupSymbol)) {
		return {};
	}
	auto result = MarkdownArticleHitTestResult();
	result.segmentIndex = segment.index;
	const auto logicalRect = LogicalTextRectForSegment(segment);
	result.state = TextStateAtLeaf(
		*segment.leaf,
		logicalRect,
		segment.textWidth,
		point,
		flags,
		segment.align,
		!insideText);
	if (!insideText) {
		result.state.link = nullptr;
	}
	result.preparedLink = ExtractPreparedLink(result.state.link);
	if (!result.preparedLink) {
		if (const auto custom = dynamic_cast<Ui::Text::CustomEmojiClickHandler*>(
				result.state.link.get())) {
			result.inlineButton = point;
			result.buttonUrl = InlineButtonUrl(custom->entityData());
		}
	}
	if (!result.preparedLink
		&& !result.inlineButton
		&& (flags & Ui::Text::StateRequest::Flag::LookupLink)) {
		if (const auto prepared = PreparedLinkForDetailsBlock(segment)) {
			result.preparedLink = prepared;
			if (!insideText) {
				result.state.link = CreatePreparedLinkHandler(*prepared);
			}
		}
	}
	result.direct = true;
	return result;
}

[[nodiscard]] MarkdownArticleHitTestResult HitCodeBlockHeader(
		const SelectableSegment &segment,
		QPoint point,
		Ui::Text::StateRequest::Flags flags) {
	if (segment.kind != SelectableSegmentKind::CodeBlock
		|| !segment.block
		|| !(flags & Ui::Text::StateRequest::Flag::LookupSymbol)
		|| !segment.block->headerRect.contains(point)) {
		return {};
	}
	auto result = MarkdownArticleHitTestResult();
	result.segmentIndex = segment.index;
	result.forcedOffset = 0;
	result.state.uponSymbol = true;
	result.direct = true;
	result.codeHeaderCopy = true;
	return result;
}

[[nodiscard]] MarkdownArticleHitTestResult HitBlockSegment(
		const SelectableSegment &segment,
		QPoint point,
		Ui::Text::StateRequest::Flags flags) {
	if (segment.isTextLeaf()
		|| !(flags & Ui::Text::StateRequest::Flag::LookupSymbol)
		|| !segment.outerRect.contains(point)) {
		return {};
	}
	const auto after = (point.y() > segment.outerRect.center().y())
		|| ((point.y() == segment.outerRect.center().y())
			&& (point.x() >= segment.outerRect.center().x()));
	auto result = HitSegmentBoundary(
		segment,
		after ? SegmentLength(segment) : 0);
	const auto applyActivation = [&](const MediaActivation &activation) {
		result.mediaActivation = activation;
		if (const auto prepared = PreparedLinkForMediaActivation(activation)) {
			result.preparedLink = prepared;
			result.state.link = CreatePreparedLinkHandler(*prepared);
		}
	};
	if (segment.block) {
		if (segment.block->kind == PreparedBlockKind::ButtonRow) {
			const auto index = ButtonRowHitIndex(
				segment.block->buttons,
				point);
			if (index >= 0) {
				const auto &button = segment.block->buttons[index];
				const auto &runtime = segment.block->buttonRowRuntime;
				if (runtime && (index < int(runtime->handlers.size()))) {
					result.state.link = runtime->handlers[index];
					const auto &record = runtime->buttons[index];
					result.buttonUrl = RichButtonUrl(record.type, record.data);
				}
				result.buttonRow = {
					.id = segment.block->buttonRowId,
					.localPoint = point - button.rect.topLeft(),
					.index = index,
				};
				if (button.elided) {
					result.customTooltip = button.fullLabel;
				}
			}
		} else if (segment.block->kind == PreparedBlockKind::RelatedArticle
			&& segment.block->preparedLink) {
			result.preparedLink = segment.block->preparedLink;
			result.state.link = segment.block->preparedLinkHandler;
			result.mediaActivation = {};
		} else if (segment.block->mediaBlock) {
			if (const auto link = segment.block->mediaBlock->linkAt(point)) {
				result.state.link = link;
				result.preparedLink = std::nullopt;
				result.mediaActivation = {};
			} else {
				applyActivation(segment.block->mediaBlock->activationAt(point));
			}
		} else {
			const auto unsupported = (segment.block->activation.kind
				== MediaActivationKind::UnsupportedBlock);
			if (!unsupported || segment.block->mediaRect.contains(point)) {
				applyActivation(segment.block->activation);
			}
			const auto kind = result.mediaActivation.kind;
			if ((kind == MediaActivationKind::Embed
				|| kind == MediaActivationKind::UnsupportedBlock)
				&& segment.block->placeholderRuntime) {
				result.state.link = segment.block->placeholderRuntime->clickHandler;
				result.placeholderLocalPoint = point
					- segment.block->mediaRect.topLeft();
			}
		}
	}
	result.direct = !segment.block
		|| (segment.block->kind != PreparedBlockKind::ButtonRow);
	return result;
}

[[nodiscard]] MarkdownArticleHitTestResult HitSegmentFallback(
		const std::vector<SelectableSegment> &segments,
		SegmentSpan span,
		QPoint point) {
	if (segments.empty() || span.empty()) {
		return {};
	}
	for (auto i = span.from; i != span.till; ++i) {
		const auto &segment = segments[i];
		const auto &rect = segment.outerRect;
		if (point.y() < rect.top()) {
			return HitSegmentBoundary(segment, 0);
		}
		if (point.y() <= rect.bottom()) {
			if (point.x() < rect.left()) {
				return HitSegmentBoundary(segment, 0);
			} else if (point.x() > rect.right()) {
				return HitSegmentBoundary(
					segment,
					SegmentLength(segment));
			}
		}
	}
	return HitSegmentBoundary(
		segments[span.till - 1],
		SegmentLength(segments[span.till - 1]));
}

[[nodiscard]] std::optional<PreparedLink> CollapsibleQuoteToggleAt(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point) {
	for (const auto &block : blocks) {
		if (!ContainsPoint(block.outer, point)) {
			continue;
		}
		if (auto nested = CollapsibleQuoteToggleAt(block.children, point)) {
			return nested;
		}
		if (QuoteHasCollapseControl(block)) {
			return PreparedLink{
				.kind = PreparedLinkKind::ToggleBlockquote,
				.target = block.collapseToggleId,
			};
		}
		break;
	}
	return std::nullopt;
}

[[nodiscard]] bool ValidBlockPath(const PreparedEditBlockPath &path) {
	return (path.index >= 0);
}

[[nodiscard]] PreparedEditHit EditHitForBlocks(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point) {
	auto fallback = PreparedEditHit();
	auto fallbackDistance = std::numeric_limits<int>::max();
	for (const auto &block : blocks) {
		if (ContainsPoint(block.outer, point)) {
			return EditHitForBlock(block, point);
		}
		const auto candidate = EditFallbackHitForBlock(block);
		if (!candidate.valid()) {
			continue;
		}
		const auto distance = (point.y() < block.outer.top())
			? (block.outer.top() - point.y())
			: (point.y() > block.outer.bottom())
			? (point.y() - block.outer.bottom())
			: 0;
		if (distance < fallbackDistance) {
			fallback = candidate;
			fallbackDistance = distance;
		}
	}
	return fallback;
}

[[nodiscard]] MarkdownArticleButtonRowButtonHit ButtonRowButtonHitForBlocks(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point) {
	for (const auto &block : blocks) {
		if (ContainsPoint(block.outer, point)) {
			return ButtonRowButtonHitForBlock(block, point);
		}
	}
	return {};
}

[[nodiscard]] MarkdownArticleEditControlHit EditControlHitForBlocks(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point) {
	for (const auto &block : blocks) {
		if (ContainsPoint(block.outer, point)) {
			return EditControlHitForBlock(block, point);
		}
	}
	return {};
}

[[nodiscard]] std::optional<PreparedEditLeafSource> EditableLeafForSegment(
		const SelectableSegment &segment) {
	if (segment.cell) {
		return segment.cell->editLeaf;
	} else if (IsDisplayMathSegment(segment) && segment.block) {
		return segment.block->editLeaf;
	} else if (segment.block && (segment.leaf == &segment.block->leaf)) {
		return segment.block->editLeaf;
	}
	return std::nullopt;
}

[[nodiscard]] MarkdownArticleDropLocation EditDropLocationForBlockContainer(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		std::optional<PreparedEditBlockContainerPath> container,
		QRect containerRect) {
	for (const auto &block : blocks) {
		if (ContainsPoint(block.outer, point)) {
			if (const auto nested = EditDropLocationForBlock(block, point);
				nested.valid()) {
				return nested;
			}
			break;
		}
	}
	auto best = DropGapCandidate();
	ConsiderBlockContainerGapCandidates(
		&best,
		blocks,
		point,
		std::move(container),
		containerRect);
	return best.location;
}

[[nodiscard]] MarkdownArticleDropLocation EditStructuralDropTarget(
		const std::vector<LaidOutBlock> &blocks,
		QPoint point,
		const PreparedEditSelection &selection) {
	if (PointInsideSelectionVerticalSpan(point, blocks, selection)) {
		return {};
	}
	switch (selection.kind) {
	case PreparedEditSelectionKind::Blocks: {
		if (selection.blocks.empty()) {
			return {};
		}
		auto best = DropGapCandidate();
		ConsiderStructuralBlockDropTargets(
			&best,
			blocks,
			point,
			PreparedEditBlockContainerPath(),
			QRect(),
			selection);
		return best.location;
	}
	case PreparedEditSelectionKind::ListItems: {
		if (selection.listItems.empty()) {
			return {};
		}
		auto best = DropGapCandidate();
		ConsiderStructuralListItemDropTargets(
			&best,
			blocks,
			point,
			selection.listItems.block,
			selection);
		return best.location;
	}
	case PreparedEditSelectionKind::TableRows:
	case PreparedEditSelectionKind::TableCells:
	case PreparedEditSelectionKind::None:
		return {};
	}
	return {};
}

} // namespace Iv::Markdown

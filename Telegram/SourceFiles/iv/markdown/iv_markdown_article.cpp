/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "iv/markdown/iv_markdown_article.h"

#include "base/algorithm.h"
#include "data/data_file_click_handler.h"
#include "iv/markdown/iv_markdown_article_caption_hit.h"
#include "iv/markdown/iv_markdown_article_geometry.h"
#include "iv/markdown/iv_markdown_article_layout_structure.h"
#include "iv/markdown/iv_markdown_article_paint.h"
#include "iv/markdown/iv_markdown_article_quote.h"
#include "iv/markdown/iv_markdown_article_selection.h"
#include "iv/markdown/iv_markdown_article_text.h"
#include "iv/markdown/iv_markdown_button_row.h"
#include "iv/markdown/iv_markdown_media_reuse.h"
#include "iv/markdown/iv_markdown_prepare_links.h"
#include "lang/lang_keys.h"
#include "ui/style/style_core_color.h"
#include "ui/style/style_core_scale.h"
#include "ui/text/text_extended_data.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/scroll_math.h"
#include "ui/basic_click_handlers.h"
#include "ui/dynamic_image.h"

#include "styles/style_iv.h"
#include "styles/style_widgets.h"

#include <QtGui/QPainter>
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Iv::Markdown {
namespace {

struct PendingHighlightKey {
	QString text;
	QString language;
};

[[nodiscard]] bool operator==(
		const PendingHighlightKey &a,
		const PendingHighlightKey &b) {
	return (a.text == b.text) && (a.language == b.language);
}

struct PendingHighlightKeyHasher {
	[[nodiscard]] size_t operator()(
			const PendingHighlightKey &key) const noexcept;
};

size_t PendingHighlightKeyHasher::operator()(
		const PendingHighlightKey &key) const noexcept {
	auto result = size_t(qHash(key.text));
	result = (result * 1315423911U) ^ size_t(qHash(key.language));
	return result;
}

struct PendingHighlightEntry {
	PendingHighlightKey key;
	std::vector<LaidOutBlock*> blocks;
};

struct RelatedArticleImageState {
	std::shared_ptr<Ui::DynamicImage> thumbnailImage;
	std::shared_ptr<Ui::DynamicImage> previousThumbnailImage;
	std::shared_ptr<Ui::DynamicImage> fullImage;
	std::shared_ptr<Ui::DynamicImage> previousFullImage;
};

[[nodiscard]] size_t CombineHash(size_t accumulator, size_t value) {
	return (accumulator * 1315423911U) ^ value;
}

struct MarkdownArticleScrollOwnerIdentity {
	std::optional<PreparedEditBlockPath> blockPath;
	std::vector<int> preparedPath;

	friend inline bool operator==(
			const MarkdownArticleScrollOwnerIdentity &a,
			const MarkdownArticleScrollOwnerIdentity &b) {
		return (a.blockPath == b.blockPath)
			&& (a.preparedPath == b.preparedPath);
	}
};

struct MarkdownArticleScrollOwnerIdentityHasher {
	[[nodiscard]] size_t operator()(
			const MarkdownArticleScrollOwnerIdentity &value) const noexcept {
		auto result = CombineHash(0, value.blockPath ? 1 : 0);
		if (value.blockPath) {
			for (const auto &step : value.blockPath->container.steps) {
				result = CombineHash(
					result,
					static_cast<size_t>(step.kind));
				result = CombineHash(
					result,
					size_t(step.blockIndex + 1));
				result = CombineHash(
					result,
					size_t(step.listItemIndex + 1));
			}
			result = CombineHash(
				result,
				size_t(value.blockPath->index + 1));
		}
		result = CombineHash(result, size_t(value.preparedPath.size() + 1));
		for (const auto step : value.preparedPath) {
			result = CombineHash(result, size_t(step + 1));
		}
		return result;
	}
};

struct MarkdownArticleHorizontalScrollLookup {
	MarkdownArticleHorizontalScrollHit hit;
	MarkdownArticleScrollOwnerIdentity identity;
	const LaidOutBlock *block = nullptr;
};

[[nodiscard]] TextWithEntities DisplayMathFallbackText() {
	auto result = TextWithEntities::Simple(u"Invalid formula"_q);
	result.entities.push_back(EntityInText(
		EntityType::Italic,
		0,
		result.text.size()));
	return result;
}

[[nodiscard]] QString DetailsStateText(bool open) {
	return open
		? tr::lng_iv_details_state_expanded(tr::now)
		: tr::lng_iv_details_state_collapsed(tr::now);
}

void StoreCachedTextLeaf(
		CachedTextLeafPool *pool,
		CachedTextLeafKey key,
		CachedTextLeafSourceSignature source,
		Ui::Text::String *leaf,
		Spellchecker::HighlightProcessId syntaxHighlightProcessId = 0) {
	if (!pool || !leaf || leaf->isEmpty()) {
		return;
	}
	pool->entries.insert_or_assign(
		std::move(key),
		CachedTextLeafEntry{
			.leaf = std::move(*leaf),
			.source = std::move(source),
			.syntaxHighlightProcessId = syntaxHighlightProcessId,
		});
	*leaf = Ui::Text::String();
}

template <typename Predicate>
void PruneCachedTextLeafs(CachedTextLeafPool *pool, Predicate &&unusable) {
	if (!pool) {
		return;
	}
	for (auto i = pool->entries.begin(); i != pool->entries.end();) {
		if (unusable(i->second)) {
			i = pool->entries.erase(i);
		} else {
			++i;
		}
	}
}

void HarvestCachedTextLeafs(
	const std::vector<PreparedBlock> &preparedBlocks,
	std::vector<LaidOutBlock> *blocks,
	const style::Markdown &st,
	CachedTextLeafPool *pool,
	std::vector<int> *preparedPath,
	bool rtl);

void RebuildCachedTextLeafs(
		const std::vector<PreparedBlock> &preparedBlocks,
		std::vector<LaidOutBlock> *blocks,
		const style::Markdown &st,
		CachedTextLeafPool *pool,
		bool rtl) {
	if (!pool) {
		return;
	}
	pool->entries.clear();
	auto preparedPath = std::vector<int>();
	HarvestCachedTextLeafs(
		preparedBlocks,
		blocks,
		st,
		pool,
		&preparedPath,
		rtl);
}

void HarvestCachedTextLeafs(
		const PreparedBlock &prepared,
		LaidOutBlock *block,
		const style::Markdown &st,
		CachedTextLeafPool *pool,
		const std::vector<int> &preparedPath,
		bool rtl) {
	const auto storeBlockLeaf = [&](CachedTextLeafSlot slot,
			CachedTextLeafSourceSignature source,
			Ui::Text::String *leaf,
			Spellchecker::HighlightProcessId syntaxHighlightProcessId = 0) {
		if (source.dependsOnInlineButtonColumn) {
			source.inlineButtonWidthCap = block->inlineButtonWidthCap;
		}
		StoreCachedTextLeaf(
			pool,
			BlockCachedTextLeafKey(slot, prepared, preparedPath),
			std::move(source),
			leaf,
			syntaxHighlightProcessId);
	};
	const auto storeTableCellLeaf = [&](
			CachedTextLeafSlot slot,
			const PreparedTableCell &preparedCell,
			int tableRowIndex,
			int tableCellIndex,
			CachedTextLeafSourceSignature source,
			Ui::Text::String *leaf) {
		if (source.dependsOnInlineButtonColumn) {
			source.inlineButtonWidthCap = block->inlineButtonWidthCap;
		}
		StoreCachedTextLeaf(
			pool,
			TableCellCachedTextLeafKey(
				slot,
				preparedCell,
				preparedPath,
				tableRowIndex,
				tableCellIndex),
			std::move(source),
			leaf);
	};

	if (!block->marker.isEmpty()) {
		storeBlockLeaf(
			CachedTextLeafSlot::Marker,
			PlainTextLeafSourceSignature(
				ListMarkerText(prepared),
				st.body,
				PlainTextMinResizeWidth(st.body),
				rtl),
			&block->marker);
	}

	switch (prepared.kind) {
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	{
		const auto &textStyle = TextStyleFor(prepared, st);
		const auto &placeholderStyle = EditPlaceholderTextStyleFor(
			prepared,
			st);
		block->leaf.removeSkipBlock();
		storeBlockLeaf(
			CachedTextLeafSlot::Leaf,
			MarkedTextLeafSourceSignature(
				prepared.text,
				textStyle,
				FlowBlockMinimumWidth(prepared, st),
				rtl),
			&block->leaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			MarkedTextLeafSourceSignature(
				EditPlaceholderTextValue(
					prepared,
					prepared.editPlaceholderText),
				placeholderStyle,
				PlainTextMinResizeWidth(placeholderStyle),
				rtl),
			&block->placeholderLeaf);
	} break;
	case PreparedBlockKind::CodeBlock:
		storeBlockLeaf(
			CachedTextLeafSlot::Leaf,
			CodeTextLeafSourceSignature(prepared, st),
			&block->leaf,
			block->syntaxHighlightProcessId);
		block->syntaxHighlightProcessId = 0;
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			PlainTextLeafSourceSignature(
				prepared.editPlaceholderText,
				st.code,
				PlainTextMinResizeWidth(st.code),
				rtl),
			&block->placeholderLeaf);
		break;
	case PreparedBlockKind::DisplayMath:
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			PlainTextLeafSourceSignature(
				prepared.editPlaceholderText,
				st.displayMath.fallbackStyle,
				DisplayMathFallbackTextMinResizeWidth(st),
				rtl),
			&block->placeholderLeaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Fallback,
			MarkedTextLeafSourceSignature(
				DisplayMathFallbackText(),
				st.displayMath.fallbackStyle,
				DisplayMathFallbackTextMinResizeWidth(st),
				false),
			&block->fallbackLeaf);
		break;
	case PreparedBlockKind::Table: {
		storeBlockLeaf(
			CachedTextLeafSlot::Leaf,
			MarkedTextLeafSourceSignature(
				prepared.text,
				st.body,
				FlowTextMinResizeWidth(st.body),
				rtl),
			&block->leaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			PlainTextLeafSourceSignature(
				prepared.editPlaceholderText,
				st.body,
				PlainTextMinResizeWidth(st.body),
				rtl),
			&block->placeholderLeaf);
		const auto rowCount = std::min(
			int(prepared.tableRows.size()),
			int(block->tableRows.size()));
		for (auto rowIndex = 0; rowIndex != rowCount; ++rowIndex) {
			const auto cellCount = std::min(
				int(prepared.tableRows[rowIndex].cells.size()),
				int(block->tableRows[rowIndex].cells.size()));
			for (auto cellIndex = 0; cellIndex != cellCount; ++cellIndex) {
				const auto &preparedCell
					= prepared.tableRows[rowIndex].cells[cellIndex];
				auto &cell = block->tableRows[rowIndex].cells[cellIndex];
				const auto &textStyle = preparedCell.header
					? st.table.headerStyle
					: st.table.bodyStyle;
				const auto minResizeWidth = TableCellTextMinResizeWidth(
					textStyle,
					st);
				storeTableCellLeaf(
					CachedTextLeafSlot::TableCellText,
					preparedCell,
					rowIndex,
					cellIndex,
					MarkedTextLeafSourceSignature(
						preparedCell.text,
						textStyle,
						minResizeWidth,
						rtl),
					&cell.leaf);
				storeTableCellLeaf(
					CachedTextLeafSlot::TableCellPlaceholder,
					preparedCell,
					rowIndex,
					cellIndex,
					PlainTextLeafSourceSignature(
						preparedCell.editPlaceholderText,
						textStyle,
						minResizeWidth,
						rtl),
					&cell.placeholderLeaf);
			}
		}
	} break;
	case PreparedBlockKind::Details:
		storeBlockLeaf(
			CachedTextLeafSlot::Leaf,
			MarkedTextLeafSourceSignature(
				prepared.text,
				st.details.summaryStyle,
				FlowTextMinResizeWidth(st.details.summaryStyle),
				rtl),
			&block->leaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			PlainTextLeafSourceSignature(
				prepared.editPlaceholderText,
				st.details.summaryStyle,
				PlainTextMinResizeWidth(st.details.summaryStyle),
				rtl),
			&block->placeholderLeaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Action,
			PlainTextLeafSourceSignature(
				DetailsStateText(prepared.detailsOpen),
				st.details.summaryStyle,
				PlainTextMinResizeWidth(st.details.summaryStyle),
				false),
			&block->actionLeaf);
		break;
	case PreparedBlockKind::Placeholder:
		storeBlockLeaf(
			CachedTextLeafSlot::Label,
			PlainTextLeafSourceSignature(
				prepared.placeholder.label,
				st.placeholder.labelStyle,
				PlainTextMinResizeWidth(st.placeholder.labelStyle),
				rtl),
			&block->labelLeaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Leaf,
			MarkedTextLeafSourceSignature(
				prepared.text,
				st.body,
				FlowTextMinResizeWidth(st.body),
				rtl),
			&block->leaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			PlainTextLeafSourceSignature(
				prepared.editPlaceholderText,
				st.body,
				PlainTextMinResizeWidth(st.body),
				rtl),
			&block->placeholderLeaf);
		break;
	case PreparedBlockKind::RelatedArticle:
		storeBlockLeaf(
			CachedTextLeafSlot::Label,
			PlainTextLeafSourceSignature(
				prepared.relatedArticle.title,
				st.relatedArticle.titleStyle,
				PlainTextMinResizeWidth(st.relatedArticle.titleStyle),
				rtl),
			&block->labelLeaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Subtitle,
			PlainTextLeafSourceSignature(
				prepared.relatedArticle.description,
				st.relatedArticle.subtitleStyle,
				PlainTextMinResizeWidth(st.relatedArticle.subtitleStyle),
				rtl),
			&block->subtitleLeaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Action,
			PlainTextLeafSourceSignature(
				prepared.relatedArticle.footer,
				st.relatedArticle.footerStyle,
				PlainTextMinResizeWidth(st.relatedArticle.footerStyle),
				rtl),
			&block->actionLeaf);
		break;
	case PreparedBlockKind::EmbedPost:
		storeBlockLeaf(
			CachedTextLeafSlot::Label,
			PlainTextLeafSourceSignature(
				prepared.embedPost.author,
				st.embedPost.authorStyle,
				PlainTextMinResizeWidth(st.embedPost.authorStyle),
				rtl),
			&block->labelLeaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Subtitle,
			PlainTextLeafSourceSignature(
				prepared.embedPost.dateText,
				st.embedPost.dateStyle,
				PlainTextMinResizeWidth(st.embedPost.dateStyle),
				rtl),
			&block->subtitleLeaf);
		break;
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
		storeBlockLeaf(
			CachedTextLeafSlot::Leaf,
			MarkedTextLeafSourceSignature(
				prepared.text,
				st.body,
				FlowTextMinResizeWidth(st.body),
				rtl),
			&block->leaf);
		storeBlockLeaf(
			CachedTextLeafSlot::Placeholder,
			PlainTextLeafSourceSignature(
				prepared.editPlaceholderText,
				st.body,
				PlainTextMinResizeWidth(st.body),
				rtl),
			&block->placeholderLeaf);
		break;
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::Quote:
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
		break;
	}

	auto childPath = preparedPath;
	HarvestCachedTextLeafs(prepared.children, &block->children, st, pool, &childPath, rtl);
}

void HarvestCachedTextLeafs(
		const std::vector<PreparedBlock> &preparedBlocks,
		std::vector<LaidOutBlock> *blocks,
		const style::Markdown &st,
		CachedTextLeafPool *pool,
		std::vector<int> *preparedPath,
		bool rtl) {
	if (!blocks || !pool || !preparedPath) {
		return;
	}
	const auto count = std::min(int(preparedBlocks.size()), int(blocks->size()));
	for (auto i = 0; i != count; ++i) {
		preparedPath->push_back(i);
		HarvestCachedTextLeafs(
			preparedBlocks[i],
			&(*blocks)[i],
			st,
			pool,
			*preparedPath,
			rtl);
		preparedPath->pop_back();
	}
}

void StoreRelatedArticleImageState(
		const LaidOutBlock &block,
		std::unordered_map<uint64, RelatedArticleImageState> *states) {
	if (block.thumbnailPhotoId) {
		(*states)[block.thumbnailPhotoId] = {
			.thumbnailImage = block.thumbnailImage,
			.previousThumbnailImage = block.previousThumbnailImage,
			.fullImage = block.fullImage,
			.previousFullImage = block.previousFullImage,
		};
	}
	for (const auto &child : block.children) {
		StoreRelatedArticleImageState(child, states);
	}
}

void StoreRelatedArticleImageStates(
		const std::vector<LaidOutBlock> &blocks,
		std::unordered_map<uint64, RelatedArticleImageState> *states) {
	for (const auto &block : blocks) {
		StoreRelatedArticleImageState(block, states);
	}
}

void RestoreRelatedArticleImageState(
		LaidOutBlock *block,
		const std::unordered_map<uint64, RelatedArticleImageState> &states) {
	if (block->thumbnailPhotoId) {
		if (const auto i = states.find(block->thumbnailPhotoId);
			i != end(states)) {
			block->thumbnailImage = i->second.thumbnailImage;
			block->previousThumbnailImage = i->second.previousThumbnailImage;
			block->fullImage = i->second.fullImage;
			block->previousFullImage = i->second.previousFullImage;
			block->subscribedThumbnailImage.reset();
			block->thumbnailRequestSize = QSize();
			block->subscribedFullImage.reset();
			block->fullRequestSize = QSize();
		}
	}
	for (auto &child : block->children) {
		RestoreRelatedArticleImageState(&child, states);
	}
}

void RestoreRelatedArticleImageStates(
		std::vector<LaidOutBlock> *blocks,
		const std::unordered_map<uint64, RelatedArticleImageState> &states) {
	for (auto &block : *blocks) {
		RestoreRelatedArticleImageState(&block, states);
	}
}

[[nodiscard]] bool IsEditableSegment(const SelectableSegment &segment) {
	return segment.isTextLeaf() || IsDisplayMathSegment(segment);
}

[[nodiscard]] QColor MarkBgColorForStyle(const style::Markdown &st) {
	auto result = st.textPalette.markBg->c;
	result.setAlphaF(result.alphaF() * std::clamp(
		st.markBgOpacity,
		0.,
		1.));
	return result;
}

template <typename T>
[[nodiscard]] int CompareValues(const T &a, const T &b) {
	return (a < b) ? -1 : (b < a) ? 1 : 0;
}

[[nodiscard]] int ComparePreparedEditBlockContainerStep(
		const PreparedEditBlockContainerStep &a,
		const PreparedEditBlockContainerStep &b) {
	if (const auto result = CompareValues(int(a.kind), int(b.kind));
		result != 0) {
		return result;
	}
	if (const auto result = CompareValues(a.blockIndex, b.blockIndex);
		result != 0) {
		return result;
	}
	return CompareValues(a.listItemIndex, b.listItemIndex);
}

[[nodiscard]] int ComparePreparedEditBlockContainerPath(
		const PreparedEditBlockContainerPath &a,
		const PreparedEditBlockContainerPath &b) {
	const auto count = std::min(a.steps.size(), b.steps.size());
	for (auto i = size_t(0); i != count; ++i) {
		if (const auto result = ComparePreparedEditBlockContainerStep(
				a.steps[i],
				b.steps[i]);
			result != 0) {
			return result;
		}
	}
	return CompareValues(a.steps.size(), b.steps.size());
}

[[nodiscard]] int ComparePreparedEditBlockPath(
		const PreparedEditBlockPath &a,
		const PreparedEditBlockPath &b) {
	if (const auto result = ComparePreparedEditBlockContainerPath(
			a.container,
			b.container);
		result != 0) {
		return result;
	}
	return CompareValues(a.index, b.index);
}

[[nodiscard]] int ComparePreparedEditListItemSource(
		const PreparedEditListItemSource &a,
		const PreparedEditListItemSource &b) {
	if (const auto result = ComparePreparedEditBlockPath(a.block, b.block);
		result != 0) {
		return result;
	}
	return CompareValues(a.listItemIndex, b.listItemIndex);
}

struct PreparedEditListItemSourceLess {
	[[nodiscard]] bool operator()(
			const PreparedEditListItemSource &a,
			const PreparedEditListItemSource &b) const {
		return ComparePreparedEditListItemSource(a, b) < 0;
	}
};

using TaskMarkerRippleRuntimeMap = std::map<
	PreparedEditListItemSource,
	std::shared_ptr<TaskMarkerRippleRuntime>,
	PreparedEditListItemSourceLess>;
using TaskMarkerSourceSet = std::set<
	PreparedEditListItemSource,
	PreparedEditListItemSourceLess>;

void CollectPlaceholderIds(
		const std::vector<LaidOutBlock> &blocks,
		std::unordered_set<uint64> *result) {
	if (!result) {
		return;
	}
	for (const auto &block : blocks) {
		if (block.placeholderId) {
			result->emplace(block.placeholderId.value);
		}
		CollectPlaceholderIds(block.children, result);
	}
}

[[nodiscard]] LaidOutBlock *FindPlaceholderBlock(
		std::vector<LaidOutBlock> *blocks,
		PreparedPlaceholderBlockId id) {
	if (!blocks || !id) {
		return nullptr;
	}
	for (auto &block : *blocks) {
		if (block.placeholderId.value == id.value) {
			return &block;
		}
		if (const auto child = FindPlaceholderBlock(&block.children, id)) {
			return child;
		}
	}
	return nullptr;
}

void CollectButtonRowIds(
		const std::vector<LaidOutBlock> &blocks,
		std::unordered_set<uint64> *result) {
	if (!result) {
		return;
	}
	for (const auto &block : blocks) {
		if (block.buttonRowId) {
			result->emplace(block.buttonRowId.value);
		}
		CollectButtonRowIds(block.children, result);
	}
}

[[nodiscard]] LaidOutBlock *FindButtonRowBlock(
		std::vector<LaidOutBlock> *blocks,
		PreparedMediaBlockId id) {
	if (!blocks || !id) {
		return nullptr;
	}
	for (auto &block : *blocks) {
		if (block.buttonRowId.value == id.value) {
			return &block;
		}
		if (const auto child = FindButtonRowBlock(&block.children, id)) {
			return child;
		}
	}
	return nullptr;
}

[[nodiscard]] const LaidOutBlock *FindButtonRowBlock(
		const std::vector<LaidOutBlock> &blocks,
		PreparedMediaBlockId id) {
	if (!id) {
		return nullptr;
	}
	for (const auto &block : blocks) {
		if (block.buttonRowId.value == id.value) {
			return &block;
		}
		if (const auto child = FindButtonRowBlock(block.children, id)) {
			return child;
		}
	}
	return nullptr;
}

void CollectTaskMarkerSources(
		const std::vector<LaidOutBlock> &blocks,
		TaskMarkerSourceSet *result) {
	if (!result) {
		return;
	}
	for (const auto &block : blocks) {
		if (block.taskState != TaskState::None && block.editListItem) {
			result->emplace(*block.editListItem);
		}
		CollectTaskMarkerSources(block.children, result);
	}
}

[[nodiscard]] LaidOutBlock *FindListItemBlock(
		std::vector<LaidOutBlock> *blocks,
		const PreparedEditListItemSource &source) {
	if (!blocks) {
		return nullptr;
	}
	for (auto &block : *blocks) {
		if (block.kind == PreparedBlockKind::ListItem
			&& block.editListItem
			&& (*block.editListItem == source)) {
			return &block;
		}
		if (const auto child = FindListItemBlock(&block.children, source)) {
			return child;
		}
	}
	return nullptr;
}

[[nodiscard]] const LaidOutBlock *FindListItemBlock(
		const std::vector<LaidOutBlock> &blocks,
		const PreparedEditListItemSource &source) {
	for (const auto &block : blocks) {
		if (block.kind == PreparedBlockKind::ListItem
			&& block.editListItem
			&& (*block.editListItem == source)) {
			return &block;
		}
		if (const auto child = FindListItemBlock(block.children, source)) {
			return child;
		}
	}
	return nullptr;
}

[[nodiscard]] QRect TaskMarkerRippleRect(
		const LaidOutBlock &block,
		const style::Markdown &st) {
	if (block.markerRect.isEmpty()) {
		return {};
	}
	const auto size = (block.taskMarkerRippleRuntime
			&& !block.taskMarkerRippleRuntime->rippleSize.isEmpty())
		? block.taskMarkerRippleRuntime->rippleSize
		: (block.markerRect.size() + QSize(
			st.list.taskCheck.rippleAreaPadding * 2,
			st.list.taskCheck.rippleAreaPadding * 2));
	return QRect(
		block.markerRect.topLeft() + st::defaultCheckbox.rippleAreaPosition,
		size);
}

[[nodiscard]] const LaidOutBlock *FindPlaceholderBlock(
		const std::vector<LaidOutBlock> &blocks,
		PreparedPlaceholderBlockId id) {
	if (!id) {
		return nullptr;
	}
	for (const auto &block : blocks) {
		if (block.placeholderId.value == id.value) {
			return &block;
		}
		if (const auto child = FindPlaceholderBlock(block.children, id)) {
			return child;
		}
	}
	return nullptr;
}

[[nodiscard]] PendingHighlightKey PendingHighlightKeyForBlock(
		const LaidOutBlock &block) {
	return {
		.text = CodeBlockDisplayText(block.copyText),
		.language = block.codeLanguage,
	};
}

[[nodiscard]] SegmentSpan FullSegmentSpan(
		const std::vector<SelectableSegment> &segments) {
	return { 0, int(segments.size()) };
}

void RebuildVisibleSegmentLookup(
		const std::vector<SelectableSegment> &segments,
		std::vector<int> *tops,
		std::vector<int> *bottoms) {
	if (!tops || !bottoms) {
		return;
	}
	tops->clear();
	bottoms->clear();
	tops->reserve(segments.size());
	bottoms->reserve(segments.size());
	auto runningBottom = std::numeric_limits<int>::lowest();
	for (const auto &segment : segments) {
		tops->push_back(segment.outerRect.top());
		runningBottom = std::max(runningBottom, segment.outerRect.bottom());
		bottoms->push_back(runningBottom);
	}
}

[[nodiscard]] SegmentSpan LookupVisibleSegmentSpan(
		const std::vector<int> &tops,
		const std::vector<int> &bottoms,
		LogicalVisibleRange range) {
	if (tops.empty() || bottoms.empty() || (range.bottom <= range.top)) {
		return {};
	}
	const auto from = int(std::lower_bound(
		bottoms.begin(),
		bottoms.end(),
		range.top) - bottoms.begin());
	if (from >= int(tops.size())) {
		return {};
	}
	const auto till = int(std::upper_bound(
		tops.begin() + from,
		tops.end(),
		range.bottom - 1) - tops.begin());
	return (from < till) ? SegmentSpan{ from, till } : SegmentSpan();
}

struct ActiveHorizontalScrollOwnerState {
	QRect viewport;
	int shift = 0;
};

[[nodiscard]] QRect TranslateRect(QRect rect, int shift) {
	return rect.isEmpty() ? rect : rect.translated(shift, 0);
}

[[nodiscard]] QPoint TranslatePoint(QPoint point, int shift) {
	return point + QPoint(shift, 0);
}

[[nodiscard]] QPoint ClampPointToViewport(QPoint point, QRect viewport) {
	if (viewport.isEmpty()) {
		return point;
	}
	const auto right = viewport.x() + std::max(viewport.width() - 1, 0);
	point.setX(std::clamp(point.x(), viewport.x(), right));
	return point;
}

[[nodiscard]] QRect BaseVisibleTableRect(const LaidOutBlock &block) {
	if (!block.scrollViewportRect.isEmpty()) {
		return block.scrollViewportRect;
	} else if (block.logicalGeometry.tableRect.isEmpty()) {
		return QRect();
	}
	return QRect(
		block.logicalGeometry.tableRect.x(),
		block.logicalGeometry.tableRect.y(),
		std::min(
			block.logicalGeometry.tableRect.width(),
			std::max(block.logicalGeometry.outer.width(), 1)),
		block.logicalGeometry.tableRect.height());
}

void RestoreLogicalBlockGeometry(LaidOutBlock *block) {
	block->outer = block->logicalGeometry.outer;
	block->headerRect = block->logicalGeometry.headerRect;
	block->bodyRect = block->logicalGeometry.bodyRect;
	block->iconRect = block->logicalGeometry.iconRect;
	block->textRect = block->logicalGeometry.textRect;
	block->labelRect = block->logicalGeometry.labelRect;
	block->subtitleRect = block->logicalGeometry.subtitleRect;
	block->actionRect = block->logicalGeometry.actionRect;
	block->markerRect = block->logicalGeometry.markerRect;
	block->contentRect = block->logicalGeometry.contentRect;
	block->collapseControlRect = block->logicalGeometry.collapseControlRect;
	block->buttonRowControlRect = block->logicalGeometry.buttonRowControlRect;
	block->formulaRect = block->logicalGeometry.formulaRect;
	block->tableRect = block->logicalGeometry.tableRect;
	block->mediaRect = block->logicalGeometry.mediaRect;
	block->thumbnailRect = block->logicalGeometry.thumbnailRect;
	block->markerCenter = block->logicalGeometry.markerCenter;
	block->visibleFormulaRect = block->formulaRect.intersected(
		block->contentRect);
	block->visibleTableRect = BaseVisibleTableRect(*block);
	block->tableScrollbarTrackRect = block->scrollScrollbarTrackRect;
	block->tableScrollbarThumbRect = QRect();
	block->scrollScrollbarThumbRect = QRect();
	block->visibleMediaRect = block->mediaRect;
	block->insideHorizontalScroll = false;
	block->horizontalScrollAncestorShift = 0;
	for (auto &row : block->tableRows) {
		row.outer = row.logicalOuter;
		for (auto &cell : row.cells) {
			cell.outer = cell.logicalOuter;
			cell.textRect = cell.logicalTextRect;
		}
	}
	for (auto &button : block->buttons) {
		button.rect = button.logicalRect;
		button.labelRect = button.logicalLabelRect;
		button.iconRect = button.logicalIconRect;
	}
}

[[nodiscard]] bool ScrollOwnerMovesOwnContent(PreparedBlockKind kind) {
	switch (kind) {
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::CodeBlock:
	case PreparedBlockKind::DisplayMath:
	case PreparedBlockKind::Table:
		return true;
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
	case PreparedBlockKind::Quote:
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
	case PreparedBlockKind::RelatedArticle:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Placeholder:
	case PreparedBlockKind::Details:
		return false;
	}
	return false;
}

[[nodiscard]] bool ScrollOwnerMovesChildren(PreparedBlockKind kind) {
	switch (kind) {
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
	case PreparedBlockKind::Quote:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Details:
		return true;
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::CodeBlock:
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
	case PreparedBlockKind::Placeholder:
		return false;
	}
	return false;
}

void ApplyTranslatedDescendantGeometry(
		LaidOutBlock *block,
		const ActiveHorizontalScrollOwnerState &state) {
	block->insideHorizontalScroll = true;
	block->horizontalScrollAncestorShift = state.shift;
	block->outer = ClipRectToViewport(
		TranslateRect(block->outer, state.shift),
		state.viewport);
	block->headerRect = ClipRectToViewport(
		TranslateRect(block->headerRect, state.shift),
		state.viewport);
	block->bodyRect = ClipRectToViewport(
		TranslateRect(block->bodyRect, state.shift),
		state.viewport);
	block->iconRect = ClipRectToViewport(
		TranslateRect(block->iconRect, state.shift),
		state.viewport);
	block->contentRect = ClipRectToViewport(
		TranslateRect(block->contentRect, state.shift),
		state.viewport);
	block->textRect = TranslateRect(block->textRect, state.shift);
	block->labelRect = TranslateRect(block->labelRect, state.shift);
	block->subtitleRect = TranslateRect(block->subtitleRect, state.shift);
	block->actionRect = TranslateRect(block->actionRect, state.shift);
	block->markerRect = ClipRectToViewport(
		TranslateRect(block->markerRect, state.shift),
		state.viewport);
	block->collapseControlRect = ClipRectToViewport(
		TranslateRect(block->collapseControlRect, state.shift),
		state.viewport);
	block->buttonRowControlRect = ClipRectToViewport(
		TranslateRect(block->buttonRowControlRect, state.shift),
		state.viewport);
	block->formulaRect = TranslateRect(block->formulaRect, state.shift);
	block->tableRect = TranslateRect(block->tableRect, state.shift);
	block->mediaRect = TranslateRect(block->mediaRect, state.shift);
	block->thumbnailRect = TranslateRect(block->thumbnailRect, state.shift);
	block->markerCenter = ClampPointToViewport(
		TranslatePoint(block->markerCenter, state.shift),
		state.viewport);
	block->visibleFormulaRect = ClipRectToViewport(
		block->formulaRect,
		state.viewport);
	block->visibleTableRect = ClipRectToViewport(
		TranslateRect(BaseVisibleTableRect(*block), state.shift),
		state.viewport);
	block->visibleMediaRect = ClipRectToViewport(
		block->mediaRect,
		state.viewport);
	for (auto &row : block->tableRows) {
		row.outer = ClipRectToViewport(
			TranslateRect(row.logicalOuter, state.shift),
			state.viewport);
		for (auto &cell : row.cells) {
			cell.outer = ClipRectToViewport(
				TranslateRect(cell.logicalOuter, state.shift),
				state.viewport);
			cell.textRect = TranslateRect(cell.logicalTextRect, state.shift);
		}
	}
	for (auto &button : block->buttons) {
		button.rect = TranslateRect(button.logicalRect, state.shift);
		button.labelRect = TranslateRect(
			button.logicalLabelRect,
			state.shift);
		button.iconRect = TranslateRect(button.logicalIconRect, state.shift);
	}
}

void ApplyOwnerContentGeometry(
		LaidOutBlock *block,
		const ActiveHorizontalScrollOwnerState &state) {
	switch (block->kind) {
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::CodeBlock:
		block->textRect = TranslateRect(block->logicalGeometry.textRect, state.shift);
		break;
	case PreparedBlockKind::DisplayMath:
		block->formulaRect = TranslateRect(
			block->logicalGeometry.formulaRect,
			state.shift);
		block->textRect = TranslateRect(block->logicalGeometry.textRect, state.shift);
		block->visibleFormulaRect = ClipRectToViewport(
			block->formulaRect,
			state.viewport);
		break;
	case PreparedBlockKind::Table:
		block->visibleTableRect = block->scrollViewportRect;
		block->tableScrollbarTrackRect = block->scrollScrollbarTrackRect;
		for (auto &row : block->tableRows) {
			row.outer = ClipRectToViewport(
				TranslateRect(row.logicalOuter, state.shift),
				block->visibleTableRect);
			for (auto &cell : row.cells) {
				cell.outer = ClipRectToViewport(
					TranslateRect(cell.logicalOuter, state.shift),
					block->visibleTableRect);
				cell.textRect = TranslateRect(
					cell.logicalTextRect,
					state.shift);
			}
		}
		break;
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
	case PreparedBlockKind::Quote:
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::GroupedMedia:
	case PreparedBlockKind::RelatedArticle:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Placeholder:
	case PreparedBlockKind::Details:
		break;
	}
}

void CollectMediaBlockGeometries(
		std::vector<MarkdownArticleMediaGeometry> *out,
		const std::vector<LaidOutBlock> &blocks) {
	for (const auto &block : blocks) {
		const auto media = (block.kind == PreparedBlockKind::Photo)
			|| (block.kind == PreparedBlockKind::Video)
			|| (block.kind == PreparedBlockKind::Document)
			|| (block.kind == PreparedBlockKind::Map)
			|| (block.kind == PreparedBlockKind::GroupedMedia);
		if (media && block.editBlock) {
			const auto grouped
				= (block.kind == PreparedBlockKind::GroupedMedia);
			auto itemRects = std::vector<QRect>();
			auto activeItemIndex = -1;
			if (grouped && block.mediaBlock) {
				itemRects = block.mediaBlock->itemRects();
				activeItemIndex = block.mediaBlock->activeItemIndex();
			}
			out->push_back({
				.block = *block.editBlock,
				.mediaRect = block.mediaRect,
				.visibleMediaRect = block.visibleMediaRect,
				.grouped = grouped,
				.itemRects = std::move(itemRects),
				.activeItemIndex = activeItemIndex,
			});
		}
		if (!block.children.empty()) {
			CollectMediaBlockGeometries(out, block.children);
		}
	}
}

void CollectButtonRowControlRects(
		std::vector<QRect> *out,
		const std::vector<LaidOutBlock> &blocks) {
	for (const auto &block : blocks) {
		if (ButtonRowControlFullyVisible(block)) {
			out->push_back(block.buttonRowControlRect);
		}
		if (!block.children.empty()) {
			CollectButtonRowControlRects(out, block.children);
		}
	}
}

void CollectUnsupportedNoticeRects(
		std::vector<QRect> *out,
		const std::vector<LaidOutBlock> &blocks) {
	for (const auto &block : blocks) {
		if (block.activation.kind == MediaActivationKind::UnsupportedBlock) {
			out->push_back(block.outer);
		}
	}
}

[[nodiscard]] bool PreparedBlocksHaveUnsupportedNotices(
		const std::vector<PreparedBlock> &blocks) {
	for (const auto &block : blocks) {
		if ((block.kind == PreparedBlockKind::Placeholder)
			&& (block.placeholder.intent
				== PlaceholderIntent::UnsupportedBlock)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool ExpectsMediaBlock(const PreparedBlock &prepared) {
	switch (prepared.kind) {
	case PreparedBlockKind::Photo:
		return prepared.photo.id
			&& prepared.photo.viewerOpen
			&& prepared.photo.urlOverride.isEmpty();
	case PreparedBlockKind::Video:
		return bool(prepared.video.id);
	case PreparedBlockKind::Map:
		return bool(prepared.map.id);
	case PreparedBlockKind::Document:
		return bool(prepared.document.id);
	case PreparedBlockKind::GroupedMedia:
		return bool(prepared.groupedMedia.id);
	default:
		return false;
	}
}

[[nodiscard]] MarkdownArticleEdgeBlock EdgeBlockOf(
		const PreparedBlock &block,
		bool top) {
	switch (block.kind) {
	case PreparedBlockKind::Photo:
	case PreparedBlockKind::Video:
	case PreparedBlockKind::Map:
	case PreparedBlockKind::GroupedMedia: {
		const auto caption = !block.text.text.isEmpty()
			|| block.forceTextSegment;
		return (!ExpectsMediaBlock(block) || (!top && caption))
			? MarkdownArticleEdgeBlock::Line
			: MarkdownArticleEdgeBlock::VisualMedia;
	}
	case PreparedBlockKind::CodeBlock:
		return MarkdownArticleEdgeBlock::CodeFrame;
	case PreparedBlockKind::Quote:
		return MarkdownArticleEdgeBlock::QuoteFrame;
	case PreparedBlockKind::Table: {
		const auto captionOnly = block.tableRows.empty()
			|| (block.tableColumnCount <= 0);
		const auto hasTitle = !block.text.text.isEmpty()
			|| block.forceTextSegment;
		return (captionOnly || (top && hasTitle))
			? MarkdownArticleEdgeBlock::Line
			: MarkdownArticleEdgeBlock::QuoteFrame;
	}
	case PreparedBlockKind::Paragraph:
	case PreparedBlockKind::Thinking:
	case PreparedBlockKind::Heading:
	case PreparedBlockKind::Rule:
	case PreparedBlockKind::ButtonRow:
	case PreparedBlockKind::List:
	case PreparedBlockKind::ListItem:
	case PreparedBlockKind::DisplayMath:
	case PreparedBlockKind::Details:
	case PreparedBlockKind::Document:
	case PreparedBlockKind::Channel:
	case PreparedBlockKind::RelatedArticle:
	case PreparedBlockKind::EmbedPost:
	case PreparedBlockKind::Placeholder:
		return MarkdownArticleEdgeBlock::Line;
	}
	Unexpected("Block kind in EdgeBlockOf.");
}

struct EdgeBlockIndices {
	int first = -1;
	int last = -1;
};

[[nodiscard]] EdgeBlockIndices FindEdgeBlockIndices(
		const std::vector<PreparedBlock> &blocks) {
	const auto count = int(blocks.size());
	auto first = 0;
	while (first != count && IsAnchorOnlyBlock(blocks[first])) {
		++first;
	}
	if (first == count) {
		return {};
	}
	auto last = count - 1;
	while (IsAnchorOnlyBlock(blocks[last])) {
		--last;
	}
	return { .first = first, .last = last };
}

[[nodiscard]] MarkdownArticleEdgeBlocks CollectEdgeBlocks(
		const std::vector<PreparedBlock> &blocks) {
	const auto indices = FindEdgeBlockIndices(blocks);
	if (indices.first < 0) {
		return {};
	}
	return {
		.top = EdgeBlockOf(blocks[indices.first], true),
		.bottom = EdgeBlockOf(blocks[indices.last], false),
	};
}

[[nodiscard]] Ui::BubbleRounding EdgeMediaRounding(
		Ui::BubbleRounding corners,
		QRect media,
		int articleWidth) {
	using Corner = Ui::BubbleCornerRounding;
	const auto keep = [](Corner corner, int gap) {
		return (gap < Ui::BubbleCornerRadius(corner))
			? corner
			: Corner::None;
	};
	const auto left = media.x();
	const auto right = articleWidth - (media.x() + media.width());
	return Ui::BubbleRounding{
		.topLeft = keep(corners.topLeft, left),
		.topRight = keep(corners.topRight, right),
		.bottomLeft = keep(corners.bottomLeft, left),
		.bottomRight = keep(corners.bottomRight, right),
	};
}

[[nodiscard]] bool ToggleDetailsBlock(
		std::vector<PreparedBlock> *blocks,
		const QString &anchorId) {
	if (!blocks) {
		return false;
	}
	for (auto &block : *blocks) {
		if (block.kind == PreparedBlockKind::Details
			&& block.anchorId == anchorId) {
			block.collapsed = !block.collapsed;
			return true;
		}
		if (ToggleDetailsBlock(&block.children, anchorId)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool ToggleBlockquoteBlock(
		std::vector<PreparedBlock> *blocks,
		const QString &toggleId) {
	if (!blocks || toggleId.isEmpty()) {
		return false;
	}
	for (auto &block : *blocks) {
		if (block.kind == PreparedBlockKind::Quote
			&& block.collapseToggleId == toggleId) {
			block.collapsed = !block.collapsed;
			return true;
		}
		if (ToggleBlockquoteBlock(&block.children, toggleId)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool PreparedBlockHasAnchor(
		const PreparedBlock &block,
		const QString &anchorId) {
	return block.anchorId == anchorId
		|| ranges::contains(block.anchorIds, anchorId);
}

[[nodiscard]] MarkdownArticleAnchorExpansion ExpandDetailsToAnchor(
		std::vector<PreparedBlock> *blocks,
		const QString &anchorId,
		bool expandTarget) {
	if (!blocks || anchorId.isEmpty()) {
		return {};
	}
	for (auto &block : *blocks) {
		auto result = MarkdownArticleAnchorExpansion();
		const auto fold = (block.kind == PreparedBlockKind::Quote)
			&& !block.collapseToggleId.isEmpty();
		const auto target = PreparedBlockHasAnchor(block, anchorId);
		if (target) {
			result.found = true;
			if (!expandTarget) {
				return result;
			}
		} else {
			result = ExpandDetailsToAnchor(
				&block.children,
				anchorId,
				expandTarget);
		}
		if (result.found) {
			if ((block.kind == PreparedBlockKind::Details
					|| (fold && !target))
				&& block.collapsed) {
				block.collapsed = false;
				result.changed = true;
			}
			return result;
		}
	}
	return {};
}

[[nodiscard]] const PreparedBlock *FindPreparedDetailsBlock(
		const std::vector<PreparedBlock> &blocks,
		const QString &anchorId) {
	for (const auto &block : blocks) {
		if (block.kind == PreparedBlockKind::Details
			&& block.anchorId == anchorId) {
			return &block;
		}
		if (const auto nested = FindPreparedDetailsBlock(
				block.children,
				anchorId)) {
			return nested;
		}
	}
	return nullptr;
}

void ClearColorizedFormulaImages(std::vector<LaidOutBlock> *blocks) {
	if (!blocks) {
		return;
	}
	for (auto &block : *blocks) {
		block.colorizedFormulaImage = QImage();
		block.colorizedFormulaColor = QColor();
		block.colorizedFormulaSize = QSize();
		ClearColorizedFormulaImages(&block.children);
	}
}

void HideLeafSpoilers(Ui::Text::String *leaf) {
	if (leaf->hasSpoilers()) {
		leaf->setSpoilerRevealed(false, anim::type::instant);
	}
}

void HideTableCellSpoilers(LaidOutTableCell *cell) {
	HideLeafSpoilers(&cell->leaf);
	HideLeafSpoilers(&cell->placeholderLeaf);
}

void HideBlockSpoilers(LaidOutBlock *block) {
	HideLeafSpoilers(&block->leaf);
	HideLeafSpoilers(&block->placeholderLeaf);
	HideLeafSpoilers(&block->labelLeaf);
	HideLeafSpoilers(&block->subtitleLeaf);
	HideLeafSpoilers(&block->actionLeaf);
	HideLeafSpoilers(&block->marker);
	HideLeafSpoilers(&block->fallbackLeaf);
	for (auto &row : block->tableRows) {
		for (auto &cell : row.cells) {
			HideTableCellSpoilers(&cell);
		}
	}
	for (auto &child : block->children) {
		HideBlockSpoilers(&child);
	}
}

void HideBlocksSpoilers(std::vector<LaidOutBlock> *blocks) {
	for (auto &block : *blocks) {
		HideBlockSpoilers(&block);
	}
}

void AccumulateFormattedDateUpdate(TimeId *result, TimeId value) {
	if (value && (!*result || value < *result)) {
		*result = value;
	}
}

[[nodiscard]] bool FormattedDateExpired(TimeId pending, TimeId now) {
	return pending && (pending <= now);
}

[[nodiscard]] TimeId CountBlocksFormattedDateUpdate(
	const std::vector<LaidOutBlock> &blocks);

[[nodiscard]] TimeId CountBlockFormattedDateUpdate(
		const LaidOutBlock &block) {
	auto result = TimeId(block.leaf.nextFormattedDateUpdate());
	for (const auto &row : block.tableRows) {
		for (const auto &cell : row.cells) {
			AccumulateFormattedDateUpdate(
				&result,
				cell.leaf.nextFormattedDateUpdate());
		}
	}
	AccumulateFormattedDateUpdate(
		&result,
		CountBlocksFormattedDateUpdate(block.children));
	return result;
}

TimeId CountBlocksFormattedDateUpdate(
		const std::vector<LaidOutBlock> &blocks) {
	auto result = TimeId(0);
	for (const auto &block : blocks) {
		AccumulateFormattedDateUpdate(
			&result,
			CountBlockFormattedDateUpdate(block));
	}
	return result;
}

[[nodiscard]] bool RefreshBlocksFormattedDates(
	const std::vector<PreparedBlock> &preparedBlocks,
	std::vector<LaidOutBlock> *blocks,
	const std::vector<PreparedFormulaSlot> *formulas,
	InlineFormulaObjectCache *inlineFormulaObjects,
	const std::shared_ptr<MediaRuntime> &mediaRuntime,
	const style::Markdown &st,
	TimeId now,
	const LayoutContext &context);

[[nodiscard]] bool RefreshBlockFormattedDates(
		const PreparedBlock &prepared,
		LaidOutBlock *block,
		const std::vector<PreparedFormulaSlot> *formulas,
		InlineFormulaObjectCache *inlineFormulaObjects,
		const std::shared_ptr<MediaRuntime> &mediaRuntime,
		const style::Markdown &st,
		TimeId now,
		const LayoutContext &context) {
	auto result = false;
	if (FormattedDateExpired(block->leaf.nextFormattedDateUpdate(), now)) {
		auto leafContext = context;
		leafContext.inlineButtonWidthCap = block->inlineButtonWidthCap;
		UpdateLaidOutLeafContent(
			block,
			prepared,
			formulas,
			inlineFormulaObjects,
			mediaRuntime,
			st,
			leafContext);
		result = true;
	}
	const auto rowCount = std::min(
		int(prepared.tableRows.size()),
		int(block->tableRows.size()));
	for (auto rowIndex = 0; rowIndex != rowCount; ++rowIndex) {
		auto &row = block->tableRows[rowIndex];
		const auto &preparedRow = prepared.tableRows[rowIndex];
		const auto cellCount = std::min(
			int(preparedRow.cells.size()),
			int(row.cells.size()));
		for (auto cellIndex = 0; cellIndex != cellCount; ++cellIndex) {
			auto &cell = row.cells[cellIndex];
			if (!FormattedDateExpired(
					cell.leaf.nextFormattedDateUpdate(),
					now)) {
				continue;
			}
			auto cellContext = context;
			cellContext.inlineButtonWidthCap = block->inlineButtonWidthCap;
			UpdateLaidOutLeafContent(
				&cell,
				preparedRow.cells[cellIndex],
				formulas,
				inlineFormulaObjects,
				mediaRuntime,
				st,
				rowIndex,
				cellIndex,
				cellContext);
			result = true;
		}
	}
	if (RefreshBlocksFormattedDates(
			prepared.children,
			&block->children,
			formulas,
			inlineFormulaObjects,
			mediaRuntime,
			st,
			now,
			context)) {
		result = true;
	}
	return result;
}

bool RefreshBlocksFormattedDates(
		const std::vector<PreparedBlock> &preparedBlocks,
		std::vector<LaidOutBlock> *blocks,
		const std::vector<PreparedFormulaSlot> *formulas,
		InlineFormulaObjectCache *inlineFormulaObjects,
		const std::shared_ptr<MediaRuntime> &mediaRuntime,
		const style::Markdown &st,
		TimeId now,
		const LayoutContext &context) {
	auto result = false;
	const auto count = std::min(
		int(preparedBlocks.size()),
		int(blocks->size()));
	for (auto i = 0; i != count; ++i) {
		if (RefreshBlockFormattedDates(
				preparedBlocks[i],
				&(*blocks)[i],
				formulas,
				inlineFormulaObjects,
				mediaRuntime,
				st,
				now,
				context)) {
			result = true;
		}
	}
	return result;
}

struct PreparedArticleLeafLookup {
	PreparedBlock *block = nullptr;
	PreparedTableCell *cell = nullptr;

	[[nodiscard]] bool valid() const {
		return block || cell;
	}
};

struct ConstPreparedArticleLeafLookup {
	const PreparedBlock *block = nullptr;
	const PreparedTableCell *cell = nullptr;

	[[nodiscard]] bool valid() const {
		return block || cell;
	}
};

struct LaidOutArticleLeafLookup {
	LaidOutBlock *owner = nullptr;
	LaidOutBlock *block = nullptr;
	LaidOutTableCell *cell = nullptr;

	[[nodiscard]] bool valid() const {
		return block || cell;
	}
};

[[nodiscard]] PreparedBlock *FindPreparedArticleBlockByPath(
		std::vector<PreparedBlock> *blocks,
		const PreparedEditBlockPath &path) {
	for (auto &block : *blocks) {
		if (block.editBlock && (block.editBlock->path == path)) {
			return &block;
		}
		if (const auto nested = FindPreparedArticleBlockByPath(
				&block.children,
				path)) {
			return nested;
		}
	}
	return nullptr;
}

[[nodiscard]] const PreparedBlock *FindPreparedArticleBlockByPath(
		const std::vector<PreparedBlock> &blocks,
		const PreparedEditBlockPath &path) {
	for (const auto &block : blocks) {
		if (block.editBlock && (block.editBlock->path == path)) {
			return &block;
		}
		if (const auto nested = FindPreparedArticleBlockByPath(
				block.children,
				path)) {
			return nested;
		}
	}
	return nullptr;
}

[[nodiscard]] PreparedBlock *FindPreparedArticleLeafBlock(
		PreparedBlock *block,
		const PreparedEditLeafSource &source) {
	if (!block) {
		return nullptr;
	}
	if (block->editLeaf && (*block->editLeaf == source)) {
		return block;
	}
	for (auto &child : block->children) {
		if (const auto nested = FindPreparedArticleLeafBlock(&child, source)) {
			return nested;
		}
	}
	return nullptr;
}

[[nodiscard]] const PreparedBlock *FindPreparedArticleLeafBlock(
		const PreparedBlock *block,
		const PreparedEditLeafSource &source) {
	if (!block) {
		return nullptr;
	}
	if (block->editLeaf && (*block->editLeaf == source)) {
		return block;
	}
	for (const auto &child : block->children) {
		if (const auto nested = FindPreparedArticleLeafBlock(&child, source)) {
			return nested;
		}
	}
	return nullptr;
}

[[nodiscard]] PreparedTableCell *FindPreparedArticleLeafCell(
		PreparedBlock *block,
		const PreparedEditLeafSource &source) {
	if (!block) {
		return nullptr;
	}
	for (auto &row : block->tableRows) {
		for (auto &cell : row.cells) {
			if (cell.editLeaf && (*cell.editLeaf == source)) {
				return &cell;
			}
		}
	}
	return nullptr;
}

[[nodiscard]] const PreparedTableCell *FindPreparedArticleLeafCell(
		const PreparedBlock *block,
		const PreparedEditLeafSource &source) {
	if (!block) {
		return nullptr;
	}
	for (const auto &row : block->tableRows) {
		for (const auto &cell : row.cells) {
			if (cell.editLeaf && (*cell.editLeaf == source)) {
				return &cell;
			}
		}
	}
	return nullptr;
}

[[nodiscard]] PreparedArticleLeafLookup FindPreparedArticleLeaf(
		std::vector<PreparedBlock> *blocks,
		const PreparedEditLeafSource &source) {
	const auto owner = FindPreparedArticleBlockByPath(blocks, source.block);
	if (!owner) {
		return {};
	}
	switch (source.kind) {
	case PreparedEditLeafKind::TableCellText:
		return { .cell = FindPreparedArticleLeafCell(owner, source) };
	case PreparedEditLeafKind::BlockText:
	case PreparedEditLeafKind::BlockCaption:
	case PreparedEditLeafKind::ListItemText:
	case PreparedEditLeafKind::MathFormula:
		return { .block = FindPreparedArticleLeafBlock(owner, source) };
	}
	return {};
}

[[nodiscard]] ConstPreparedArticleLeafLookup FindPreparedArticleLeaf(
		const std::vector<PreparedBlock> &blocks,
		const PreparedEditLeafSource &source) {
	const auto owner = FindPreparedArticleBlockByPath(blocks, source.block);
	if (!owner) {
		return {};
	}
	switch (source.kind) {
	case PreparedEditLeafKind::TableCellText:
		return { .cell = FindPreparedArticleLeafCell(owner, source) };
	case PreparedEditLeafKind::BlockText:
	case PreparedEditLeafKind::BlockCaption:
	case PreparedEditLeafKind::ListItemText:
	case PreparedEditLeafKind::MathFormula:
		return { .block = FindPreparedArticleLeafBlock(owner, source) };
	}
	return {};
}

[[nodiscard]] LaidOutBlock *FindLaidOutArticleBlockByPath(
		std::vector<LaidOutBlock> *blocks,
		const PreparedEditBlockPath &path) {
	for (auto &block : *blocks) {
		if (block.editBlock && (block.editBlock->path == path)) {
			return &block;
		}
		if (const auto nested = FindLaidOutArticleBlockByPath(
				&block.children,
				path)) {
			return nested;
		}
	}
	return nullptr;
}

[[nodiscard]] LaidOutBlock *FindLaidOutArticleLeafBlock(
		LaidOutBlock *block,
		const PreparedEditLeafSource &source) {
	if (!block) {
		return nullptr;
	}
	if (block->editLeaf && (*block->editLeaf == source)) {
		return block;
	}
	for (auto &child : block->children) {
		if (const auto nested = FindLaidOutArticleLeafBlock(&child, source)) {
			return nested;
		}
	}
	return nullptr;
}

[[nodiscard]] LaidOutTableCell *FindLaidOutArticleLeafCell(
		LaidOutBlock *block,
		const PreparedEditLeafSource &source) {
	if (!block) {
		return nullptr;
	}
	for (auto &row : block->tableRows) {
		for (auto &cell : row.cells) {
			if (cell.editLeaf && (*cell.editLeaf == source)) {
				return &cell;
			}
		}
	}
	return nullptr;
}

[[nodiscard]] LaidOutArticleLeafLookup FindLaidOutArticleLeaf(
		std::vector<LaidOutBlock> *blocks,
		const PreparedEditLeafSource &source) {
	const auto owner = FindLaidOutArticleBlockByPath(blocks, source.block);
	if (!owner) {
		return {};
	}
	switch (source.kind) {
	case PreparedEditLeafKind::TableCellText:
		return {
			.owner = owner,
			.cell = FindLaidOutArticleLeafCell(owner, source),
		};
	case PreparedEditLeafKind::BlockText:
	case PreparedEditLeafKind::BlockCaption:
	case PreparedEditLeafKind::ListItemText:
	case PreparedEditLeafKind::MathFormula:
		return {
			.owner = owner,
			.block = FindLaidOutArticleLeafBlock(owner, source),
		};
	}
	return {};
}

void PatchPreparedArticleLeaf(
		PreparedBlock *block,
		const PreparedBlock &prepared,
		const PreparedEditLeafSource &source) {
	block->text = prepared.text;
	block->links = prepared.links;
	block->editPlaceholderText = prepared.editPlaceholderText;
	if (source.kind == PreparedEditLeafKind::MathFormula) {
		block->formulaTex = prepared.formulaTex;
		block->formulaIndex = prepared.formulaIndex;
	}
}

void PatchPreparedArticleLeaf(
		PreparedTableCell *cell,
		const PreparedTableCell &prepared) {
	cell->text = prepared.text;
	cell->links = prepared.links;
	cell->editPlaceholderText = prepared.editPlaceholderText;
}

void CollectCodeBlockHighlightKeys(
		const std::vector<PreparedBlock> &blocks,
		std::unordered_set<
			PendingHighlightKey,
			PendingHighlightKeyHasher> *keys) {
	for (const auto &block : blocks) {
		if (block.kind == PreparedBlockKind::CodeBlock
			&& !block.codeLanguage.isEmpty()) {
			keys->insert({
				.text = CodeBlockDisplayText(block.text.text),
				.language = block.codeLanguage,
			});
		}
		CollectCodeBlockHighlightKeys(block.children, keys);
	}
}

} // namespace

PlaceholderBlockRuntime::PlaceholderBlockRuntime(Fn<void()> repaint)
: clickHandler(std::make_shared<LambdaClickHandler>([] {
}))
, loadingAnimation(
	[repaint = std::move(repaint)] {
		if (repaint) {
			repaint();
		}
	},
	st::defaultInfiniteRadialAnimation) {
}

TaskMarkerRippleRuntime::TaskMarkerRippleRuntime(Fn<void()> repaint)
: repaint(std::move(repaint)) {
}

class MarkdownArticle::Impl final : public CodeBlockSyntaxHighlightTracker {
public:
	Impl(
		const style::Markdown &st,
		std::shared_ptr<MathRenderer> renderer);
	~Impl();

	void setRenderer(std::shared_ptr<MathRenderer> renderer);
	bool setStyle(const style::Markdown &st);

	void setMediaBlockHost(MediaBlockHost *host);

	void setMediaPixelScale(double scale);

	void setTextRepaintCallbacks(
		Fn<void()> repaint,
		Fn<void(QRect)> repaintRect,
		Fn<bool(const ClickContext&)> spoilerLinkFilter);

	void setContent(MarkdownArticleContent content);
	void setSearchMatches(
		std::vector<MarkdownArticleSearchMatch> matches,
		int current);
	[[nodiscard]] auto searchSources() const
	-> std::vector<MarkdownArticleSearchSource>;
	[[nodiscard]] rpl::producer<> searchSourcesChanges() const;
	void updatePreparedLeaf(
		const PreparedEditLeafSource &source,
		const MarkdownArticleContent &prepared);
	void setEditableMaxLineWidthOverride(
		const PreparedEditLeafSource &source,
		int width);

	void setEditableTextEmptyOverride(
		const PreparedEditLeafSource &source,
		bool empty);

	void setEditableHeightOverride(int editableIndex, int height);

	void setEditableHeightOverrideForSegment(int segmentIndex, int height);

	void clearEditableMaxLineWidthOverride();

	void clearEditableTextEmptyOverride();

	void clearEditableHeightOverride();

	void setTextLeafHeightOverride(int textLeafIndex, int height);

	void clearTextLeafHeightOverride();

	[[nodiscard]] int maxWidth();
	[[nodiscard]] int lastLayoutWidth() const;
	[[nodiscard]] int contentDemandedWidth() const;
	[[nodiscard]] bool hasMissingMediaBlocks() const;

	int resizeGetHeight(int width);

	[[nodiscard]] auto countRevealLinesGeometry(int width)
	-> std::vector<MarkdownArticleRevealLine>;

	void setVisibleTopBottom(int visibleTop, int visibleBottom);

	void paint(QPainter &p, const MarkdownArticlePaintContext &context);

	[[nodiscard]] MarkdownArticleHitTestResult hitTest(
		QPoint point,
		Ui::Text::StateRequest::Flags flags) const;

	[[nodiscard]] PreparedEditHit editHitTest(QPoint point) const;
	[[nodiscard]] std::vector<MarkdownArticleMediaGeometry>
		mediaBlockGeometries() const;
	[[nodiscard]] std::vector<QRect> buttonRowControlRects() const;
	[[nodiscard]] std::vector<QRect> unsupportedNoticeRects() const;
	[[nodiscard]] bool hasUnsupportedNotices() const;
	void setBubbleEdges(MarkdownArticleBubbleEdges edges);
	[[nodiscard]] MarkdownArticleBubbleEdges bubbleEdges() const;
	[[nodiscard]] MarkdownArticleEdgeBlocks edgeBlocks() const;
	bool updateSkipBlock(int width, int height);
	bool removeSkipBlock();
	[[nodiscard]] bool hasSkipBlock() const;
	void setGroupedActiveIndex(
		const PreparedEditBlockSource &source,
		int index);
	[[nodiscard]] MarkdownArticleDropLocation editDropTarget(
		QPoint point) const;
	[[nodiscard]] MarkdownArticleDropLocation editBlockDropTarget(
		QPoint point) const;
	[[nodiscard]] MarkdownArticleDropLocation editStructuralDropTarget(
		QPoint point,
		const PreparedEditSelection &selection) const;
	[[nodiscard]] MarkdownArticleEditControlHit editControlHitTest(
		QPoint point) const;
	[[nodiscard]] MarkdownArticleButtonRowButtonHit buttonRowButtonHitTest(
		QPoint point) const;

	void clickHandlerActiveChanged(
		const ClickHandlerPtr &handler,
		bool active);
	void clickHandlerPressedChanged(
		const ClickHandlerPtr &handler,
		bool pressed);
	void updatePressed(QPoint point);

	[[nodiscard]] MarkdownArticleHorizontalScrollHit horizontalScrollHit(
		QPoint point) const;
	[[nodiscard]] bool canConsumeHorizontalScroll(
		QPoint point,
		int delta) const;
	bool consumeHorizontalScroll(
		QPoint point,
		int delta,
		Qt::ScrollPhase phase);
	[[nodiscard]] bool beginHorizontalScroll(QPoint point, bool fromTouch);
	bool updateHorizontalScroll(QPoint point);
	void endHorizontalScroll();

	[[nodiscard]] int anchorTop(const QString &anchorId) const;

	[[nodiscard]] auto scrollAnchorForTop(int top) const
	-> std::optional<MarkdownArticleScrollAnchor>;

	[[nodiscard]] int scrollTopForAnchor(
		const MarkdownArticleScrollAnchor &anchor) const;

	[[nodiscard]] MarkdownArticleAnchorExpansion expandDetailsToAnchor(
		const QString &anchorId);

	[[nodiscard]] MarkdownArticleAnchorExpansion expandDetailsBlock(
		const QString &anchorId);

	[[nodiscard]] bool toggleDetails(const QString &anchorId);

	[[nodiscard]] bool toggleBlockquote(const QString &toggleId);

	[[nodiscard]] bool segmentIsText(int index) const;

	[[nodiscard]] bool segmentIsDisplayMath(int index) const;

	[[nodiscard]] bool segmentIsEditable(int index) const;

	[[nodiscard]] int segmentLength(int index) const;

	[[nodiscard]] int firstTextSegmentIndex() const;

	[[nodiscard]] int firstEditableSegmentIndex() const;

	[[nodiscard]] int textLeafIndexForSegment(int segmentIndex) const;

	[[nodiscard]] int segmentIndexForTextLeafIndex(int textLeafIndex) const;

	[[nodiscard]] int editableIndexForSegment(int segmentIndex) const;

	[[nodiscard]] int segmentIndexForEditableIndex(int editableIndex) const;

	[[nodiscard]] auto editableLeafForSegment(int segmentIndex) const
	-> std::optional<PreparedEditLeafSource>;

	[[nodiscard]] int segmentIndexForEditableLeaf(
		const PreparedEditLeafSource &source) const;

	[[nodiscard]] QuoteLeafLookup quoteLeaf(
		const PreparedEditLeafSource &source,
		int segmentIndex) const;
	[[nodiscard]] int groupedCaptionSegment(int segmentIndex) const;
	[[nodiscard]] QRect displayRangesRect(
		const std::vector<MarkdownArticleSearchMatch> &ranges) const;

	[[nodiscard]] QRect textSegmentRect(int segmentIndex) const;
	[[nodiscard]] QRect logicalSegmentRect(int segmentIndex) const;

	[[nodiscard]] QRect segmentRect(int segmentIndex) const;
	[[nodiscard]] QRect displayMathEditRect(int segmentIndex) const;
	[[nodiscard]] QRect displayMathBlockRect(int segmentIndex) const;
	[[nodiscard]] int pullquoteAvailableTextWidthForEditableLeaf(
		const PreparedEditLeafSource &source) const;
	[[nodiscard]] bool revealSegment(int segmentIndex);

	[[nodiscard]] MarkdownArticleTextLeafStyle textLeafStyleForSegment(
		int segmentIndex) const;

	[[nodiscard]] MarkdownArticleTextLeafStyle editableStyleForSegment(
		int segmentIndex) const;

	[[nodiscard]] int selectionOffsetFromHit(
		const MarkdownArticleHitTestResult &result,
		TextSelectType selectionType) const;

	[[nodiscard]] TextSelection adjustSelection(
		int segmentIndex,
		TextSelection selection,
		TextSelectType selectionType) const;

	[[nodiscard]] bool selectionContains(
		MarkdownArticleSelection selection,
		const MarkdownArticleSelectionEndpoints *endpoints,
		const MarkdownArticleHitTestResult &result) const;

	[[nodiscard]] TextForMimeData textForContext(
		const MarkdownArticleHitTestResult &result) const;

	[[nodiscard]] TextForMimeData textForSelection(
		MarkdownArticleSelection selection,
		const MarkdownArticleSelectionEndpoints *endpoints,
		const PreparedEditSelection *structuralSelection) const;

	[[nodiscard]] TextForMimeData textForAll() const;

	[[nodiscard]] std::vector<RichPage::Block> richPageSliceForSelection(
		MarkdownArticleSelection selection) const;

	[[nodiscard]] bool richPageRtl() const;

	[[nodiscard]] bool highlightProcessDone(
		Spellchecker::HighlightProcessId processId);

	[[nodiscard]] TimeId nextFormattedDateUpdate() const;
	void refreshFormattedDates(TimeId now);

	void invalidatePaletteCache();

	void invalidateRasterCache();

	[[nodiscard]] bool hasHeavyPart() const;

	void unloadHeavyPart();

	void hideSpoilers();

	[[nodiscard]] MediaBlockHost *mediaBlockHost() const;

	void setPlaceholderLoading(PreparedPlaceholderBlockId id);
	void clearPlaceholderLoading(PreparedPlaceholderBlockId id);
	void clearAllPlaceholderLoading();
	void addTaskMarkerRipple(
		const PreparedEditListItemSource &source,
		QPoint point);
	void addPlaceholderRipple(PreparedPlaceholderBlockId id, QPoint point);
	void stopPlaceholderRipple(PreparedPlaceholderBlockId id);
	void addButtonRowRipple(
		PreparedMediaBlockId id,
		int index,
		QPoint point);
	void stopButtonRowRipple(PreparedMediaBlockId id);
	void addInlineButtonRipple(QPoint point);
	void stopInlineButtonRipple();

	void invalidateLayout();

private:
	struct ActiveHorizontalScrollDrag {
		MarkdownArticleScrollOwnerIdentity owner;
		QPoint pressPoint;
		int startScrollLeft = 0;
		int thumbGrabOffset = 0;
		bool fromTouch = false;
	};

	[[nodiscard]] int currentDevicePixelRatio() const;

	[[nodiscard]] MarkdownArticleHitTestResult hitTestSegments(
		QPoint point,
		Ui::Text::StateRequest::Flags flags) const;

	void rebuildVisibleSegmentLookup();

	void refreshVisibleSegmentSpan();

	void clearMediaBlocks();
	void releasePressedHandler();

	void refreshMediaBlockHosts();
	void refreshMediaBlockBubbleRounding();

	void clearPlaceholderRuntimes();

	[[nodiscard]] std::shared_ptr<PlaceholderBlockRuntime>
	getOrCreatePlaceholderRuntime(PreparedPlaceholderBlockId id);

	void prunePlaceholderRuntimes();

	void requestPlaceholderRepaint(PreparedPlaceholderBlockId id);

	void clearButtonRowRuntimes();

	void clearInlineButtonRipple();

	[[nodiscard]] auto getOrCreateButtonRowRuntime(PreparedMediaBlockId id)
	-> std::shared_ptr<ButtonRowRuntime>;

	void pruneButtonRowRuntimes();

	void requestButtonRowRepaint(PreparedMediaBlockId id);

	[[nodiscard]] auto getOrCreateTaskMarkerRippleRuntime(
		const PreparedEditListItemSource &source)
	-> std::shared_ptr<TaskMarkerRippleRuntime>;

	void requestTaskMarkerRepaint(
		const PreparedEditListItemSource &source);

	void pruneTaskMarkerRuntimes();

	[[nodiscard]] std::shared_ptr<MediaBlock> getOrCreateMediaBlock(
		const PreparedBlock &prepared);

	template <typename Factory>
	[[nodiscard]] std::shared_ptr<MediaBlock> getOrCreateMediaBlock(
		PreparedMediaBlockId id,
		Factory &&factory);

	[[nodiscard]] Spellchecker::HighlightProcessId tryHighlightSyntax(
		const QString &displayText,
		const QString &language,
		TextWithEntities &marked) override;

	[[nodiscard]] SegmentSpan candidateSegmentSpan(QPoint point) const;

	void clearPendingHighlightBlockPointers();

	void prunePendingHighlightProcessesForContent();

	void registerPendingHighlightProcess(
		const PendingHighlightKey &key,
		Spellchecker::HighlightProcessId processId);

	void registerPendingHighlightBlock(LaidOutBlock &block);

	void registerPendingHighlightBlocks(std::vector<LaidOutBlock> &blocks);

	void resetFormulaRasterCache();

	void setPlaceholderLoadingValue(
		PreparedPlaceholderBlockId id,
		bool loading);

	void invalidateLayout(bool harvestCurrentBlocks);
	void invalidateGeometry();

	[[nodiscard]] const style::Markdown &layoutStyle() const;
	[[nodiscard]] bool contentRtl() const;
	[[nodiscard]] MarkdownArticleScrollOwnerIdentity scrollOwnerIdentity(
		const LaidOutBlock &block,
		const std::vector<int> &preparedPath) const;
	[[nodiscard]] MarkdownArticleHorizontalScrollLookup
	findHorizontalScrollOwner(QPoint point) const;
	[[nodiscard]] MarkdownArticleHorizontalScrollLookup
	findHorizontalScrollOwner(
		const std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		QPoint point,
		std::vector<int> *preparedPath) const;
	[[nodiscard]] std::optional<MarkdownArticleHorizontalScrollLookup>
	findHorizontalScrollOwner(int segmentIndex) const;
	[[nodiscard]] std::optional<MarkdownArticleHorizontalScrollLookup>
	findHorizontalScrollOwner(
		const std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		const SelectableSegment &segment,
		std::optional<MarkdownArticleHorizontalScrollLookup> owner,
		std::vector<int> *preparedPath) const;
	[[nodiscard]] LaidOutBlock *findScrollOwnerByIdentity(
		const MarkdownArticleScrollOwnerIdentity &identity);
	[[nodiscard]] LaidOutBlock *findScrollOwnerByIdentity(
		std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		const MarkdownArticleScrollOwnerIdentity &identity,
		std::vector<int> *preparedPath);
	void captureScrollState();
	void captureScrollState(
		const std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		std::vector<int> *preparedPath);
	void restoreScrollState();
	void restoreScrollState(
		std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		std::vector<int> *preparedPath);
	void refreshScrolledGeometry(LaidOutBlock &block);
	void refreshScrolledGeometry(
		LaidOutBlock &block,
		const ActiveHorizontalScrollOwnerState *activeOwner);
	void refreshScrolledGeometry(std::vector<LaidOutBlock> &blocks);
	void refreshScrolledGeometry(
		std::vector<LaidOutBlock> &blocks,
		const ActiveHorizontalScrollOwnerState *activeOwner);
	void updateScrollbarThumb(LaidOutBlock &block);
	[[nodiscard]] bool setScrollLeft(
		LaidOutBlock &block,
		const MarkdownArticleScrollOwnerIdentity &identity,
		int left);

	void finalizeRelayout(int heightBottom);
	[[nodiscard]] int inlineButtonWidthCap() const;
	void publishInlineButtonWidthCap();
	void relayout(int width);
	void relayoutRetained(int width);
	void retainBlocks();
	[[nodiscard]] const LaidOutBlock *pullquoteBlockForEditableLeaf(
		const PreparedEditLeafSource &source) const;

	mutable MarkdownArticleContent _content;
	style::Markdown _style;
	const style::Markdown *_styleSource = nullptr;
	std::vector<RenderedFormula> _formulaRenders;
	std::shared_ptr<MathRenderer> _renderer;
	std::shared_ptr<InlineFormulaObjectCache> _inlineFormulaObjects;
	std::shared_ptr<InlineButtonPaintState> _inlineButtonPaintState
		= std::make_shared<InlineButtonPaintState>();
	RichButtonLoadingState _buttonLoading;
	MediaBlockHost *_mediaBlockHost = nullptr;
	Fn<void()> _textRepaint;
	Fn<void(QRect)> _textRepaintRect;
	Fn<bool(const ClickContext&)> _textSpoilerLinkFilter;
	int _width = -1;
	int _relayoutWidth = 1;
	int _laidOutWidth = 0;
	int _horizontalOverflow = 0;
	int _height = 0;
	int _layoutGeneration = 0;
	TimeId _nextFormattedDateUpdate = 0;
	double _mediaPixelScale = 1.;
	MarkdownArticleRevealLineCountsCache _revealLineCounts;
	CachedTextLeafPool _cachedTextLeafs;
	std::vector<LaidOutBlock> _blocks;
	std::vector<LaidOutBlock> _retainedBlocks;
	MediaBlockStorage _mediaBlocks;
	int _missingMediaBlocks = 0;
	std::unordered_map<uint64, std::shared_ptr<PlaceholderBlockRuntime>>
		_placeholderRuntimes;
	std::unordered_map<uint64, std::shared_ptr<ButtonRowRuntime>>
		_buttonRowRuntimes;
	TaskMarkerRippleRuntimeMap _taskMarkerRippleRuntimes;
	std::unordered_map<
		uint64,
		RelatedArticleImageState> _relatedArticleImages;
	std::unordered_map<
		PendingHighlightKey,
		Spellchecker::HighlightProcessId,
		PendingHighlightKeyHasher> _pendingHighlightProcesses;
	std::unordered_map<
		Spellchecker::HighlightProcessId,
		PendingHighlightEntry> _pendingHighlightEntries;
	std::vector<std::pair<QString, int>> _anchors;
	std::vector<SelectableSegment> _segments;
	std::vector<MarkdownArticleSearchMatch> _searchMatches;
	rpl::event_stream<> _searchSourcesChanges;
	int _currentSearchMatch = -1;
	std::optional<LogicalVisibleRange> _visibleRange;
	SegmentSpan _visibleSegmentSpan;
	std::vector<int> _segmentTops;
	std::vector<int> _segmentBottoms;
	std::unordered_map<
		MarkdownArticleScrollOwnerIdentity,
		int,
		MarkdownArticleScrollOwnerIdentityHasher> _capturedScrollLefts;
	std::optional<ActiveHorizontalScrollDrag> _activeHorizontalScrollDrag;
	std::optional<PreparedEditLeafSource> _editableMaxLineWidthOverrideLeaf;
	int _editableMaxLineWidthOverride = 0;
	std::optional<PreparedEditLeafSource> _editableTextEmptyOverrideLeaf;
	bool _editableTextEmptyOverride = true;
	int _editableHeightOverrideIndex = -1;
	int _editableHeightOverride = 0;
	MarkdownArticleBubbleEdges _bubbleEdges;
	QSize _skipBlock;
	bool _blocksPainted = false;

};

MarkdownArticle::Impl::Impl(
	const style::Markdown &st,
	std::shared_ptr<MathRenderer> renderer)
: _style(st)
, _styleSource(&st)
, _renderer(std::move(renderer))
, _inlineFormulaObjects(CreateInlineFormulaObjectCache(_renderer)) {
	_style.code.font = _style.code.font->monospace();
}

MarkdownArticle::Impl::~Impl() {
	releasePressedHandler();
}

void MarkdownArticle::Impl::setRenderer(std::shared_ptr<MathRenderer> renderer) {
	_renderer = std::move(renderer);
	SetInlineFormulaObjectCacheRenderer(_inlineFormulaObjects, _renderer);
	invalidateRasterCache();
	invalidateLayout();
}

bool MarkdownArticle::Impl::setStyle(const style::Markdown &st) {
	if (_styleSource == &st) {
		return false;
	}
	_styleSource = &st;
	_style = st;
	_style.code.font = _style.code.font->monospace();
	_cachedTextLeafs.entries.clear();
	invalidateRasterCache();
	invalidateLayout(false);
	return true;
}

void MarkdownArticle::Impl::setMediaBlockHost(MediaBlockHost *host) {
	if (_mediaBlockHost == host) {
		return;
	}
	_mediaBlockHost = host;
	refreshMediaBlockHosts();
}

void MarkdownArticle::Impl::setMediaPixelScale(double scale) {
	if (_mediaPixelScale == scale) {
		return;
	}
	_mediaPixelScale = scale;
	invalidateLayout();
}

void MarkdownArticle::Impl::setTextRepaintCallbacks(
		Fn<void()> repaint,
		Fn<void(QRect)> repaintRect,
		Fn<bool(const ClickContext&)> spoilerLinkFilter) {
	_textRepaint = std::move(repaint);
	_buttonLoading.repaint = _textRepaint;
	_textRepaintRect = std::move(repaintRect);
	_textSpoilerLinkFilter = std::move(spoilerLinkFilter);
}

void MarkdownArticle::Impl::setContent(MarkdownArticleContent content) {
	releasePressedHandler();
	if (hasHeavyPart()) {
		unloadHeavyPart();
	}
	auto reusedMediaBlocks = MediaBlockStorage();
	const auto reuseMediaBlocks = (_content.mediaRuntime == content.mediaRuntime);
	RebuildCachedTextLeafs(
		_content.blocks.blocks,
		&_blocks,
		layoutStyle(),
		&_cachedTextLeafs,
		contentRtl());
	if (!reuseMediaBlocks) {
		PruneCachedTextLeafs(
			&_cachedTextLeafs,
			[](const CachedTextLeafEntry &entry) {
				return entry.source.dependsOnMediaRuntime;
			});
	}
	if (reuseMediaBlocks) {
		auto oldMediaBlocks = MediaBlockStorage();
		oldMediaBlocks.swap(_mediaBlocks);
		reusedMediaBlocks = ReuseMediaBlocks(
			_content.blocks.blocks,
			&oldMediaBlocks,
			content.blocks.blocks);
	} else {
		clearMediaBlocks();
	}
	clearPlaceholderRuntimes();
	clearButtonRowRuntimes();
	_relatedArticleImages.clear();
	_content = std::move(content);
	_inlineButtonPaintState->editMode = _content.editMode;
	_inlineButtonPaintState->pressPending = false;
	clearInlineButtonRipple();
	if (reuseMediaBlocks) {
		_mediaBlocks = std::move(reusedMediaBlocks);
	}
	prunePendingHighlightProcessesForContent();
	ClearInlineFormulaObjectCache(_inlineFormulaObjects);
	resetFormulaRasterCache();
	_searchMatches.clear();
	_currentSearchMatch = -1;
	invalidateLayout(false);
}

void MarkdownArticle::Impl::setSearchMatches(
		std::vector<MarkdownArticleSearchMatch> matches,
		int current) {
	_searchMatches = std::move(matches);
	_currentSearchMatch = (current >= 0
		&& current < int(_searchMatches.size()))
		? current
		: -1;
}

auto MarkdownArticle::Impl::searchSources() const
-> std::vector<MarkdownArticleSearchSource> {
	auto result = std::vector<MarkdownArticleSearchSource>();
	result.reserve(_segments.size());
	for (const auto &segment : _segments) {
		auto source = MarkdownArticleSearchSource();
		if (segment.isTextLeaf()) {
			source.text = segment.leaf->toString();
		}
		const auto block = segment.block;
		if (block && block->kind == PreparedBlockKind::Details) {
			source.detailsAnchorId = block->anchorId;
			if (block->collapsed) {
				const auto prepared = FindPreparedDetailsBlock(
					_content.blocks.blocks,
					block->anchorId);
				if (prepared) {
					AppendPreparedBlocksText(
						prepared->children,
						&source.hiddenText);
				}
			}
		}
		result.push_back(std::move(source));
	}
	auto folds = std::vector<QuoteFoldHiddenRange>();
	CollectQuoteFoldHiddenRanges(_content.blocks.blocks, _blocks, &folds);
	for (const auto &fold : folds) {
		if (fold.segmentIndex < int(result.size())) {
			auto &source = result[fold.segmentIndex];
			source.detailsAnchorId = fold.toggleId;
			AppendPreparedBlocksText(fold.blocks, &source.hiddenText);
		}
	}
	return result;
}

rpl::producer<> MarkdownArticle::Impl::searchSourcesChanges() const {
	return _searchSourcesChanges.events();
}

void MarkdownArticle::Impl::updatePreparedLeaf(
		const PreparedEditLeafSource &source,
		const MarkdownArticleContent &prepared) {
	if (!ValidBlockPath(source.block)
		|| (_content.mediaRuntime != prepared.mediaRuntime)
		|| (_content.editMode != prepared.editMode)
		|| IsQuotableNativeContent(_content)
		|| IsQuotableNativeContent(prepared)) {
		setContent(prepared);
		return;
	}
	const auto current = FindPreparedArticleLeaf(&_content.blocks.blocks, source);
	const auto incoming = FindPreparedArticleLeaf(prepared.blocks.blocks, source);
	const auto live = FindLaidOutArticleLeaf(&_blocks, source);
	if (!current.valid() || !incoming.valid() || !live.valid()) {
		setContent(prepared);
		return;
	}

	auto codeTextChanged = false;
	auto displayMathOldIndex = -1;
	auto displayMathNewIndex = -1;

	switch (source.kind) {
	case PreparedEditLeafKind::TableCellText:
		if (!current.cell
			|| !incoming.cell
			|| !live.cell
			|| (current.cell->header != incoming.cell->header)
			|| (current.cell->alignment != incoming.cell->alignment)
			|| (current.cell->verticalAlignment
				!= incoming.cell->verticalAlignment)
			|| (current.cell->column != incoming.cell->column)
			|| (current.cell->colspan != incoming.cell->colspan)
			|| (current.cell->rowspan != incoming.cell->rowspan)) {
			setContent(prepared);
			return;
		}
		PatchPreparedArticleLeaf(current.cell, *incoming.cell);
		break;
	case PreparedEditLeafKind::BlockText:
	case PreparedEditLeafKind::BlockCaption:
	case PreparedEditLeafKind::ListItemText:
	case PreparedEditLeafKind::MathFormula:
		if (!current.block
			|| !incoming.block
			|| !live.block
			|| (current.block->kind != incoming.block->kind)
			|| (current.block->codeLanguage != incoming.block->codeLanguage)
			|| ((source.kind == PreparedEditLeafKind::MathFormula)
				&& (current.block->kind != PreparedBlockKind::DisplayMath))) {
			setContent(prepared);
			return;
		}
		codeTextChanged = (current.block->kind == PreparedBlockKind::CodeBlock)
			&& (CodeBlockDisplayText(current.block->text.text)
				!= CodeBlockDisplayText(incoming.block->text.text));
		displayMathOldIndex = current.block->formulaIndex;
		displayMathNewIndex = incoming.block->formulaIndex;
		PatchPreparedArticleLeaf(current.block, *incoming.block, source);
		break;
	}

	_content.formulas = prepared.formulas;
	_formulaRenders.resize(_content.formulas.size());
	if (source.kind == PreparedEditLeafKind::MathFormula) {
		if (displayMathOldIndex >= 0
			&& displayMathOldIndex < int(_formulaRenders.size())) {
			_formulaRenders[displayMathOldIndex] = RenderedFormula();
		}
		if (displayMathNewIndex >= 0
			&& displayMathNewIndex < int(_formulaRenders.size())) {
			_formulaRenders[displayMathNewIndex] = RenderedFormula();
		}
		if (live.block) {
			live.block->colorizedFormulaImage = QImage();
			live.block->colorizedFormulaColor = QColor();
			live.block->colorizedFormulaSize = QSize();
		}
	}

	auto context = LayoutContext();
	context.rtl = contentRtl();
	context.syntaxHighlightTracker = this;
	context.repaint = _textRepaint;
	context.repaintRect = _textRepaintRect;
	context.spoilerLinkFilter = _textSpoilerLinkFilter;
	context.inlineButtonPaintState = _inlineButtonPaintState;
	if (live.block && incoming.block) {
		context.inlineButtonWidthCap = live.block->inlineButtonWidthCap;
		live.block->carriesInlineButton = PreparedBlockHasInlineButton(
			*incoming.block);
		UpdateLaidOutLeafContent(
			live.block,
			*incoming.block,
			&_content.formulas,
			_inlineFormulaObjects.get(),
			_content.mediaRuntime,
			layoutStyle(),
			context);
	} else if (live.cell && incoming.cell) {
		context.inlineButtonWidthCap = live.owner->inlineButtonWidthCap;
		if (TextHasInlineButton(incoming.cell->text)) {
			live.owner->carriesInlineButton = true;
		}
		UpdateLaidOutLeafContent(
			live.cell,
			*incoming.cell,
			&_content.formulas,
			_inlineFormulaObjects.get(),
			_content.mediaRuntime,
			layoutStyle(),
			source.tableRowIndex,
			source.tableCellIndex,
			context);
	} else {
		setContent(prepared);
		return;
	}

	if (codeTextChanged) {
		prunePendingHighlightProcessesForContent();
	}
	if (_width > 0) {
		invalidateGeometry();
	}
}

void MarkdownArticle::Impl::setEditableMaxLineWidthOverride(
		const PreparedEditLeafSource &source,
		int width) {
	width = std::max(width, 0);
	if (_editableMaxLineWidthOverrideLeaf
		&& (*_editableMaxLineWidthOverrideLeaf == source)
		&& (_editableMaxLineWidthOverride == width)) {
		return;
	}
	_editableMaxLineWidthOverrideLeaf = source;
	_editableMaxLineWidthOverride = width;
	invalidateGeometry();
}

void MarkdownArticle::Impl::setEditableTextEmptyOverride(
		const PreparedEditLeafSource &source,
		bool empty) {
	if (_editableTextEmptyOverrideLeaf
		&& (*_editableTextEmptyOverrideLeaf == source)
		&& (_editableTextEmptyOverride == empty)) {
		return;
	}
	_editableTextEmptyOverrideLeaf = source;
	_editableTextEmptyOverride = empty;
	invalidateGeometry();
}

void MarkdownArticle::Impl::setEditableHeightOverride(
		int editableIndex,
		int height) {
	editableIndex = std::max(editableIndex, -1);
	height = std::max(height, 0);
	if (_editableHeightOverrideIndex == editableIndex
		&& _editableHeightOverride == height) {
		return;
	}
	_editableHeightOverrideIndex = editableIndex;
	_editableHeightOverride = height;
	invalidateGeometry();
}

void MarkdownArticle::Impl::setEditableHeightOverrideForSegment(
		int segmentIndex,
		int height) {
	setEditableHeightOverride(editableIndexForSegment(segmentIndex), height);
}

void MarkdownArticle::Impl::clearEditableMaxLineWidthOverride() {
	if (!_editableMaxLineWidthOverrideLeaf
		&& (_editableMaxLineWidthOverride == 0)) {
		return;
	}
	_editableMaxLineWidthOverrideLeaf = std::nullopt;
	_editableMaxLineWidthOverride = 0;
	invalidateGeometry();
}

void MarkdownArticle::Impl::clearEditableTextEmptyOverride() {
	if (!_editableTextEmptyOverrideLeaf) {
		return;
	}
	_editableTextEmptyOverrideLeaf = std::nullopt;
	_editableTextEmptyOverride = true;
	invalidateGeometry();
}

void MarkdownArticle::Impl::clearEditableHeightOverride() {
	setEditableHeightOverride(-1, 0);
}

void MarkdownArticle::Impl::setTextLeafHeightOverride(
		int textLeafIndex,
		int height) {
	setEditableHeightOverrideForSegment(
		segmentIndexForTextLeafIndex(textLeafIndex),
		height);
}

void MarkdownArticle::Impl::clearTextLeafHeightOverride() {
	clearEditableHeightOverride();
}

int MarkdownArticle::Impl::maxWidth() {
	const auto &st = layoutStyle();
	return std::max(
		st.pageMaxWidth,
		st.pagePadding.left()
			+ st.pagePadding.right()
			+ 1);
}

int MarkdownArticle::Impl::lastLayoutWidth() const {
	return _laidOutWidth;
}

int MarkdownArticle::Impl::contentDemandedWidth() const {
	return _laidOutWidth + _horizontalOverflow;
}

bool MarkdownArticle::Impl::hasMissingMediaBlocks() const {
	return _missingMediaBlocks > 0;
}

int MarkdownArticle::Impl::resizeGetHeight(int width) {
	width = std::max(width, 1);
	if (_width != width) {
		if (_blocks.empty()) {
			relayout(width);
		} else {
			relayoutRetained(width);
		}
	}
	return std::max(_height, 1);
}

auto MarkdownArticle::Impl::countRevealLinesGeometry(int width)
-> std::vector<MarkdownArticleRevealLine> {
	width = std::max(width, 1);
	if (_width != width) {
		if (_blocks.empty()) {
			relayout(width);
		} else {
			relayoutRetained(width);
		}
	}
	return CollectRevealLines(_blocks, layoutStyle());
}

void MarkdownArticle::Impl::setVisibleTopBottom(int visibleTop, int visibleBottom) {
	if (visibleBottom <= visibleTop) {
		_visibleRange = std::nullopt;
		_visibleSegmentSpan = {};
		return;
	}
	_visibleRange = LogicalVisibleRange{
		.top = visibleTop,
		.bottom = visibleBottom,
	};
	refreshVisibleSegmentSpan();
}

void MarkdownArticle::Impl::paint(
		QPainter &p,
		const MarkdownArticlePaintContext &context) {
	const auto &st = layoutStyle();
	auto local = context;
	local.selectionState.segments = &_segments;
	local.searchState.matches = &_searchMatches;
	local.searchState.current = _currentSearchMatch;
	const auto &paintSt = local.paintMarkdownStyle(st);
	local.buttonLoading.state = &_buttonLoading;
	const auto laidOut = QRect(
		0,
		0,
		std::max(_width, 1),
		std::max(_height, 1));
	if (RichButtonLoadingPassCovered(
			context.buttonLoadingCoverage,
			laidOut,
			context.clip)) {
		_buttonLoading.lastCoveringPassAt = crl::now();
	}
	_inlineButtonPaintState->st = &paintSt;
	_inlineButtonPaintState->bubbleGradient = local.bubbleGradient;
	_inlineButtonPaintState->buttonLoading = local.buttonLoading;
	const auto inlineButtonPaintGuard = gsl::finally([&] {
		_inlineButtonPaintState->st = nullptr;
		_inlineButtonPaintState->bubbleGradient = false;
		_inlineButtonPaintState->buttonLoading = {};
	});
	auto textPalette = paintSt.textPalette;
	auto markBg = MarkBgColorForStyle(paintSt);
	const auto ownedMarkBg = style::internal::OwnedColor(markBg);
	textPalette.markBg = ownedMarkBg.color();
	if (local.reveal) {
		if (_revealLineCounts.layoutGeneration != _layoutGeneration) {
			_revealLineCounts.layoutGeneration = _layoutGeneration;
			_revealLineCounts.counts.clear();
		}
		local.reveal->lineCounts = &_revealLineCounts;
	} else if (!_revealLineCounts.counts.empty()) {
		_revealLineCounts = {};
	}
	local.textPalette = &textPalette;
	_blocksPainted = true; // painting may relayout, keep these blocks alive
	PaintBlocks(
		p,
		_blocks,
		&_content.formulas,
		&_formulaRenders,
		_renderer.get(),
		currentDevicePixelRatio(),
		std::max(_width, 1),
		st,
		local);
	_retainedBlocks.clear();
}

MarkdownArticleHitTestResult MarkdownArticle::Impl::hitTestSegments(
		QPoint point,
		Ui::Text::StateRequest::Flags flags) const {
	const auto span = candidateSegmentSpan(point);
	for (auto i = span.from; i != span.till; ++i) {
		const auto &segment = _segments[i];
		if (const auto result = HitCodeBlockHeader(segment, point, flags);
			result.valid()) {
			return result;
		}
	}
	for (auto i = span.from; i != span.till; ++i) {
		const auto &segment = _segments[i];
		if (const auto result = HitTextSegment(segment, point, flags);
			result.valid()) {
			return result;
		}
	}
	for (auto i = span.from; i != span.till; ++i) {
		const auto &segment = _segments[i];
		if (const auto result = HitBlockSegment(segment, point, flags);
			result.valid()) {
			return result;
		}
	}
	const auto band = HitScrolledCaptionBand(
		_segments,
		span,
		point,
		[&](int index) {
			const auto owner = findHorizontalScrollOwner(index);
			return owner ? owner->block : nullptr;
		},
		[&](const SelectableSegment &segment) {
			return HitTextSegment(segment, point, flags);
		});
	if (band.valid()) {
		return band;
	}
	if (flags & Ui::Text::StateRequest::Flag::LookupSymbol) {
		return HitSegmentFallback(_segments, span, point);
	}
	return {};
}

MarkdownArticleHitTestResult MarkdownArticle::Impl::hitTest(
		QPoint point,
		Ui::Text::StateRequest::Flags flags) const {
	auto result = hitTestSegments(point, flags);
	if ((flags & Ui::Text::StateRequest::Flag::LookupLink)
		&& !result.state.link
		&& !result.preparedLink
		&& !result.inlineButton
		&& (result.buttonRow.index < 0)
		&& (result.mediaActivation.kind == MediaActivationKind::None)
		&& !result.codeHeaderCopy) {
		if (auto toggle = CollapsibleQuoteToggleAt(_blocks, point)) {
			result.state.link = CreatePreparedLinkHandler(*toggle);
			result.preparedLink = std::move(toggle);
		}
	}
	return result;
}

PreparedEditHit MarkdownArticle::Impl::editHitTest(QPoint point) const {
	return EditHitForBlocks(_blocks, point);
}

std::vector<MarkdownArticleMediaGeometry>
MarkdownArticle::Impl::mediaBlockGeometries() const {
	auto result = std::vector<MarkdownArticleMediaGeometry>();
	CollectMediaBlockGeometries(&result, _blocks);
	return result;
}

std::vector<QRect> MarkdownArticle::Impl::buttonRowControlRects() const {
	auto result = std::vector<QRect>();
	CollectButtonRowControlRects(&result, _blocks);
	return result;
}

std::vector<QRect> MarkdownArticle::Impl::unsupportedNoticeRects() const {
	auto result = std::vector<QRect>();
	CollectUnsupportedNoticeRects(&result, _blocks);
	return result;
}

bool MarkdownArticle::Impl::hasUnsupportedNotices() const {
	return PreparedBlocksHaveUnsupportedNotices(_content.blocks.blocks);
}

void MarkdownArticle::Impl::setBubbleEdges(
		MarkdownArticleBubbleEdges edges) {
	if (_bubbleEdges == edges) {
		return;
	}
	_bubbleEdges = edges;
	refreshMediaBlockBubbleRounding();
}

MarkdownArticleBubbleEdges MarkdownArticle::Impl::bubbleEdges() const {
	return _bubbleEdges;
}

MarkdownArticleEdgeBlocks MarkdownArticle::Impl::edgeBlocks() const {
	return CollectEdgeBlocks(_content.blocks.blocks);
}

bool MarkdownArticle::Impl::updateSkipBlock(int width, int height) {
	const auto size = QSize(width, height);
	if (size.isEmpty()) {
		return removeSkipBlock();
	} else if (_skipBlock == size) {
		return false;
	}
	_skipBlock = size;
	invalidateLayout();
	return true;
}

bool MarkdownArticle::Impl::removeSkipBlock() {
	if (_skipBlock.isEmpty()) {
		return false;
	}
	_skipBlock = QSize();
	invalidateLayout();
	return true;
}

bool MarkdownArticle::Impl::hasSkipBlock() const {
	if (_skipBlock.isEmpty()) {
		return false;
	}
	const auto &blocks = _content.blocks.blocks;
	const auto last = FindEdgeBlockIndices(blocks).last;
	return (last >= 0) && TakesMessageSkipBlock(blocks[last]);
}

void MarkdownArticle::Impl::setGroupedActiveIndex(
		const PreparedEditBlockSource &source,
		int index) {
	const auto block = FindLaidOutArticleBlockByPath(&_blocks, source.path);
	if (block && block->mediaBlock) {
		block->mediaBlock->setActiveItemIndex(index);
	}
}

MarkdownArticleDropLocation MarkdownArticle::Impl::editDropTarget(
		QPoint point) const {
	if (const auto result = hitTest(
			point,
			Ui::Text::StateRequest::Flag::LookupSymbol);
		result.valid() && result.direct && !result.codeHeaderCopy) {
		if (const auto segment = FindSegment(&_segments, result.segmentIndex)) {
			if (const auto leaf = EditableLeafForSegment(*segment)) {
				if (leaf->kind != PreparedEditLeafKind::MathFormula) {
					auto location = MarkdownArticleDropLocation();
					location.target = PreparedEditDropTarget(
						PreparedEditTextDropTarget{
							.leaf = *leaf,
							.offset = selectionOffsetFromHit(
								result,
								TextSelectType::Letters),
						});
					return location;
				}
			}
		}
	}
	return EditDropLocationForBlockContainer(
		_blocks,
		point,
		PreparedEditBlockContainerPath(),
		QRect());
}

MarkdownArticleDropLocation MarkdownArticle::Impl::editBlockDropTarget(
		QPoint point) const {
	return EditDropLocationForBlockContainer(
		_blocks,
		point,
		PreparedEditBlockContainerPath(),
		QRect());
}

MarkdownArticleDropLocation MarkdownArticle::Impl::editStructuralDropTarget(
		QPoint point,
		const PreparedEditSelection &selection) const {
	return EditStructuralDropTarget(_blocks, point, selection);
}

MarkdownArticleEditControlHit MarkdownArticle::Impl::editControlHitTest(
		QPoint point) const {
	return EditControlHitForBlocks(_blocks, point);
}

auto MarkdownArticle::Impl::buttonRowButtonHitTest(QPoint point) const
-> MarkdownArticleButtonRowButtonHit {
	return ButtonRowButtonHitForBlocks(_blocks, point);
}

int MarkdownArticle::Impl::anchorTop(const QString &anchorId) const {
	for (const auto &entry : _anchors) {
		if (entry.first == anchorId) {
			return entry.second;
		}
	}
	return -1;
}

auto MarkdownArticle::Impl::scrollAnchorForTop(int top) const
-> std::optional<MarkdownArticleScrollAnchor> {
	if (_segments.empty()) {
		return std::nullopt;
	}
	const auto make = [&](const SelectableSegment &segment) {
		const auto rect = segment.outerRect;
		const auto height = std::max(rect.height(), 1);
		const auto fraction = std::clamp(
			(top - rect.top()) / double(height),
			0.,
			1.);
		return MarkdownArticleScrollAnchor{ segment.index, fraction };
	};
	const auto span = LookupVisibleSegmentSpan(
		_segmentTops,
		_segmentBottoms,
		{ top, top + 1 });
	const auto containsVertically = [&](const SelectableSegment &segment) {
		const auto rect = segment.outerRect;
		return (rect.top() <= top) && (top < rect.top() + rect.height());
	};
	auto found = (const SelectableSegment*)nullptr;
	for (auto i = span.from; i != span.till; ++i) {
		const auto &segment = _segments[i];
		if (!containsVertically(segment)) {
			continue;
		} else if (!found || (segment.isTextLeaf() && !found->isTextLeaf())) {
			found = &segment;
		}
	}
	if (found) {
		return make(*found);
	}
	for (const auto &segment : _segments) {
		if (segment.outerRect.top() >= top) {
			return MarkdownArticleScrollAnchor{ segment.index, 0. };
		}
	}
	return make(_segments.back());
}

int MarkdownArticle::Impl::scrollTopForAnchor(
		const MarkdownArticleScrollAnchor &anchor) const {
	const auto segment = FindSegment(&_segments, anchor.segmentIndex);
	if (!segment) {
		return -1;
	}
	const auto rect = segment->outerRect;
	const auto fraction = std::clamp(anchor.fraction, 0., 1.);
	return rect.top() + int(std::round(fraction * rect.height()));
}

MarkdownArticleAnchorExpansion MarkdownArticle::Impl::expandDetailsToAnchor(
		const QString &anchorId) {
	const auto result = ExpandDetailsToAnchor(
		&_content.blocks.blocks,
		anchorId,
		false);
	if (result.changed) {
		invalidateLayout();
	}
	return result;
}

MarkdownArticleAnchorExpansion MarkdownArticle::Impl::expandDetailsBlock(
		const QString &anchorId) {
	auto result = ExpandQuoteFold(&_content.blocks.blocks, anchorId);
	if (!result.found) {
		result = ExpandDetailsToAnchor(
			&_content.blocks.blocks,
			anchorId,
			true);
	}
	if (result.changed) {
		invalidateLayout();
	}
	return result;
}

bool MarkdownArticle::Impl::toggleDetails(const QString &anchorId) {
	if (!ToggleDetailsBlock(&_content.blocks.blocks, anchorId)) {
		return false;
	}
	invalidateLayout();
	return true;
}

bool MarkdownArticle::Impl::toggleBlockquote(const QString &toggleId) {
	if (!ToggleBlockquoteBlock(&_content.blocks.blocks, toggleId)) {
		return false;
	}
	invalidateLayout();
	return true;
}

bool MarkdownArticle::Impl::segmentIsText(int index) const {
	const auto segment = FindSegment(&_segments, index);
	return segment && segment->isTextLeaf();
}

bool MarkdownArticle::Impl::segmentIsDisplayMath(int index) const {
	const auto segment = FindSegment(&_segments, index);
	return segment && IsDisplayMathSegment(*segment);
}

bool MarkdownArticle::Impl::segmentIsEditable(int index) const {
	const auto segment = FindSegment(&_segments, index);
	return segment && IsEditableSegment(*segment);
}

int MarkdownArticle::Impl::segmentLength(int index) const {
	const auto segment = FindSegment(&_segments, index);
	return segment ? SegmentLength(*segment) : 0;
}

int MarkdownArticle::Impl::firstTextSegmentIndex() const {
	for (const auto &segment : _segments) {
		if (segment.isTextLeaf()) {
			return segment.index;
		}
	}
	return -1;
}

int MarkdownArticle::Impl::firstEditableSegmentIndex() const {
	for (const auto &segment : _segments) {
		if (IsEditableSegment(segment)) {
			return segment.index;
		}
	}
	return -1;
}

int MarkdownArticle::Impl::textLeafIndexForSegment(int segmentIndex) const {
	auto textLeafIndex = 0;
	for (const auto &segment : _segments) {
		if (!segment.isTextLeaf()) {
			continue;
		} else if (segment.index == segmentIndex) {
			return textLeafIndex;
		}
		++textLeafIndex;
	}
	return -1;
}

int MarkdownArticle::Impl::segmentIndexForTextLeafIndex(
		int textLeafIndex) const {
	if (textLeafIndex < 0) {
		return -1;
	}
	auto current = 0;
	for (const auto &segment : _segments) {
		if (!segment.isTextLeaf()) {
			continue;
		} else if (current == textLeafIndex) {
			return segment.index;
		}
		++current;
	}
	return -1;
}

int MarkdownArticle::Impl::editableIndexForSegment(int segmentIndex) const {
	auto editableIndex = 0;
	for (const auto &segment : _segments) {
		if (!IsEditableSegment(segment)) {
			continue;
		} else if (segment.index == segmentIndex) {
			return editableIndex;
		}
		++editableIndex;
	}
	return -1;
}

int MarkdownArticle::Impl::segmentIndexForEditableIndex(
		int editableIndex) const {
	if (editableIndex < 0) {
		return -1;
	}
	auto current = 0;
	for (const auto &segment : _segments) {
		if (!IsEditableSegment(segment)) {
			continue;
		} else if (current == editableIndex) {
			return segment.index;
		}
		++current;
	}
	return -1;
}

std::optional<PreparedEditLeafSource>
MarkdownArticle::Impl::editableLeafForSegment(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	return (segment && IsEditableSegment(*segment))
		? EditableLeafForSegment(*segment)
		: std::nullopt;
}

int MarkdownArticle::Impl::segmentIndexForEditableLeaf(
		const PreparedEditLeafSource &source) const {
	for (const auto &segment : _segments) {
		if (!IsEditableSegment(segment)) {
			continue;
		}
		const auto leaf = EditableLeafForSegment(segment);
		if (leaf && (*leaf == source)) {
			return segment.index;
		}
	}
	return -1;
}

QuoteLeafLookup MarkdownArticle::Impl::quoteLeaf(
		const PreparedEditLeafSource &source,
		int segmentIndex) const {
	const auto prepared = FindPreparedArticleLeaf(
		_content.blocks.blocks,
		source);
	return {
		.content = &_content,
		.segment = FindSegment(&_segments, segmentIndex),
		.block = prepared.block,
		.cell = prepared.cell,
	};
}

int MarkdownArticle::Impl::groupedCaptionSegment(int segmentIndex) const {
	return GroupedCaptionSegment(_segments, segmentIndex);
}

QRect MarkdownArticle::Impl::displayRangesRect(
		const std::vector<MarkdownArticleSearchMatch> &ranges) const {
	return DisplayRangesRect(
		_segments,
		ranges,
		layoutStyle(),
		currentDevicePixelRatio(),
		[&](int index) {
			const auto owner = findHorizontalScrollOwner(index);
			return QuoteSegmentGeometry{
				.logical = logicalSegmentRect(index),
				.scrollOwner = owner ? owner->block : nullptr,
			};
		});
}

QRect MarkdownArticle::Impl::textSegmentRect(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	return (segment && segment->isTextLeaf()) ? segment->textRect : QRect();
}

QRect MarkdownArticle::Impl::logicalSegmentRect(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment) {
		return QRect();
	} else if (segment->isTextLeaf()) {
		return LogicalTextRectForSegment(*segment);
	} else if (IsDisplayMathSegment(*segment)) {
		return segment->block ? segment->block->formulaRect : QRect();
	}
	return QRect();
}

QRect MarkdownArticle::Impl::segmentRect(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment) {
		return QRect();
	} else if (segment->isTextLeaf()) {
		return segment->textRect;
	} else if (IsDisplayMathSegment(*segment)) {
		if (!segment->outerRect.isEmpty()) {
			return segment->outerRect;
		}
		return segment->block ? segment->block->formulaRect : QRect();
	}
	return QRect();
}

QRect MarkdownArticle::Impl::displayMathEditRect(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment || !IsDisplayMathSegment(*segment) || !segment->block) {
		return QRect();
	}
	const auto &block = *segment->block;
	if (!block.contentRect.isEmpty()) {
		return block.contentRect;
	} else if (!block.outer.isEmpty()) {
		return block.outer;
	}
	return block.formulaRect;
}

QRect MarkdownArticle::Impl::displayMathBlockRect(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment || !IsDisplayMathSegment(*segment) || !segment->block) {
		return QRect();
	}
	const auto &block = *segment->block;
	if (!block.outer.isEmpty()) {
		return block.outer;
	}
	return displayMathEditRect(segmentIndex);
}

const LaidOutBlock *MarkdownArticle::Impl::pullquoteBlockForEditableLeaf(
		const PreparedEditLeafSource &source) const {
	const auto find = [&](const auto &self,
			const std::vector<LaidOutBlock> &blocks,
			const LaidOutBlock *activePullquote) -> const LaidOutBlock * {
		for (const auto &block : blocks) {
			const auto nextPullquote = (block.kind == PreparedBlockKind::Quote)
				&& block.pullquote
				? &block
				: activePullquote;
			if (block.editLeaf && (*block.editLeaf == source) && nextPullquote) {
				return nextPullquote;
			}
			if (const auto nested = self(self, block.children, nextPullquote)) {
				return nested;
			}
		}
		return nullptr;
	};
	return find(find, _blocks, nullptr);
}

int MarkdownArticle::Impl::pullquoteAvailableTextWidthForEditableLeaf(
		const PreparedEditLeafSource &source) const {
	const auto block = pullquoteBlockForEditableLeaf(source);
	if (block) {
		return block->textWidth;
	}
	return 0;
}

MarkdownArticleTextLeafStyle MarkdownArticle::Impl::textLeafStyleForSegment(
		int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment || !segment->isTextLeaf()) {
		return {};
	}
	const auto &st = layoutStyle();
	const auto &textStyle = TextStyleForSegment(*segment, st);
	return {
		.textStyle = &textStyle,
		.textColor = TextColorForSegment(*segment, st),
		.markBg = MarkBgColorForStyle(st),
		.lineHeight = TextLineHeight(textStyle),
		.align = segment->align,
		.italic = segment->block
			&& segment->block->pullquote
			&& !segment->block->quoteAuthor,
	};
}

MarkdownArticleTextLeafStyle MarkdownArticle::Impl::editableStyleForSegment(
		int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment) {
		return {};
	} else if (segment->isTextLeaf()) {
		return textLeafStyleForSegment(segmentIndex);
	} else if (!IsDisplayMathSegment(*segment)) {
		return {};
	}
	const auto &st = layoutStyle();
	return {
		.textStyle = &st.displayMath.fallbackStyle,
		.textColor = st.displayMath.fg,
		.markBg = MarkBgColorForStyle(st),
		.lineHeight = TextLineHeight(st.displayMath.fallbackStyle),
		.align = ::style::al_center,
	};
}

int MarkdownArticle::Impl::selectionOffsetFromHit(
		const MarkdownArticleHitTestResult &result,
		TextSelectType selectionType) const {
	const auto segment = FindSegment(&_segments, result.segmentIndex);
	if (!segment) {
		return 0;
	}
	if (result.forcedOffset >= 0) {
		return std::clamp(result.forcedOffset, 0, SegmentLength(*segment));
	}
	auto offset = int(result.state.symbol);
	if (selectionType == TextSelectType::Letters
		&& result.state.afterSymbol) {
		++offset;
	}
	return std::clamp(offset, 0, SegmentLength(*segment));
}

TextSelection MarkdownArticle::Impl::adjustSelection(
		int segmentIndex,
		TextSelection selection,
		TextSelectType selectionType) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment || !segment->isTextLeaf()) {
		return selection;
	}
	const auto adjusted = segment->leaf->adjustSelection(
		selection,
		selectionType);
	const auto length = SegmentLength(*segment);
	if (length == segment->leaf->length()) {
		return adjusted;
	}
	return TextSelection(
		uint16(std::min(int(adjusted.from), length)),
		uint16(std::min(int(adjusted.to), length)));
}

bool MarkdownArticle::Impl::selectionContains(
		MarkdownArticleSelection selection,
		const MarkdownArticleSelectionEndpoints *endpoints,
		const MarkdownArticleHitTestResult &result) const {
	if (result.codeHeaderCopy) {
		return false;
	}
	const auto segment = FindSegment(&_segments, result.segmentIndex);
	if (!segment || selection.empty() || !result.valid()) {
		return false;
	}
	const auto selectionState = PaintSelectionState{
		.segments = &_segments,
		.selection = selection,
		.endpoints = endpoints,
	};
	if (segment->tableSegmentIndex >= 0
		&& TableSegmentSelected(selectionState, segment->tableSegmentIndex)) {
		return true;
	}
	if (!segment->isTextLeaf()) {
		return WholeSegmentSelected(*segment, selectionState);
	}
	const auto textSelection = TextSelectionForSegment(*segment, selectionState);
	if (!textSelection || textSelection->empty()) {
		return false;
	}
	const auto offset = selectionOffsetFromHit(result, TextSelectType::Letters);
	return (offset >= textSelection->from) && (offset < textSelection->to);
}

TextForMimeData MarkdownArticle::Impl::textForContext(
		const MarkdownArticleHitTestResult &result) const {
	if (!result.valid() || !result.direct) {
		return TextForMimeData();
	}
	const auto segment = FindSegment(&_segments, result.segmentIndex);
	return segment ? TextForSegment(*segment) : TextForMimeData();
}

TextForMimeData MarkdownArticle::Impl::textForSelection(
		MarkdownArticleSelection selection,
		const MarkdownArticleSelectionEndpoints *endpoints,
		const PreparedEditSelection *structuralSelection) const {
	return TextForSelectedSegments(
		_segments,
		selection,
		endpoints,
		structuralSelection);
}

TextForMimeData MarkdownArticle::Impl::textForAll() const {
	if (_segments.empty()) {
		return {};
	}
	const auto &last = _segments.back();
	return TextForSelectedSegments(_segments, {
		.from = { .segment = _segments.front().index },
		.to = { .segment = last.index, .offset = SegmentLength(last) },
	}, nullptr);
}

std::vector<RichPage::Block> MarkdownArticle::Impl::richPageSliceForSelection(
		MarkdownArticleSelection selection) const {
	if (!_content.richPage) {
		return {};
	}
	return RichPageBlocksForSelectedSegments(
		*_content.richPage,
		_segments,
		selection,
		[&](
				const PreparedEditLeafSource &source,
				MarkdownArticleSelectionPosition position,
				MarkdownArticleTextEdge edge)
		-> std::optional<MarkdownArticleLeafPoint> {
			const auto segment = FindSegment(&_segments, position.segment);
			const auto &modifications = segment->leaf->modifications();
			const auto shifted = !modifications.empty()
				&& (modifications.front().position < SegmentLength(*segment));
			if (_content.editMode
				|| (_content.linkSplices.empty() && !shifted)) {
				return MarkdownArticleLeafPoint{
					.leaf = source,
					.position = position.offset,
				};
			}
			return LeafPointForDisplay(
				quoteLeaf(source, position.segment),
				source,
				position.offset,
				edge);
		});
}

bool MarkdownArticle::Impl::richPageRtl() const {
	return _content.richPage && _content.richPage->rtl;
}

bool MarkdownArticle::Impl::highlightProcessDone(
		Spellchecker::HighlightProcessId processId) {
	const auto i = _pendingHighlightEntries.find(processId);
	if (i == end(_pendingHighlightEntries)) {
		return false;
	}
	auto entry = std::move(i->second);
	_pendingHighlightEntries.erase(i);
	_pendingHighlightProcesses.erase(entry.key);

	auto rebuilt = false;
	for (const auto block : entry.blocks) {
		RepopulateCodeBlockLeaf(
			*block,
			&_content.formulas,
			_inlineFormulaObjects.get(),
			_inlineButtonPaintState,
			block->inlineButtonWidthCap,
			_content.mediaRuntime,
			layoutStyle(),
			true,
			this,
			_textRepaint,
			_textRepaintRect,
			_textSpoilerLinkFilter);
		registerPendingHighlightBlock(*block);
		rebuilt = true;
	}
	return rebuilt;
}

TimeId MarkdownArticle::Impl::nextFormattedDateUpdate() const {
	return _nextFormattedDateUpdate;
}

void MarkdownArticle::Impl::refreshFormattedDates(TimeId now) {
	if (!FormattedDateExpired(_nextFormattedDateUpdate, now)) {
		return;
	}
	_nextFormattedDateUpdate = 0;
	PruneCachedTextLeafs(
		&_cachedTextLeafs,
		[&](const CachedTextLeafEntry &entry) {
			return FormattedDateExpired(
				entry.leaf.nextFormattedDateUpdate(),
				now);
		});
	if (_blocks.empty()) {
		return;
	}
	auto context = LayoutContext();
	context.rtl = contentRtl();
	context.syntaxHighlightTracker = this;
	context.repaint = _textRepaint;
	context.repaintRect = _textRepaintRect;
	context.spoilerLinkFilter = _textSpoilerLinkFilter;
	context.inlineButtonPaintState = _inlineButtonPaintState;
	const auto refreshed = RefreshBlocksFormattedDates(
		_content.blocks.blocks,
		&_blocks,
		&_content.formulas,
		_inlineFormulaObjects.get(),
		_content.mediaRuntime,
		layoutStyle(),
		now,
		context);
	if (refreshed && _width > 0) {
		invalidateGeometry();
	}
}

void MarkdownArticle::Impl::invalidatePaletteCache() {
	InvalidateInlineFormulaPaletteCache(_inlineFormulaObjects);
	ClearColorizedFormulaImages(&_blocks);
}

void MarkdownArticle::Impl::invalidateRasterCache() {
	resetFormulaRasterCache();
	InvalidateInlineFormulaRasterCache(_inlineFormulaObjects);
	ClearColorizedFormulaImages(&_blocks);
}

bool MarkdownArticle::Impl::hasHeavyPart() const {
	for (const auto &entry : _mediaBlocks) {
		const auto &block = entry.second;
		if (block && block->hasHeavyPart()) {
			return true;
		}
	}
	return false;
}

void MarkdownArticle::Impl::unloadHeavyPart() {
	for (const auto &entry : _mediaBlocks) {
		if (const auto &block = entry.second) {
			block->unloadHeavyPart();
		}
	}
}

void MarkdownArticle::Impl::hideSpoilers() {
	HideBlocksSpoilers(&_blocks);
	HideBlocksSpoilers(&_retainedBlocks);
	for (auto &entry : _cachedTextLeafs.entries) {
		HideLeafSpoilers(&entry.second.leaf);
	}
	for (const auto &entry : _mediaBlocks) {
		if (const auto &block = entry.second) {
			block->hideSpoilers();
		}
	}
}

MediaBlockHost *MarkdownArticle::Impl::mediaBlockHost() const {
	return _mediaBlockHost;
}

void MarkdownArticle::Impl::setPlaceholderLoading(
		PreparedPlaceholderBlockId id) {
	setPlaceholderLoadingValue(id, true);
}

void MarkdownArticle::Impl::clearPlaceholderLoading(
		PreparedPlaceholderBlockId id) {
	setPlaceholderLoadingValue(id, false);
}

void MarkdownArticle::Impl::clearAllPlaceholderLoading() {
	auto repaintIds = std::vector<PreparedPlaceholderBlockId>();
	repaintIds.reserve(_placeholderRuntimes.size());
	for (const auto &[value, runtime] : _placeholderRuntimes) {
		if (!runtime || !runtime->loading) {
			continue;
		}
		runtime->loading = false;
		runtime->loadingAnimation.stop(anim::type::instant);
		repaintIds.push_back({ .value = value });
	}
	for (const auto id : repaintIds) {
		requestPlaceholderRepaint(id);
	}
}

void MarkdownArticle::Impl::addTaskMarkerRipple(
		const PreparedEditListItemSource &source,
		QPoint point) {
	auto block = FindListItemBlock(&_blocks, source);
	if (!block
		|| block->taskState == TaskState::None
		|| block->markerRect.isEmpty()) {
		return;
	}
	auto runtime = block->taskMarkerRippleRuntime
		? block->taskMarkerRippleRuntime
		: getOrCreateTaskMarkerRippleRuntime(source);
	if (!runtime) {
		return;
	}
	block->taskMarkerRippleRuntime = runtime;
	auto view = Ui::CheckView(
		layoutStyle().list.taskCheck,
		block->taskState == TaskState::Checked);
	const auto mask = view.prepareRippleMask();
	const auto size = mask.size();
	if (!runtime->ripple || runtime->rippleSize != size) {
		runtime->ripple = std::make_unique<Ui::RippleAnimation>(
			st::defaultCheckbox.ripple,
			mask,
			[repaint = runtime->repaint] {
				if (repaint) {
					repaint();
				}
			});
		runtime->rippleSize = size;
	}
	point -= (block->markerRect.topLeft()
		+ st::defaultCheckbox.rippleAreaPosition);
	point.setX(std::clamp(point.x(), 0, std::max(size.width() - 1, 0)));
	point.setY(std::clamp(point.y(), 0, std::max(size.height() - 1, 0)));
	runtime->ripple->add(point);
	runtime->ripple->lastStop();
	if (runtime->repaint) {
		runtime->repaint();
	}
}

void MarkdownArticle::Impl::addPlaceholderRipple(
		PreparedPlaceholderBlockId id,
		QPoint point) {
	const auto block = FindPlaceholderBlock(&_blocks, id);
	if (!block) {
		return;
	}
	auto runtime = block->placeholderRuntime
		? block->placeholderRuntime
		: getOrCreatePlaceholderRuntime(id);
	if (!runtime) {
		return;
	}
	block->placeholderRuntime = runtime;
	const auto size = block->mediaRect.size();
	const auto radius = (block->activation.kind
		== MediaActivationKind::UnsupportedBlock)
		? (block->mediaRect.height() / 2)
		: layoutStyle().placeholder.radius;
	if (!runtime->ripple || runtime->rippleSize != size) {
		runtime->ripple = std::make_unique<Ui::RippleAnimation>(
			st::defaultRippleAnimation,
			Ui::RippleAnimation::RoundRectMask(size, radius),
			[=] {
				requestPlaceholderRepaint(id);
			});
		runtime->rippleSize = size;
	}
	point.setX(std::clamp(point.x(), 0, std::max(size.width() - 1, 0)));
	point.setY(std::clamp(point.y(), 0, std::max(size.height() - 1, 0)));
	runtime->ripple->add(point);
	requestPlaceholderRepaint(id);
}

void MarkdownArticle::Impl::stopPlaceholderRipple(
		PreparedPlaceholderBlockId id) {
	if (!id) {
		return;
	}
	const auto i = _placeholderRuntimes.find(id.value);
	if (i == end(_placeholderRuntimes)
		|| !i->second
		|| !i->second->ripple) {
		return;
	}
	i->second->ripple->lastStop();
	requestPlaceholderRepaint(id);
}

void MarkdownArticle::Impl::addButtonRowRipple(
		PreparedMediaBlockId id,
		int index,
		QPoint point) {
	const auto block = FindButtonRowBlock(&_blocks, id);
	if (!block) {
		return;
	}
	auto runtime = block->buttonRowRuntime
		? block->buttonRowRuntime
		: getOrCreateButtonRowRuntime(id);
	if (!runtime) {
		return;
	}
	block->buttonRowRuntime = runtime;
	AddButtonRowRipple(runtime, block->buttons, index, point);
}

void MarkdownArticle::Impl::stopButtonRowRipple(PreparedMediaBlockId id) {
	if (!id) {
		return;
	}
	const auto i = _buttonRowRuntimes.find(id.value);
	if (i == end(_buttonRowRuntimes)) {
		return;
	}
	StopButtonRowRipple(i->second);
}

void MarkdownArticle::Impl::addInlineButtonRipple(QPoint point) {
	if (!_textRepaint) {
		return;
	}
	_inlineButtonPaintState->repaint = _textRepaint;
	clearInlineButtonRipple();
	_inlineButtonPaintState->pressPoint = point;
	_inlineButtonPaintState->pressPending = true;
	_textRepaint();
}

void MarkdownArticle::Impl::stopInlineButtonRipple() {
	_inlineButtonPaintState->pressPending = false;
	StopPillRipple(_inlineButtonPaintState->ripple, _textRepaint);
}

void MarkdownArticle::Impl::invalidateLayout() {
	invalidateLayout(true);
}

void MarkdownArticle::Impl::invalidateGeometry() {
	_width = -1;
	_laidOutWidth = 0;
	_horizontalOverflow = 0;
	_height = 0;
	captureScrollState();
	clearPendingHighlightBlockPointers();
	_anchors.clear();
	_segments.clear();
	_visibleSegmentSpan = {};
	_segmentTops.clear();
	_segmentBottoms.clear();
}

void MarkdownArticle::Impl::invalidateLayout(bool harvestCurrentBlocks) {
	invalidateGeometry();
	if (harvestCurrentBlocks) {
		RebuildCachedTextLeafs(
			_content.blocks.blocks,
			&_blocks,
			layoutStyle(),
			&_cachedTextLeafs,
			contentRtl());
	}
	retainBlocks();
}

void MarkdownArticle::Impl::retainBlocks() {
	if (_blocks.empty()) {
		_blocksPainted = false;
		return;
	}
	if (_blocksPainted) {
		_retainedBlocks = std::move(_blocks);
	}
	_blocks.clear();
	_blocksPainted = false;
}

int MarkdownArticle::Impl::currentDevicePixelRatio() const {
	return std::max(style::DevicePixelRatio(), 1);
}

void MarkdownArticle::Impl::rebuildVisibleSegmentLookup() {
	RebuildVisibleSegmentLookup(
		_segments,
		&_segmentTops,
		&_segmentBottoms);
	refreshVisibleSegmentSpan();
}

void MarkdownArticle::Impl::refreshVisibleSegmentSpan() {
	_visibleSegmentSpan = _visibleRange
		? LookupVisibleSegmentSpan(
			_segmentTops,
			_segmentBottoms,
			*_visibleRange)
		: SegmentSpan();
}

void MarkdownArticle::Impl::clearMediaBlocks() {
	ClearMediaBlockStorage(&_mediaBlocks);
}

void MarkdownArticle::Impl::releasePressedHandler() {
	if (const auto handler = ClickHandler::getPressed()) {
		clickHandlerPressedChanged(handler, false);
	}
}

void MarkdownArticle::Impl::clearPlaceholderRuntimes() {
	_placeholderRuntimes.clear();
}

void MarkdownArticle::Impl::clearButtonRowRuntimes() {
	_buttonRowRuntimes.clear();
}

void MarkdownArticle::Impl::clearInlineButtonRipple() {
	_inlineButtonPaintState->ripple = nullptr;
	_inlineButtonPaintState->rippleRect = QRect();
	_inlineButtonPaintState->rippleSize = QSize();
}

void MarkdownArticle::Impl::refreshMediaBlockHosts() {
	for (const auto &[id, block] : _mediaBlocks) {
		if (block) {
			block->setLayoutStyle(layoutStyle());
			block->setHost(_mediaBlockHost);
		}
	}
}

void MarkdownArticle::Impl::refreshMediaBlockBubbleRounding() {
	for (const auto &[id, block] : _mediaBlocks) {
		if (block) {
			block->setBubbleRounding(_bubbleEdges.standalone
				? _bubbleEdges.corners
				: Ui::BubbleRounding());
		}
	}
	const auto &prepared = _content.blocks.blocks;
	if (_bubbleEdges.standalone
		|| _blocks.empty()
		|| (_blocks.size() != prepared.size())) {
		return;
	}
	const auto apply = [&](int index, bool top) {
		const auto &laidOut = _blocks[index];
		const auto &block = laidOut.mediaBlock;
		if (!block
			|| (EdgeBlockOf(prepared[index], top)
				!= MarkdownArticleEdgeBlock::VisualMedia)) {
			return;
		}
		const auto edge = EdgeMediaRounding(
			_bubbleEdges.corners,
			laidOut.mediaRect,
			_width);
		auto rounding = block->bubbleRounding();
		if (top) {
			rounding.topLeft = edge.topLeft;
			rounding.topRight = edge.topRight;
		} else {
			rounding.bottomLeft = edge.bottomLeft;
			rounding.bottomRight = edge.bottomRight;
		}
		block->setBubbleRounding(rounding);
	};
	const auto indices = FindEdgeBlockIndices(prepared);
	if (indices.first >= 0) {
		apply(indices.first, true);
		apply(indices.last, false);
	}
}

auto MarkdownArticle::Impl::getOrCreateTaskMarkerRippleRuntime(
		const PreparedEditListItemSource &source)
-> std::shared_ptr<TaskMarkerRippleRuntime> {
	if (const auto i = _taskMarkerRippleRuntimes.find(source);
		i != end(_taskMarkerRippleRuntimes)) {
		return i->second;
	}
	auto runtime = std::make_shared<TaskMarkerRippleRuntime>([=] {
		requestTaskMarkerRepaint(source);
	});
	_taskMarkerRippleRuntimes.emplace(source, runtime);
	return runtime;
}

std::shared_ptr<PlaceholderBlockRuntime>
MarkdownArticle::Impl::getOrCreatePlaceholderRuntime(
		PreparedPlaceholderBlockId id) {
	if (!id) {
		return nullptr;
	}
	if (const auto i = _placeholderRuntimes.find(id.value);
		i != end(_placeholderRuntimes)) {
		return i->second;
	}
	auto runtime = std::make_shared<PlaceholderBlockRuntime>([=] {
		requestPlaceholderRepaint(id);
	});
	_placeholderRuntimes.emplace(id.value, runtime);
	return runtime;
}

auto MarkdownArticle::Impl::getOrCreateButtonRowRuntime(
		PreparedMediaBlockId id)
-> std::shared_ptr<ButtonRowRuntime> {
	if (!id) {
		return nullptr;
	}
	if (const auto i = _buttonRowRuntimes.find(id.value);
		i != end(_buttonRowRuntimes)) {
		return i->second;
	}
	auto runtime = std::make_shared<ButtonRowRuntime>([=] {
		requestButtonRowRepaint(id);
	});
	_buttonRowRuntimes.emplace(id.value, runtime);
	return runtime;
}

void MarkdownArticle::Impl::pruneTaskMarkerRuntimes() {
	auto live = TaskMarkerSourceSet();
	CollectTaskMarkerSources(_blocks, &live);
	for (auto i = _taskMarkerRippleRuntimes.begin();
		i != _taskMarkerRippleRuntimes.end();) {
		if (live.find(i->first) != end(live)) {
			++i;
		} else {
			i = _taskMarkerRippleRuntimes.erase(i);
		}
	}
}

void MarkdownArticle::Impl::prunePlaceholderRuntimes() {
	auto live = std::unordered_set<uint64>();
	CollectPlaceholderIds(_blocks, &live);
	for (auto i = _placeholderRuntimes.begin(); i != _placeholderRuntimes.end();) {
		if (live.find(i->first) != end(live)) {
			++i;
		} else {
			i = _placeholderRuntimes.erase(i);
		}
	}
}

void MarkdownArticle::Impl::pruneButtonRowRuntimes() {
	auto live = std::unordered_set<uint64>();
	CollectButtonRowIds(_blocks, &live);
	for (auto i = _buttonRowRuntimes.begin(); i != _buttonRowRuntimes.end();) {
		if (live.find(i->first) != end(live)) {
			++i;
		} else {
			i = _buttonRowRuntimes.erase(i);
		}
	}
}

void MarkdownArticle::Impl::requestTaskMarkerRepaint(
		const PreparedEditListItemSource &source) {
	if (const auto block = FindListItemBlock(_blocks, source)) {
		const auto rect = TaskMarkerRippleRect(*block, layoutStyle());
		if (_textRepaintRect && !rect.isEmpty()) {
			_textRepaintRect(rect);
		} else if (_textRepaint) {
			_textRepaint();
		}
	} else if (_textRepaint) {
		_textRepaint();
	}
}

void MarkdownArticle::Impl::requestPlaceholderRepaint(
		PreparedPlaceholderBlockId id) {
	if (const auto block = FindPlaceholderBlock(_blocks, id)) {
		if (_textRepaintRect) {
			_textRepaintRect(block->mediaRect);
		} else if (_textRepaint) {
			_textRepaint();
		}
	} else if (_textRepaint) {
		_textRepaint();
	}
}

void MarkdownArticle::Impl::requestButtonRowRepaint(PreparedMediaBlockId id) {
	if (const auto block = FindButtonRowBlock(_blocks, id)) {
		if (_textRepaintRect) {
			_textRepaintRect(block->outer);
		} else if (_textRepaint) {
			_textRepaint();
		}
	} else if (_textRepaint) {
		_textRepaint();
	}
}

std::shared_ptr<MediaBlock> MarkdownArticle::Impl::getOrCreateMediaBlock(
		const PreparedBlock &prepared) {
	switch (prepared.kind) {
	case PreparedBlockKind::Photo:
		return getOrCreateMediaBlock(
			prepared.photo.id,
			[=] {
				return CreatePhotoMediaBlock(
					prepared.photo,
					_content.mediaRuntime,
					layoutStyle());
			});
	case PreparedBlockKind::Video:
		return getOrCreateMediaBlock(
			prepared.video.id,
			[=] {
				return CreateVideoMediaBlock(
					prepared.video,
					_content.mediaRuntime,
					layoutStyle());
			});
	case PreparedBlockKind::Map:
		return getOrCreateMediaBlock(
			prepared.map.id,
			[=] {
				return CreateMapMediaBlock(
					prepared.map,
					_content.mediaRuntime,
					layoutStyle());
			});
	case PreparedBlockKind::Document:
		return getOrCreateMediaBlock(
			prepared.document.id,
			[=] {
				return CreateDocumentMediaBlock(
					prepared.document,
					_content.mediaRuntime,
					layoutStyle());
			});
	case PreparedBlockKind::Channel:
		return getOrCreateMediaBlock(
			prepared.channel.id,
			[=] {
				return CreateChannelMediaBlock(
					prepared.channel,
					_content.mediaRuntime,
					layoutStyle());
			});
	case PreparedBlockKind::GroupedMedia:
		return getOrCreateMediaBlock(
			prepared.groupedMedia.id,
			[=] {
				return CreateGroupedMediaBlock(
					prepared.groupedMedia,
					_content.mediaRuntime,
					layoutStyle());
			});
	default:
		return nullptr;
	}
}

template <typename Factory>
std::shared_ptr<MediaBlock> MarkdownArticle::Impl::getOrCreateMediaBlock(
		PreparedMediaBlockId id,
		Factory &&factory) {
	if (!id) {
		return nullptr;
	}
	if (const auto i = _mediaBlocks.find(id.value);
		i != end(_mediaBlocks)) {
		if (i->second && !i->second->alive()) {
			i->second->setHost(nullptr);
			_mediaBlocks.erase(i);
		} else {
			if (i->second) {
				i->second->setLayoutStyle(layoutStyle());
				i->second->setHost(_mediaBlockHost);
			}
			return i->second;
		}
	}
	auto block = factory();
	if (block) {
		block->setLayoutStyle(layoutStyle());
		block->setHost(_mediaBlockHost);
		_mediaBlocks.emplace(id.value, block);
	}
	return block;
}

Spellchecker::HighlightProcessId MarkdownArticle::Impl::tryHighlightSyntax(
		const QString &displayText,
		const QString &language,
		TextWithEntities &marked) {
	const auto key = PendingHighlightKey{
		.text = displayText,
		.language = language,
	};
	if (const auto i = _pendingHighlightProcesses.find(key);
		i != end(_pendingHighlightProcesses)) {
		return i->second;
	}
	const auto processId = Spellchecker::TryHighlightSyntax(marked);
	if (processId) {
		registerPendingHighlightProcess(key, processId);
	}
	return processId;
}

SegmentSpan MarkdownArticle::Impl::candidateSegmentSpan(QPoint point) const {
	if (_visibleRange
		&& (_visibleRange->top <= point.y())
		&& (point.y() < _visibleRange->bottom)) {
		return _visibleSegmentSpan.empty()
			? FullSegmentSpan(_segments)
			: _visibleSegmentSpan;
	}
	return FullSegmentSpan(_segments);
}

void MarkdownArticle::Impl::clearPendingHighlightBlockPointers() {
	for (auto &entry : _pendingHighlightEntries) {
		entry.second.blocks.clear();
	}
}

void MarkdownArticle::Impl::prunePendingHighlightProcessesForContent() {
	if (_pendingHighlightProcesses.empty()) {
		return;
	}
	auto live = std::unordered_set<
		PendingHighlightKey,
		PendingHighlightKeyHasher>();
	CollectCodeBlockHighlightKeys(_content.blocks.blocks, &live);
	for (auto i = _pendingHighlightProcesses.begin();
			i != end(_pendingHighlightProcesses);) {
		if (live.contains(i->first)) {
			++i;
			continue;
		}
		_pendingHighlightEntries.erase(i->second);
		i = _pendingHighlightProcesses.erase(i);
	}
}

void MarkdownArticle::Impl::registerPendingHighlightProcess(
		const PendingHighlightKey &key,
		Spellchecker::HighlightProcessId processId) {
	_pendingHighlightProcesses[key] = processId;
	auto &entry = _pendingHighlightEntries[processId];
	entry.key = key;
}

void MarkdownArticle::Impl::registerPendingHighlightBlock(LaidOutBlock &block) {
	if (!block.syntaxHighlightProcessId) {
		return;
	}
	if (!_pendingHighlightEntries.contains(block.syntaxHighlightProcessId)) {
		registerPendingHighlightProcess(
			PendingHighlightKeyForBlock(block),
			block.syntaxHighlightProcessId);
	}
	_pendingHighlightEntries[block.syntaxHighlightProcessId].blocks.push_back(
		&block);
}

void MarkdownArticle::Impl::registerPendingHighlightBlocks(std::vector<LaidOutBlock> &blocks) {
	for (auto &block : blocks) {
		registerPendingHighlightBlock(block);
		registerPendingHighlightBlocks(block.children);
	}
}

void MarkdownArticle::Impl::resetFormulaRasterCache() {
	_formulaRenders.clear();
	_formulaRenders.resize(_content.formulas.size());
}

void MarkdownArticle::Impl::setPlaceholderLoadingValue(
		PreparedPlaceholderBlockId id,
		bool loading) {
	if (!id) {
		return;
	}
	const auto runtime = loading
		? getOrCreatePlaceholderRuntime(id)
		: [&]() -> std::shared_ptr<PlaceholderBlockRuntime> {
			if (const auto i = _placeholderRuntimes.find(id.value);
				i != end(_placeholderRuntimes)) {
				return i->second;
			}
			return nullptr;
		}();
	if (!runtime || runtime->loading == loading) {
		return;
	}
	runtime->loading = loading;
	if (loading) {
		runtime->loadingAnimation.start();
	} else {
		runtime->loadingAnimation.stop(anim::type::instant);
	}
	requestPlaceholderRepaint(id);
}

const style::Markdown &MarkdownArticle::Impl::layoutStyle() const {
	return _style;
}

bool MarkdownArticle::Impl::contentRtl() const {
	return _content.richPage && _content.richPage->rtl;
}

MarkdownArticleScrollOwnerIdentity MarkdownArticle::Impl::scrollOwnerIdentity(
		const LaidOutBlock &block,
		const std::vector<int> &preparedPath) const {
	if (block.editBlock && ValidBlockPath(block.editBlock->path)) {
		return { .blockPath = block.editBlock->path };
	}
	return { .preparedPath = preparedPath };
}

MarkdownArticleHorizontalScrollLookup
MarkdownArticle::Impl::findHorizontalScrollOwner(QPoint point) const {
	auto preparedPath = std::vector<int>();
	return findHorizontalScrollOwner(
		_blocks,
		&_content.blocks.blocks,
		point,
		&preparedPath);
}

MarkdownArticleHorizontalScrollLookup
MarkdownArticle::Impl::findHorizontalScrollOwner(
		const std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		QPoint point,
		std::vector<int> *preparedPath) const {
	for (auto i = 0, count = int(blocks.size()); i != count; ++i) {
		const auto &block = blocks[i];
		preparedPath->push_back(i);
		const auto preparedBlock = (prepared && (i < prepared->size()))
			? &(*prepared)[i]
			: nullptr;
		if (const auto result = findHorizontalScrollOwner(
				block.children,
				preparedBlock ? &preparedBlock->children : nullptr,
				point,
				preparedPath);
			result.block) {
			return result;
		}
		if (block.horizontalScrollMax > 0
			&& !block.scrollViewportRect.isEmpty()) {
			const auto identity = scrollOwnerIdentity(block, *preparedPath);
			auto hit = MarkdownArticleHorizontalScrollHit{
				.scrollable = true,
				.overViewport = ContainsPoint(block.scrollViewportRect, point),
				.overScrollbar = ContainsPoint(
					block.scrollScrollbarTrackRect,
					point),
				.overScrollbarThumb = ContainsPoint(
					block.scrollScrollbarThumbRect,
					point),
			};
			if (hit.overViewport || hit.overScrollbar) {
				return {
					.hit = hit,
					.identity = identity,
					.block = &block,
				};
			}
		}
		if (block.mediaBlock
			&& block.mediaBlock->canHandleHorizontalScroll()
			&& ContainsPoint(block.mediaBlock->geometry(), point)) {
			return {
				.hit = { .scrollable = true, .overViewport = true },
				.identity = scrollOwnerIdentity(block, *preparedPath),
				.block = &block,
			};
		}
		preparedPath->pop_back();
	}
	return {};
}

std::optional<MarkdownArticleHorizontalScrollLookup>
MarkdownArticle::Impl::findHorizontalScrollOwner(int segmentIndex) const {
	const auto segment = FindSegment(&_segments, segmentIndex);
	if (!segment || !IsEditableSegment(*segment)) {
		return std::nullopt;
	}
	auto preparedPath = std::vector<int>();
	return findHorizontalScrollOwner(
		_blocks,
		&_content.blocks.blocks,
		*segment,
		std::nullopt,
		&preparedPath);
}

std::optional<MarkdownArticleHorizontalScrollLookup>
MarkdownArticle::Impl::findHorizontalScrollOwner(
		const std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		const SelectableSegment &segment,
		std::optional<MarkdownArticleHorizontalScrollLookup> owner,
		std::vector<int> *preparedPath) const {
	for (auto i = 0, count = int(blocks.size()); i != count; ++i) {
		const auto &block = blocks[i];
		preparedPath->push_back(i);
		const auto preparedBlock = (prepared && (i < prepared->size()))
			? &(*prepared)[i]
			: nullptr;
		auto nextOwner = owner;
		if (!block.scrollViewportRect.isEmpty()) {
			nextOwner = MarkdownArticleHorizontalScrollLookup{
				.identity = scrollOwnerIdentity(block, *preparedPath),
				.block = &block,
			};
		}
		const auto matchesCell = [&] {
			if (!segment.cell) {
				return false;
			}
			for (const auto &row : block.tableRows) {
				for (const auto &cell : row.cells) {
					if (segment.cell == &cell) {
						return true;
					}
				}
			}
			return false;
		}();
		if (segment.block == &block || matchesCell) {
			return nextOwner;
		}
		if (const auto result = findHorizontalScrollOwner(
				block.children,
				preparedBlock ? &preparedBlock->children : nullptr,
				segment,
				nextOwner,
				preparedPath)) {
			return result;
		}
		preparedPath->pop_back();
	}
	return std::nullopt;
}

LaidOutBlock *MarkdownArticle::Impl::findScrollOwnerByIdentity(
		const MarkdownArticleScrollOwnerIdentity &identity) {
	auto preparedPath = std::vector<int>();
	return findScrollOwnerByIdentity(
		_blocks,
		&_content.blocks.blocks,
		identity,
		&preparedPath);
}

LaidOutBlock *MarkdownArticle::Impl::findScrollOwnerByIdentity(
		std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		const MarkdownArticleScrollOwnerIdentity &identity,
		std::vector<int> *preparedPath) {
	for (auto i = 0, count = int(blocks.size()); i != count; ++i) {
		auto &block = blocks[i];
		preparedPath->push_back(i);
		const auto preparedBlock = (prepared && (i < prepared->size()))
			? &(*prepared)[i]
			: nullptr;
		if (!block.scrollViewportRect.isEmpty()) {
			const auto current = scrollOwnerIdentity(block, *preparedPath);
			if (current == identity) {
				return &block;
			}
		}
		if (const auto child = findScrollOwnerByIdentity(
				block.children,
				preparedBlock ? &preparedBlock->children : nullptr,
				identity,
				preparedPath)) {
			return child;
		}
		preparedPath->pop_back();
	}
	return nullptr;
}

void MarkdownArticle::Impl::captureScrollState() {
	auto preparedPath = std::vector<int>();
	captureScrollState(
		_blocks,
		&_content.blocks.blocks,
		&preparedPath);
}

void MarkdownArticle::Impl::captureScrollState(
		const std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		std::vector<int> *preparedPath) {
	for (auto i = 0, count = int(blocks.size()); i != count; ++i) {
		const auto &block = blocks[i];
		preparedPath->push_back(i);
		const auto preparedBlock = (prepared && (i < prepared->size()))
			? &(*prepared)[i]
			: nullptr;
		if (!block.scrollViewportRect.isEmpty()) {
			const auto identity = scrollOwnerIdentity(block, *preparedPath);
			if (block.horizontalScrollLeft > 0) {
				_capturedScrollLefts[identity] = block.horizontalScrollLeft;
			} else {
				_capturedScrollLefts.erase(identity);
			}
		}
		captureScrollState(
			block.children,
			preparedBlock ? &preparedBlock->children : nullptr,
			preparedPath);
		preparedPath->pop_back();
	}
}

void MarkdownArticle::Impl::restoreScrollState() {
	auto preparedPath = std::vector<int>();
	restoreScrollState(
		_blocks,
		&_content.blocks.blocks,
		&preparedPath);
}

void MarkdownArticle::Impl::restoreScrollState(
		std::vector<LaidOutBlock> &blocks,
		const std::vector<PreparedBlock> *prepared,
		std::vector<int> *preparedPath) {
	for (auto i = 0, count = int(blocks.size()); i != count; ++i) {
		auto &block = blocks[i];
		preparedPath->push_back(i);
		const auto preparedBlock = (prepared && (i < prepared->size()))
			? &(*prepared)[i]
			: nullptr;
		if (!block.scrollViewportRect.isEmpty()) {
			const auto identity = scrollOwnerIdentity(block, *preparedPath);
			const auto j = _capturedScrollLefts.find(identity);
			block.horizontalScrollLeft = (j != end(_capturedScrollLefts))
				? std::clamp(j->second, 0, block.horizontalScrollMax)
				: 0;
		}
		restoreScrollState(
			block.children,
			preparedBlock ? &preparedBlock->children : nullptr,
			preparedPath);
		preparedPath->pop_back();
	}
}

void MarkdownArticle::Impl::refreshScrolledGeometry(
		LaidOutBlock &block,
		const ActiveHorizontalScrollOwnerState *activeOwner) {
	RestoreLogicalBlockGeometry(&block);
	if (activeOwner) {
		ApplyTranslatedDescendantGeometry(&block, *activeOwner);
	}

	std::optional<ActiveHorizontalScrollOwnerState> nextOwner;
	if (!activeOwner && !block.scrollViewportRect.isEmpty()) {
		block.horizontalScrollLeft = std::clamp(
			block.horizontalScrollLeft,
			0,
			block.horizontalScrollMax);
		if (block.horizontalScrollMax > 0) {
			const auto owner = ActiveHorizontalScrollOwnerState{
				.viewport = block.scrollViewportRect,
				.shift = -block.horizontalScrollLeft,
			};
			if (ScrollOwnerMovesOwnContent(block.kind)) {
				ApplyOwnerContentGeometry(&block, owner);
			}
			if (ScrollOwnerMovesChildren(block.kind)) {
				nextOwner = owner;
			}
		}
		updateScrollbarThumb(block);
	}
	refreshScrolledGeometry(
		block.children,
		nextOwner ? &*nextOwner : activeOwner);
}

void MarkdownArticle::Impl::refreshScrolledGeometry(LaidOutBlock &block) {
	refreshScrolledGeometry(block, nullptr);
}

void MarkdownArticle::Impl::refreshScrolledGeometry(
		std::vector<LaidOutBlock> &blocks) {
	refreshScrolledGeometry(blocks, nullptr);
}

void MarkdownArticle::Impl::refreshScrolledGeometry(
		std::vector<LaidOutBlock> &blocks,
		const ActiveHorizontalScrollOwnerState *activeOwner) {
	for (auto &block : blocks) {
		refreshScrolledGeometry(block, activeOwner);
	}
}

void MarkdownArticle::Impl::updateScrollbarThumb(LaidOutBlock &block) {
	if (block.horizontalScrollMax <= 0
		|| block.scrollScrollbarTrackRect.isEmpty()) {
		block.scrollScrollbarThumbRect = QRect();
		block.tableScrollbarThumbRect = QRect();
		return;
	}
	const auto trackWidth = block.scrollScrollbarTrackRect.width();
	if (trackWidth <= 0) {
		block.scrollScrollbarThumbRect = QRect();
		block.tableScrollbarThumbRect = QRect();
		return;
	}
	const auto viewportWidth = std::max(block.scrollViewportRect.width(), 1);
	const auto contentWidth = std::max(block.scrollLogicalContentRect.width(), 1);
	auto thumbWidth = (trackWidth * viewportWidth + (contentWidth / 2))
		/ contentWidth;
	thumbWidth = std::clamp(
		thumbWidth,
		std::min(layoutStyle().table.scrollbarMinThumbWidth, trackWidth),
		trackWidth);
	const auto available = std::max(trackWidth - thumbWidth, 0);
	const auto thumbOffset = (available > 0)
		? ((block.horizontalScrollLeft * available)
			+ (block.horizontalScrollMax / 2))
			/ block.horizontalScrollMax
		: 0;
	block.scrollScrollbarThumbRect = QRect(
		block.scrollScrollbarTrackRect.x() + thumbOffset,
		block.scrollScrollbarTrackRect.y(),
		thumbWidth,
		block.scrollScrollbarTrackRect.height());
	if (block.kind == PreparedBlockKind::Table) {
		block.tableScrollbarThumbRect = block.scrollScrollbarThumbRect;
	}
}

bool MarkdownArticle::Impl::setScrollLeft(
		LaidOutBlock &block,
		const MarkdownArticleScrollOwnerIdentity &identity,
		int left) {
	left = std::clamp(left, 0, block.horizontalScrollMax);
	if (block.horizontalScrollLeft == left) {
		return false;
	}
	block.horizontalScrollLeft = left;
	if (left > 0) {
		_capturedScrollLefts[identity] = left;
	} else {
		_capturedScrollLefts.erase(identity);
	}
	refreshScrolledGeometry(block);
	RefreshScrollableSegmentRects(block, &_segments);
	if (_textRepaintRect) {
		_textRepaintRect(block.outer);
	} else if (_textRepaint) {
		_textRepaint();
	}
	return true;
}

bool MarkdownArticle::Impl::revealSegment(int segmentIndex) {
	const auto logicalRect = logicalSegmentRect(segmentIndex);
	if (logicalRect.isEmpty()) {
		return false;
	}
	const auto lookup = findHorizontalScrollOwner(segmentIndex);
	if (!lookup || !lookup->block) {
		return false;
	}
	const auto &owner = *lookup->block;
	if (owner.scrollViewportRect.isEmpty()
		|| owner.scrollLogicalContentRect.isEmpty()) {
		return false;
	}
	const auto viewportWidth = owner.scrollViewportRect.width();
	if (viewportWidth <= 0) {
		return false;
	}
	const auto toLeft = logicalRect.x()
		+ owner.horizontalScrollLeft
		- owner.scrollLogicalContentRect.x();
	const auto left = Ui::ComputeScrollTo(
		toLeft,
		toLeft + logicalRect.width(),
		0,
		owner.horizontalScrollMax,
		owner.horizontalScrollLeft,
		viewportWidth);
	if (left == owner.horizontalScrollLeft) {
		return false;
	}
	if (const auto block = findScrollOwnerByIdentity(lookup->identity)) {
		return setScrollLeft(*block, lookup->identity, left);
	}
	return false;
}

void MarkdownArticle::Impl::clickHandlerActiveChanged(
		const ClickHandlerPtr &handler,
		bool active) {
	for (const auto &entry : _mediaBlocks) {
		if (const auto &block = entry.second) {
			block->clickHandlerActiveChanged(handler, active);
		}
	}
}

void MarkdownArticle::Impl::clickHandlerPressedChanged(
		const ClickHandlerPtr &handler,
		bool pressed) {
	for (const auto &entry : _mediaBlocks) {
		if (const auto &block = entry.second) {
			block->clickHandlerPressedChanged(handler, pressed);
		}
	}
}

void MarkdownArticle::Impl::updatePressed(QPoint point) {
	if (!std::dynamic_pointer_cast<VoiceSeekClickHandler>(
			ClickHandler::getPressed())) {
		return;
	}
	for (const auto &entry : _mediaBlocks) {
		if (const auto &block = entry.second) {
			block->updatePressed(point);
		}
	}
}

MarkdownArticleHorizontalScrollHit MarkdownArticle::Impl::horizontalScrollHit(
		QPoint point) const {
	return findHorizontalScrollOwner(point).hit;
}

bool MarkdownArticle::Impl::canConsumeHorizontalScroll(
		QPoint point,
		int delta) const {
	if (const auto lookup = findHorizontalScrollOwner(point);
		lookup.block) {
		if (lookup.block->mediaBlock
			&& lookup.block->mediaBlock->canHandleHorizontalScroll()) {
			return true;
		}
		const auto left = std::clamp(
			lookup.block->horizontalScrollLeft - delta,
			0,
			lookup.block->horizontalScrollMax);
		return (left != lookup.block->horizontalScrollLeft);
	}
	return false;
}

bool MarkdownArticle::Impl::consumeHorizontalScroll(
		QPoint point,
		int delta,
		Qt::ScrollPhase phase) {
	const auto lookup = findHorizontalScrollOwner(point);
	if (!lookup.block) {
		return false;
	}
	if (const auto &media = lookup.block->mediaBlock) {
		if (media->canHandleHorizontalScroll()) {
			return media->handleHorizontalScroll(delta, phase);
		}
	}
	if (const auto block = findScrollOwnerByIdentity(lookup.identity)) {
		return setScrollLeft(
			*block,
			lookup.identity,
			block->horizontalScrollLeft - delta);
	}
	return false;
}

bool MarkdownArticle::Impl::beginHorizontalScroll(
		QPoint point,
		bool fromTouch) {
	const auto lookup = findHorizontalScrollOwner(point);
	if (!lookup.block) {
		return false;
	}
	if (lookup.block->scrollViewportRect.isEmpty()) {
		return false;
	}
	if (fromTouch) {
		if (!lookup.hit.overViewport) {
			return false;
		}
		_activeHorizontalScrollDrag = ActiveHorizontalScrollDrag{
			.owner = lookup.identity,
			.pressPoint = point,
			.startScrollLeft = lookup.block->horizontalScrollLeft,
			.fromTouch = true,
		};
		return true;
	}
	if (!lookup.hit.overScrollbar) {
		return false;
	}
	const auto &thumb = lookup.block->scrollScrollbarThumbRect;
	_activeHorizontalScrollDrag = ActiveHorizontalScrollDrag{
		.owner = lookup.identity,
		.pressPoint = point,
		.startScrollLeft = lookup.block->horizontalScrollLeft,
		.thumbGrabOffset = lookup.hit.overScrollbarThumb
			? (point.x() - thumb.x())
			: (thumb.width() / 2),
	};
	if (!lookup.hit.overScrollbarThumb) {
		updateHorizontalScroll(point);
	}
	return true;
}

bool MarkdownArticle::Impl::updateHorizontalScroll(QPoint point) {
	if (!_activeHorizontalScrollDrag) {
		return false;
	}
	const auto drag = *_activeHorizontalScrollDrag;
	const auto block = findScrollOwnerByIdentity(drag.owner);
	if (!block) {
		return false;
	}
	if (drag.fromTouch) {
		return setScrollLeft(
			*block,
			drag.owner,
			drag.startScrollLeft - (point.x() - drag.pressPoint.x()));
	}
	if (block->scrollScrollbarTrackRect.isEmpty()) {
		return false;
	}
	const auto available = std::max(
		block->scrollScrollbarTrackRect.width()
			- block->scrollScrollbarThumbRect.width(),
		0);
	auto thumbLeft = point.x() - drag.thumbGrabOffset;
	thumbLeft = std::clamp(
		thumbLeft,
		block->scrollScrollbarTrackRect.x(),
		block->scrollScrollbarTrackRect.x() + available);
	const auto left = (available > 0)
		? (((thumbLeft - block->scrollScrollbarTrackRect.x())
			* block->horizontalScrollMax)
			+ (available / 2))
		/ available
		: 0;
	return setScrollLeft(*block, drag.owner, left);
}

void MarkdownArticle::Impl::endHorizontalScroll() {
	_activeHorizontalScrollDrag.reset();
}

// The laid out width is passed to these relayout helpers through the _width
// and _relayoutWidth fields, assigned by the callers right before the call,
// instead of a parameter, because GCC 15 IPA-CP with LTO wrongly
// constant-folded such a parameter to 1 (the lower bound of the
// std::max(width, 1) clamps in the callers), collapsing rich message bubbles
// to the minimum width in release Linux builds.
void MarkdownArticle::Impl::finalizeRelayout(int heightBottom) {
	const auto &page = layoutStyle().pagePadding;
	++_layoutGeneration;
	restoreScrollState();
	refreshScrolledGeometry(_blocks);
	_laidOutWidth = std::min(
		_width,
		std::max(
			ArticleContentMaxRight(_blocks, layoutStyle(), contentRtl()) + page.right(),
			page.left() + page.right() + 1));
	_horizontalOverflow = ArticleHorizontalOverflow(_blocks);
	pruneTaskMarkerRuntimes();
	prunePlaceholderRuntimes();
	pruneButtonRowRuntimes();
	_relatedArticleImages.clear();
	StoreRelatedArticleImageStates(
		_blocks,
		&_relatedArticleImages);
	_height = heightBottom + page.bottom();
	clearPendingHighlightBlockPointers();
	_anchors.clear();
	_segments.clear();
	_visibleSegmentSpan = {};
	_segmentTops.clear();
	_segmentBottoms.clear();
	registerPendingHighlightBlocks(_blocks);
	CollectAnchors(_blocks, &_anchors);
	CollectSelectableSegments(&_blocks, &_segments);
	RefreshScrollableSegmentRects(_blocks, &_segments);
	rebuildVisibleSegmentLookup();
	_nextFormattedDateUpdate = CountBlocksFormattedDateUpdate(_blocks);
	refreshMediaBlockBubbleRounding();
	_searchSourcesChanges.fire({});
}

int MarkdownArticle::Impl::inlineButtonWidthCap() const {
	const auto &st = layoutStyle();
	const auto &page = st.pagePadding;
	const auto inner = std::max(
		_relayoutWidth - page.left() - page.right(),
		1);
	const auto column = std::max(
		inner - st.textPadding.left() - st.textPadding.right(),
		1);
	return std::min(column, st.inlineButton.maxWidth);
}

void MarkdownArticle::Impl::publishInlineButtonWidthCap() {
	const auto cap = inlineButtonWidthCap();
	if (_inlineButtonPaintState->widthCap == cap) {
		return;
	}
	_inlineButtonPaintState->widthCap = cap;
}

void MarkdownArticle::Impl::relayout(int width) {
	width = std::max(width, 1);
	_relayoutWidth = width;
	if (_width == width) {
		return;
	}
	StoreRelatedArticleImageStates(
		_blocks,
		&_relatedArticleImages);
	invalidateGeometry();
	RebuildCachedTextLeafs(
		_content.blocks.blocks,
		&_blocks,
		layoutStyle(),
		&_cachedTextLeafs,
		contentRtl());
	retainBlocks();
	_missingMediaBlocks = 0;
	publishInlineButtonWidthCap();

	const auto &st = layoutStyle();
	const auto &page = st.pagePadding;
	const auto innerWidth = std::max(width - page.left() - page.right(), 1);
	auto context = LayoutContext{
		.articleLeft = page.left(),
		.articleWidth = innerWidth,
		.mediaPixelScale = _mediaPixelScale,
		.useArticleBands = true,
		.editMode = _content.editMode,
		.rtl = contentRtl(),
		.syntaxHighlightTracker = this,
		.cachedTextLeafs = &_cachedTextLeafs,
		.repaint = _textRepaint,
		.repaintRect = _textRepaintRect,
		.spoilerLinkFilter = _textSpoilerLinkFilter,
		.inlineButtonPaintState = _inlineButtonPaintState,
	};
	context.skipBlock = _skipBlock;
	if (_editableMaxLineWidthOverrideLeaf
		&& (_editableMaxLineWidthOverride > 0)) {
		context.editableMaxLineWidthOverride
			= std::make_shared<EditableMaxLineWidthOverride>(
				EditableMaxLineWidthOverride{
					.leaf = *_editableMaxLineWidthOverrideLeaf,
					.width = _editableMaxLineWidthOverride,
				});
	}
	if (_editableTextEmptyOverrideLeaf) {
		context.editableTextEmptyOverride
			= std::make_shared<EditableTextEmptyOverride>(
				EditableTextEmptyOverride{
					.leaf = *_editableTextEmptyOverrideLeaf,
					.empty = _editableTextEmptyOverride,
				});
	}
	if (_editableHeightOverrideIndex >= 0 && _editableHeightOverride > 0) {
		context.editableHeightOverride
			= std::make_shared<EditableHeightOverride>(
				EditableHeightOverride{
					.editableIndex = _editableHeightOverrideIndex,
					.height = _editableHeightOverride,
				});
	}
	context.mediaBlockFactory = [=](const PreparedBlock &prepared) {
		auto block = getOrCreateMediaBlock(prepared);
		if (!block
			&& _content.mediaRuntime
			&& ExpectsMediaBlock(prepared)) {
			++_missingMediaBlocks;
		}
		return block;
	};
	context.placeholderRuntimeFactory = [=](PreparedPlaceholderBlockId id) {
		return getOrCreatePlaceholderRuntime(id);
	};
	context.buttonRowRuntimeFactory = [=](PreparedMediaBlockId id) {
		return getOrCreateButtonRowRuntime(id);
	};
	context.taskMarkerRippleRuntimeFactory
		= [=](const PreparedEditListItemSource &source) {
			return getOrCreateTaskMarkerRippleRuntime(source);
		};
	const auto y = LayoutBlocks(
		_content.blocks.blocks,
		&_content.formulas,
		&_formulaRenders,
		_renderer.get(),
		_inlineFormulaObjects.get(),
		_content.mediaRuntime,
		&_blocks,
		st,
		page.left(),
		page.top(),
		innerWidth,
		context);
	RestoreRelatedArticleImageStates(
		&_blocks,
		_relatedArticleImages);
	_width = width;
	finalizeRelayout(y);
}

void MarkdownArticle::Impl::relayoutRetained(int width) {
	width = std::max(width, 1);
	_relayoutWidth = width;
	if (_width == width) {
		return;
	} else if (_blocks.empty()) {
		relayout(width);
		return;
	}
	captureScrollState();
	publishInlineButtonWidthCap();

	const auto &st = layoutStyle();
	const auto &page = st.pagePadding;
	const auto innerWidth = std::max(width - page.left() - page.right(), 1);
	auto context = LayoutContext{
		.articleLeft = page.left(),
		.articleWidth = innerWidth,
		.mediaPixelScale = _mediaPixelScale,
		.useArticleBands = true,
		.editMode = _content.editMode,
		.rtl = contentRtl(),
		.syntaxHighlightTracker = this,
		.cachedTextLeafs = &_cachedTextLeafs,
		.repaint = _textRepaint,
		.repaintRect = _textRepaintRect,
		.spoilerLinkFilter = _textSpoilerLinkFilter,
		.inlineButtonPaintState = _inlineButtonPaintState,
	};
	context.skipBlock = _skipBlock;
	if (_editableMaxLineWidthOverrideLeaf
		&& (_editableMaxLineWidthOverride > 0)) {
		context.editableMaxLineWidthOverride
			= std::make_shared<EditableMaxLineWidthOverride>(
				EditableMaxLineWidthOverride{
					.leaf = *_editableMaxLineWidthOverrideLeaf,
					.width = _editableMaxLineWidthOverride,
				});
	}
	if (_editableTextEmptyOverrideLeaf) {
		context.editableTextEmptyOverride
			= std::make_shared<EditableTextEmptyOverride>(
				EditableTextEmptyOverride{
					.leaf = *_editableTextEmptyOverrideLeaf,
					.empty = _editableTextEmptyOverride,
				});
	}
	if (_editableHeightOverrideIndex >= 0 && _editableHeightOverride > 0) {
		context.editableHeightOverride
			= std::make_shared<EditableHeightOverride>(
				EditableHeightOverride{
					.editableIndex = _editableHeightOverrideIndex,
					.height = _editableHeightOverride,
				});
	}
	context.mediaBlockFactory = [=](const PreparedBlock &prepared) {
		return getOrCreateMediaBlock(prepared);
	};
	context.placeholderRuntimeFactory = [=](PreparedPlaceholderBlockId id) {
		return getOrCreatePlaceholderRuntime(id);
	};
	context.buttonRowRuntimeFactory = [=](PreparedMediaBlockId id) {
		return getOrCreateButtonRowRuntime(id);
	};
	context.taskMarkerRippleRuntimeFactory
		= [=](const PreparedEditListItemSource &source) {
			return getOrCreateTaskMarkerRippleRuntime(source);
		};
	const auto y = RecountLaidOutBlocks(
		_content.blocks.blocks,
		_content.formulas,
		&_blocks,
		st,
		page.left(),
		page.top(),
		innerWidth,
		context);
	if (!y) {
		relayout(width);
		return;
	}
	_width = width;
	finalizeRelayout(*y);
}

MarkdownArticle::MarkdownArticle(
	const style::Markdown &st,
	std::shared_ptr<MathRenderer> renderer)
: _impl(std::make_unique<Impl>(st, std::move(renderer))) {
}

MarkdownArticle::~MarkdownArticle() = default;
MarkdownArticle::MarkdownArticle(MarkdownArticle &&) noexcept = default;
MarkdownArticle &MarkdownArticle::operator=(MarkdownArticle &&) noexcept = default;

void MarkdownArticle::setRenderer(std::shared_ptr<MathRenderer> renderer) {
	_impl->setRenderer(std::move(renderer));
}

bool MarkdownArticle::setStyle(const style::Markdown &st) {
	return _impl->setStyle(st);
}

void MarkdownArticle::setMediaBlockHost(MediaBlockHost *host) {
	_impl->setMediaBlockHost(host);
}

void MarkdownArticle::setMediaPixelScale(double scale) {
	_impl->setMediaPixelScale(scale);
}

void MarkdownArticle::setTextRepaintCallbacks(
		Fn<void()> repaint,
		Fn<void(QRect)> repaintRect,
		Fn<bool(const ClickContext&)> spoilerLinkFilter) {
	_impl->setTextRepaintCallbacks(
		std::move(repaint),
		std::move(repaintRect),
		std::move(spoilerLinkFilter));
}

void MarkdownArticle::setContent(MarkdownArticleContent content) {
	_impl->setContent(std::move(content));
}

void MarkdownArticle::setSearchMatches(
		std::vector<MarkdownArticleSearchMatch> matches,
		int current) {
	_impl->setSearchMatches(std::move(matches), current);
}

auto MarkdownArticle::searchSources() const
-> std::vector<MarkdownArticleSearchSource> {
	return _impl->searchSources();
}

rpl::producer<> MarkdownArticle::searchSourcesChanges() const {
	return _impl->searchSourcesChanges();
}

void MarkdownArticle::updatePreparedLeaf(
		const PreparedEditLeafSource &source,
		const MarkdownArticleContent &prepared) {
	_impl->updatePreparedLeaf(source, prepared);
}

void MarkdownArticle::setEditableMaxLineWidthOverride(
		const PreparedEditLeafSource &source,
		int width) {
	_impl->setEditableMaxLineWidthOverride(source, width);
}

void MarkdownArticle::setEditableTextEmptyOverride(
		const PreparedEditLeafSource &source,
		bool empty) {
	_impl->setEditableTextEmptyOverride(source, empty);
}

void MarkdownArticle::setEditableHeightOverride(
		int editableIndex,
		int height) {
	_impl->setEditableHeightOverride(editableIndex, height);
}

void MarkdownArticle::setEditableHeightOverrideForSegment(
		int segmentIndex,
		int height) {
	_impl->setEditableHeightOverrideForSegment(segmentIndex, height);
}

void MarkdownArticle::clearEditableMaxLineWidthOverride() {
	_impl->clearEditableMaxLineWidthOverride();
}

void MarkdownArticle::clearEditableTextEmptyOverride() {
	_impl->clearEditableTextEmptyOverride();
}

void MarkdownArticle::clearEditableHeightOverride() {
	_impl->clearEditableHeightOverride();
}

void MarkdownArticle::setTextLeafHeightOverride(
		int textLeafIndex,
		int height) {
	_impl->setTextLeafHeightOverride(textLeafIndex, height);
}

void MarkdownArticle::clearTextLeafHeightOverride() {
	_impl->clearTextLeafHeightOverride();
}

void MarkdownArticle::invalidateLayout() {
	_impl->invalidateLayout();
}

int MarkdownArticle::maxWidth() const {
	return const_cast<Impl*>(_impl.get())->maxWidth();
}

int MarkdownArticle::lastLayoutWidth() const {
	return _impl->lastLayoutWidth();
}

int MarkdownArticle::contentDemandedWidth() const {
	return _impl->contentDemandedWidth();
}

bool MarkdownArticle::hasMissingMediaBlocks() const {
	return _impl->hasMissingMediaBlocks();
}

int MarkdownArticle::resizeGetHeight(int width) {
	return _impl->resizeGetHeight(width);
}

auto MarkdownArticle::countRevealLinesGeometry(int width)
-> std::vector<MarkdownArticleRevealLine> {
	return _impl->countRevealLinesGeometry(width);
}

void MarkdownArticle::setVisibleTopBottom(int visibleTop, int visibleBottom) {
	_impl->setVisibleTopBottom(visibleTop, visibleBottom);
}

void MarkdownArticle::paint(
		QPainter &p,
		const MarkdownArticlePaintContext &context) const {
	_impl->paint(p, context);
}

MarkdownArticleHitTestResult MarkdownArticle::hitTest(
		QPoint point,
		Ui::Text::StateRequest::Flags flags) const {
	return _impl->hitTest(point, flags);
}

PreparedEditHit MarkdownArticle::editHitTest(QPoint point) const {
	return _impl->editHitTest(point);
}

MarkdownArticleDropLocation MarkdownArticle::editDropTarget(
		QPoint point) const {
	return _impl->editDropTarget(point);
}

MarkdownArticleDropLocation MarkdownArticle::editBlockDropTarget(
		QPoint point) const {
	return _impl->editBlockDropTarget(point);
}

MarkdownArticleDropLocation MarkdownArticle::editStructuralDropTarget(
		QPoint point,
		const PreparedEditSelection &selection) const {
	return _impl->editStructuralDropTarget(point, selection);
}

MarkdownArticleEditControlHit MarkdownArticle::editControlHitTest(
		QPoint point) const {
	return _impl->editControlHitTest(point);
}

MarkdownArticleButtonRowButtonHit MarkdownArticle::buttonRowButtonHitTest(
		QPoint point) const {
	return _impl->buttonRowButtonHitTest(point);
}

void MarkdownArticle::addTaskMarkerRipple(
		const PreparedEditListItemSource &source,
		QPoint point) {
	_impl->addTaskMarkerRipple(source, point);
}

void MarkdownArticle::clickHandlerActiveChanged(
		const ClickHandlerPtr &handler,
		bool active) {
	_impl->clickHandlerActiveChanged(handler, active);
}

void MarkdownArticle::clickHandlerPressedChanged(
		const ClickHandlerPtr &handler,
		bool pressed) {
	_impl->clickHandlerPressedChanged(handler, pressed);
}

void MarkdownArticle::updatePressed(QPoint point) {
	_impl->updatePressed(point);
}

MarkdownArticleHorizontalScrollHit MarkdownArticle::horizontalScrollHit(
		QPoint point) const {
	return _impl->horizontalScrollHit(point);
}

bool MarkdownArticle::canConsumeHorizontalScroll(
		QPoint point,
		int delta) const {
	return _impl->canConsumeHorizontalScroll(point, delta);
}

bool MarkdownArticle::consumeHorizontalScroll(
		QPoint point,
		int delta,
		Qt::ScrollPhase phase) {
	return _impl->consumeHorizontalScroll(point, delta, phase);
}

bool MarkdownArticle::beginHorizontalScroll(QPoint point, bool fromTouch) {
	return _impl->beginHorizontalScroll(point, fromTouch);
}

bool MarkdownArticle::updateHorizontalScroll(QPoint point) {
	return _impl->updateHorizontalScroll(point);
}

void MarkdownArticle::endHorizontalScroll() {
	_impl->endHorizontalScroll();
}

int MarkdownArticle::anchorTop(const QString &anchorId) const {
	return _impl->anchorTop(anchorId);
}

auto MarkdownArticle::scrollAnchorForTop(int top) const
-> std::optional<MarkdownArticleScrollAnchor> {
	return _impl->scrollAnchorForTop(top);
}

int MarkdownArticle::scrollTopForAnchor(
		const MarkdownArticleScrollAnchor &anchor) const {
	return _impl->scrollTopForAnchor(anchor);
}

MarkdownArticleAnchorExpansion MarkdownArticle::expandDetailsToAnchor(
		const QString &anchorId) {
	return _impl->expandDetailsToAnchor(anchorId);
}

MarkdownArticleAnchorExpansion MarkdownArticle::expandDetailsBlock(
		const QString &anchorId) {
	return _impl->expandDetailsBlock(anchorId);
}

bool MarkdownArticle::toggleDetails(const QString &anchorId) {
	return _impl->toggleDetails(anchorId);
}

bool MarkdownArticle::toggleBlockquote(const QString &toggleId) {
	return _impl->toggleBlockquote(toggleId);
}

bool MarkdownArticle::segmentIsText(int index) const {
	return _impl->segmentIsText(index);
}

bool MarkdownArticle::segmentIsDisplayMath(int index) const {
	return _impl->segmentIsDisplayMath(index);
}

bool MarkdownArticle::segmentIsEditable(int index) const {
	return _impl->segmentIsEditable(index);
}

int MarkdownArticle::segmentLength(int index) const {
	return _impl->segmentLength(index);
}

int MarkdownArticle::firstTextSegmentIndex() const {
	return _impl->firstTextSegmentIndex();
}

int MarkdownArticle::firstEditableSegmentIndex() const {
	return _impl->firstEditableSegmentIndex();
}

int MarkdownArticle::textLeafIndexForSegment(int segmentIndex) const {
	return _impl->textLeafIndexForSegment(segmentIndex);
}

int MarkdownArticle::segmentIndexForTextLeafIndex(int textLeafIndex) const {
	return _impl->segmentIndexForTextLeafIndex(textLeafIndex);
}

int MarkdownArticle::editableIndexForSegment(int segmentIndex) const {
	return _impl->editableIndexForSegment(segmentIndex);
}

int MarkdownArticle::segmentIndexForEditableIndex(int editableIndex) const {
	return _impl->segmentIndexForEditableIndex(editableIndex);
}

std::optional<PreparedEditLeafSource> MarkdownArticle::editableLeafForSegment(
		int segmentIndex) const {
	return _impl->editableLeafForSegment(segmentIndex);
}

int MarkdownArticle::segmentIndexForEditableLeaf(
		const PreparedEditLeafSource &source) const {
	return _impl->segmentIndexForEditableLeaf(source);
}

void MarkdownArticle::appendDisplayRangesForLeafText(
		const PreparedEditLeafSource &source,
		std::span<const MarkdownArticleTextRange> ranges,
		not_null<std::vector<MarkdownArticleSearchMatch>*> result) const {
	const auto segmentIndex = _impl->segmentIndexForEditableLeaf(source);
	const auto leaf = _impl->quoteLeaf(source, segmentIndex);
	AppendDisplayRangesForLeafText(leaf, source, ranges, result);
}

std::optional<MarkdownArticleLeafPoint> MarkdownArticle::leafPointForDisplay(
		int segmentIndex,
		int offset,
		MarkdownArticleTextEdge edge) const {
	const auto source = _impl->editableLeafForSegment(segmentIndex);
	if (!source) {
		return std::nullopt;
	}
	const auto leaf = _impl->quoteLeaf(*source, segmentIndex);
	return IsQuotableNativeContent(*leaf.content)
		? LeafPointForDisplay(leaf, *source, offset, edge)
		: std::nullopt;
}

int MarkdownArticle::groupedCaptionSegment(int segmentIndex) const {
	return _impl->groupedCaptionSegment(segmentIndex);
}

QRect MarkdownArticle::displayRangesRect(
		const std::vector<MarkdownArticleSearchMatch> &ranges) const {
	return _impl->displayRangesRect(ranges);
}

QRect MarkdownArticle::textSegmentRect(int segmentIndex) const {
	return _impl->textSegmentRect(segmentIndex);
}

QRect MarkdownArticle::logicalSegmentRect(int segmentIndex) const {
	return _impl->logicalSegmentRect(segmentIndex);
}

QRect MarkdownArticle::segmentRect(int segmentIndex) const {
	return _impl->segmentRect(segmentIndex);
}

std::vector<MarkdownArticleMediaGeometry>
MarkdownArticle::mediaBlockGeometries() const {
	return _impl->mediaBlockGeometries();
}

std::vector<QRect> MarkdownArticle::buttonRowControlRects() const {
	return _impl->buttonRowControlRects();
}

std::vector<QRect> MarkdownArticle::unsupportedNoticeRects() const {
	return _impl->unsupportedNoticeRects();
}

bool MarkdownArticle::hasUnsupportedNotices() const {
	return _impl->hasUnsupportedNotices();
}

void MarkdownArticle::setBubbleEdges(MarkdownArticleBubbleEdges edges) {
	_impl->setBubbleEdges(edges);
}

MarkdownArticleBubbleEdges MarkdownArticle::bubbleEdges() const {
	return _impl->bubbleEdges();
}

MarkdownArticleEdgeBlocks MarkdownArticle::edgeBlocks() const {
	return _impl->edgeBlocks();
}

bool MarkdownArticle::updateSkipBlock(int width, int height) {
	return _impl->updateSkipBlock(width, height);
}

bool MarkdownArticle::removeSkipBlock() {
	return _impl->removeSkipBlock();
}

bool MarkdownArticle::hasSkipBlock() const {
	return _impl->hasSkipBlock();
}

void MarkdownArticle::setGroupedActiveIndex(
		const PreparedEditBlockSource &source,
		int index) {
	_impl->setGroupedActiveIndex(source, index);
}

QRect MarkdownArticle::displayMathEditRect(int segmentIndex) const {
	return _impl->displayMathEditRect(segmentIndex);
}

QRect MarkdownArticle::displayMathBlockRect(int segmentIndex) const {
	return _impl->displayMathBlockRect(segmentIndex);
}

int MarkdownArticle::pullquoteAvailableTextWidthForEditableLeaf(
		const PreparedEditLeafSource &source) const {
	return _impl->pullquoteAvailableTextWidthForEditableLeaf(source);
}

bool MarkdownArticle::revealSegment(int segmentIndex) {
	return _impl->revealSegment(segmentIndex);
}

MarkdownArticleTextLeafStyle MarkdownArticle::textLeafStyleForSegment(
		int segmentIndex) const {
	return _impl->textLeafStyleForSegment(segmentIndex);
}

MarkdownArticleTextLeafStyle MarkdownArticle::editableStyleForSegment(
		int segmentIndex) const {
	return _impl->editableStyleForSegment(segmentIndex);
}

int MarkdownArticle::selectionOffsetFromHit(
		const MarkdownArticleHitTestResult &result,
		TextSelectType selectionType) const {
	return _impl->selectionOffsetFromHit(result, selectionType);
}

TextSelection MarkdownArticle::adjustSelection(
		int segmentIndex,
		TextSelection selection,
		TextSelectType selectionType) const {
	return _impl->adjustSelection(segmentIndex, selection, selectionType);
}

bool MarkdownArticle::selectionContains(
		MarkdownArticleSelection selection,
		const MarkdownArticleSelectionEndpoints *endpoints,
		const MarkdownArticleHitTestResult &result) const {
	return _impl->selectionContains(selection, endpoints, result);
}

TextForMimeData MarkdownArticle::textForContext(
		const MarkdownArticleHitTestResult &result) const {
	return _impl->textForContext(result);
}

TextForMimeData MarkdownArticle::textForSelection(
		MarkdownArticleSelection selection,
		const MarkdownArticleSelectionEndpoints *endpoints,
		const PreparedEditSelection *structuralSelection) const {
	return _impl->textForSelection(
		selection,
		endpoints,
		structuralSelection);
}

TextForMimeData MarkdownArticle::textForAll() const {
	return _impl->textForAll();
}

std::vector<RichPage::Block> MarkdownArticle::richPageSliceForSelection(
		MarkdownArticleSelection selection) const {
	return _impl->richPageSliceForSelection(selection);
}

bool MarkdownArticle::richPageRtl() const {
	return _impl->richPageRtl();
}

bool MarkdownArticle::highlightProcessDone(
		Spellchecker::HighlightProcessId processId) {
	return _impl->highlightProcessDone(processId);
}

TimeId MarkdownArticle::nextFormattedDateUpdate() const {
	return _impl->nextFormattedDateUpdate();
}

void MarkdownArticle::refreshFormattedDates(TimeId now) {
	_impl->refreshFormattedDates(now);
}

void MarkdownArticle::invalidatePaletteCache() {
	_impl->invalidatePaletteCache();
}

void MarkdownArticle::invalidateRasterCache() {
	_impl->invalidateRasterCache();
}

bool MarkdownArticle::hasHeavyPart() const {
	return _impl && _impl->hasHeavyPart();
}

void MarkdownArticle::unloadHeavyPart() {
	_impl->unloadHeavyPart();
}

void MarkdownArticle::hideSpoilers() {
	_impl->hideSpoilers();
}

MediaBlockHost *MarkdownArticle::mediaBlockHost() const {
	return _impl->mediaBlockHost();
}

void MarkdownArticle::setPlaceholderLoading(PreparedPlaceholderBlockId id) {
	_impl->setPlaceholderLoading(id);
}

void MarkdownArticle::clearPlaceholderLoading(PreparedPlaceholderBlockId id) {
	_impl->clearPlaceholderLoading(id);
}

void MarkdownArticle::clearAllPlaceholderLoading() {
	_impl->clearAllPlaceholderLoading();
}

void MarkdownArticle::addPlaceholderRipple(
		PreparedPlaceholderBlockId id,
		QPoint point) {
	_impl->addPlaceholderRipple(id, point);
}

void MarkdownArticle::stopPlaceholderRipple(PreparedPlaceholderBlockId id) {
	_impl->stopPlaceholderRipple(id);
}

void MarkdownArticle::addButtonRowRipple(
		PreparedMediaBlockId id,
		int index,
		QPoint point) {
	_impl->addButtonRowRipple(id, index, point);
}

void MarkdownArticle::stopButtonRowRipple(PreparedMediaBlockId id) {
	_impl->stopButtonRowRipple(id);
}

void MarkdownArticle::addInlineButtonRipple(QPoint point) {
	_impl->addInlineButtonRipple(point);
}

void MarkdownArticle::stopInlineButtonRipple() {
	_impl->stopInlineButtonRipple();
}

void MarkdownArticle::clearBeforeDestroy() {
    base::take(_impl);
}

} // namespace Iv::Markdown

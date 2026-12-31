/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_inner_widget_internal.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/ui_integration.h"
#include "data/components/sponsored_messages.h"
#include "data/data_changes.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_filters.h"
#include "data/data_community.h"
#include "data/data_document.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_stories.h"
#include "data/data_user.h"
#include "dialogs/dialogs_community_requestable_list.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_list_views.h"
#include "dialogs/dialogs_quick_action.h"
#include "dialogs/dialogs_search_tags.h"
#include "dialogs/dialogs_selection.h"
#include "dialogs/dialogs_three_state_icon.h"
#include "dialogs/dialogs_widget.h"
#include "dialogs/ui/chat_search_in.h"
#include "dialogs/ui/dialogs_layout.h"
#include "dialogs/ui/dialogs_message_view.h"
#include "dialogs/ui/dialogs_pill.h"
#include "dialogs/ui/dialogs_video_userpic.h"
#include "extras/extras_settings.h"
#include "extras/features/window_material/window_material.h"
#include "extras/ui/extras_userpic.h"
#include "extras/utils/telegram_helpers.h"
#include "history/history_item.h"
#include "history/view/history_view_subsection_tabs.h"
#include "lang/lang_keys.h"
#include "lottie/lottie_icon.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_color_indices.h"
#include "styles/style_dialogs.h"
#include "styles/style_extras_icons.h"
#include "styles/style_extras_styles.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"
#include "ui/dynamic_thumbnails.h"
#include "ui/effects/ripple_animation.h"
#include "ui/effects/skeleton_rows.h"
#include "ui/effects/thanos_effect_session.h"
#include "ui/painter.h"
#include "ui/rect.h"
#include "ui/text/text_options.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "ui/widgets/scroll_area.h"
#include "window/window_session_controller.h"

namespace Dialogs {
namespace {

// 两种选中状态分别画到离屏再逐像素插值，透明底色下也是线性过渡。
void PaintActiveFade(
		QPainter &p,
		QSize size,
		float64 active,
		Fn<void(QPainter&, bool)> paint) {
	const auto ratio = style::DevicePixelRatio();
	const auto layer = [&](bool state) {
		auto result = QImage(
			size * ratio,
			QImage::Format_ARGB32_Premultiplied);
		result.setDevicePixelRatio(ratio);
		result.fill(Qt::transparent);
		{
			auto q = QPainter(&result);
			paint(q, state);
		}
		return result;
	};
	auto frame = layer(false);
	{
		auto q = QPainter(&frame);
		// Source 模式带不透明度 o 时结果为 o * 本层 + (1 - o) * 底。
		q.setCompositionMode(QPainter::CompositionMode_Source);
		q.setOpacity(active);
		q.drawImage(0, 0, layer(true));
	}
	p.drawImage(0, 0, frame);
}

} // namespace

void InnerWidget::paintEvent(QPaintEvent *e) {
#ifdef _DEBUG
	if (isVisible() && _controller->isPrimary()
		&& !_savedSublists && !_openedFolder && !_openedForum && !_openedCommunity) {
		if (!property("firstPaintFilter").isValid()) {
			setProperty("firstPaintFilter", qlonglong(_filterId));
			setProperty("firstPaintRows", _shownList->size());
			setProperty("firstPaintWaiting", waitingForChatsFilter());
		}
		setProperty("paintedFilter", qlonglong(_filterId));
		setProperty("paintedRows", _shownList->size());
		if (!_filterId && !_shownList->empty()
			&& ExtrasSettings::getInstance().hideAllChatsFolder()
			&& session().data().chatsFilters().defaultId() != 0) {
			setProperty("hiddenAllPaints", property("hiddenAllPaints").toInt() + 1);
		}
	}
#endif
	auto p = QPainter(this);

	if (!_savedSublists && _controller->contentOverlapped(this, e)) {
		return;
	}
	const auto activeEntry = _controller->activeChatEntryCurrent();
	const auto videoPaused = _controller->isGifPausedAtLeastFor(
		Window::GifPauseReason::Any);
	auto fullWidth = width();
	const auto r = e->rect();
	auto dialogsClip = r;
	const auto ms = crl::now();
	const auto windowMaterial = ExtrasFeatures::WindowMaterial::isActive(this);
	const auto childListShown = _childListShown.current();
	auto context = Ui::PaintContext{
		.st = _st,
		.topicJumpCache = _topicJumpCache.get(),
		.folder = _openedFolder,
		.forum = _openedForum,
		.community = communityModeShown() ? _openedCommunity : nullptr,
		.currentBg = currentBg(),
		.filter = _filterId,
		.now = ms,
		.width = fullWidth,
		.paused = videoPaused,
		.narrow = (fullWidth < st::columnMinimalWidthLeft / 2),
		.insideCommunity = communityModeShown(),
		.windowMaterial = windowMaterial,
	};
	const auto fillGuard = gsl::finally([&] {
		// We translate painter down, but it'll be cropped below rect.
		p.fillRect(rect(), context.currentBg);
	});
	const auto paintRowState = [&](
			QPainter &p,
			not_null<Row*> row,
			bool selected,
			bool active) {
		const auto &key = row->key();
		const auto history = key.history();
		const auto forum = history && history->peer->displayAsForum();
		const auto monoforum = history && history->amMonoforumAdmin();
		if ((forum || monoforum) && !_topicJumpCache) {
			_topicJumpCache = std::make_unique<Ui::TopicJumpCache>();
		}
		const auto expanding = (forum || monoforum)
			&& (history->peer->id == childListShown.peerId);
		context.rightButton = maybeCacheRightButton(row);
		if (history) {
			if (_activeQuickAction
				&& (_activeQuickAction->data.msgBareId
					== history->peer->id.value)) {
				context.quickActionContext = _activeQuickAction.get();
			} else if (!_inactiveQuickActions.empty()) {
				auto it = _inactiveQuickActions.begin();
				while (it != _inactiveQuickActions.end()) {
					const auto raw = it->get();
					if (raw->finishedAt
						&& (ms - raw->finishedAt
							> st::defaultRippleAnimation.hideDuration)) {
						it = _inactiveQuickActions.erase(it);
					} else {
						if (raw->data.msgBareId == history->peer->id.value) {
							context.quickActionContext = raw;
						}
						++it;
					}
				}
			}
		}

		context.st = (forum || monoforum) ? &st::forumDialogRow : _st.get();

		const auto videoUserpic = validateVideoUserpic(row);
		const auto cacheRatio = style::DevicePixelRatio();
		const auto cacheKey = details::RowsCacheKey(row->entry());
		const auto cacheSize = QSize(fullWidth, row->height()) * cacheRatio;
		const auto cacheSelected = _menuRow.key
			? (row->key() == _menuRow.key)
			: _chatPreviewRow.key
			? (row->key() == _chatPreviewRow.key)
			: selected;
		const auto cacheAllowed = _rowsScrollCache.scrolling()
			&& !ExtrasFeatures::WindowMaterial::isActive(this)
			&& (!videoUserpic || !context.narrow)
			&& !active
			&& !cacheSelected
			&& !context.quickActionContext
			&& !context.rightButton
			&& !expanding
			&& !childListShown.shown
			&& (fullWidth > 0);
		if (cacheAllowed && _rowsScrollCache.hasFresh(cacheKey, cacheSize)) {
			context.topicsExpanded = 0.;
			context.active = false;
			context.selected = false;
			context.topicJumpSelected = false;
			context.chatsFilterTags = nullptr;
			_rowsScrollCache.paintRow(
				p,
				cacheKey,
				cacheSize,
				cacheRatio,
				[](QImage &) {});
			paintCachedRowOverlays(p, row, cacheKey, context);
			return;
		}

		auto chatsFilterTags = std::vector<QImage*>();
		if (context.narrow) {
			context.chatsFilterTags = nullptr;
		} else if (row->entry()->hasChatsFilterTags(context.filter)) {
			const auto a = active;
			context.st = (forum || monoforum)
				? &st::taggedForumDialogRow
				: &st::taggedDialogRow;
			auto availableWidth = context.width
				- context.st->padding.right()
				- st::dialogsUnreadPadding
				- context.st->nameLeft;
			auto more = uint8(0);
			const auto &list = session().data().chatsFilters().list();
			for (const auto &filter : list) {
				if (!row->entry()->inChatList(filter.id())
					|| (filter.id() == context.filter)) {
					continue;
				}
				if (active
					&& (filter.flags() & Data::ChatFilter::Flag::NoRead)
					&& !filter.contains(history, true)) {
					// Hack for History::fakeUnreadWhileOpened().
					continue;
				}
				if (const auto tag = cacheChatsFilterTag(filter, 0, a)) {
					if (more) {
						more++;
						continue;
					}
					const auto tagWidth = tag->width()
						/ style::DevicePixelRatio();
					if (availableWidth < tagWidth) {
						more++;
					} else {
						chatsFilterTags.push_back(tag);
						availableWidth -= tagWidth
							+ st::dialogRowFilterTagSkip;
					}
				}
			}
			if (more) {
				if (const auto tag = cacheChatsFilterTag({}, more, a)) {
					const auto tagWidth = tag->width()
						/ style::DevicePixelRatio();
					if (availableWidth < tagWidth) {
						more++;
						if (!chatsFilterTags.empty()) {
							const auto tag = cacheChatsFilterTag({}, more, a);
							if (tag) {
								chatsFilterTags.back() = tag;
							}
						}
					} else {
						chatsFilterTags.push_back(tag);
					}
				}
			}
			context.chatsFilterTags = &chatsFilterTags;
		} else {
			context.chatsFilterTags = nullptr;
		}

		context.topicsExpanded = (expanding && !active)
			? childListShown.shown
			: 0.;
		context.active = active;
		context.selected = _menuRow.key
			? (row->key() == _menuRow.key)
			: _chatPreviewRow.key
			? (row->key() == _chatPreviewRow.key)
			: selected;
		context.topicJumpSelected = selected
			&& _selectedTopicJump
			&& (!_pressed || _pressedTopicJump);
		if (cacheAllowed) {
			const auto thread = row->thread();
			const auto view = thread
				? &thread->lastItemDialogsView()
				: nullptr;
			const auto &badge = row->entry()->chatListPeerBadge();
			_rowsScrollCache.paintRow(
				p,
				cacheKey,
				cacheSize,
				cacheRatio,
				[&](QImage &image) {
					if (view) {
						view->resetLastPaintGeometry();
					}
					auto q = QPainter(&image);
					Ui::RowPainter::Paint(q, row, nullptr, context);
					auto cached = CachedRow();
					cached.badge = badge.emojiStatusRect();
					cached.preview = (view && view->hasAnimatedContent())
						? view->lastPaintGeometry()
						: QRect();
					cached.video = (videoUserpic != nullptr);
					cached.userpic = history
						? history->peer->userpicUniqueKey(
							row->userpicView())
						: std::pair<uint64, uint64>();
					if (!cached.badge.isEmpty()) {
						q.fillRect(cached.badge, st::dialogsBg);
					}
					_cachedRows[cacheKey] = std::move(cached);
				});
			paintCachedRowOverlays(p, row, cacheKey, context);
		} else {
			Ui::RowPainter::Paint(p, row, videoUserpic, context);
		}
		if (context.quickActionContext) {
			context.quickActionContext = nullptr;
		}
	};
	const auto paintRowOn = [&](
			QPainter &p,
			not_null<Row*> row,
			bool selected,
			bool mayBeActive) {
		const auto active = mayBeActive && isRowActive(row, activeEntry);
		const auto wasActive = mayBeActive
			&& _activeFade.animating()
			&& isRowActive(row, _activeFadeFrom);
		if (active == wasActive) {
			paintRowState(p, row, selected, active);
			return;
		}
		const auto shown = _activeFade.value(1.);
		PaintActiveFade(
			p,
			QSize(fullWidth, row->height()),
			active ? shown : (1. - shown),
			[&](QPainter &q, bool state) {
				paintRowState(q, row, selected, state);
			});
	};
	const auto paintRow = [&](
			not_null<Row*> row,
			bool selected,
			bool mayBeActive) {
		paintRowOn(p, row, selected, mayBeActive);
	};
	if (_state == WidgetState::Default) {
		if (communityModeShown()) {
			p.save();
		}
		const auto archiveShift = _archiveSlide.shift();
		const auto archiveBandTransform = p.transform();
		if (archiveShift) {
			p.translate(0, archiveShift);
			dialogsClip.translate(0, -archiveShift);
		}
		const auto collapsedSkip = collapsedRowsOffset();
		p.translate(0, collapsedSkip);
		paintCollapsedRows(p, dialogsClip.translated(0, -collapsedSkip));

		if (communityModeShown() && !_shownList->empty()) {
			p.translate(0, st::communityBarHeight);
		}

		const auto &list = _shownList->all();
		const auto shownBottom = _shownList->height() - skipTopHeight();
		const auto selected = isPressed()
			? (_pressed ? _pressed->key() : Key())
			: (_selected ? _selected->key() : Key());
		if (shownBottom) {
			const auto skip = dialogsOffset();
			const auto promoted = fixedOnTopCount();
			const auto reorderingPinned = (_aboveIndex >= 0)
				&& !_pinnedRows.empty();
			const auto reorderingIndex = reorderingPinned
				? (promoted + _aboveIndex)
				: -1;
			const auto reorderingRow = (reorderingIndex >= 0
				&& reorderingIndex < list.size())
				? (list.cbegin() + reorderingIndex)->get()
				: nullptr;
			if (reorderingRow) {
				dialogsClip = dialogsClip.marginsAdded({
					0,
					reorderingRow->height(),
					0,
					reorderingRow->height(),
				});
			}
			const auto skippedTop = skipTopHeight();
			const auto checks = _selection && _selection->visible();
			const auto paintDialog = [&](not_null<Row*> row) {
				const auto pinned = row->index() - promoted;
				const auto count = _pinnedRows.size();
				const auto xadd = 0;
				const auto yadd = base::in_range(pinned, 0, count)
					? int(base::SafeRound(_pinnedRows[pinned].yadd.current()))
					: 0;
				if (xadd || yadd) {
					p.translate(xadd, yadd);
				}
				paintRow(row, (row->key() == selected), true);
				if (checks) {
					_selection->paint(p, row->history(), fullWidth);
				}
				if (xadd || yadd) {
					p.translate(-xadd, -yadd);
				}
			};

			const auto shifting = _rowsShift.animating() && !reorderingPinned;
			auto i = shifting
				? list.cend()
				: list.findByY(dialogsClip.top() - skip);
			if (_skipTopDialog && i != list.cend() && !(*i)->index()) {
				++i;
			}
			if (i != list.cend()) {
				auto top = (*i)->top();

				// If we're reordering pinned chats we need to fill this area background first.
				if (reorderingPinned) {
					const auto pinnedBottom = shownHeight(promoted + _pinnedRows.size());
					const auto pinnedTop = shownHeight(promoted);
					p.fillRect(0, pinnedTop - skippedTop, fullWidth, pinnedBottom - pinnedTop, currentBg());
				}

				p.translate(0, top - skippedTop);
				for (auto e = list.cend(); i != e; ++i) {
					auto row = (*i);
					if (top >= dialogsClip.top() - skip + dialogsClip.height()) {
						break;
					}

					// Skip currently dragged chat to paint it above others after.
					if (row->index() != promoted + _aboveIndex || _aboveIndex < 0) {
						paintDialog(row);
					}

					p.translate(0, row->height());
					top += row->height();
				}

				// Paint the dragged chat above all others.
				if (reorderingRow) {
					p.translate(0, reorderingRow->top() - top);
					paintDialog(reorderingRow);
					p.translate(0, top - reorderingRow->top());
				}
			}
			if (shifting) {
				// 换位过渡中逐个绘制片段，画笔最后停在末尾，供底色填充下方。
				const auto from = dialogsClip.top() - skip;
				const auto till = from + dialogsClip.height();
				auto origin = skippedTop;
				auto bottom = skippedTop;
				_rowsShift.enumerate(list, from, till, [&](
						const RowsShift::Piece &piece) {
					p.translate(0, piece.top - origin);
					origin = piece.top;
					bottom = piece.top + piece.height;
					const auto row = piece.row;
					if (!row) {
						p.fillRect(0, 0, fullWidth, piece.height, currentBg());
						return true;
					}
					if (!piece.ghost && _skipTopDialog && !row->index()) {
						return true;
					}
					if (!piece.ghost
						&& piece.shown >= 1.
						&& piece.height == row->height()) {
						paintDialog(row);
						return true;
					}
					const auto rowSelected = !piece.ghost
						&& (row->key() == selected);
					PaintShiftedRow(
						p,
						QSize(fullWidth, row->height()),
						piece.height,
						piece.shown,
						currentBg(),
						[&](QPainter &q) {
							paintRowOn(q, row, rowSelected, true);
						});
					return true;
				});
				p.translate(0, bottom - origin);
			}
		} else {
			p.fillRect(dialogsClip, currentBg());
		}
		if (archiveShift) {
			const auto transform = p.transform();
			p.setTransform(archiveBandTransform);
			_archiveSlide.paintBand(p);
			p.setTransform(transform);
		}
		if (communityModeShown()) {
			p.restore();
			const auto paintBar = [&](
					const QString &text,
					const style::icon &icon) {
				p.fillRect(
					0,
					0,
					fullWidth,
					st::communityBarHeight,
					currentBg());
				if (context.narrow) {
					icon.paintInCenter(
						p,
						QRect(0, 0, fullWidth, st::searchedBarHeight));
					return;
				}
				const auto &font = st::defaultSubsectionTitle.style.font;
				p.setFont(font);
				p.setPen(st::windowActiveTextFg);
				Ui::DrawTextLeft(
					p,
					st::communityBarPosition.x(),
					st::communityBarPosition.y(),
					fullWidth,
					font->elided(
						text,
						fullWidth - 2 * st::communityBarPosition.x()));
			};
			const auto paintSection = [&](
					int sectionTop,
					const CommunityRowsView &view,
					const QString &text,
					const style::icon &icon,
					int flatBase) {
				if (view.empty()) {
					return;
				}
				p.save();
				p.translate(0, sectionTop);
				paintBar(text, icon);
				const auto rowsTop = st::communityBarHeight;
				p.translate(0, rowsTop);
				const auto localClip = r.translated(
					0,
					-(sectionTop + rowsTop));
				view.paint(p, localClip, [&](
						not_null<Row*> row,
						int index,
						int top) {
					const auto selected = isPressed()
						? (_communityPressed == flatBase + index)
						: (_communitySelected == flatBase + index);
					p.translate(0, top);
					paintRow(row, selected, false);
					p.translate(0, -top);
				});
				p.restore();
			};
			if (!_shownList->empty()) {
				p.save();
				p.translate(0, dialogsOffset() - st::communityBarHeight);
				paintBar(
					tr::lng_community_chats_joined(tr::now),
					st::dialogsCommunityJoinedIcon);
				p.restore();
			}
			paintSection(
				communityViewableTop(),
				_communityViewable,
				tr::lng_community_chats_viewable(tr::now),
				st::dialogsCommunityViewableIcon,
				0);
			if (_communityRequestableList
				&& (_communityRequestableCount > 0)) {
				p.save();
				p.translate(0, communityRequestableTop());
				paintBar(
					tr::lng_community_chats_requestable(tr::now),
					st::dialogsCommunityRequestableIcon);
				p.restore();
			}
			p.translate(0, communitySectionsBottom());
		}
	} else if (_state == WidgetState::Filtered) {
		const auto paintSearchedBar = [&](const QString &text, int actionWidth = 0, bool loading = false) {
			const auto bar = QRect(0, 0, fullWidth, st::searchedBarHeight);
			p.fillRect(bar, context.currentBg);
			const auto font = loading ? st::normalFont : st::searchedBarFont;
			p.setFont(font);
			p.setPen(st::windowSubTextFg);
			Ui::DrawTextLeft(
				p,
				st::searchedBarPosition.x(),
				st::searchedBarPosition.y(),
				width(),
				font->elided(text, std::max(0,
					fullWidth - 2 * st::searchedBarPosition.x()
						- actionWidth - (actionWidth ? st::searchedBarPosition.x() : 0))));
		};
		if (_searchTags) {
			paintSearchTags(p, {
				.st = &st::forumTopicRow,
				.currentBg = currentBg(),
				.now = ms,
				.width = fullWidth,
				.paused = videoPaused,
			});
			p.translate(0, _searchTags->height());
		}
		if (_searchIn) {
			p.translate(0, searchInChatSkip());
			if (_previewResults.empty() && _searchResults.empty()) {
				p.fillRect(0, 0, fullWidth, st::lineWidth, st::shadowFg);
			}
		}
		if (!_hashtagResults.empty()) {
			const auto skip = hashtagsOffset();
			auto [from, to] = Ui::RowsInRange(
				r.y() - skip,
				r.y() + r.height() - skip,
				st::mentionHeight,
				_hashtagResults.size());
			p.translate(0, from * st::mentionHeight);
			if (from < _hashtagResults.size()) {
				const auto htagleft = st::defaultDialogRow.padding.left();
				auto htagwidth = fullWidth
					- htagleft
					- st::defaultDialogRow.padding.right();

				p.setFont(st::mentionFont);
				for (; from < to; ++from) {
					const auto &result = _hashtagResults[from];
					bool selected = (from == (isPressed() ? _hashtagPressed : _hashtagSelected));
					p.fillRect(0, 0, fullWidth, st::mentionHeight, selected ? st::mentionBgOver : currentBg());
					const auto &tag = result->tag;
					if (selected) {
						int skip = (st::mentionHeight - st::smallCloseIconOver.height()) / 2;
						st::smallCloseIconOver.paint(p, QPoint(fullWidth - st::smallCloseIconOver.width() - skip, skip), width());
					}
					auto first = (_hashtagFilter.size() < 2) ? QString() : ('#' + tag.mid(0, _hashtagFilter.size() - 1));
					auto second = (_hashtagFilter.size() < 2) ? ('#' + tag) : tag.mid(_hashtagFilter.size() - 1);
					auto firstwidth = st::mentionFont->width(first);
					auto secondwidth = st::mentionFont->width(second);
					if (htagwidth < firstwidth + secondwidth) {
						if (htagwidth < firstwidth + st::mentionFont->elidew) {
							first = st::mentionFont->elided(first + second, htagwidth);
							second = QString();
						} else {
							second = st::mentionFont->elided(second, htagwidth - firstwidth);
						}
					}

					p.setFont(st::mentionFont);
					if (!first.isEmpty()) {
						p.setPen(selected ? st::mentionFgOverActive : st::mentionFgActive);
						p.drawText(htagleft, st::mentionTop + st::mentionFont->ascent, first);
					}
					if (!second.isEmpty()) {
						p.setPen(selected ? st::mentionFgOver : st::mentionFg);
						p.drawText(htagleft + firstwidth, st::mentionTop + st::mentionFont->ascent, second);
					}
					p.translate(0, st::mentionHeight);
				}
				if (to < _hashtagResults.size()) {
					p.translate(0, (_hashtagResults.size() - to) * st::mentionHeight);
				}
			}
		}
		if (!_filterResults.empty()) {
			auto skip = filteredOffset();
			auto from = filteredIndex(r.y() - skip);
			auto to = std::min(
				filteredIndex(r.bottom() - skip) + 1,
				int(_filterResults.size()));
			const auto height = filteredHeight(from);
			p.translate(0, height);
			for (; from < to; ++from) {
				const auto selected = isPressed()
					? (from == _filteredPressed)
					: (from == _filteredSelected);
				const auto row = _filterResults[from].row;
				paintRow(row, selected, !activeEntry.fullId);
				p.translate(0, row->height());
			}
		}

		if (!_idSearchResults.empty()) {
			paintSearchedBar(tr::extras_SearchByIDResults(tr::now));
			p.translate(0, st::searchedBarHeight);

			auto skip = idSearchOffset();
			auto [from, to] = Ui::RowsInRange(
				r.y() - skip,
				r.y() + r.height() - skip,
				st::dialogsRowHeight,
				_idSearchResults.size());
			p.translate(0, from * st::dialogsRowHeight);
			if (from < _idSearchResults.size()) {
				const auto activePeer = activeEntry.key.peer();
				for (; from < to; ++from) {
					const auto &result = _idSearchResults[from];
					const auto peer = result->peer;
					const auto active = !activeEntry.fullId
						&& activePeer
						&& ((peer == activePeer)
							|| (peer->migrateTo() == activePeer));
					const auto selected = (from == (isPressed()
						? _idSearchPressed
						: _idSearchSelected));

					paintPeerSearchResult(p, result.get(), {
						.st = &st::defaultDialogRow,
						.currentBg = currentBg(),
						.now = ms,
						.width = fullWidth,
						.active = active,
						.selected = selected,
						.paused = videoPaused,
						.windowMaterial = windowMaterial,
					});
					p.translate(0, st::dialogsRowHeight);
				}
				if (to < _idSearchResults.size()) {
					p.translate(0, (_idSearchResults.size() - to) * st::dialogsRowHeight);
				}
			}
		}

		if (!_peerSearchResults.empty()) {
			paintSearchedBar(tr::lng_search_global_results(tr::now));
			p.translate(0, st::searchedBarHeight);

			auto skip = peerSearchOffset();
			auto [from, to] = Ui::RowsInRange(
				r.y() - skip,
				r.y() + r.height() - skip,
				st::dialogsRowHeight,
				_peerSearchResults.size());
			p.translate(0, from * st::dialogsRowHeight);
			if (from < _peerSearchResults.size()) {
				const auto activePeer = activeEntry.key.peer();
				for (; from < to; ++from) {
					const auto &result = _peerSearchResults[from];
					if (result->sponsored
						&& r.y() <= (skip + from * st::dialogsRowHeight)
						&& r.y() + r.height() >= (skip + (from + 1) * st::dialogsRowHeight)) {
						session().sponsoredMessages().view(
							result->sponsored->data.randomId);
					}
					const auto peer = result->peer;
					const auto active = !activeEntry.fullId
						&& activePeer
						&& ((peer == activePeer)
							|| (peer->migrateTo() == activePeer));
					const auto selected = (from == ((_peerSearchMenu >= 0)
						? _peerSearchMenu
						: isPressed()
						? _peerSearchPressed
						: _peerSearchSelected));
					if (result->sponsored
						&& result->sponsored->button.text.isEmpty()) {
						fillRightButton(
							result->sponsored->button,
							tr::lng_search_sponsored_button(
								tr::now,
								tr::marked),
							st::dialogsSponsoredButton);
					}

					paintPeerSearchResult(p, result.get(), {
						.rightButton = (result->sponsored
							? &result->sponsored->button
							: nullptr),
						.st = &st::defaultDialogRow,
						.currentBg = currentBg(),
						.now = ms,
						.width = fullWidth,
						.active = active,
						.selected = selected,
						.paused = videoPaused,
						.windowMaterial = windowMaterial,
					});
					p.translate(0, st::dialogsRowHeight);
				}
				if (to < _peerSearchResults.size()) {
					p.translate(0, (_peerSearchResults.size() - to) * st::dialogsRowHeight);
				}
			}
		}

		const auto showUnreadInSearchResults = uniqueSearchResults();
		if (_idSearchResults.empty() && _previewResults.empty() && _searchResults.empty()) {
			if (_loadingAnimation) {
				paintSearchedBar(tr::lng_contacts_loading(tr::now), 0, true);
				p.translate(0, st::searchedBarHeight);
			}
			return;
		}
		if (!_previewResults.empty()) {
			const auto moreFont = (_selectedMorePosts || _pressedMorePosts)
				? st::searchedBarLink.font->underline()
				: st::searchedBarLink.font;
			{
				const auto text = tr::lng_channels_your_more(tr::now);
				if (!_morePostsWidth) {
					_morePostsWidth = moreFont->width(text);
				}
				paintSearchedBar(tr::lng_search_tab_public_posts(tr::now), _morePostsWidth);
				p.setFont(moreFont);
				p.setPen(st::windowActiveTextFg);
				Ui::DrawTextLeft(
					p,
					width() - st::searchedBarPosition.x() - _morePostsWidth,
					st::searchedBarPosition.y(),
					width(),
					text);
				p.translate(0, st::searchedBarHeight);
			}
			auto skip = previewOffset();
			auto [from, to] = Ui::RowsInRange(
				r.y() - skip,
				r.y() + r.height() - skip,
				_st->height,
				_previewResults.size());
			p.translate(0, from * _st->height);
			if (from < _previewResults.size()) {
				const auto searchLowerText = (_searchHashOrCashtag == HashOrCashtag::None)
					? _searchState.query.toLower()
					: QString();
				for (; from < to; ++from) {
					const auto &result = _previewResults[from];
					const auto active = isSearchResultActive(result.get(), activeEntry);
					const auto selected = _menuRow.key
						? isSearchResultActive(result.get(), _menuRow)
						: _chatPreviewRow.key
						? isSearchResultActive(result.get(), _chatPreviewRow)
						: (from == (isPressed()
							? _previewPressed
							: _previewSelected));
					Ui::RowPainter::Paint(p, result.get(), {
						.st = _st,
						.folder = _openedFolder,
						.forum = _openedForum,
						.currentBg = currentBg(),
						.filter = _filterId,
						.now = ms,
						.searchLowerText = QStringView(searchLowerText),
						.width = fullWidth,
						.active = active,
						.selected = selected,
						.paused = videoPaused,
						.search = true,
						.narrow = (fullWidth < st::columnMinimalWidthLeft / 2),
						.displayUnreadInfo = showUnreadInSearchResults,
						.windowMaterial = windowMaterial,
					});
					p.translate(0, _st->height);
				}
			}
			if (to < _previewResults.size()) {
				p.translate(0, (_previewResults.size() - to) * _st->height);
			}
		}

		if (!_searchResults.empty()) {
			const auto text = showUnreadInSearchResults
				? tr::lng_search_results_header(tr::now)
				: _searchResultsOnlyTitle
				? _searchResultsOnlyTitle(
					_searchedMigratedCount + _searchedCount)
				: (_searchState.tab == ChatSearchTab::PublicPosts && !_searchIn)
				? (_searchState.query.isEmpty()
					? tr::lng_posts_subtitle_empty(tr::now)
					: tr::lng_posts_subtitle(tr::now))
				: tr::lng_search_found_results(
					tr::now,
					lt_count,
					_searchedMigratedCount + _searchedCount);
			const auto searchLowerText = (_searchHashOrCashtag == HashOrCashtag::None)
				? _searchState.query.toLower()
				: QString();
			const auto filterOver = _selectedChatTypeFilter
				|| _pressedChatTypeFilter;
			const auto filterFont = filterOver
				? st::searchedBarLink.font->underline()
				: st::searchedBarLink.font;
			if (hasChatTypeFilter()) {
				const auto filterText = (_searchState.filter == ChatTypeFilter::All
					&& !_searchState.fromArchive)
					? tr::lng_search_filter_non_archived(tr::now)
					: details::ChatTypeFilterLabel(_searchState.filter);
				if (!_chatTypeFilterWidth) {
					_chatTypeFilterWidth = filterFont->width(filterText);
				}
				paintSearchedBar(text, _chatTypeFilterWidth);
				p.setFont(filterFont);
				p.setPen(st::windowActiveTextFg);
				Ui::DrawTextLeft(
					p,
					(width()
						- st::searchedBarPosition.x()
						- _chatTypeFilterWidth),
					st::searchedBarPosition.y(),
					width(),
					filterText);
			} else {
				paintSearchedBar(text);
			}
			p.translate(0, st::searchedBarHeight);

			auto skip = searchedOffset();
			auto [from, to] = Ui::RowsInRange(
				r.y() - skip,
				r.y() + r.height() - skip,
				_st->height,
				_searchResults.size());
			p.translate(0, from * _st->height);
			if (from < _searchResults.size()) {
				for (; from < to; ++from) {
					const auto &result = _searchResults[from];
					const auto active = isSearchResultActive(result.get(), activeEntry);
					const auto selected = _menuRow.key
						? isSearchResultActive(result.get(), _menuRow)
						: _chatPreviewRow.key
						? isSearchResultActive(result.get(), _chatPreviewRow)
						: (from == (isPressed()
							? _searchedPressed
							: _searchedSelected));
					Ui::RowPainter::Paint(p, result.get(), {
						.st = _st,
						.folder = _openedFolder,
						.forum = _openedForum,
						.currentBg = currentBg(),
						.filter = _filterId,
						.now = ms,
						.searchLowerText = QStringView(searchLowerText),
						.width = fullWidth,
						.active = active,
						.selected = selected,
						.paused = videoPaused,
						.search = true,
						.narrow = (fullWidth < st::columnMinimalWidthLeft / 2),
						.displayUnreadInfo = showUnreadInSearchResults,
						.windowMaterial = windowMaterial,
					});
					p.translate(0, _st->height);
				}
			}
		}
	}
}

void InnerWidget::fillRightButton(
		RightButton &button,
		const TextWithEntities &text,
		const style::DialogRightButton &st) {
	button.st = &st;
	button.text.setMarkedText(st.button.style, text);
	const auto size = QSize(
		button.text.maxWidth() + button.text.minHeight(),
		st.button.height);
	const auto generateBg = [&](const style::color &c) {
		auto bg = QImage(
			style::DevicePixelRatio() * size,
			QImage::Format_ARGB32_Premultiplied);
		bg.setDevicePixelRatio(style::DevicePixelRatio());
		bg.fill(Qt::transparent);
		{
			auto p = QPainter(&bg);
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(c);
			const auto r = size.height() / 2;
			p.drawRoundedRect(Rect(size), r, r);
		}
		return bg;
	};
	button.bg = generateBg(st.button.textBg);
	button.selectedBg = generateBg(st.button.textBgOver);
	button.activeBg = generateBg(st.button.textFg);
}

RightButton *InnerWidget::maybeCacheRightButton(Row *row) {
	if (const auto user = details::MaybeBotWithApp(row)) {
		const auto it = _rightButtons.find(user->id);
		if (it == _rightButtons.end()) {
			auto rightButton = RightButton();
			fillRightButton(
				rightButton,
				tr::lng_profile_open_app_short(
					tr::now,
					tr::marked),
				st::dialogRowOpenBot);
			return &(_rightButtons.emplace(
				user->id,
				std::move(rightButton)).first->second);
		} else {
			return &(it->second);
		}
	}
	return nullptr;
}

Ui::VideoUserpic *InnerWidget::validateVideoUserpic(not_null<Row*> row) {
	const auto history = row->history();
	return history ? validateVideoUserpic(history) : nullptr;
}

Ui::VideoUserpic *InnerWidget::validateVideoUserpic(
		not_null<History*> history) {
	const auto peer = history->peer;
	if (!peer->isPremium()
		|| peer->userpicPhotoUnknown()
		|| !peer->userpicHasVideo()
		|| peer->isSelf()
		|| peer->isRepliesChat()) {
		_videoUserpics.remove(peer);
		return nullptr;
	}
	const auto i = _videoUserpics.find(peer);
	if (i != end(_videoUserpics)) {
		return i->second.get();
	}
	const auto repaint = [=] {
		updateDialogRow({ history, FullMsgId() });
		updateSearchResult(history->peer);
	};
	return _videoUserpics.emplace(peer, std::make_unique<Ui::VideoUserpic>(
		peer,
		repaint
	)).first->second.get();
}

void InnerWidget::paintCollapsedRows(QPainter &p, QRect clip) const {
	auto index = 0;
	const auto rowHeight = st::dialogsImportantBarHeight;
	for (const auto &row : _collapsedRows) {
		const auto increment = gsl::finally([&] {
			p.translate(0, rowHeight);
			++index;
		});

		const auto y = index * rowHeight;
		if (!clip.intersects(QRect(0, y, width(), rowHeight))) {
			continue;
		}
		const auto selected = (index == _collapsedSelected)
			|| (index == _collapsedPressed);
		paintCollapsedRow(p, row.get(), selected);
	}
}

void InnerWidget::paintCollapsedRow(
		QPainter &p,
		not_null<const CollapsedRow*> row,
		bool selected) const {
	Expects(row->folder != nullptr);

	const auto text = row->folder->chatListName();
	const auto unread = row->folder->chatListBadgesState().unreadCounter;
	const auto fullWidth = width();
	Ui::PaintCollapsedRow(p, row->row, row->folder, text, unread, {
		.st = _st,
		.currentBg = currentBg(),
		.width = fullWidth,
		.selected = selected,
		.narrow = (fullWidth < st::columnMinimalWidthLeft / 2),
	});
}

bool InnerWidget::isRowActive(
		not_null<Row*> row,
		const RowDescriptor &entry) const {
	const auto key = row->key();
	if (entry.key == key) {
		return true;
	} else if (const auto topic = entry.key.topic()) {
		if (const auto history = key.history()) {
			return (history->peer == topic->peer())
				&& HistoryView::SubsectionTabs::UsedFor(history);
		}
		return false;
	} else if (const auto sublist = entry.key.sublist()) {
		return key.history() && key.history() == sublist->owningHistory();
	}
	return false;
}

bool InnerWidget::isSearchResultActive(
		not_null<FakeRow*> result,
		const RowDescriptor &entry) const {
	const auto item = result->item();
	const auto peer = item->history()->peer;
	return (item->fullId() == entry.fullId)
		|| (peer->migrateTo()
			&& (peer->migrateTo()->id == entry.fullId.peer)
			&& (item->id == -entry.fullId.msg))
		|| (uniqueSearchResults() && peer == entry.key.peer());
}

void InnerWidget::paintPeerSearchResult(
		QPainter &p,
		not_null<const PeerSearchResult*> result,
		const Ui::PaintContext &context) {
	const auto fullRect = QRect(0, 0, context.width, st::dialogsRowHeight);
	const auto highlight = fullRect.marginsRemoved(context.st->activeMargin);
	const auto radius = context.st->activeRadius;
	p.fillRect(fullRect, currentBg());
	if (context.active || context.selected) {
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(context.active ? st::dialogsBgActive : st::dialogsBgOver);
		p.drawRoundedRect(highlight, radius, radius);
	}

	auto peer = result->peer;
	auto userpicPeer = (peer->migrateTo() ? peer->migrateTo() : peer);
	userpicPeer->paintUserpicLeft(
		p,
		result->row.userpicView(),
		context.st->padding.left(),
		context.st->padding.top(),
		width(),
		context.st->photoSize);

	auto nameleft = context.st->nameLeft;
	auto available = context.width - nameleft - context.st->padding.right();
	auto namewidth = available;
	if (const auto used = Ui::PaintRightButton(p, context)) {
		namewidth -= used - st::dialogsUnreadPadding;
	}
	QRect rectForName(nameleft, context.st->nameTop, namewidth, st::semiboldFont->height);

	if (result->name.isEmpty()) {
		result->name.setText(
			st::semiboldTextStyle,
			peer->name(),
			Ui::NameTextOptions());
	}

	if (const auto info = peer->botVerifyDetails()) {
		if (!result->badge.ready(info)) {
			result->badge.set(
				info,
				peer->owner().customEmojiManager().factory(
					Data::CustomEmojiSizeTag::Isolated),
				[=] { updateSearchResult(peer); });
		}
		const auto &st = Ui::VerifiedStyle(context);
		const auto position = rectForName.topLeft();
		const auto skip = result->badge.drawVerified(p, position, st);
		rectForName.setLeft(position.x() + skip + st::dialogsChatTypeSkip);
	} else if (const auto chatTypeIcon = Ui::ChatTypeIcon(peer, context)) {
		chatTypeIcon->paint(p, rectForName.topLeft(), context.width);
		rectForName.setLeft(rectForName.left()
			+ chatTypeIcon->width()
			+ st::dialogsChatTypeSkip);
	}
	const auto badgeWidth = result->badge.drawGetWidth(p, {
		.peer = peer,
		.rectForName = rectForName,
		.nameWidth = result->name.maxWidth(),
		.outerWidth = context.width,
		.verified = (context.active
			? &st::dialogsVerifiedIconActive
			: context.selected
			? &st::dialogsVerifiedIconOver
			: &st::dialogsVerifiedIcon),
		.exteraOfficial = &ThreeStateIcon(
			st::dialogsExteraOfficialIcon,
			context.active,
			context.selected),
		.exteraSupporter = &ThreeStateIcon(
			st::dialogsExteraSupporterIcon,
			context.active,
			context.selected),
		.premium = &ThreeStateIcon(
			st::dialogsPremiumIcon,
			context.active,
			context.selected),
		.scam = (context.active
			? &st::dialogsScamFgActive
			: context.selected
			? &st::dialogsScamFgOver
			: &st::dialogsScamFg),
		.direct = (context.active
			? &st::dialogsDraftFgActive
			: context.selected
			? &st::windowSubTextFgOver
			: &st::windowSubTextFg),
		.premiumFg = (context.active
			? &st::dialogsVerifiedIconBgActive
			: context.selected
			? &st::dialogsVerifiedIconBgOver
			: &st::dialogsVerifiedIconBg),
		.customEmojiRepaint = [=] { updateSearchResult(peer); },
		.now = context.now,
		.prioritizeVerification = true,
		.paused = context.paused,
	});
	rectForName.setWidth(rectForName.width() - badgeWidth);

	QRect tr(context.st->textLeft, context.st->textTop, namewidth, st::dialogsTextFont->height);
	p.setFont(st::dialogsTextFont);
	QString username = peer->username();
	if (username.isEmpty()) {
		const auto idText = QString("ID: ") + QString::number(abs(getDialogIdFromPeer(peer)));
		p.setPen(context.active ? st::dialogsTextFgActive : st::dialogsTextFgService);
		p.drawText(tr.left(), tr.top() + st::dialogsTextFont->ascent, st::dialogsTextFont->elided(idText, tr.width()));
	} else if (!context.active && username.startsWith(_peerSearchQuery, Qt::CaseInsensitive)) {
		auto first = '@' + username.mid(0, _peerSearchQuery.size());
		auto second = username.mid(_peerSearchQuery.size());
		auto w = st::dialogsTextFont->width(first);
		if (w >= tr.width()) {
			p.setPen(st::dialogsTextFgService);
			p.drawText(tr.left(), tr.top() + st::dialogsTextFont->ascent, st::dialogsTextFont->elided(first, tr.width()));
		} else {
			p.setPen(st::dialogsTextFgService);
			p.drawText(tr.left(), tr.top() + st::dialogsTextFont->ascent, first);
			p.setPen(Ui::SecondaryTextFg(
				context,
				st::dialogsTextFgActive,
				st::dialogsTextFg,
				st::dialogsTextFg));
			p.drawText(tr.left() + w, tr.top() + st::dialogsTextFont->ascent, st::dialogsTextFont->elided(second, tr.width() - w));
		}
	} else {
		p.setPen(context.active ? st::dialogsTextFgActive : st::dialogsTextFgService);
		p.drawText(tr.left(), tr.top() + st::dialogsTextFont->ascent, st::dialogsTextFont->elided('@' + username, tr.width()));
	}

	p.setPen(context.active ? st::dialogsTextFgActive : st::dialogsNameFg);
	result->name.draw(
		p,
		{
			.position = rectForName.topLeft(),
			.availableWidth = rectForName.width(),
			.paused = context.paused,
			.elisionLines = 1,
		});
}

QBrush InnerWidget::currentBg() const {
	return ExtrasFeatures::WindowMaterial::surfaceColor(this, anim::brush(
		st::dialogsBg,
		st::dialogsBgOver,
		_childListShown.current().shown).color());
}

void InnerWidget::paintSearchTags(
		QPainter &p,
		const Ui::PaintContext &context) const {
	Expects(_searchTags != nullptr);

	const auto height = _searchTags->height();
	p.fillRect(0, 0, width(), height, currentBg());
	const auto top = st::dialogsSearchTagBottom / 2;
	const auto position = QPoint(_searchTagsLeft, top);
	_searchTags->paint(p, position, context.now, context.paused);
}

} // namespace Dialogs

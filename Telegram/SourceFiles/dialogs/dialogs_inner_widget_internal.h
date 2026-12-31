/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "dialogs/dialogs_inner_widget.h"

#include "api/api_peer_search.h"
#include "data/data_user.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "ui/chat/chats_filter_tag.h"
#include "ui/unread_badge.h"

namespace Dialogs {

struct InnerWidget::CollapsedRow {
	CollapsedRow(Data::Folder *folder) : folder(folder) {
	}

	Data::Folder *folder = nullptr;
	BasicRow row;
};

struct InnerWidget::HashtagResult {
	HashtagResult(const QString &tag) : tag(tag) {
	}
	QString tag;
	BasicRow row;
};

struct InnerWidget::SponsoredSearchResult {
	Api::SponsoredSearchResult data;
	RightButton button;
};

struct InnerWidget::PeerSearchResult {
	explicit PeerSearchResult(not_null<PeerData*> peer) : peer(peer) {
	}

	not_null<PeerData*> peer;
	std::unique_ptr<SponsoredSearchResult> sponsored;
	mutable Ui::Text::String name;
	mutable Ui::PeerBadge badge;
	BasicRow row;
};

struct InnerWidget::TagCache {
	Ui::ChatsFilterTagContext context;
	QImage frame;
};

namespace details {

inline constexpr auto kFreezeTimeout = 2 * crl::time(1000);

[[nodiscard]] inline int FindSearchResult(
		const std::vector<std::unique_ptr<FakeRow>> &results,
		FakeRow *row) {
	const auto i = ranges::find(
		results,
		row,
		&std::unique_ptr<FakeRow>::get);
	return (i != end(results)) ? int(i - begin(results)) : -1;
}

[[nodiscard]] inline uint64 RowsCacheKey(Entry *entry) {
	return uint64(reinterpret_cast<quintptr>(entry));
}

[[nodiscard]] inline UserData *MaybeBotWithApp(Row *row) {
	if (row) {
		if (const auto history = row->key().history()) {
			if (const auto user = history->peer->asUser()) {
				if (user->botInfo && user->botInfo->hasMainApp) {
					if (!history->unreadCount() && !history->unreadMark()) {
						return user;
					}
				}
			}
		}
	}
	return nullptr;
}

[[nodiscard]] inline QString ChatTypeFilterLabel(ChatTypeFilter filter) {
	switch (filter) {
	case ChatTypeFilter::All:
		return tr::lng_search_filter_all(tr::now);
	case ChatTypeFilter::Private:
		return tr::lng_search_filter_private(tr::now);
	case ChatTypeFilter::Groups:
		return tr::lng_search_filter_group(tr::now);
	case ChatTypeFilter::Channels:
		return tr::lng_search_filter_channel(tr::now);
	}
	Unexpected("Chat type filter in search results.");
}

} // namespace details

} // namespace Dialogs

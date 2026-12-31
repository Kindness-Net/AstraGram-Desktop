#pragma once

#ifdef _DEBUG

namespace Main {
class Session;
} // namespace Main

namespace ExtrasDebug {
struct Result;

[[nodiscard]] bool newsSampleActive(not_null<Main::Session*> session);
[[nodiscard]] QVector<MTPMessage> newsSamplePosts(
	not_null<Main::Session*> session,
	int page,
	const QString &query,
	bool refresh);
[[nodiscard]] MTPmessages_SponsoredMessages newsSampleAds(
	not_null<Main::Session*> session,
	bool forYou);
[[nodiscard]] MTPFeedSettings newsSampleSettings(
	not_null<Main::Session*> session);
[[nodiscard]] MTPfeed_InterestCategories newsSampleInterests(
	const base::flat_set<int> &selected);

namespace Commands {
[[nodiscard]] Result simulateNews(const QStringList &args);
} // namespace Commands
} // namespace ExtrasDebug

#endif // _DEBUG

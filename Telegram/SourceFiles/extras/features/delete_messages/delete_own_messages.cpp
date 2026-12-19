#include "extras/features/delete_messages/delete_own_messages.h"

#include "data/data_peer.h"
#include "extras/ui/toasts.h"
#include "lang/lang_keys.h"
#include "ui/text/text_utilities.h"
#include "window/window_session_controller.h"

#ifdef _DEBUG
#include "extras/debug/debug_login.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#endif

namespace ExtrasDeleteMessages {
namespace {

#ifdef _DEBUG
void deleteFakeOwnMessages(not_null<PeerData*> peer) {
	const auto session = &peer->session();
	const auto history = session->data().historyLoaded(peer);
	if (!history) {
		return;
	}
	const auto ids = history->collectMessagesFromParticipantToDelete(session->user());
	auto items = std::vector<not_null<HistoryItem*>>();
	for (const auto id : ids) {
		if (const auto item = session->data().message(peer->id, id)) {
			items.push_back(item);
		}
	}
	session->data().destroyMessagesWithCacheCleanup(items);
	session->data().sendHistoryChangeNotifications();
}
#endif

} // namespace

void scheduleDeleteOwnMessages(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		Fn<void()> deleteMessages) {
	const auto session = &peer->session();
	Extras::Ui::ShowUndoCountdownToast({
		.show = controller->uiShow(),
		.session = session,
		.text = tr::extras_DeleteOwnMessagesPending(
			tr::now,
			lt_chat,
			tr::bold(peer->name()),
			tr::rich),
		.toastObjectName = u"deleteOwnMessagesToast"_q,
		.buttonObjectName = u"deleteOwnMessagesUndo"_q,
		.onTimeout = [=] {
#ifdef _DEBUG
			if (ExtrasDebug::isSimulationSession(session)) {
				deleteFakeOwnMessages(peer);
				return;
			}
#endif
			deleteMessages();
		},
	});
}

}

/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/history_item.h"

#include "api/api_premium.h"
#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "base/call_delayed.h"
#include "base/timer_rpl.h"
#include "boxes/send_credits_box.h"
#include "calls/calls_instance.h"
#include "chat_helpers/stickers_gift_box_pack.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/data_bot_app.h"
#include "data/data_saved_messages.h"
#include "data/data_saved_sublist.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_game.h"
#include "data/data_group_call.h"
#include "data/data_histories.h"
#include "data/data_photo.h"
#include "data/data_poll.h"
#include "data/data_session.h"
#include "data/data_stories.h"
#include "data/data_todo_list.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_gift_onchain_offer.h"
#include "history/history_item_bot_invite.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "lang/lang_keys.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "media/audio/media_audio.h"
#include "menu/menu_ttl_validator.h"
#include "payments/payments_checkout_process.h"
#include "payments/payments_non_panel_process.h"
#include "settings/settings_credits_graphics.h"
#include "ui/text/format_values.h"
#include "ui/text/text_utilities.h"
#include "wallet/wallet_address.h"
#include "wallet/wallet_panel.h"
#include "wallet/wallet_session.h"
#include "wallet/wallet_ton_connect.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_credits.h"

namespace {

constexpr auto kPinnedMessageTextLimit = 16;
constexpr auto kTonConnectRequestMaxDelay = 24 * 3600 * crl::time(1000);

template <typename T>
[[nodiscard]] PreparedServiceText PrepareEmptyText(const T &) {
	return PreparedServiceText();
};

template <typename T>
[[nodiscard]] PreparedServiceText PrepareErrorText(const T &data) {
	if constexpr (!std::is_same_v<T, MTPDmessageActionEmpty>) {
		const auto name = QString::fromUtf8(typeid(data).name());
		LOG(("API Error: %1 received.").arg(name));
	}
	return PreparedServiceText{ { tr::lng_message_empty(tr::now) } };
}

[[nodiscard]] bool TonConnectRequestPending(
		not_null<const HistoryServiceTonConnectRequest*> request) {
	return !request->accepted
		&& !request->declined
		&& (request->expires > base::unixtime::now());
}

[[nodiscard]] QString TonConnectAppName(
		not_null<Main::Session*> session,
		not_null<const HistoryServiceTonConnectRequest*> request) {
	const auto info = session->wallet().tonConnect().session(
		request->sessionId);
	return (info && info->manifest)
		? Wallet::TonConnectManifestName(*info->manifest)
		: Wallet::TonConnectDappName(request->dappName);
}

[[nodiscard]] bool TonConnectTopicReviewable(const QString &topic) {
	return (topic != u"signData"_q)
		&& (topic != u"signMessage"_q)
		&& (topic != u"disconnect"_q);
}

[[nodiscard]] ClickHandlerPtr TonConnectRequestLink(FullMsgId itemId) {
	return std::make_shared<LambdaClickHandler>([=](ClickContext context) {
		const auto my = context.other.value<ClickHandlerContext>();
		if (const auto window = my.sessionWindow.get()) {
			Wallet::OpenTonConnectRequest(window, itemId);
		}
	});
}

[[nodiscard]] TextWithEntities AmountAndStarCurrency(
		int64 amount,
		const QString &currency) {
	if (currency == Ui::kCreditsCurrency) {
		return Ui::CreditsEmojiSmall().append(
			Lang::FormatCountDecimal(std::abs(amount)));
	}
	return { Ui::FillAmountAndCurrency(amount, currency) };
}

[[nodiscard]] PreparedServiceText PrepareGiftCostText(
		not_null<PeerData*> from,
		not_null<PeerData*> peer,
		bool isSelf,
		int64 amount,
		const QString &currency) {
	auto result = PreparedServiceText();
	const auto cost = AmountAndStarCurrency(amount, currency);
	const auto anonymous = from->isServiceUser();
	if (anonymous) {
		result.text = tr::lng_action_gift_received_anonymous(
			tr::now,
			lt_cost,
			cost,
			tr::marked);
	} else {
		result.links.push_back(peer->createOpenLink());
		result.text = isSelf
			? tr::lng_action_gift_sent(tr::now,
				lt_cost,
				cost,
				tr::marked)
			: tr::lng_action_gift_received(
				tr::now,
				lt_user,
				tr::link(peer->shortName(), 1), // Link 1.
				lt_cost,
				cost,
				tr::marked);
	}
	return result;
}

} // namespace

PreparedServiceText HistoryItem::prepareServiceTextForMessage(
		const MTPMessageMedia &media,
		bool unread) {
	return media.match([&](const MTPDmessageMediaStory &data) {
		return prepareStoryMentionText();
	}, [&](const MTPDmessageMediaPhoto &data) -> PreparedServiceText {
		if (unread) {
			const auto ttl = data.vttl_seconds();
			Assert(ttl != nullptr);

			if (out()) {
				return {
					tr::lng_ttl_photo_sent(tr::now, tr::marked)
				};
			} else {
				auto result = PreparedServiceText();
				result.links.push_back(fromLink());
				result.text = tr::lng_ttl_photo_received(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					tr::marked);
				return result;
			}
		} else {
			return {
				tr::lng_ttl_photo_expired(tr::now, tr::marked)
			};
		}
	}, [&](const MTPDmessageMediaDocument &data) -> PreparedServiceText {
		if (unread) {
			const auto ttl = data.vttl_seconds();
			Assert(ttl != nullptr);

			if (data.is_video()) {
				if (out()) {
					return {
						tr::lng_ttl_video_sent(
							tr::now,
							tr::marked)
					};
				} else {
					auto result = PreparedServiceText();
					result.links.push_back(fromLink());
					result.text = tr::lng_ttl_video_received(
						tr::now,
						lt_from,
						fromLinkText(), // Link 1.
						tr::marked);
					return result;
				}
			} else if (out()) {
				auto text = (data.is_voice()
					? tr::lng_ttl_voice_sent
					: data.is_round()
					? tr::lng_ttl_round_sent
					: tr::lng_message_empty)(tr::now, tr::marked);
				return { std::move(text) };
			}
			return {};
		} else {
			auto text = (data.is_video()
				? tr::lng_ttl_video_expired
				: data.is_voice()
				? tr::lng_ttl_voice_expired
				: data.is_round()
				? tr::lng_ttl_round_expired
				: tr::lng_message_empty)(tr::now, tr::marked);
			return { std::move(text) };
		}
	}, [](const auto &) {
		return PreparedServiceText();
	});
}

void HistoryItem::createServiceFromMtp(const MTPDmessage &message) {
	AddComponents(HistoryServiceData::Bit());

	_flags |= MessageFlag::ReactionsAllowed;

	const auto unread = message.is_media_unread();
	const auto media = message.vmedia();
	Assert(media != nullptr);

	media->match([&](const MTPDmessageMediaPhoto &data) {
		if (unread) {
			const auto ttl = data.vttl_seconds();
			Assert(ttl != nullptr);

			setSelfDestruct(HistoryServiceSelfDestruct::Type::Photo, ttl->v);
		}
	}, [&](const MTPDmessageMediaDocument &data) {
		if (unread) {
			const auto ttl = data.vttl_seconds();
			Assert(ttl != nullptr);

			if (data.is_video()) {
				setSelfDestruct(
					HistoryServiceSelfDestruct::Type::Video,
					ttl->v);
			}
		}
	}, [](const auto &) {});

	setServiceText(prepareServiceTextForMessage(*media, unread));
}

void HistoryItem::createServiceFromMtp(const MTPDmessageService &message) {
	_isServiceMessage = true;
	AddComponents(HistoryServiceData::Bit());

	const auto &action = message.vaction();
	const auto type = action.type();
	if (type == mtpc_messageActionPinMessage) {
		UpdateComponents(HistoryServicePinned::Bit());
	} else if (type == mtpc_messageActionHistoryClear) {
		UpdateComponents(HistoryServiceClearHistory::Bit());
	} else if (type == mtpc_messageActionTopicCreate
		|| type == mtpc_messageActionTopicEdit) {
		UpdateComponents(HistoryServiceTopicInfo::Bit());
		const auto info = Get<HistoryServiceTopicInfo>();
		info->topicPost = true;
		if (type == mtpc_messageActionTopicEdit) {
			const auto &data = action.c_messageActionTopicEdit();
			if (const auto title = data.vtitle()) {
				info->title = qs(*title);
				info->renamed = true;
			}
			if (const auto icon = data.vicon_emoji_id()) {
				info->iconId = icon->v;
				info->reiconed = true;
			}
			if (const auto closed = data.vclosed()) {
				info->closed = mtpIsTrue(*closed);
				info->reopened = !info->closed;
			}
			if (const auto hidden = data.vhidden()) {
				info->hidden = mtpIsTrue(*hidden);
				info->unhidden = !info->hidden;
			}
		} else {
			const auto &data = action.c_messageActionTopicCreate();
			info->title = qs(data.vtitle());
			info->iconId = data.vicon_emoji_id().value_or_empty();
		}
	} else if (type == mtpc_messageActionSetChatTheme) {
		setupChatThemeChange();
	} else if (type == mtpc_messageActionSetMessagesTTL) {
		setupTTLChange();
	} else if (type == mtpc_messageActionGameScore) {
		const auto &data = action.c_messageActionGameScore();
		UpdateComponents(HistoryServiceGameScore::Bit());
		Get<HistoryServiceGameScore>()->score = data.vscore().v;
	} else if (type == mtpc_messageActionPaymentSent) {
		const auto &data = action.c_messageActionPaymentSent();
		UpdateComponents(HistoryServicePayment::Bit());
		const auto amount = data.vtotal_amount().v;
		const auto currency = qs(data.vcurrency());
		const auto payment = Get<HistoryServicePayment>();
		const auto id = fullId();
		const auto owner = &_history->owner();
		payment->slug = data.vinvoice_slug().value_or_empty();
		payment->recurringInit = data.is_recurring_init();
		payment->recurringUsed = data.is_recurring_used();
		payment->isCreditsCurrency = (currency == Ui::kCreditsCurrency);
		payment->amount = AmountAndStarCurrency(amount, currency);
		payment->invoiceLink = std::make_shared<LambdaClickHandler>([=](
				ClickContext context) {
			using namespace Payments;
			const auto my = context.other.value<ClickHandlerContext>();
			const auto weak = my.sessionWindow;
			if (const auto item = owner->message(id)) {
				CheckoutProcess::Start(
					item,
					Mode::Receipt,
					crl::guard(weak, [=](auto) { weak->window().activate(); }),
					Payments::ProcessNonPanelPaymentFormFactory(
						weak,
						item));
			}
		});
	} else if (type == mtpc_messageActionGramTransfer) {
		const auto &data = action.c_messageActionGramTransfer();
		UpdateComponents(HistoryServiceGramTransfer::Bit());
		const auto transfer = Get<HistoryServiceGramTransfer>();
		transfer->amount = data.vamount().v;
		transfer->peerAddress = qs(data.vpeer_address());
		transfer->transactionId = qs(data.vtransaction_id());
		transfer->comment = qs(data.vcomment().value_or_empty());
		transfer->onrampProvider = qs(
			data.vonramp_provider_name().value_or_empty()).trimmed();
		transfer->commentEncrypted = data.is_comment_encrypted();
	} else if (type == mtpc_messageActionWalletTonConnectRequest) {
		const auto &data = action.c_messageActionWalletTonConnectRequest();
		UpdateComponents(HistoryServiceTonConnectRequest::Bit());
		const auto request = Get<HistoryServiceTonConnectRequest>();
		request->sessionId = uint64(data.vsession_id().v);
		request->topic = qs(data.vtopic().value_or_empty());
		request->dappName = qs(data.vdapp_name().value_or_empty());
		request->expires = data.vexpires().v;
		request->accepted = data.is_accepted();
		request->declined = data.is_declined();
		setupTonConnectRequest();
	} else if (type == mtpc_messageActionGroupCall
		|| type == mtpc_messageActionGroupCallScheduled) {
		const auto started = (type == mtpc_messageActionGroupCall);
		const auto &callData = started
			? action.c_messageActionGroupCall().vcall()
			: action.c_messageActionGroupCallScheduled().vcall();
		const auto duration = started
			? action.c_messageActionGroupCall().vduration()
			: tl::conditional<MTPint>();
		if (duration) {
			RemoveComponents(HistoryServiceOngoingCall::Bit());
		} else {
			UpdateComponents(HistoryServiceOngoingCall::Bit());
			const auto call = Get<HistoryServiceOngoingCall>();
			call->id = CallIdFromInput(callData);
			call->link = GroupCallClickHandler(_history->peer, call->id);
		}
	} else if (type == mtpc_messageActionInviteToGroupCall) {
		const auto &data = action.c_messageActionInviteToGroupCall();
		const auto id = CallIdFromInput(data.vcall());
		const auto peer = _history->peer;
		const auto has = PeerHasThisCall(peer, id);
		auto hasLink = !has.has_value()
			? PeerHasThisCallValue(peer, id)
			: (*has)
			? PeerHasThisCallValue(
				peer,
				id) | rpl::skip(1) | rpl::type_erased
			: rpl::producer<bool>();
		if (!hasLink) {
			RemoveComponents(HistoryServiceOngoingCall::Bit());
		} else {
			UpdateComponents(HistoryServiceOngoingCall::Bit());
			const auto call = Get<HistoryServiceOngoingCall>();
			call->id = id;
			call->lifetime.destroy();

			const auto users = data.vusers().v;
			std::move(hasLink) | rpl::on_next([=](bool has) {
				updateServiceText(
					prepareInvitedToCallText(
						ParseInvitedToCallUsers(this, users),
						has ? id : 0));
				if (!has) {
					RemoveComponents(HistoryServiceOngoingCall::Bit());
				}
			}, call->lifetime);
		}
	} else if (type == mtpc_messageActionSetChatWallPaper) {
		if (action.c_messageActionSetChatWallPaper().is_same()) {
			UpdateComponents(HistoryServiceSameBackground::Bit());
		} else {
			RemoveComponents(HistoryServiceSameBackground::Bit());
		}
	} else if (type == mtpc_messageActionGiveawayResults) {
		UpdateComponents(HistoryServiceGiveawayResults::Bit());
	} else if (type == mtpc_messageActionPaymentRefunded) {
		const auto &data = action.c_messageActionPaymentRefunded();
		UpdateComponents(HistoryServicePaymentRefund::Bit());
		const auto refund = Get<HistoryServicePaymentRefund>();
		refund->peer = _history->owner().peer(peerFromMTP(data.vpeer()));
		refund->amount = data.vtotal_amount().v;
		refund->currency = qs(data.vcurrency());
		refund->transactionId = qs(data.vcharge().data().vid());
		const auto id = fullId();
		refund->link = std::make_shared<LambdaClickHandler>([=](
			ClickContext context) {
			const auto my = context.other.value<ClickHandlerContext>();
			if (const auto window = my.sessionWindow.get()) {
				Settings::ShowRefundInfoBox(window, id);
			}
		});
	} else if (type == mtpc_messageActionTodoCompletions) {
		const auto &data = action.c_messageActionTodoCompletions();
		UpdateComponents(HistoryServiceTodoCompletions::Bit());
		const auto done = Get<HistoryServiceTodoCompletions>();
		done->completed = data.vcompleted().v
			| ranges::views::transform(&MTPint::v)
			| ranges::to_vector;
		done->incompleted = data.vincompleted().v
			| ranges::views::transform(&MTPint::v)
			| ranges::to_vector;
	} else if (type == mtpc_messageActionTodoAppendTasks) {
		const auto session = &_history->session();
		const auto &data = action.c_messageActionTodoAppendTasks();
		UpdateComponents(HistoryServiceTodoAppendTasks::Bit());
		const auto append = Get<HistoryServiceTodoAppendTasks>();
		append->list = ranges::views::all(
			data.vlist().v
		) | ranges::views::transform([&](const MTPTodoItem &item) {
			return TodoListItemFromMTP(session, item);
		}) | ranges::to_vector;
	} else if (type == mtpc_messageActionPollAppendAnswer) {
		const auto &data = action.c_messageActionPollAppendAnswer();
		UpdateComponents(HistoryServicePollAppendAnswer::Bit());
		const auto append = Get<HistoryServicePollAppendAnswer>();
		data.vanswer().match([&](const MTPDpollAnswer &answer) {
			append->answer.option = answer.voption().v;
			append->answer.text = Api::ParseTextWithEntities(
				&_history->session(),
				answer.vtext());
		}, [](const auto &) {
		});
	} else if (type == mtpc_messageActionPollDeleteAnswer) {
		const auto &data = action.c_messageActionPollDeleteAnswer();
		UpdateComponents(HistoryServicePollDeleteAnswer::Bit());
		const auto del = Get<HistoryServicePollDeleteAnswer>();
		data.vanswer().match([&](const MTPDpollAnswer &answer) {
			del->answer.option = answer.voption().v;
			del->answer.text = Api::ParseTextWithEntities(
				&_history->session(),
				answer.vtext());
		}, [](const auto &) {
		});
	} else if (type == mtpc_messageActionSuggestedPostApproval) {
		const auto &data = action.c_messageActionSuggestedPostApproval();
		UpdateComponents(HistoryServiceSuggestDecision::Bit());
		const auto decision = Get<HistoryServiceSuggestDecision>();
		decision->price = CreditsAmountFromTL(data.vprice());
		decision->balanceTooLow = data.is_balance_too_low();
		decision->rejected = data.is_rejected();
		decision->rejectComment = qs(data.vreject_comment().value_or_empty());
		decision->date = data.vschedule_date().value_or_empty();
	} else if (type == mtpc_messageActionSuggestedPostSuccess) {
		const auto &data = action.c_messageActionSuggestedPostSuccess();
		UpdateComponents(HistoryServiceSuggestFinish::Bit());
		const auto finish = Get<HistoryServiceSuggestFinish>();
		finish->price = CreditsAmountFromTL(data.vprice());
	} else if (type == mtpc_messageActionSuggestedPostRefund) {
		const auto &data = action.c_messageActionSuggestedPostRefund();
		UpdateComponents(HistoryServiceSuggestFinish::Bit());
		const auto finish = Get<HistoryServiceSuggestFinish>();
		finish->refundType = data.is_payer_initiated()
			? SuggestRefundType::User
			: SuggestRefundType::Admin;
	} else if (type == mtpc_messageActionStarGiftPurchaseOffer) {
		const auto &data = action.c_messageActionStarGiftPurchaseOffer();
		const auto accepted = data.is_accepted();
		const auto rejected = data.is_declined();
		const auto expiresAt = data.vexpires_at().v;
		const auto gift = Api::FromTL(&history()->session(), data.vgift());
		if (const auto unique = gift ? gift->unique : nullptr) {
			auto mask = HistoryMessageSuggestion::Bit();
			const auto actions = computeSuggestionActions(
				accepted,
				rejected,
				expiresAt);
			if (actions != SuggestionActions::None) {
				mask |= HistoryMessageReplyMarkup::Bit();
			}
			UpdateComponents(mask);

			const auto suggestion = Get<HistoryMessageSuggestion>();
			suggestion->price = CreditsAmountFromTL(data.vprice());
			suggestion->date = expiresAt;
			suggestion->accepted = accepted;
			suggestion->rejected = rejected;
			suggestion->gift = unique;

			if (actions != SuggestionActions::None) {
				const auto markup = Get<HistoryMessageReplyMarkup>();
				markup->updateSuggestControls(actions);
			}
		}
	} else if (type == mtpc_messageActionStarGiftPurchaseOfferDeclined) {
		const auto &data = action.c_messageActionStarGiftPurchaseOfferDeclined();
		UpdateComponents(HistoryServiceSuggestFinish::Bit());
		const auto finish = Get<HistoryServiceSuggestFinish>();
		finish->refundType = data.is_expired()
			? SuggestRefundType::Expired
			: SuggestRefundType::User;
		finish->price = CreditsAmountFromTL(data.vprice());
	} else if (type == mtpc_messageActionStarGiftOnchainOffer) {
		UpdateComponents(HistoryServiceGiftOnchainOffer::Bit());
		FillGiftOnchainOffer(
			this,
			action.c_messageActionStarGiftOnchainOffer());
	} else if (type == mtpc_messageActionNoForwardsToggle) {
		AddComponents(HistoryServiceNoForwardsToggle::Bit());
	} else if (type == mtpc_messageActionNoForwardsRequest) {
		const auto &data = action.c_messageActionNoForwardsRequest();
		const auto expired = data.is_expired();
		const auto period = _history->session().appConfig()
			.noForwardsRequestExpirePeriod();
		const auto expiresAt = TimeId(_date + period);
		const auto isExpired = expired
			|| (expiresAt <= base::unixtime::now());
		auto mask = HistoryServiceNoForwardsRequest::Bit();
		const auto actions = (!isExpired && !out())
			? SuggestionActions::NoForwardsRequest
			: SuggestionActions::None;
		if (actions != SuggestionActions::None) {
			mask |= HistoryMessageReplyMarkup::Bit();
		}
		UpdateComponents(mask);
		const auto request = Get<HistoryServiceNoForwardsRequest>();
		request->expired = isExpired;
		request->expiresAt = expiresAt;
		if (actions != SuggestionActions::None) {
			const auto markup = Get<HistoryMessageReplyMarkup>();
			markup->updateSuggestControls(actions);
		}
	} else if (type == mtpc_messageActionChangeCommunity) {
		const auto &data = action.c_messageActionChangeCommunity();
		if (data.vcommunity_id().has_value()) {
			const auto communityId = ChannelId(data.vcommunity_id()->v);
			const auto owner = &_history->owner();
			UpdateComponents(HistoryServiceCommunityAdded::Bit());
			const auto added = Get<HistoryServiceCommunityAdded>();
			added->communityId = communityId;
			added->community = owner->channelLoaded(communityId);
			added->lifetime.destroy();
			if (!added->community) {
				// The community channel isn't loaded yet, re-resolve once it
				// materializes so that both the card and the text appear.
				using Flag = Data::PeerUpdate::Flag;
				owner->session().changes().peerUpdates(
					owner->channel(communityId),
					Flag::Name | Flag::Photo | Flag::Username | Flag::FullInfo
				) | rpl::filter([=] {
					return (owner->channelLoaded(communityId) != nullptr);
				}) | rpl::take(1) | rpl::on_next([=] {
					const auto added = Get<HistoryServiceCommunityAdded>();
					if (!added) {
						return;
					}
					added->community = owner->channelLoaded(communityId);
					setServiceMessageByAction(action);
					owner->requestItemViewRefresh(this);
				}, added->lifetime);
			}
		}
	} else if (type == mtpc_messageActionChatJoinedViaCommunity) {
		const auto &data = action.c_messageActionChatJoinedViaCommunity();
		const auto communityId = ChannelId(data.vcommunity_id().v);
		const auto owner = &_history->owner();
		UpdateComponents(HistoryServiceJoinedViaCommunity::Bit());
		const auto joined = Get<HistoryServiceJoinedViaCommunity>();
		joined->communityId = communityId;
		joined->community = owner->channelLoaded(communityId);
		joined->lifetime.destroy();
		if (!joined->community || joined->community->name().isEmpty()) {
			using Flag = Data::PeerUpdate::Flag;
			owner->session().changes().peerUpdates(
				owner->channel(communityId),
				Flag::Name | Flag::Photo | Flag::Username | Flag::FullInfo
			) | rpl::filter([=] {
				const auto community = owner->channelLoaded(communityId);
				return community && !community->name().isEmpty();
			}) | rpl::take(1) | rpl::on_next([=] {
				const auto joined = Get<HistoryServiceJoinedViaCommunity>();
				if (!joined) {
					return;
				}
				joined->community = owner->channelLoaded(communityId);
				setServiceMessageByAction(action);
				owner->requestItemViewRefresh(this);
			}, joined->lifetime);
		}
	}
	if (const auto replyTo = message.vreply_to()) {
		replyTo->match([&](const MTPDmessageReplyHeader &data) {
			const auto peerId = data.vreply_to_peer_id()
				? peerFromMTP(*data.vreply_to_peer_id())
				: _history->peer->id;
			const auto id = data.vreply_to_msg_id().value_or_empty();
			if (!id) {
				return;
			}
			if (const auto offer = Get<HistoryServiceGiftOnchainOffer>()) {
				offer->originalOfferLink = JumpToMessageClickHandler(
					_history->owner().peer(peerId),
					id,
					fullId());
			} else if (const auto dependent = GetServiceDependentData()) {
				dependent->peerId = (peerId != _history->peer->id)
					? peerId
					: 0;
				dependent->msgId = id;
				dependent->topId = data.vreply_to_top_id().value_or(id);
				dependent->topicPost = data.is_forum_topic()
					|| Has<HistoryServiceTopicInfo>();
				updateServiceDependent();
			}
		}, [](const MTPDmessageReplyStoryHeader &data) {
		});
	}

	const auto savedSublistPeer = message.vsaved_peer_id()
		? peerFromMTP(*message.vsaved_peer_id())
		: PeerId();
	const auto requiresMonoforumPeer = _history->peer->amMonoforumAdmin();
	if (!isBusinessShortcut()
		&& (savedSublistPeer || requiresMonoforumPeer)) {
		AddComponents(HistoryMessageSaved::Bit());
		const auto saved = Get<HistoryMessageSaved>();
		saved->sublistPeerId = savedSublistPeer
			? savedSublistPeer
			: _from->id;
		if (_history->peer->isSelf()) {
			saved->savedMessagesSublist
				= _history->owner().savedMessages().sublist(
					_history->owner().peer(saved->sublistPeerId));
		}
	}

	setServiceMessageByAction(action);
}

void HistoryItem::setMedia(const MTPMessageMedia &media) {
	_media = CreateMedia(this, media);
	checkStoryForwardInfo();
	checkBuyButton();
}

void HistoryItem::checkStoryForwardInfo() {
	if (const auto storyId = _media ? _media->storyId() : FullStoryId()) {
		const auto adding = !Has<HistoryMessageForwarded>();
		if (adding) {
			AddComponents(HistoryMessageForwarded::Bit());
		}
		const auto forwarded = Get<HistoryMessageForwarded>();
		if (forwarded->story || adding) {
			const auto peer = history()->owner().peer(storyId.peer);
			forwarded->story = true;
			forwarded->originalSender = peer;
		}
	} else if (const auto forwarded = Get<HistoryMessageForwarded>()) {
		if (forwarded->story) {
			RemoveComponents(HistoryMessageForwarded::Bit());
		}
	}
}

void HistoryItem::applyServiceDateEdition(const MTPDmessageService &data) {
	const auto date = data.vdate().v;
	if (_date == date) {
		return;
	}
	_date = date;
}

void HistoryItem::setServiceMessageByAction(const MTPmessageAction &action) {
	auto prepareChatAddUserText = [this](const MTPDmessageActionChatAddUser &action) {
		auto result = PreparedServiceText();
		const auto &users = action.vusers().v;
		if (users.size() == 1) {
			auto u = _history->owner().user(users[0].v);
			if (u == _from) {
				result.links.push_back(fromLink());
				result.text = tr::lng_action_user_joined(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					tr::marked);
			} else {
				result.links.push_back(fromLink());
				result.links.push_back(u->createOpenLink());
				result.text = tr::lng_action_add_user(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					lt_user,
					tr::link(u->name(), 2), // Link 2.
					tr::marked);
			}
		} else if (users.isEmpty()) {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_add_user(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_user,
				{ .text = u"somebody"_q },
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			for (auto i = 0, l = int(users.size()); i != l; ++i) {
				auto user = _history->owner().user(users[i].v);
				result.links.push_back(user->createOpenLink());

				auto linkText = tr::link(user->name(), 2 + i);
				if (i == 0) {
					result.text = linkText;
				} else if (i + 1 == l) {
					result.text = tr::lng_action_add_users_and_last(
						tr::now,
						lt_accumulated,
						result.text,
						lt_user,
						linkText,
						tr::marked);
				} else {
					result.text = tr::lng_action_add_users_and_one(
						tr::now,
						lt_accumulated,
						result.text,
						lt_user,
						linkText,
						tr::marked);
				}
			}
			result.text = tr::lng_action_add_users_many(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_users,
				result.text,
				tr::marked);
		}
		return result;
	};

	auto prepareChatJoinedByLink = [this](const MTPDmessageActionChatJoinedByLink &action) {
		auto result = PreparedServiceText();
		result.links.push_back(fromLink());
		result.text = tr::lng_action_user_joined_by_link(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			tr::marked);
		return result;
	};

	auto prepareChatCreate = [this](const MTPDmessageActionChatCreate &action) {
		auto result = PreparedServiceText();
		if (_history->peer->isMonoforum()) {
			result.text = tr::lng_action_created_monoforum(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_created_chat(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_title,
				{ .text = qs(action.vtitle()) },
				tr::marked);
		}
		return result;
	};

	auto prepareChannelCreate = [this](const MTPDmessageActionChannelCreate &action) {
		auto result = PreparedServiceText();
		if (_history->peer->isMonoforum()) {
			result.text = tr::lng_action_created_monoforum(
				tr::now,
				tr::marked);
		} else if (isPost()) {
			result.text = tr::lng_action_created_channel(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_created_chat(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_title,
				{ .text = qs(action.vtitle()) },
				tr::marked);
		}
		return result;
	};

	auto prepareChatDeletePhoto = [&](const MTPDmessageActionChatDeletePhoto &action) {
		auto result = PreparedServiceText();
		if (isPost()) {
			result.text = tr::lng_action_removed_photo_channel(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_removed_photo(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		}
		return result;
	};

	auto prepareChatDeleteUser = [this](const MTPDmessageActionChatDeleteUser &action) {
		auto result = PreparedServiceText();
		if (peerFromUser(action.vuser_id()) == _from->id) {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_user_left(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		} else {
			auto user = _history->owner().user(action.vuser_id().v);
			result.links.push_back(fromLink());
			result.links.push_back(user->createOpenLink());
			result.text = tr::lng_action_kick_user(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_user,
				tr::link(user->name(), 2), // Link 2.
				tr::marked);
		}
		return result;
	};

	auto prepareChatEditPhoto = [this](const MTPDmessageActionChatEditPhoto &action) {
		auto result = PreparedServiceText();
		if (isPost()) {
			result.text = tr::lng_action_changed_photo_channel(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_changed_photo(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		}
		return result;
	};

	auto prepareChatEditTitle = [this](const MTPDmessageActionChatEditTitle &action) {
		auto result = PreparedServiceText();
		if (isPost()) {
			result.text = tr::lng_action_changed_title_channel(
				tr::now,
				lt_title,
				{ .text = (qs(action.vtitle())) },
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_changed_title(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_title,
				{ .text = qs(action.vtitle()) },
				tr::marked);
		}
		return result;
	};

	auto preparePinMessage = [&](const MTPDmessageActionPinMessage &) {
		return preparePinnedText();
	};

	auto prepareGameScore = [&](const MTPDmessageActionGameScore &) {
		return prepareGameScoreText();
	};

	auto preparePhoneCall = [&](const MTPDmessageActionPhoneCall &) -> PreparedServiceText {
		Unexpected("PhoneCall type in setServiceMessageFromMtp.");
	};

	auto preparePaymentSent = [&](const MTPDmessageActionPaymentSent &) {
		return preparePaymentSentText();
	};

	auto prepareGramTransfer = [&](const MTPDmessageActionGramTransfer &) {
		return prepareGramTransferText();
	};

	auto prepareTonConnectRequest = [&](const MTPDmessageActionWalletTonConnectRequest &) {
		return prepareTonConnectRequestText();
	};

	auto prepareStarGiftOnchainOffer = [&](const MTPDmessageActionStarGiftOnchainOffer &) {
		return PrepareGiftOnchainOfferText(this);
	};

	auto prepareNoPaidMessagesTokenUsed = [this](const MTPDmessageActionNoPaidMessagesTokenUsed &) {
		auto result = PreparedServiceText();
		if (out()) {
			result.text = tr::lng_action_you_no_paid_token_used(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_no_paid_token_used(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		}
		return result;
	};

	auto preparePaymentSentMe = [&](const MTPDmessageActionPaymentSentMe &data) {
		auto result = PreparedServiceText();
		result.text = (data.is_recurring_used()
			? tr::lng_action_payment_bot_recurring
			: tr::lng_action_payment_bot_done)(
				tr::now,
				lt_amount,
				AmountAndStarCurrency(data.vtotal_amount().v, qs(data.vcurrency())),
				tr::marked);
		return result;
	};

	auto prepareScreenshotTaken = [this](const MTPDmessageActionScreenshotTaken &) {
		auto result = PreparedServiceText();
		if (out()) {
			result.text = tr::lng_action_you_took_screenshot(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_took_screenshot(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		}
		return result;
	};

	auto prepareCustomAction = [&](const MTPDmessageActionCustomAction &action) {
		auto result = PreparedServiceText();
		result.text = { .text = qs(action.vmessage()) };
		return result;
	};

	auto prepareBotAllowed = [&](const MTPDmessageActionBotAllowed &action) {
		auto result = PreparedServiceText();
		if (action.is_attach_menu()) {
			result.text = {
				tr::lng_action_attach_menu_bot_allowed(tr::now)
			};
		} else if (action.is_from_request()) {
			result.text = {
				tr::lng_action_webapp_bot_allowed(tr::now)
			};
		} else if (const auto app = action.vapp()) {
			const auto bot = history()->peer->asUser();
			const auto botId = bot ? bot->id : PeerId();
			const auto info = history()->owner().processBotApp(botId, *app);
			const auto url = (bot && info)
				? history()->session().createInternalLinkFull(
					bot->username() + '/' + info->shortName)
				: QString();
			result.text = tr::lng_action_bot_allowed_from_app(
				tr::now,
				lt_app,
				(url.isEmpty()
					? TextWithEntities{ u"App"_q }
					: tr::link(info->title, url)),
				tr::marked);
		} else {
			const auto domain = qs(action.vdomain().value_or_empty());
			result.text = tr::lng_action_bot_allowed_from_domain(
				tr::now,
				lt_domain,
				tr::link(domain, u"http://"_q + domain),
				tr::marked);
		}
		return result;
	};

	auto prepareSecureValuesSent = [&](const MTPDmessageActionSecureValuesSent &action) {
		auto result = PreparedServiceText();
		auto documents = QStringList();
		for (const auto &type : action.vtypes().v) {
			documents.push_back([&] {
				switch (type.type()) {
				case mtpc_secureValueTypePersonalDetails:
					return tr::lng_action_secure_personal_details(tr::now);
				case mtpc_secureValueTypePassport:
				case mtpc_secureValueTypeDriverLicense:
				case mtpc_secureValueTypeIdentityCard:
				case mtpc_secureValueTypeInternalPassport:
					return tr::lng_action_secure_proof_of_identity(tr::now);
				case mtpc_secureValueTypeAddress:
					return tr::lng_action_secure_address(tr::now);
				case mtpc_secureValueTypeUtilityBill:
				case mtpc_secureValueTypeBankStatement:
				case mtpc_secureValueTypeRentalAgreement:
				case mtpc_secureValueTypePassportRegistration:
				case mtpc_secureValueTypeTemporaryRegistration:
					return tr::lng_action_secure_proof_of_address(tr::now);
				case mtpc_secureValueTypePhone:
					return tr::lng_action_secure_phone(tr::now);
				case mtpc_secureValueTypeEmail:
					return tr::lng_action_secure_email(tr::now);
				}
				Unexpected("Type in prepareSecureValuesSent.");
			}());
		};
		result.links.push_back(_history->peer->createOpenLink());
		result.text = tr::lng_action_secure_values_sent(
			tr::now,
			lt_user,
			tr::link(_history->peer->name(), QString()), // Link 1.
			lt_documents,
			{ .text = documents.join(", ") },
			tr::marked);
		return result;
	};

	auto prepareContactSignUp = [this](const MTPDmessageActionContactSignUp &data) {
		auto result = PreparedServiceText();
		result.links.push_back(fromLink());
		result.text = tr::lng_action_user_registered(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			tr::marked);
		return result;
	};

	auto prepareProximityReached = [this](const MTPDmessageActionGeoProximityReached &action) {
		auto result = PreparedServiceText();
		const auto fromId = peerFromMTP(action.vfrom_id());
		const auto fromPeer = _history->owner().peer(fromId);
		const auto toId = peerFromMTP(action.vto_id());
		const auto toPeer = _history->owner().peer(toId);
		const auto selfId = _from->session().userPeerId();
		const auto distanceMeters = action.vdistance().v;
		const auto distance = [&] {
			if (distanceMeters >= 1000) {
				const auto km = (10 * (distanceMeters / 10)) / 1000.;
				return tr::lng_action_proximity_distance_km(
					tr::now,
					lt_count,
					km);
			} else {
				return tr::lng_action_proximity_distance_m(
					tr::now,
					lt_count,
					distanceMeters);
			}
		}();
		result.text = [&] {
			if (fromId == selfId) {
				result.links.push_back(toPeer->createOpenLink());
				return tr::lng_action_you_proximity_reached(
					tr::now,
					lt_distance,
					{ .text = distance },
					lt_user,
					tr::link(toPeer->name(), QString()), // Link 1.
					tr::marked);
			} else if (toId == selfId) {
				result.links.push_back(fromPeer->createOpenLink());
				return tr::lng_action_proximity_reached_you(
					tr::now,
					lt_from,
					tr::link(fromPeer->name(), QString()), // Link 1.
					lt_distance,
					{ .text = distance },
					tr::marked);
			} else {
				result.links.push_back(fromPeer->createOpenLink());
				result.links.push_back(toPeer->createOpenLink());
				return tr::lng_action_proximity_reached(
					tr::now,
					lt_from,
					tr::link(fromPeer->name(), 1), // Link 1.
					lt_distance,
					{ .text = distance },
					lt_user,
					tr::link(toPeer->name(), 2), // Link 2.
					tr::marked);
			}
		}();
		return result;
	};

	auto prepareGroupCall = [this](const MTPDmessageActionGroupCall &action) {
		auto result = PreparedServiceText();
		if (const auto duration = action.vduration()) {
			const auto seconds = duration->v;
			const auto days = seconds / 86400;
			const auto hours = seconds / 3600;
			const auto minutes = seconds / 60;
			auto text = (days > 1)
				? tr::lng_days(tr::now, lt_count, days)
				: (hours > 1)
				? tr::lng_hours(tr::now, lt_count, hours)
				: (minutes > 1)
				? tr::lng_minutes(tr::now, lt_count, minutes)
				: tr::lng_seconds(tr::now, lt_count, seconds);
			if (_history->peer->isBroadcast()) {
				result.text = tr::lng_action_group_call_finished(
					tr::now,
					lt_duration,
					{ .text = text },
					tr::marked);
			} else {
				result.links.push_back(fromLink());
				result.text = tr::lng_action_group_call_finished_group(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					lt_duration,
					{ .text = text },
					tr::marked);
			}
			return result;
		}
		if (_history->peer->isBroadcast()) {
			result.text = tr::lng_action_group_call_started_channel(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_group_call_started_group(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		}
		return result;
	};

	auto prepareInviteToGroupCall = [this](const MTPDmessageActionInviteToGroupCall &action) {
		const auto callId = CallIdFromInput(action.vcall());
		const auto owner = &_history->owner();
		const auto peer = _history->peer;
		for (const auto &id : action.vusers().v) {
			const auto user = owner->user(id.v);
			if (callId) {
				owner->registerInvitedToCallUser(callId, peer, user, false);
			}
		};
		const auto linkCallId = PeerHasThisCall(peer, callId).value_or(false)
			? callId
			: 0;
		return prepareInvitedToCallText(
			ParseInvitedToCallUsers(this, action.vusers().v),
			linkCallId);
	};

	auto prepareSetMessagesTTL = [this](const MTPDmessageActionSetMessagesTTL &action) {
		auto result = PreparedServiceText();
		const auto period = action.vperiod().v;
		const auto duration = (period == 5)
			? u"5 seconds"_q
			: Ui::FormatTTL(period);
		if (const auto from = action.vauto_setting_from(); from && period) {
			if (const auto peer = _from->owner().peer(peerFromUser(*from))) {
				result.text = (peer->id == peer->session().userPeerId())
					? tr::lng_action_ttl_global_me(
						tr::now,
						lt_duration,
						{ .text = duration },
						tr::marked)
					: tr::lng_action_ttl_global(
						tr::now,
						lt_from,
						tr::link(peer->name(), 1), // Link 1.
						lt_duration,
						{ .text = duration },
						tr::marked);
				return result;
			}
		}
		if (isPost()) {
			if (!period) {
				result.text = tr::lng_action_ttl_removed_channel(
					tr::now,
					tr::marked);
			} else {
				result.text = tr::lng_action_ttl_changed_channel(
					tr::now,
					lt_duration,
					{ .text = duration },
					tr::marked);
			}
		} else if (_from->isSelf()) {
			if (!period) {
				result.text = tr::lng_action_ttl_removed_you(
					tr::now,
					tr::marked);
			} else {
				result.text = tr::lng_action_ttl_changed_you(
					tr::now,
					lt_duration,
					{ .text = duration },
					tr::marked);
			}
		} else {
			result.links.push_back(fromLink());
			if (!period) {
				result.text = tr::lng_action_ttl_removed(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					tr::marked);
			} else {
				result.text = tr::lng_action_ttl_changed(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					lt_duration,
					{ .text = duration },
					tr::marked);
			}
		}
		return result;
	};

	auto prepareGroupCallScheduled = [&](const MTPDmessageActionGroupCallScheduled &data) {
		return prepareCallScheduledText(data.vschedule_date().v);
	};

	auto prepareSetChatTheme = [this](const MTPDmessageActionSetChatTheme &action) {
		auto result = PreparedServiceText();
		action.vtheme().match([&](const MTPDchatTheme &data) {
			const auto text = qs(data.vemoticon());
			if (!text.isEmpty()) {
				if (_from->isSelf()) {
					result.text = tr::lng_action_you_theme_changed(
						tr::now,
						lt_emoji,
						{ .text = text },
						tr::marked);
				} else {
					result.links.push_back(fromLink());
					result.text = tr::lng_action_theme_changed(
						tr::now,
						lt_from,
						fromLinkText(), // Link 1.
						lt_emoji,
						{ .text = text },
						tr::marked);
				}
			} else {
				if (_from->isSelf()) {
					result.text = tr::lng_action_you_theme_disabled(
						tr::now,
						tr::marked);
				} else {
					result.links.push_back(fromLink());
					result.text = tr::lng_action_theme_disabled(
						tr::now,
						lt_from,
						fromLinkText(), // Link 1.
						tr::marked);
				}
			}
		}, [&](const MTPDchatThemeUniqueGift &data) {
			data.vgift().match([&](const MTPDstarGiftUnique &data) {
				const auto giftName = tr::bold(qs(data.vtitle())
					+ u" #"_q
					+ QString::number(data.vnum().v));
				if (_from->isSelf()) {
					result.text = tr::lng_action_you_gift_theme_changed(
						tr::now,
						lt_name,
						giftName,
						tr::marked);
				} else {
					result.links.push_back(fromLink());
					result.text = tr::lng_action_gift_theme_changed(
						tr::now,
						lt_from,
						fromLinkText(),
						lt_name,
						giftName,
						tr::marked);
				}
			}, [](const MTPDstarGift &) {
			});
		});
		return result;
	};

	auto prepareChatJoinedByRequest = [this](const MTPDmessageActionChatJoinedByRequest &action) {
		auto result = PreparedServiceText();
		result.links.push_back(fromLink());
		result.text = tr::lng_action_user_joined_by_request(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			tr::marked);
		return result;
	};

	auto prepareChatJoinedViaCommunity = [this](
			const MTPDmessageActionChatJoinedViaCommunity &action) {
		auto result = PreparedServiceText();
		result.links.push_back(fromLink());
		const auto joined = Get<HistoryServiceJoinedViaCommunity>();
		const auto community = (joined && joined->community)
			? joined->community
			: _history->owner().channelLoaded(
				ChannelId(action.vcommunity_id().v));
		if (community && !community->name().isEmpty()) {
			result.links.push_back(community->createOpenLink());
			result.text = tr::lng_action_user_joined_via_community(
				tr::now,
				lt_from,
				fromLinkText(),
				lt_community,
				tr::link(community->name(), 2),
				tr::marked);
		} else {
			result.text = tr::lng_action_user_joined_via_community_unknown(
				tr::now,
				lt_from,
				fromLinkText(),
				tr::marked);
		}
		return result;
	};

	auto prepareWebViewDataSent = [](const MTPDmessageActionWebViewDataSent &action) {
		auto result = PreparedServiceText();
		result.text = tr::lng_action_webview_data_done(
			tr::now,
			lt_text,
			{ .text = qs(action.vtext()) },
			tr::marked);
		return result;
	};

	auto prepareGiftPremium = [&](
			const MTPDmessageActionGiftPremium &action) {
		const auto session = &_history->session();
		const auto isSelf = _from->isSelf();
		const auto peer = isSelf ? _history->peer : _from;
		session->giftBoxStickersPacks().load();
		return PrepareGiftCostText(
			_from,
			peer,
			isSelf,
			action.vamount().v,
			qs(action.vcurrency()));
	};

	auto prepareTopicCreate = [&](const MTPDmessageActionTopicCreate &action) {
		auto result = PreparedServiceText();
		const auto topicUrl = UrlClickHandler::EncodeInternalWrappedUrl(
			u"https://t.me/c/%1/%2"_q
				.arg(peerToChannel(_history->peer->id).bare)
				.arg(id.bare));
		result.text = tr::lng_action_topic_created(
			tr::now,
			lt_topic,
			tr::link(
				Data::ForumTopicIconWithTitle(
					id,
					action.vicon_emoji_id().value_or_empty(),
					qs(action.vtitle())),
				topicUrl),
			tr::marked);
		return result;
	};

	auto prepareTopicEdit = [&](const MTPDmessageActionTopicEdit &action) {
		auto result = PreparedServiceText();
		const auto linkText = history()->peer->isBot()
			? tr::lng_action_topic_bot_thread(tr::now)
			: tr::lng_action_topic_placeholder(tr::now);
		if (const auto closed = action.vclosed()) {
			result.links.push_back(fromLink());
			result.text = (mtpIsTrue(*closed)
				? tr::lng_action_topic_closed_inside_by(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					tr::marked)
				: tr::lng_action_topic_reopened_inside_by(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					tr::marked));
		} else if (const auto hidden = action.vhidden()) {
			result.text = { mtpIsTrue(*hidden)
				? tr::lng_action_topic_hidden_inside(tr::now)
				: tr::lng_action_topic_unhidden_inside(tr::now) };
		} else if (!action.vtitle()) {
			if (const auto icon = action.vicon_emoji_id()) {
				if (const auto iconId = icon->v) {
					result.links.push_back(fromLink());
					result.text = tr::lng_action_topic_icon_changed(
						tr::now,
						lt_from,
						fromLinkText(), // Link 1.
						lt_link,
						{ linkText },
						lt_emoji,
						Data::SingleCustomEmoji(iconId),
						tr::marked);
				} else {
					result.links.push_back(fromLink());
					result.text = tr::lng_action_topic_icon_removed(
						tr::now,
						lt_from,
						fromLinkText(), // Link 1.
						lt_link,
						{ linkText },
						tr::marked);
				}
			}
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_topic_renamed(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_link,
				{ linkText },
				lt_title,
				Data::ForumTopicIconWithTitle(
					topicRootId(),
					action.vicon_emoji_id().value_or_empty(),
					qs(*action.vtitle())),
				tr::marked);
		}
		if (result.text.empty()) {
			result.text = { tr::lng_message_empty(tr::now) };
		}
		return result;
	};

	auto prepareSuggestProfilePhoto = [this](const MTPDmessageActionSuggestProfilePhoto &action) {
		auto result = PreparedServiceText{};
		const auto isSelf = (_from->id == _from->session().userPeerId());
		const auto isVideo = action.vphoto().match([&](const MTPDphoto &data) {
			return data.vvideo_sizes().has_value()
				&& !data.vvideo_sizes()->v.isEmpty();
		}, [](const MTPDphotoEmpty &) {
			return false;
		});
		const auto peer = isSelf ? history()->peer : _from;
		const auto user = peer->asUser();
		const auto name = (user && !user->firstName.isEmpty())
			? user->firstName
			: peer->name();
		result.links.push_back(peer->createOpenLink());
		result.text = (isSelf
			? (isVideo
				? tr::lng_action_suggested_video_me
				: tr::lng_action_suggested_photo_me)
			: (isVideo
				? tr::lng_action_suggested_video
				: tr::lng_action_suggested_photo))(
				tr::now,
				lt_user,
				tr::link(name, 1), // Link 1.
				tr::marked);
		return result;
	};

	auto prepareRequestedPeer = [&](
			const MTPDmessageActionRequestedPeer &action) {
		auto result = PreparedServiceText{};
		result.links.push_back(history()->peer->createOpenLink());

		const auto &list = action.vpeers().v;
		for (auto i = 0, count = int(list.size()); i != count; ++i) {
			const auto id = peerFromMTP(list[i]);

			auto user = _history->owner().peer(id);
			result.links.push_back(user->createOpenLink());

			auto linkText = tr::link(user->name(), 2 + i);
			if (i == 0) {
				result.text = linkText;
			} else if (i + 1 == count) {
				result.text = tr::lng_action_add_users_and_last(
					tr::now,
					lt_accumulated,
					result.text,
					lt_user,
					linkText,
					tr::marked);
			} else {
				result.text = tr::lng_action_add_users_and_one(
					tr::now,
					lt_accumulated,
					result.text,
					lt_user,
					linkText,
					tr::marked);
			}
		}

		result.text = tr::lng_action_shared_chat_with_bot(
			tr::now,
			lt_chat,
			result.text,
			lt_bot,
			tr::link(history()->peer->name(), 1),
			tr::marked);
		return result;
	};

	auto prepareSetChatWallPaper = [&](
			const MTPDmessageActionSetChatWallPaper &action) {
		const auto isSelf = (_from->id == _from->session().userPeerId());
		const auto same = action.is_same();
		const auto both = action.is_for_both();
		const auto peer = isSelf ? history()->peer : _from;
		const auto user = peer->asUser();
		const auto name = (user && !user->firstName.isEmpty())
			? user->firstName
			: peer->name();
		auto result = PreparedServiceText{};
		if (!isSelf) {
			result.links.push_back(peer->createOpenLink());
		}
		result.text = isSelf
			? ((!same && both)
				? tr::lng_action_set_wallpaper_both_me(
					tr::now,
					lt_user,
					tr::link(tr::bold(name), 1),
					tr::marked)
				: (same
					? tr::lng_action_set_same_wallpaper_me
					: tr::lng_action_set_wallpaper_me)(
						tr::now,
						tr::marked))
			: (same
				? tr::lng_action_set_same_wallpaper
				: tr::lng_action_set_wallpaper)(
					tr::now,
					lt_user,
					tr::link(tr::bold(name), 1),
					tr::marked);
		return result;
	};

	auto prepareGiftCode = [&](const MTPDmessageActionGiftCode &action) {
		auto result = PreparedServiceText();
		_history->session().giftBoxStickersPacks().load();
		if (const auto boosted = action.vboost_peer()) {
			result.text = {
				(action.is_unclaimed()
					? tr::lng_prize_unclaimed_about
					: action.is_via_giveaway()
					? tr::lng_prize_about
					: tr::lng_prize_gift_about)(
						tr::now,
						lt_channel,
						_from->owner().peer(
							peerFromMTP(*action.vboost_peer()))->name()),
			};
		} else {
			const auto isSelf = (_from->id == _from->session().userPeerId());
			const auto peer = isSelf ? _history->peer : _from;
			const auto cost = AmountAndStarCurrency(
				action.vamount().value_or_empty(),
				qs(action.vcurrency().value_or_empty()));
			result.links.push_back(peer->createOpenLink());
			result.text = isSelf
				? tr::lng_action_gift_sent(tr::now,
					lt_cost,
					cost,
					tr::marked)
				: tr::lng_action_gift_received(
					tr::now,
					lt_user,
					tr::link(peer->shortName(), 1), // Link 1.
					lt_cost,
					cost,
					tr::marked);

		}
		return result;
	};

	auto prepareGiveawayLaunch = [&](const MTPDmessageActionGiveawayLaunch &action) {
		const auto credits = action.vstars().value_or_empty();
		auto result = PreparedServiceText();
		result.links.push_back(fromLink());
		result.text = credits
			? (_history->peer->isMegagroup()
				? tr::lng_action_giveaway_credits_started_group
				: tr::lng_action_giveaway_credits_started)(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					lt_amount,
					tr::lng_action_giveaway_credits_started_amount(
						tr::now,
						lt_count_decimal,
						float64(credits),
						tr::bold),
					tr::marked)
			: (_history->peer->isMegagroup()
				? tr::lng_action_giveaway_started_group
				: tr::lng_action_giveaway_started)(
					tr::now,
					lt_from,
					fromLinkText(), // Link 1.
					tr::marked);
		return result;
	};

	auto prepareGiveawayResults = [&](const MTPDmessageActionGiveawayResults &action) {
		auto result = PreparedServiceText();
		const auto winners = action.vwinners_count().v;
		const auto unclaimed = action.vunclaimed_count().v;
		const auto credits = action.is_stars();
		result.text = {
			(!winners
				? tr::lng_action_giveaway_results_none(tr::now)
				: (credits && unclaimed)
				? tr::lng_action_giveaway_results_credits_some(tr::now)
				: (!credits && unclaimed)
				? tr::lng_action_giveaway_results_some(tr::now)
				: (credits && !unclaimed)
				? tr::lng_action_giveaway_results_credits(
					tr::now,
					lt_count,
					winners)
				: tr::lng_action_giveaway_results(tr::now, lt_count, winners))
		};
		return result;
	};

	auto prepareBoostApply = [&](const MTPDmessageActionBoostApply &action) {
		auto result = PreparedServiceText();
		const auto boosts = action.vboosts().v;
		const auto isSelf = (_from->id == _from->session().userPeerId());
		result.links.push_back(fromLink());
		result.text = isSelf
			? tr::lng_action_boost_apply_me(tr::now, tr::marked)
			: tr::lng_action_boost_apply(
				tr::now,
				lt_count,
				boosts,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		const auto channel = _history->peer->asChannel();
		setCustomServiceLink(std::make_shared<LambdaClickHandler>([=](
				ClickContext context) {
			const auto my = context.other.value<ClickHandlerContext>();
			const auto weak = my.sessionWindow;
			if (const auto strong = channel ? weak.get() : nullptr) {
				strong->resolveBoostState(channel);
			}
		}));
		return result;
	};
	auto preparePaymentRefunded = [&](const MTPDmessageActionPaymentRefunded &action) {
		auto result = PreparedServiceText();
		const auto refund = Get<HistoryServicePaymentRefund>();
		Assert(refund != nullptr);
		Assert(refund->peer != nullptr);

		const auto amount = refund->amount;
		const auto currency = refund->currency;
		result.links.push_back(refund->peer->createOpenLink());
		result.text = tr::lng_action_payment_refunded(
			tr::now,
			lt_peer,
			tr::link(refund->peer->name(), 1), // Link 1.
			lt_amount,
			AmountAndStarCurrency(amount, currency),
			tr::marked);
		return result;
	};

	auto prepareGiftStars = [&](
			const MTPDmessageActionGiftStars &action) {
		const auto isSelf = (_from->id == _from->session().userPeerId());
		const auto peer = isSelf ? _history->peer : _from;
		_history->session().giftBoxStickersPacks().load();
		return PrepareGiftCostText(
			_from,
			peer,
			isSelf,
			action.vamount().v,
			qs(action.vcurrency()));
	};

	auto prepareGiftTon = [&](
			const MTPDmessageActionGiftTon &action) {
		const auto isSelf = (_from->id == _from->session().userPeerId());
		const auto peer = isSelf ? _history->peer : _from;
		_history->session().giftBoxStickersPacks().tonLoad();
		return PrepareGiftCostText(
			_from,
			peer,
			isSelf,
			action.vamount().v,
			qs(action.vcurrency()));
	};

	auto prepareGiftPrize = [&](
			const MTPDmessageActionPrizeStars &action) {
		auto result = PreparedServiceText();
		_history->session().giftBoxStickersPacks().load();
		result.text = {
			(action.is_unclaimed()
				? tr::lng_prize_unclaimed_about
				: tr::lng_prize_about)(
					tr::now,
					lt_channel,
					_from->owner().peer(
						peerFromMTP(action.vboost_peer()))->name()),
		};
		return result;
	};

	auto prepareStarGift = [&](
			const MTPDmessageActionStarGift &action) {
		auto result = PreparedServiceText();
		const auto upgradeGifted = action.is_prepaid_upgrade();
		const auto upgradeSeparate = action.is_upgrade_separate();
		const auto isSelf = _from->isSelf();
		const auto peer = isSelf ? _history->peer : _from;
		const auto stars = action.vgift().match([&](
				const MTPDstarGift &data) {
			return upgradeGifted
				? uint64(action.vupgrade_stars().value_or_empty())
				: upgradeSeparate
				? uint64(data.vstars().v)
				: (uint64(data.vstars().v)
					+ uint64(action.vupgrade_stars().value_or_empty()));
		}, [](const MTPDstarGiftUnique &) {
			return uint64();
		});
		if (!stars) {
			if (!isSelf) {
				result.links.push_back(peer->createOpenLink());
			}
			result.text = isSelf
				? tr::lng_action_gift_unique_sent(
					tr::now,
					tr::marked)
				: tr::lng_action_gift_unique_received(
					tr::now,
					lt_user,
					tr::link(peer->shortName(), 1), // Link 1.
					tr::marked);
			return result;
		}
		const auto cost = TextWithEntities{
			tr::lng_action_gift_for_stars(tr::now, lt_count, stars),
		};
		const auto giftPeer = action.vpeer()
			? peerFromMTP(*action.vpeer())
			: PeerId();
		const auto service = _from->isServiceUser();
		const auto toChannel = service && peerIsChannel(giftPeer);
		const auto anonymous = service && !toChannel;
		if (toChannel) {
			const auto fromId = action.vfrom_id()
				? peerFromMTP(*action.vfrom_id())
				: PeerId();
			const auto from = fromId
				? peer->owner().peer(fromId).get()
				: nullptr;
			const auto channel = peer->owner().channel(
				peerToChannel(giftPeer));
			if (!from || from->isSelf()) {
				result.links.push_back(channel->createOpenLink());
				if (upgradeGifted) {
					result.text = tr::lng_action_gift_sent_upgrade_self_channel(
						tr::now,
						lt_cost,
						cost,
						lt_name,
						tr::link(channel->name(), 1),
						tr::marked);
				} else {
					result.text = tr::lng_action_gift_sent_self_channel(
							tr::now,
							lt_name,
							tr::link(channel->name(), 1),
							lt_cost,
							cost,
							tr::marked);
				}
			} else {
				result.links.push_back(from->createOpenLink());
				result.links.push_back(channel->createOpenLink());
				if (upgradeGifted) {
					result.text = tr::lng_action_gift_sent_upgrade_self_other(
						tr::now,
						lt_cost,
						cost,
						lt_name,
						tr::link(channel->name(), 2),
						lt_user,
						tr::link(from->shortName(), 1),
						tr::marked);
				} else {
					result.text = tr::lng_action_gift_sent_channel(
						tr::now,
						lt_user,
						tr::link(from->shortName(), 1),
						lt_name,
						tr::link(channel->name(), 2),
						lt_cost,
						cost,
						tr::marked);
				}
			}
		} else if (anonymous || _history->peer->isSelf()) {
			result.text = (action.is_auction_acquired()
				? tr::lng_action_gift_auction_won
				: anonymous
				? tr::lng_action_gift_received_anonymous
				: tr::lng_action_gift_self_bought)(
					tr::now,
					lt_cost,
					cost,
					tr::marked);
		} else if (upgradeGifted) {
			// Who sent the gift.
			const auto fromId = action.vfrom_id()
				? peerFromMTP(*action.vfrom_id())
				: PeerId();
			const auto from = fromId
				? peer->owner().peer(fromId).get()
				: nullptr;
			if (isSelf) {
				result.links.push_back(peer->createOpenLink());
				if (!from || from->isSelf()) {
					result.text = tr::lng_action_gift_sent_upgrade_self(
						tr::now,
						lt_cost,
						cost,
						tr::marked);
				} else {
					result.links.push_back(from->createOpenLink());
					result.text = tr::lng_action_gift_sent_upgrade_self_other(
						tr::now,
						lt_cost,
						cost,
						lt_name,
						tr::link(peer->shortName(), 1),
						lt_user,
						tr::link(from->shortName(), 2),
						tr::marked);
				}
			} else {
				result.links.push_back(peer->createOpenLink());
				if (from && from != peer && !from->isSelf()) {
					result.links.push_back(from->createOpenLink());
					result.text = tr::lng_action_gift_sent_upgrade_other(
						tr::now,
						lt_from,
						tr::link(peer->shortName(), 1),
						lt_cost,
						cost,
						lt_user,
						tr::link(from->shortName(), 2),
						tr::marked);
				} else {
					result.text = tr::lng_action_gift_sent_upgrade(
						tr::now,
						lt_from,
						tr::link(peer->shortName(), 1),
						lt_cost,
						cost,
						tr::marked);
				}
			}
		} else {
			if (!isSelf) {
				result.links.push_back(peer->createOpenLink());
			}
			result.text = isSelf
				? tr::lng_action_gift_sent(
					tr::now,
					lt_cost,
					cost,
					tr::marked)
				: tr::lng_action_gift_received(
					tr::now,
					lt_user,
					tr::link(peer->shortName(), 1), // Link 1.
					lt_cost,
					cost,
					tr::marked);
		}
		return result;
	};

	auto prepareStarGiftUnique = [&](
			const MTPDmessageActionStarGiftUnique &action) {
		auto result = PreparedServiceText();
		const auto isSelf = _from->isSelf();
		const auto resale = CreditsAmountFromTL(action.vresale_amount());
		const auto fromOffer = action.is_from_offer();
		const auto resaleCost = !resale
			? tr::marked()
			: tr::marked(PrepareCreditsAmountText(resale));
		const auto giftPeer = action.vpeer()
			? peerFromMTP(*action.vpeer())
			: PeerId();
		const auto service = _from->isServiceUser();
		const auto toChannel = service && peerIsChannel(giftPeer);
		const auto upgradeHelped = action.is_prepaid_upgrade();
		const auto peer = isSelf ? _history->peer : _from;
		const auto fromId = action.vfrom_id()
			? peerFromMTP(*action.vfrom_id())
			: PeerId();
		const auto from = fromId ? peer->owner().peer(fromId) : peer;
		if (toChannel) {
			const auto channel = peer->owner().channel(
				peerToChannel(giftPeer));
			if (!from->isServiceUser() && !from->isSelf()) {
				result.links.push_back(from->createOpenLink());
				if (resale) {
					result.links.push_back(channel->createOpenLink());
				}
				result.text = resale
					? tr::lng_action_gift_sent_channel(
						tr::now,
						lt_user,
						tr::link(from->shortName(), 1),
						lt_name,
						tr::link(channel->name(), 2),
						lt_cost,
						resaleCost,
						tr::marked)
					: (action.is_upgrade()
						? tr::lng_action_gift_upgraded_channel
						: tr::lng_action_gift_transferred_channel)(
							tr::now,
							lt_user,
							tr::link(from->shortName(), 1),
							lt_channel,
							tr::link(channel->name(), 2),
							tr::marked);
			} else {
				result.text = resale
					? tr::lng_action_gift_sent_self_channel(
						tr::now,
						lt_name,
						tr::link(channel->name(), 1),
						lt_cost,
						resaleCost,
						tr::marked)
					: (from->isServiceUser()
						? tr::lng_action_gift_transferred_unknown_channel
						: action.is_upgrade()
						? tr::lng_action_gift_upgraded_self_channel
						: tr::lng_action_gift_transferred_self_channel)(
							tr::now,
							lt_channel,
							tr::link(channel->name(), 1),
							tr::marked);
			}
			result.links.push_back(channel->createOpenLink());
		} else {
			if (upgradeHelped) {
				result.links.push_back(peer->createOpenLink());
				if (isSelf) {
					result.text = tr::lng_action_gift_upgraded_helped_self(
						tr::now,
						lt_user,
						tr::link(peer->shortName(), 1),
						tr::marked);
				} else {
					result.text = tr::lng_action_gift_upgraded_helped(
						tr::now,
						lt_user,
						tr::link(peer->shortName(), 1),
						tr::marked);
				}
			} else if (!from->isServiceUser() && !_history->peer->isSelf()) {
				if (!resale || !isSelf) {
					result.links.push_back(from->createOpenLink());
				}
				result.text = fromOffer
					? (isSelf
						? tr::lng_action_gift_sent_sold(
							tr::now,
							lt_cost,
							resaleCost,
							tr::marked)
						: tr::lng_action_gift_received_sold(
							tr::now,
							lt_user,
							tr::link(peer->shortName(), 1), // Link 1.
							lt_cost,
							resaleCost,
							tr::marked))
					: resale
					? (isSelf
						? tr::lng_action_gift_sent(
							tr::now,
							lt_cost,
							resaleCost,
							tr::marked)
						: tr::lng_action_gift_received(
							tr::now,
							lt_user,
							tr::link(peer->shortName(), 1), // Link 1.
							lt_cost,
							resaleCost,
							tr::marked))
					: (action.is_upgrade()
						? (isSelf
							? tr::lng_action_gift_upgraded_mine
							: tr::lng_action_gift_upgraded)
						: (isSelf
							? tr::lng_action_gift_transferred_mine
							: tr::lng_action_gift_transferred))(
								tr::now,
								lt_user,
								tr::link(from->shortName(), 1),
								tr::marked);
			} else if (action.is_assigned() && !resale) {
				const auto gift = Api::FromTL(
					&history()->session(),
					action.vgift());
				result.text = tr::lng_action_gift_displayed_self(
					tr::now,
					lt_name,
					TextWithEntities{ (gift && gift->unique)
						? Data::UniqueGiftName(*gift->unique)
						: QString(),
					},
					tr::marked);
			} else if (action.is_craft()) {
				result.text = tr::lng_action_gift_crafted(
					tr::now,
					tr::marked);
			} else {
				result.text = resale
					? tr::lng_action_gift_self_bought(
						tr::now,
						lt_cost,
						resaleCost,
						tr::marked)
					: (from->isServiceUser()
						? tr::lng_action_gift_transferred_unknown
						: action.is_upgrade()
						? tr::lng_action_gift_upgraded_self
						: tr::lng_action_gift_transferred_self)(
							tr::now,
							tr::marked);
			}
		}
		return result;
	};

	auto preparePaidMessagesRefunded = [&](const MTPDmessageActionPaidMessagesRefunded &action) {
		auto result = PreparedServiceText();
		const auto sublist = _history->amMonoforumAdmin()
			? savedSublist()
			: nullptr;
		const auto recipient = sublist
			? sublist->sublistPeer().get()
			: _history->peer.get();
		if (_from->isSelf() || sublist) {
			result.links.push_back(recipient->createOpenLink());
			result.text = tr::lng_action_paid_message_refund_self(
				tr::now,
				lt_count,
				action.vstars().v,
				lt_name,
				tr::link(recipient->shortName(), 1),
				tr::marked);
		} else {
			result.links.push_back(_from->createOpenLink());
			result.text = tr::lng_action_paid_message_refund(
				tr::now,
				lt_count,
				action.vstars().v,
				lt_from,
				tr::link(_from->shortName(), 1),
				tr::marked);
		}
		return result;
	};

	auto preparePaidMessagesPrice = [&](const MTPDmessageActionPaidMessagesPrice &action) {
		const auto stars = action.vstars().v;
		const auto broadcastAllowed = action.is_broadcast_messages_allowed();
		auto result = PreparedServiceText();
		result.text = _history->peer->isBroadcast()
			? (stars > 0
				? tr::lng_action_direct_messages_paid(
					tr::now,
					lt_count,
					stars,
					tr::marked)
				: broadcastAllowed
				? tr::lng_action_direct_messages_enabled(
					tr::now,
					tr::marked)
				: tr::lng_action_direct_messages_disabled(
					tr::now,
					tr::marked))
			: stars
			? tr::lng_action_message_price_paid(
				tr::now,
				lt_count,
				stars,
				tr::marked)
			: tr::lng_action_message_price_free(
				tr::now,
				tr::marked);
		return result;
	};

	auto prepareTodoCompletions = [&](const MTPDmessageActionTodoCompletions &) {
		return prepareTodoCompletionsText();
	};

	auto prepareTodoAppendTasks = [&](const MTPDmessageActionTodoAppendTasks &) {
		return prepareTodoAppendTasksText();
	};

	auto preparePollAppendAnswer = [&](const MTPDmessageActionPollAppendAnswer &) {
		return preparePollAppendAnswerText();
	};

	auto preparePollDeleteAnswer = [&](const MTPDmessageActionPollDeleteAnswer &) {
		return preparePollDeleteAnswerText();
	};

	auto prepareSuggestedPostApproval = [&](const MTPDmessageActionSuggestedPostApproval &data) {
		return PreparedServiceText{ { data.is_rejected()
			? tr::lng_action_post_rejected(tr::now)
			: data.is_balance_too_low()
			? tr::lng_action_not_enough_funds(tr::now)
			: tr::lng_suggest_action_agreement(tr::now) } };
	};

	auto prepareSuggestedPostSuccess = [&](const MTPDmessageActionSuggestedPostSuccess &data) {
		const auto price = CreditsAmountFromTL(&data.vprice());
		auto result = PreparedServiceText();
		result.links.push_back(_from->createOpenLink());
		result.text = (price.stars()
			? tr::lng_action_suggest_success_stars
			: tr::lng_action_suggest_success_ton)(
				tr::now,
				lt_count_decimal,
				price.value(),
				lt_from,
				tr::link(_from->shortName(), 1),
				tr::marked);
		return result;
	};

	auto prepareSuggestedPostRefund = [&](const MTPDmessageActionSuggestedPostRefund &data) {
		return PreparedServiceText{ { data.is_payer_initiated()
			? tr::lng_action_suggest_refund_user(tr::now)
			: tr::lng_action_suggest_refund_admin(tr::now)
		} };
	};

	auto prepareConferenceCall = [&](const MTPDmessageActionConferenceCall &) -> PreparedServiceText {
		Unexpected("PhoneCall type in setServiceMessageFromMtp.");
	};

	auto prepareSuggestBirthday = [&](const MTPDmessageActionSuggestBirthday &action) {
		auto result = PreparedServiceText{};
		const auto isSelf = (_from->id == _from->session().userPeerId());
		const auto peer = isSelf ? history()->peer : _from;
		const auto user = peer->asUser();
		const auto name = (user && !user->firstName.isEmpty())
			? user->firstName
			: peer->name();
		result.links.push_back(peer->createOpenLink());
		result.text = (isSelf
			? tr::lng_action_suggested_birthday_me
			: tr::lng_action_suggested_birthday)(
				tr::now,
				lt_user,
				tr::link(name, 1), // Link 1.
				tr::marked);
		return result;
	};

	auto prepareStarGiftPurchaseOffer = [&](const MTPDmessageActionStarGiftPurchaseOffer &action) {
		auto result = PreparedServiceText{};
		action.vgift().match([&](const MTPDstarGiftUnique &data) {
			const auto amount = CreditsAmountFromTL(action.vprice());
			const auto cost = tr::marked(PrepareCreditsAmountText(amount));
			const auto giftName = tr::bold(qs(data.vtitle())
				+ u" #"_q
				+ QString::number(data.vnum().v));
			if (_from->isSelf()) {
				result.text = tr::lng_action_gift_offer_you(
					tr::now,
					lt_cost,
					cost,
					lt_name,
					giftName,
					tr::marked);
			} else {
				result.text = tr::lng_action_gift_offer_incoming(
					tr::now,
					lt_amount,
					cost,
					tr::marked);
			}
		}, [](const MTPDstarGift &) {
		});
		return result;
	};

	auto prepareStarGiftPurchaseOfferDeclined = [&](const MTPDmessageActionStarGiftPurchaseOfferDeclined &action) {
		auto result = PreparedServiceText{};
		action.vgift().match([&](const MTPDstarGiftUnique &data) {
			const auto amount = CreditsAmountFromTL(action.vprice());
			const auto cost = tr::marked(PrepareCreditsAmountText(amount));
			const auto giftName = tr::bold(qs(data.vtitle())
				+ u" #"_q
				+ QString::number(data.vnum().v));
			const auto expired = action.is_expired();
			if (_from->isSelf()) {
				result.links.push_back(_history->peer->createOpenLink());
				result.text = expired
					? tr::lng_action_gift_offer_expired(
						tr::now,
						lt_user,
						tr::link(st::wrap_rtl(_history->peer->name()), 1),
						lt_name,
						giftName,
						lt_cost,
						cost,
						tr::marked)
					: tr::lng_action_gift_offer_declined_you(
						tr::now,
						lt_user,
						tr::link(st::wrap_rtl(_history->peer->name()), 1),
						lt_name,
						giftName,
						lt_cost,
						cost,
						tr::marked);
			} else {
				if (!expired) {
					result.links.push_back(fromLink());
				}
				result.text = expired
					? tr::lng_action_gift_offer_expired_your(
						tr::now,
						lt_name,
						giftName,
						lt_cost,
						cost,
						tr::marked)
					: tr::lng_action_gift_offer_declined(
						tr::now,
						lt_user,
						fromLinkText(),
						lt_name,
						giftName,
						lt_cost,
						cost,
						tr::marked);
			}
		}, [](const MTPDstarGift &) {
		});
		return result;
	};

	auto prepareNewCreatorPending = [this](const MTPDmessageActionNewCreatorPending &action) {
		auto result = PreparedServiceText();
		auto user = _history->owner().user(action.vnew_creator_id().v);
		result.links.push_back(fromLink());
		result.links.push_back(user->createOpenLink());
		result.text = tr::lng_action_new_creator_pending(
			tr::now,
			lt_user,
			tr::link(user->name(), 2),
			lt_from,
			fromLinkText(),
			tr::marked);
		return result;
	};

	auto prepareChangeCreator = [this](const MTPDmessageActionChangeCreator &action) {
		auto result = PreparedServiceText();
		auto user = _history->owner().user(action.vnew_creator_id().v);
		result.links.push_back(fromLink());
		result.links.push_back(user->createOpenLink());
		result.text = tr::lng_action_change_creator(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_user,
			tr::link(user->name(), 2),
			tr::marked);
		return result;
	};

	auto prepareNoForwardsToggle = [this](const MTPDmessageActionNoForwardsToggle &action) {
		auto result = PreparedServiceText();
		const auto enabled = mtpIsTrue(action.vnew_value());
		const auto prevEnabled = mtpIsTrue(action.vprev_value());
		if (enabled == prevEnabled) {
			result.text = tr::lng_action_no_forwards_still_disabled(
				tr::now,
				tr::marked);
		} else if (out()) {
			result.text = (enabled
				? tr::lng_action_no_forwards_you_disabled
				: tr::lng_action_no_forwards_you_enabled)(
					tr::now,
					tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = (enabled
				? tr::lng_action_no_forwards_disabled
				: tr::lng_action_no_forwards_enabled)(
					tr::now,
					lt_from,
					fromLinkText(),
					tr::marked);
		}
		return result;
	};

	auto prepareNoForwardsRequest = [this](const MTPDmessageActionNoForwardsRequest &action) {
		auto result = PreparedServiceText();
		const auto nfr = Get<HistoryServiceNoForwardsRequest>();
		if (nfr && nfr->expired && !nfr->actionTaken) {
			result.text = tr::lng_action_no_forwards_request_expired(
				tr::now,
				tr::marked);
		} else if (_from->isSelf()) {
			result.text = tr::lng_action_no_forwards_request_you(
				tr::now,
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_no_forwards_request(
				tr::now,
				lt_from,
				fromLinkText(),
				tr::marked);
		}
		return result;
	};

	auto prepareManagedBotCreated = [this](const MTPDmessageActionManagedBotCreated &action) {
		auto result = PreparedServiceText();
		auto bot = _history->owner().user(action.vbot_id().v);
		result.links.push_back(fromLink());
		result.links.push_back(bot->createOpenLink());
		result.text = tr::lng_action_managed_bot_created(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_bot,
			tr::link(bot->name(), 2),
			tr::marked);
		return result;
	};

	auto prepareBotInvite = [this](const MTPDmessageActionBotInvite &action) {
		const auto sender = _from->asUser();
		return PrepareBotInviteText(
			_history->owner().user(action.vinviter_id().v),
			sender && sender->isBot(),
			fromLinkText(),
			fromLink());
	};

	auto prepareChangeCommunity = [this](const MTPDmessageActionChangeCommunity &action) {
		auto result = PreparedServiceText();
		const auto fromChatItself = (_from == _history->peer);
		const auto present = action.vcommunity_id().has_value();
		// Resolve against the same cached community as the card uses, so the
		// text and the card never disagree.
		const auto community = [&]() -> ChannelData* {
			if (!present) {
				return nullptr;
			} else if (const auto added = Get<HistoryServiceCommunityAdded>()
				; added && added->community) {
				return added->community;
			}
			return _history->owner().channelLoaded(
				ChannelId(action.vcommunity_id()->v));
		}();
		if (community && !community->name().isEmpty()) {
			if (fromChatItself) {
				result.links.push_back(community->createOpenLink());
				result.text = (_history->peer->isBroadcast()
					? tr::lng_action_community_added_channel
					: tr::lng_action_community_added_chat)(
						tr::now,
						lt_community,
						tr::link(community->name(), 1),
						tr::marked);
			} else {
				result.links.push_back(fromLink());
				result.links.push_back(community->createOpenLink());
				result.text = tr::lng_action_community_added(
					tr::now,
					lt_from,
					fromLinkText(),
					lt_community,
					tr::link(community->name(), 2),
					tr::marked);
			}
		} else if (present) {
			if (fromChatItself) {
				result.text = (_history->peer->isBroadcast()
					? tr::lng_action_community_added_unknown_channel
					: tr::lng_action_community_added_unknown_chat)(
						tr::now,
						tr::marked);
			} else {
				result.links.push_back(fromLink());
				result.text = tr::lng_action_community_added_unknown(
					tr::now,
					lt_from,
					fromLinkText(),
					tr::marked);
			}
		} else if (fromChatItself) {
			result.text = (_history->peer->isBroadcast()
				? tr::lng_action_community_removed_channel
				: tr::lng_action_community_removed_chat)(
					tr::now,
					tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_community_removed(
				tr::now,
				lt_from,
				fromLinkText(),
				tr::marked);
		}
		return result;
	};

	setServiceText(action.match(
		prepareChatAddUserText,
		prepareChatJoinedByLink,
		prepareChatCreate,
		PrepareEmptyText<MTPDmessageActionChatMigrateTo>,
		PrepareEmptyText<MTPDmessageActionChannelMigrateFrom>,
		PrepareEmptyText<MTPDmessageActionHistoryClear>,
		prepareChannelCreate,
		prepareChatDeletePhoto,
		prepareChatDeleteUser,
		prepareChatEditPhoto,
		prepareChatEditTitle,
		preparePinMessage,
		prepareGameScore,
		preparePhoneCall,
		preparePaymentSent,
		prepareScreenshotTaken,
		prepareCustomAction,
		prepareBotAllowed,
		prepareSecureValuesSent,
		prepareContactSignUp,
		prepareProximityReached,
		preparePaymentSentMe,
		PrepareErrorText<MTPDmessageActionSecureValuesSentMe>,
		prepareGroupCall,
		prepareInviteToGroupCall,
		prepareSetMessagesTTL,
		prepareGroupCallScheduled,
		prepareSetChatTheme,
		prepareChatJoinedByRequest,
		prepareChatJoinedViaCommunity,
		prepareWebViewDataSent,
		prepareGiftPremium,
		prepareTopicCreate,
		prepareTopicEdit,
		PrepareErrorText<MTPDmessageActionWebViewDataSentMe>,
		prepareSuggestProfilePhoto,
		prepareRequestedPeer,
		prepareSetChatWallPaper,
		prepareGiftCode,
		prepareGiveawayLaunch,
		prepareGiveawayResults,
		prepareBoostApply,
		preparePaymentRefunded,
		prepareGiftStars,
		prepareGiftTon,
		prepareGiftPrize,
		prepareStarGift,
		prepareStarGiftUnique,
		preparePaidMessagesRefunded,
		preparePaidMessagesPrice,
		prepareConferenceCall,
		prepareTodoCompletions,
		prepareTodoAppendTasks,
		preparePollAppendAnswer,
		prepareSuggestedPostApproval,
		prepareSuggestedPostSuccess,
		prepareSuggestedPostRefund,
		prepareSuggestBirthday,
		prepareStarGiftPurchaseOffer,
		prepareStarGiftPurchaseOfferDeclined,
		prepareNewCreatorPending,
		prepareChangeCreator,
		prepareNoForwardsToggle,
		prepareNoForwardsRequest,
		prepareManagedBotCreated,
		PrepareEmptyText<MTPDmessageActionPollAppendAnswer>,
		preparePollDeleteAnswer,
		PrepareEmptyText<MTPDmessageActionRequestedPeerSentMe>,
		prepareChangeCommunity,
		prepareGramTransfer,
		prepareTonConnectRequest,
		prepareNoPaidMessagesTokenUsed,
		prepareStarGiftOnchainOffer,
		prepareBotInvite,
		PrepareErrorText<MTPDmessageActionEmpty>));

	processAction(action);
}

void HistoryItem::processAction(const MTPMessageAction &action) {
	action.match([&](const MTPDmessageActionChatAddUser &data) {
		if (const auto channel = _history->peer->asMegagroup()) {
			const auto selfUserId = _history->session().userId();
			for (const auto &item : data.vusers().v) {
				if (peerFromUser(item) == selfUserId) {
					channel->mgInfo->joinedMessageFound = true;
					break;
				}
			}
		}
	}, [&](const MTPDmessageActionChatJoinedByLink &data) {
		if (_from->isSelf()) {
			if (const auto channel = _history->peer->asMegagroup()) {
				channel->mgInfo->joinedMessageFound = true;
			}
		}
	}, [&](const MTPDmessageActionChatEditPhoto &data) {
		data.vphoto().match([&](const MTPDphoto &photo) {
			_media = std::make_unique<Data::MediaPhoto>(
				this,
				_history->peer,
				_history->owner().processPhoto(photo));
		}, [](const MTPDphotoEmpty &) {
		});
	}, [&](const MTPDmessageActionChatCreate &) {
		_flags |= MessageFlag::IsGroupEssential;
	}, [&](const MTPDmessageActionChannelCreate &) {
		_flags |= MessageFlag::IsGroupEssential;
	}, [&](const MTPDmessageActionChatMigrateTo &) {
		_flags |= MessageFlag::IsGroupEssential;
	}, [&](const MTPDmessageActionChannelMigrateFrom &) {
		_flags |= MessageFlag::IsGroupEssential;
	}, [&](const MTPDmessageActionContactSignUp &) {
		_flags |= MessageFlag::IsContactSignUp;
	}, [&](const MTPDmessageActionChatJoinedByRequest &data) {
		if (_from->isSelf()) {
			if (const auto channel = _history->peer->asMegagroup()) {
				channel->mgInfo->joinedMessageFound = true;
			}
		}
	}, [&](const MTPDmessageActionChatJoinedViaCommunity &data) {
		if (_from->isSelf()) {
			if (const auto channel = _history->peer->asMegagroup()) {
				channel->mgInfo->joinedMessageFound = true;
			}
		}
	}, [&](const MTPDmessageActionGiftPremium &data) {
		const auto session = &history()->session();
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			Data::GiftCode{
				.message = (data.vmessage()
					? Api::ParseTextWithEntities(session, *data.vmessage())
					: TextWithEntities()),
				.count = data.vdays().v,
				.type = Data::GiftType::Premium,
			});
	}, [&](const MTPDmessageActionSuggestProfilePhoto &data) {
		data.vphoto().match([&](const MTPDphoto &photo) {
			_flags |= MessageFlag::IsUserpicSuggestion;
			_media = std::make_unique<Data::MediaPhoto>(
				this,
				history()->peer,
				history()->owner().processPhoto(photo));
		}, [](const MTPDphotoEmpty &) {
		});
	}, [&](const MTPDmessageActionSetChatWallPaper &data) {
		if (!data.is_same()) {
			using namespace Data;
			const auto session = &history()->session();
			const auto &attached = data.vwallpaper();
			if (const auto paper = WallPaper::Create(session, attached)) {
				_media = std::make_unique<MediaWallPaper>(
					this,
					*paper,
					data.is_for_both());
			}
		}
	}, [&](const MTPDmessageActionSetChatTheme &data) {
		data.vtheme().match([](const MTPDchatTheme &) {
		}, [&](const MTPDchatThemeUniqueGift &data) {
			const auto session = &history()->session();
			if (const auto gift = Api::FromTL(session, data.vgift())) {
				_media = std::make_unique<Data::MediaGiftBox>(
					this,
					_from,
					Data::GiftCode{
						.unique = gift->unique,
						.type = Data::GiftType::ChatTheme,
					});
			}
		}, [](const MTPDchatTheme &) {});
	}, [&](const MTPDmessageActionGiftCode &data) {
		const auto boostedId = data.vboost_peer()
			? peerToChannel(peerFromMTP(*data.vboost_peer()))
			: ChannelId();
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			Data::GiftCode{
				.slug = qs(data.vslug()),
				.message = (data.vmessage()
					? Api::ParseTextWithEntities(
						&history()->session(),
						*data.vmessage())
					: TextWithEntities()),
				.channel = (boostedId
					? history()->owner().channel(boostedId).get()
					: nullptr),
				.count = data.vdays().v,
				.type = Data::GiftType::Premium,
				.viaGiveaway = data.is_via_giveaway(),
				.unclaimed = data.is_unclaimed(),
			});
	}, [&](const MTPDmessageActionGiftStars &data) {
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			Data::GiftType::Credits,
			data.vstars().v);
	}, [&](const MTPDmessageActionGiftTon &data) {
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			Data::GiftType::Ton,
			data.vcrypto_amount().v);
	}, [&](const MTPDmessageActionPrizeStars &data) {
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			Data::GiftCode{
				.slug = qs(data.vtransaction_id()),
				.channel = history()->owner().channel(
					peerToChannel(peerFromMTP(data.vboost_peer()))),
				.giveawayMsgId = data.vgiveaway_msg_id().v,
				.count = int(data.vstars().v),
				.type = Data::GiftType::Credits,
				.viaGiveaway = true,
				.unclaimed = data.is_unclaimed(),
			});
	}, [&](const MTPDmessageActionStarGift &data) {
		const auto service = _from->isServiceUser();
		const auto from = data.vfrom_id()
			? peerFromMTP(*data.vfrom_id())
			: PeerId();
		const auto to = data.vpeer()
			? peerFromMTP(*data.vpeer())
			: PeerId();
		const auto upgradeMsgId = data.vupgrade_msg_id().value_or_empty();
		const auto giftMsgId = data.vgift_msg_id().value_or_empty();
		const auto title = data.vgift().match([&](const MTPDstarGift &gift) {
			return qs(gift.vtitle().value_or_empty());
		}, [](const MTPDstarGiftUnique &) {
			return QString();
		});
		const auto bid = data.vgift().match([&](const MTPDstarGift &gift) {
			return data.is_auction_acquired()
				? (int(gift.vstars().v)
					+ int(gift.vupgrade_stars().value_or_empty()))
				: 0;
		}, [](const MTPDstarGiftUnique &) {
			return 0;
		});
		const auto channel = (service && peerIsChannel(to))
			? history()->owner().channel(peerToChannel(to)).get()
			: nullptr;
		const auto channelSavedId = channel
			? data.vsaved_id().value_or_empty()
			: uint64();
		const auto realGiftMsgId = (peerIsUser(to) && data.vsaved_id())
			? MsgId(data.vsaved_id().value_or_empty())
			: upgradeMsgId
			? upgradeMsgId
			: giftMsgId;

		using Fields = Data::GiftCode;
		auto fields = Fields{
			.message = (data.vmessage()
				? Api::ParseTextWithEntities(
					&history()->session(),
					*data.vmessage())
				: TextWithEntities()),
			.auctionTo = (service
				&& data.is_auction_acquired()
				&& data.vto_id())
				? history()->owner().peer(
					peerFromMTP(*data.vto_id())).get()
				: nullptr,
			.channel = channel,
			.channelFrom = ((service && from)
				? history()->owner().peer(from).get()
				: nullptr),
			.channelSavedId = channelSavedId,
			.giftPrepayUpgradeHash = qs(
				data.vprepaid_upgrade_hash().value_or_empty()),
			.giftTitle = title,
			.realGiftMsgId = realGiftMsgId,
			.starsConverted = int(data.vconvert_stars().value_or_empty()),
			.starsUpgradedBySender = int(
				data.vupgrade_stars().value_or_empty()),
			.starsBid = bid,
			.giftNum = data.vgift_num().value_or_empty(),
			.type = Data::GiftType::StarGift,
			.upgradeSeparate = data.is_upgrade_separate(),
			.upgradeGifted = data.is_prepaid_upgrade(),
			.upgradable = data.is_can_upgrade(),
			.anonymous = data.is_name_hidden(),
			.converted = data.is_converted(),
			.upgraded = data.is_upgraded(),
			.saved = data.is_saved(),
		};
		if (auto gift = Api::FromTL(&history()->session(), data.vgift())) {
			fields.stargiftId = gift->id;
			fields.starsToUpgrade = gift->starsToUpgrade;
			fields.document = gift->document;
			fields.stargiftReleasedBy = gift->releasedBy;
			fields.limitedCount = gift->limitedCount;
			fields.limitedLeft = gift->limitedLeft;
			fields.count = gift->stars;
			fields.unique = gift->unique;
		}
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			std::move(fields));
	}, [&](const MTPDmessageActionStarGiftUnique &data) {
		const auto service = _from->isServiceUser();
		const auto from = data.vfrom_id()
			? peerFromMTP(*data.vfrom_id())
			: PeerId();
		const auto to = data.vpeer()
			? peerFromMTP(*data.vpeer())
			: PeerId();
		const auto channel = (service && peerIsChannel(to))
			? history()->owner().channel(peerToChannel(to)).get()
			: nullptr;
		const auto channelSavedId = channel
			? data.vsaved_id().value_or_empty()
			: uint64();
		const auto realGiftMsgId = (peerIsUser(to) && data.vsaved_id())
			? MsgId(data.vsaved_id().value_or_empty())
			: id;
		auto message = (data.vmessage()
			? Api::ParseTextWithEntities(
				&history()->session(),
				*data.vmessage())
			: TextWithEntities());
		const auto anonymous = data.is_name_hidden();
		auto messageAuthor = static_cast<PeerData*>(nullptr);
		if (!message.empty() && !anonymous) {
			if (data.vfrom_id()) {
				const auto peer = history()->owner().peerLoaded(from);
				if (peer && !peer->isServiceUser()) {
					messageAuthor = peer;
				}
			} else if (!_from->isServiceUser()) {
				messageAuthor = _from.get();
			}
		}

		using Fields = Data::GiftCode;
		auto fields = Fields{
			.message = std::move(message),
			.messageAuthor = messageAuthor,
			.channel = channel,
			.channelFrom = ((service && from)
				? history()->owner().peer(from).get()
				: nullptr),
			.channelSavedId = channelSavedId,
			.realGiftMsgId = realGiftMsgId,
			.starsForDetailsRemove = int(
				data.vdrop_original_details_stars().value_or_empty()),
			.type = Data::GiftType::StarGift,
			.transferred = data.is_transferred(),
			.messageFromUniqueAction = true,
			.anonymous = anonymous,
			.refunded = data.is_refunded(),
			.upgrade = data.is_upgrade(),
			.saved = data.is_saved(),
			.craft = data.is_craft(),
		};
		if (auto gift = Api::FromTL(&history()->session(), data.vgift())) {
			fields.stargiftId = gift->id;
			fields.document = gift->document;
			fields.stargiftReleasedBy = gift->releasedBy;
			fields.limitedCount = gift->limitedCount;
			fields.limitedLeft = gift->limitedLeft;
			fields.count = gift->stars;
			fields.unique = std::move(gift->unique);
			if (const auto unique = fields.unique.get()) {
				unique->starsForTransfer
					= data.vtransfer_stars().value_or(-1);
				unique->exportAt = data.vcan_export_at().value_or_empty();
				unique->canTransferAt = data.vcan_transfer_at().value_or_empty();
				unique->canResellAt = data.vcan_resell_at().value_or_empty();
				unique->canCraftAt = data.vcan_craft_at().value_or_empty();
			}
		}
		_media = std::make_unique<Data::MediaGiftBox>(
			this,
			_from,
			std::move(fields));
	}, [&](const MTPDmessageActionSuggestBirthday &data) {
		const auto &fields = data.vbirthday().data();
		const auto birthday = Data::Birthday(
			fields.vday().v,
			fields.vmonth().v,
			fields.vyear().value_or_empty());
		if (birthday) {
			_media = std::make_unique<Data::MediaGiftBox>(
				this,
				_from,
				Data::GiftCode{
					.count = birthday.serialize(),
					.type = Data::GiftType::BirthdaySuggest,
				});
		}
	}, [&](const MTPDmessageActionStarGiftPurchaseOffer &data) {
		if (const auto suggestion = Get<HistoryMessageSuggestion>()) {
			Assert(suggestion->gift != nullptr);

			_media = std::make_unique<Data::MediaGiftBox>(
				this,
				_from,
				Data::GiftCode{
					.unique = suggestion->gift,
					.type = Data::GiftType::GiftOffer,
				});
		}
	}, [&](const MTPDmessageActionStarGiftOnchainOffer &) {
		_media = CreateGiftOnchainOfferMedia(this);
	}, [](const auto &) {
	});
}

void HistoryItem::setSelfDestruct(
		HistorySelfDestructType type,
		TimeId ttlSeconds) {
	AddComponents(HistoryServiceSelfDestruct::Bit());
	const auto selfdestruct = Get<HistoryServiceSelfDestruct>();
	if (ttlSeconds == TimeId(0x7FFFFFFF)) {
		selfdestruct->timeToLive = TimeToLiveSingleView();
	} else {
		selfdestruct->timeToLive = ttlSeconds;
	}
	selfdestruct->type = type;
}

void HistoryItem::armMediaDestroy(TimeId destroyAt) {
	Expects(destroyAt > 0);

	const auto selfdestruct = Get<HistoryServiceSelfDestruct>();
	if (!selfdestruct) {
		return;
	}
	const auto at = std::get_if<TimeId>(&selfdestruct->destructAt);
	if (!at || *at == destroyAt) {
		return;
	} else if (*at > 0) {
		_history->owner().unregisterMediaDestroy(*at, this);
	}
	selfdestruct->destructAt = destroyAt;
	if (destroyAt <= base::unixtime::now()) {
		clearMediaAsExpired();
	} else {
		_history->owner().registerMediaDestroy(destroyAt, this);
		_history->owner().requestItemRepaint(this);
	}
}

void HistoryItem::unarmMediaDestroy() {
	if (const auto selfdestruct = Get<HistoryServiceSelfDestruct>()) {
		const auto at = std::get_if<TimeId>(&selfdestruct->destructAt);
		if (at && *at > 0) {
			_history->owner().unregisterMediaDestroy(*at, this);
		}
	}
}

void HistoryItem::applyMediaContentsRead(TimeId readDate) {
	const auto media = _media.get();
	const auto ttl = media ? TimeId(media->ttlSeconds()) : TimeId();
	if (ttl <= 0) {
		return;
	}
	const auto now = base::unixtime::now();
	if (media->ttlSecondsSingleView() || !readDate || readDate + ttl <= now) {
		clearMediaAsExpired();
	} else {
		AddComponents(HistoryServiceSelfDestruct::Bit());
		const auto selfdestruct = Get<HistoryServiceSelfDestruct>();
		selfdestruct->timeToLive = ttl;
		selfdestruct->type = media->document()
			? HistoryServiceSelfDestruct::Type::Video
			: HistoryServiceSelfDestruct::Type::Photo;
		armMediaDestroy(readDate + ttl);
	}
}

PreparedServiceText HistoryItem::prepareInvitedToCallText(
		const std::vector<not_null<UserData*>> &users,
		CallId linkCallId) {
	auto chatText = tr::lng_action_invite_user_chat(
		tr::now,
		tr::marked);
	auto result = PreparedServiceText();
	result.links.push_back(fromLink());
	auto linkIndex = 1;
	if (linkCallId) {
		const auto peer = _history->peer;
		result.links.push_back(GroupCallClickHandler(peer, linkCallId));
		chatText = tr::link(chatText.text, ++linkIndex);
	}
	if (users.size() == 1) {
		auto user = users[0];
		result.links.push_back(user->createOpenLink());
		result.text = tr::lng_action_invite_user(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			lt_user,
			tr::link(user->name(), ++linkIndex), // Link N.
			lt_chat,
			chatText,
			tr::marked);
	} else if (users.empty()) {
		result.text = tr::lng_action_invite_user(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			lt_user,
			{ .text = u"somebody"_q },
			lt_chat,
			chatText,
			tr::marked);
	} else {
		for (auto i = 0, l = int(users.size()); i != l; ++i) {
			const auto user = users[i];
			result.links.push_back(user->createOpenLink());

			auto linkText = tr::link(user->name(), ++linkIndex);
			if (i == 0) {
				result.text = linkText;
			} else if (i + 1 == l) {
				result.text = tr::lng_action_invite_users_and_last(
					tr::now,
					lt_accumulated,
					result.text,
					lt_user,
					linkText,
					tr::marked);
			} else {
				result.text = tr::lng_action_invite_users_and_one(
					tr::now,
					lt_accumulated,
					result.text,
					lt_user,
					linkText,
					tr::marked);
			}
		}
		result.text = tr::lng_action_invite_users_many(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			lt_users,
			result.text,
			lt_chat,
			chatText,
			tr::marked);
	}
	return result;
}

PreparedServiceText HistoryItem::preparePinnedText() {
	auto result = PreparedServiceText();
	auto pinned = Get<HistoryServicePinned>();
	if (pinned && pinned->msg) {
		const auto reason = pinned->msg->computeUnavailableReason();
		const auto mediaText = [&] {
			using TTL = HistoryServiceSelfDestruct;
			if (!reason.isEmpty()) {
				return QString();
			} else if (const auto media = pinned->msg->media()) {
				return media->pinnedTextSubstring();
			} else if (const auto selfdestruct = pinned->msg->Get<TTL>()) {
				if (selfdestruct->type == TTL::Type::Photo) {
					return tr::lng_action_pinned_media_photo(tr::now);
				} else if (selfdestruct->type == TTL::Type::Video) {
					return tr::lng_action_pinned_media_video(tr::now);
				}
			}
			return QString();
		}();
		result.links.push_back(fromLink());
		result.links.push_back(pinned->lnk);
		if (mediaText.isEmpty()) {
			auto original = reason.isEmpty()
				? pinned->msg->translatedText()
				: tr::italic(reason);
			auto cutAt = 0;
			auto limit = kPinnedMessageTextLimit;
			auto size = original.text.size();
			for (; limit != 0;) {
				--limit;
				if (cutAt >= size) break;
				if (original.text.at(cutAt).isLowSurrogate()
					&& (cutAt + 1 < size)
					&& original.text.at(cutAt + 1).isHighSurrogate()) {
					cutAt += 2;
				} else {
					++cutAt;
				}
			}
			if (!limit && cutAt + 5 < size) {
				original = Ui::Text::Mid(original, 0, cutAt).append(
					Ui::kQEllipsis);
			}
			original = tr::link(
				Ui::Text::Filtered(
					std::move(original),
					{
						EntityType::Spoiler,
						EntityType::StrikeOut,
						EntityType::Italic,
						EntityType::CustomEmoji,
					}),
				2);
			result.text = tr::lng_action_pinned_message(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_text,
				st::wrap_rtl(original), // Link 2.
				tr::marked);
		} else {
			result.text = tr::lng_action_pinned_media(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_media,
				tr::link(mediaText, 2), // Link 2.
				tr::marked);
		}
	} else if (pinned && pinned->msgId) {
		result.links.push_back(fromLink());
		result.links.push_back(pinned->lnk);
		result.text = tr::lng_action_pinned_media(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			lt_media,
			tr::link(tr::lng_contacts_loading(tr::now), 2), // Link 2.
			tr::marked);
	} else {
		result.links.push_back(fromLink());
		result.text = tr::lng_action_pinned_deleted(
			tr::now,
			lt_from,
			fromLinkText(), // Link 1.
			tr::marked);
	}
	return result;
}

PreparedServiceText HistoryItem::prepareGameScoreText() {
	auto result = PreparedServiceText();
	auto gamescore = Get<HistoryServiceGameScore>();

	auto computeGameTitle = [&]() -> TextWithEntities {
		if (gamescore && gamescore->msg) {
			if (const auto media = gamescore->msg->media()) {
				if (const auto game = media->game()) {
					auto titleText = game->title;
					if (gamescore->msg->hideInlineKeyboard()) {
						setHasHiddenLinks(true);
						return tr::marked(titleText);
					}
					const auto row = 0;
					const auto column = 0;
					result.links.push_back(
						std::make_shared<ReplyMarkupClickHandler>(
							&_history->owner(),
							row,
							column,
							gamescore->msg->fullId()));
					return tr::link(titleText, QString());
				}
			}
			return tr::lng_deleted_message(tr::now, tr::marked);
		} else if (gamescore && gamescore->msgId) {
			return tr::lng_contacts_loading(tr::now, tr::marked);
		}
		return {};
	};

	const auto scoreNumber = gamescore ? gamescore->score : 0;
	if (_from->isSelf()) {
		auto gameTitle = computeGameTitle();
		if (gameTitle.text.isEmpty()) {
			result.text = tr::lng_action_game_you_scored_no_game(
				tr::now,
				lt_count,
				scoreNumber,
				tr::marked);
		} else {
			result.text = tr::lng_action_game_you_scored(
				tr::now,
				lt_count,
				scoreNumber,
				lt_game,
				gameTitle,
				tr::marked);
		}
	} else {
		result.links.push_back(fromLink());
		auto gameTitle = computeGameTitle();
		if (gameTitle.text.isEmpty()) {
			result.text = tr::lng_action_game_score_no_game(
				tr::now,
				lt_count,
				scoreNumber,
				lt_from,
				fromLinkText(), // Link 1.
				tr::marked);
		} else {
			result.text = tr::lng_action_game_score(
				tr::now,
				lt_count,
				scoreNumber,
				lt_from,
				fromLinkText(), // Link 1.
				lt_game,
				gameTitle,
				tr::marked);
		}
	}
	return result;
}

PreparedServiceText HistoryItem::preparePaymentSentText() {
	auto result = PreparedServiceText();
	const auto payment = Get<HistoryServicePayment>();
	Assert(payment != nullptr);

	auto invoiceTitle = [&] {
		if (payment->msg) {
			if (const auto media = payment->msg->media()) {
				if (const auto invoice = media->invoice()) {
					return tr::link(invoice->title, QString());
				}
			}
		}
		return TextWithEntities();
	}();

	if (invoiceTitle.text.isEmpty()) {
		if (payment->recurringUsed) {
			result.text = tr::lng_action_payment_used_recurring(
				tr::now,
				lt_amount,
				payment->amount,
				tr::marked);
		} else {
			result.text = (payment->recurringInit
				? tr::lng_action_payment_init_recurring
				: tr::lng_action_payment_done)(
					tr::now,
					lt_amount,
					payment->amount,
					lt_user,
					{ .text = _history->peer->name() },
					tr::marked);
		}
	} else {
		result.text = (payment->recurringInit
			? tr::lng_action_payment_init_recurring_for
			: tr::lng_action_payment_done_for)(
				tr::now,
				lt_amount,
				payment->amount,
				lt_user,
				{ .text = _history->peer->name() },
				lt_invoice,
				invoiceTitle,
				tr::marked);
		if (payment->msg) {
			result.links.push_back(payment->lnk);
		}
	}
	return result;
}

PreparedServiceText HistoryItem::prepareGramTransferText(
		bool includeComment) {
	auto result = PreparedServiceText();
	const auto transfer = Get<HistoryServiceGramTransfer>();
	if (!transfer) {
		return result;
	}
	auto amount = PrepareGramAmountWithFiat(
		&history()->session(),
		transfer->amount,
		tr::marked(PrepareGramAmountText(transfer->amount)));
	const auto hidden = history()->peer->isNotificationsUser();
	auto name = tr::marked();
	if (!hidden) {
		const auto counterparty = out() ? history()->peer : from();
		const auto user = history()->owner().userLoaded(
			peerToUser(counterparty->id));
		if (user && !user->shortName().isEmpty()) {
			name = tr::link(user->shortName(), 1);
			result.links.push_back(user->createOpenLink());
		} else if (const auto address = Wallet::ParseAddress(
				transfer->peerAddress)) {
			name = tr::marked(Wallet::FormatFriendly(
				address->raw,
				address->bounceable,
				address->testnet));
		}
	}
	if (hidden && !out()) {
		result.text = tr::lng_action_gram_transfer_received_unknown(
			tr::now,
			lt_amount,
			amount,
			tr::marked);
	} else if (name.empty()) {
		result.text = (out()
			? tr::lng_action_gram_transfer_sent_unknown
			: tr::lng_action_gram_transfer_received_unknown)(
				tr::now,
				lt_amount,
				amount,
				tr::marked);
	} else if (out()) {
		result.text = tr::lng_action_gram_transfer_sent(
			tr::now,
			lt_amount,
			amount,
			lt_user,
			name,
			tr::marked);
	} else {
		result.text = tr::lng_action_gram_transfer_received(
			tr::now,
			lt_user,
			name,
			lt_amount,
			amount,
			tr::marked);
	}
	const auto comment = includeComment ? transfer->commentText() : QString();
	if (!comment.isEmpty()) {
		result.text = tr::lng_action_gram_transfer_comment(
			tr::now,
			lt_text,
			result.text,
			lt_comment,
			tr::marked(comment),
			tr::marked);
	}
	return result;
}

PreparedServiceText HistoryItem::prepareTonConnectRequestText() {
	auto result = PreparedServiceText();
	const auto request = Get<HistoryServiceTonConnectRequest>();
	if (!request) {
		return result;
	}
	request->notificationText = {};
	const auto name = TonConnectAppName(&_history->session(), request);
	const auto app = tr::bold(name);
	const auto pick = [&](auto &&named, auto &&unknown) {
		return name.isEmpty()
			? unknown(tr::now, tr::marked)
			: named(tr::now, lt_app, app, tr::marked);
	};
	if (request->accepted) {
		result.text = pick(
			tr::lng_action_ton_connect_accepted,
			tr::lng_action_ton_connect_accepted_unknown);
	} else if (request->declined) {
		result.text = pick(
			tr::lng_action_ton_connect_declined,
			tr::lng_action_ton_connect_declined_unknown);
	} else if (!TonConnectRequestPending(request)) {
		result.text = pick(
			tr::lng_action_ton_connect_expired,
			tr::lng_action_ton_connect_expired_unknown);
	} else {
		const auto text = Wallet::TonConnectRequestText(request->topic, name);
		if (TonConnectTopicReviewable(request->topic)) {
			request->notificationText = text;
			result.text = tr::lng_action_ton_connect_review(
				tr::now,
				lt_text,
				text,
				lt_arrow,
				Ui::Text::IconEmoji(&st::textMoreIconEmoji),
				tr::marked);
		} else {
			result.text = text;
		}
	}
	return result;
}

PreparedServiceText HistoryItem::prepareStoryMentionText() {
	auto result = PreparedServiceText();
	const auto peer = history()->peer;
	result.links.push_back(peer->createOpenLink());
	const auto phrase = (this->media() && this->media()->storyExpired(true))
		? (out()
			? tr::lng_action_story_mention_me_unavailable
			: tr::lng_action_story_mention_unavailable)
		: (out()
			? tr::lng_action_story_mention_me
			: tr::lng_action_story_mention);
	result.text = phrase(
		tr::now,
		lt_user,
		Ui::Text::Wrapped(
			tr::bold(peer->shortName()),
			EntityType::CustomUrl,
			u"internal:index"_q + QChar(1)),
		tr::marked);
	return result;
}

PreparedServiceText HistoryItem::prepareCallScheduledText(
		TimeId scheduleDate) {
	const auto call = Get<HistoryServiceOngoingCall>();
	Assert(call != nullptr);

	const auto scheduled = base::unixtime::parse(scheduleDate);
	const auto date = scheduled.date();
	const auto now = QDateTime::currentDateTime();
	const auto secsToDateAddDays = [&](int days) {
		return now.secsTo(QDateTime(date.addDays(days), QTime(0, 0)));
	};
	auto result = PreparedServiceText();
	const auto prepareWithDate = [&](const QString &date) {
		if (_history->peer->isBroadcast()) {
			result.text = tr::lng_action_group_call_scheduled_channel(
				tr::now,
				lt_date,
				{ .text = date },
				tr::marked);
		} else {
			result.links.push_back(fromLink());
			result.text = tr::lng_action_group_call_scheduled_group(
				tr::now,
				lt_from,
				fromLinkText(), // Link 1.
				lt_date,
				{ .text = date },
				tr::marked);
		}
	};
	const auto time = QLocale().toString(
		scheduled.time(),
		QLocale::ShortFormat);
	const auto prepareGeneric = [&] {
		prepareWithDate(tr::lng_group_call_starts_date(
			tr::now,
			lt_date,
			langDayOfMonthFull(date),
			lt_time,
			time));
	};
	auto nextIn = TimeId(0);
	if (now.date().addDays(1) < scheduled.date()) {
		nextIn = secsToDateAddDays(-1);
		prepareGeneric();
	} else if (now.date().addDays(1) == scheduled.date()) {
		nextIn = secsToDateAddDays(0);
		prepareWithDate(
			tr::lng_group_call_starts_tomorrow(tr::now, lt_time, time));
	} else if (now.date() == scheduled.date()) {
		nextIn = secsToDateAddDays(1);
		prepareWithDate(
			tr::lng_group_call_starts_today(tr::now, lt_time, time));
	} else {
		prepareGeneric();
	}
	if (nextIn) {
		call->lifetime = base::timer_once(
			(nextIn + 2) * crl::time(1000)
		) | rpl::on_next([=] {
			updateServiceText(prepareCallScheduledText(scheduleDate));
		});
	}
	return result;
}

PreparedServiceText HistoryItem::composeTodoIncompleted(
		not_null<HistoryServiceTodoCompletions*> done) {
	const auto tasks = ComposeTodoTasksList(done->msg, done->incompleted);
	if (out()) {
		return {
			tr::lng_action_todo_marked_not_done_self(
				tr::now,
				lt_tasks,
				tasks,
				tr::marked),
		};
	}
	return {
		.text = tr::lng_action_todo_marked_not_done(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_tasks,
			tasks,
			tr::marked),
		.links = { fromLink() },
	};
}

PreparedServiceText HistoryItem::composeTodoCompleted(
		not_null<HistoryServiceTodoCompletions*> done) {
	const auto tasks = ComposeTodoTasksList(done->msg, done->completed);
	if (out()) {
		return {
			tr::lng_action_todo_marked_done_self(
				tr::now,
				lt_tasks,
				tasks,
				tr::marked),
		};
	}
	return {
		.text = tr::lng_action_todo_marked_done(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_tasks,
			tasks,
			tr::marked),
		.links = { fromLink() },
	};
}

PreparedServiceText HistoryItem::prepareTodoCompletionsText() {
	auto result = PreparedServiceText();
	const auto done = Get<HistoryServiceTodoCompletions>();
	Assert(done != nullptr);

	return done->completed.empty()
		? composeTodoIncompleted(done)
		: composeTodoCompleted(done);
}

PreparedServiceText HistoryItem::prepareTodoAppendTasksText() {
	auto result = PreparedServiceText();
	auto append = Get<HistoryServiceTodoAppendTasks>();
	Assert(append != nullptr);

	const auto tasks = ComposeTodoTasksList(append);
	if (out()) {
		return {
			tr::lng_action_todo_added_self(
				tr::now,
				lt_tasks,
				tasks,
				tr::marked),
		};
	}
	return {
		.text = tr::lng_action_todo_added(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_tasks,
			tasks,
			tr::marked),
		.links = { fromLink() },
	};
	return result;
}

PreparedServiceText HistoryItem::preparePollAppendAnswerText() {
	const auto append = Get<HistoryServicePollAppendAnswer>();
	const auto option = append
		? append->answer.text.text
		: QString();
	if (out()) {
		return {
			tr::lng_action_poll_added_answer_self(
				tr::now,
				lt_option,
				{ option },
				tr::marked),
		};
	}
	return {
		.text = tr::lng_action_poll_added_answer(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_option,
			{ option },
			tr::marked),
		.links = { fromLink() },
	};
}

PreparedServiceText HistoryItem::preparePollDeleteAnswerText() {
	const auto del = Get<HistoryServicePollDeleteAnswer>();
	const auto option = del
		? del->answer.text.text
		: QString();
	if (out()) {
		return {
			tr::lng_action_poll_deleted_answer_self(
				tr::now,
				lt_option,
				{ option },
				tr::marked),
		};
	}
	return {
		.text = tr::lng_action_poll_deleted_answer(
			tr::now,
			lt_from,
			fromLinkText(),
			lt_option,
			{ option },
			tr::marked),
		.links = { fromLink() },
	};
}

void HistoryItem::setupChatThemeChange() {
	if (const auto user = history()->peer->asUser()) {
		auto link = std::make_shared<LambdaClickHandler>([=](
				ClickContext context) {
			const auto my = context.other.value<ClickHandlerContext>();
			if (const auto controller = my.sessionWindow.get()) {
				controller->toggleChooseChatTheme(user);
			}
		});

		UpdateComponents(HistoryServiceChatThemeChange::Bit());
		Get<HistoryServiceChatThemeChange>()->link = std::move(link);
	} else {
		RemoveComponents(HistoryServiceChatThemeChange::Bit());
	}
}

void HistoryItem::setupTTLChange() {
	const auto peer = history()->peer;
	auto link = std::make_shared<LambdaClickHandler>([=](
			ClickContext context) {
		const auto my = context.other.value<ClickHandlerContext>();
		if (const auto controller = my.sessionWindow.get()) {
			const auto validator = TTLMenu::TTLValidator(
				controller->uiShow(),
				peer);
			if (validator.can()) {
				validator.showBox();
			}
		}
	});

	UpdateComponents(HistoryServiceTTLChange::Bit());
	Get<HistoryServiceTTLChange>()->link = std::move(link);
}

void HistoryItem::setupTonConnectRequest() {
	const auto request = Get<HistoryServiceTonConnectRequest>();
	Assert(request != nullptr);

	const auto sessionId = request->sessionId;
	auto &wallet = _history->session().wallet();
	if (TonConnectRequestPending(request)) {
		setCustomServiceLink(TonConnectRequestLink(fullId()));
		// WHY: nothing else loads the wallet for an incoming request, and
		// the store that names the dApp fills only once the wallet is
		// Ready, so the first pending request asks for that one load.
		wallet.ensureLoaded();
		armTonConnectRequestExpiry();
	}
	wallet.tonConnect().updates(
	) | rpl::filter([=](uint64 id) {
		return !id || (id == sessionId);
	}) | rpl::on_next([=] {
		updateTonConnectRequestText();
	}, Get<HistoryServiceTonConnectRequest>()->lifetime);
}

void HistoryItem::armTonConnectRequestExpiry() {
	const auto request = Get<HistoryServiceTonConnectRequest>();
	if (!request || !TonConnectRequestPending(request)) {
		return;
	}
	const auto session = &_history->session();
	const auto delay = crl::time(request->expires - base::unixtime::now());
	base::call_delayed(
		std::clamp(delay * 1000, crl::time(0), kTonConnectRequestMaxDelay),
		session,
		[session, id = fullId()] {
			if (const auto item = session->data().message(id)) {
				item->updateTonConnectRequestText();
				item->armTonConnectRequestExpiry();
			}
		});
}

void HistoryItem::updateTonConnectRequestText() {
	const auto request = Get<HistoryServiceTonConnectRequest>();
	if (!request) {
		return;
	} else if (!TonConnectRequestPending(request)) {
		RemoveComponents(HistoryServiceCustomLink::Bit());
	}
	updateServiceText(prepareTonConnectRequestText());
}

void HistoryItem::clearDependencyMessage() {
	if (const auto dependent = GetServiceDependentData()) {
		if (dependent->msg) {
			_history->owner().unregisterDependentMessage(
				this,
				dependent->msg);
			dependent->msg = nullptr;
			dependent->msgId = 0;
		}
	}
}

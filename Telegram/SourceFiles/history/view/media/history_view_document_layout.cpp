/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/media/history_view_document.h"

#include "api/api_transcribes.h"
#include "apiwrap.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_transcription.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_message.h"
#include "history/view/history_view_transcribe_button.h"
#include "lang/lang_keys.h"
#include "lottie/lottie_icon.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_float.h" // Media::Player::RoundPainter.
#include "ui/effects/voice_once_particles.h"
#include "ui/paint/blobs.h"
#include "ui/rect.h"
#include "ui/text/format_values.h"
#include "ui/text/text_lottie_custom_emoji.h"
#include "ui/text/text_utilities.h"
#include "styles/style_chat.h"
#include "styles/style_chat_style.h"

namespace HistoryView {
namespace {

[[nodiscard]] bool IsHostedInstantViewMedia(not_null<const Element*> parent) {
	return parent->Get<InstantViewMediaRuntime>() != nullptr;
}

[[nodiscard]] int MaxStatusWidth(not_null<DocumentData*> document) {
	using namespace Ui;
	auto result = 0;
	const auto add = [&](const QString &text) {
		accumulate_max(result, st::normalFont->width(text));
	};
	add(FormatDownloadText(document->size, document->size));
	const auto duration = document->duration() / 1000;
	if (document->song()) {
		add(FormatPlayedText(duration, duration));
		add(FormatDurationAndSizeText(duration, document->size));
	} else if (document->voice() ? document->voice() : document->round()) {
		add(FormatPlayedText(duration, duration));
		add(FormatDurationAndSizeText(duration, document->size));
	} else if (document->isVideoFile()) {
		add(FormatDurationAndSizeText(duration, document->size));
	} else {
		add(FormatSizeText(document->size));
	}
	return result;
}

} // namespace

int Document::nameWrapExtraHeight(
		int width,
		const style::HistoryFileLayout &st) const {
	const auto named = Get<HistoryDocumentNamed>();
	if (!named || _data->song()) {
		return 0;
	}
	const auto available = std::max(
		controlsWidth(width) - rect::m::sum::h(st.padding)
			- st.thumbSize - st.thumbSkip,
		1);
	return std::max(
		named->name.countHeight(available) - st::semiboldFont->height,
		0);
}

QSize Document::countOptimalSize() {
	auto hasTranscribe = false;
	auto timedTranscribe = false;
	const auto voice = Get<HistoryDocumentVoice>();
	if (voice) {
		const auto history = _realParent->history();
		const auto session = &history->session();
		const auto transcribes = &session->api().transcribes();
		const auto saved = _realParent->Get<HistoryMessageTranscription>();
		const auto savedShown = transcribes->savedShown(_realParent);
		const auto media = _parent->data()->media();
		const auto restricted = !session->premium()
			&& !transcribes->onDevice(_realParent);
		const auto setTranscribeText = [&](
				const TextWithEntities &text,
				const Ui::Text::MarkedContext &context) {
			const auto minResizeWidth = st::minPhotoSize
				- rect::m::sum::h(_parent->bubblePadding());
			voice->transcribeText = Ui::Text::String(minResizeWidth);
			voice->transcribeText.setMarkedText(
				st::messageTextStyle,
				text,
				kMarkupTextOptions,
				context);
			hasTranscribe = true;
			if (const auto skipBlockWidth = (_parent->hasVisibleText()
					|| !isBubbleBottom())
				? 0
				: _parent->skipBlockWidth()) {
				voice->transcribeText.updateSkipBlock(
					skipBlockWidth,
					_parent->skipBlockHeight());
			}
		};
		voice->transcribeCollapsed = saved && !savedShown;
		voice->transcribeLayoutWidth = 0;
		if (!voice->transcribeCollapsed
			|| !transcribes->entry(_realParent).searched) {
			voice->transcribeQuery = QString();
		}
		if (saved) {
			if (!voice->transcribe) {
				voice->transcribe = std::make_unique<TranscribeButton>(
					_realParent,
					false);
			}
			voice->transcribe->setLoading(false);
			voice->transcribe->setOpened(true, nullptr);
			setTranscribeText(tr::marked(saved->text), {});
			timedTranscribe = !saved->units.empty();
		} else if ((media && media->ttlSeconds())
			|| IsHostedInstantViewMedia(_parent)
			|| _realParent->isScheduled()
			|| _realParent->isAdminLogEntry()
			|| (restricted
				&& !transcribes->freeFor(_realParent)
				&& !transcribes->trialsSupport())
			|| (restricted
				&& _data->duration() > transcribes->trialsMaxLengthMs())) {
			voice->transcribe = nullptr;
			voice->transcribeText = {};
		} else {
			const auto creating = !voice->transcribe;
			if (creating) {
				voice->transcribe = std::make_unique<TranscribeButton>(
					_realParent,
					false);
			}
			const auto &entry = transcribes->entry(_realParent);
			const auto update = [=] { repaint(); };
			voice->transcribe->setLoading(
				entry.shown && (entry.requestId || entry.pending));
			const auto pending = entry.pending;
			auto descriptor = pending
				? Lottie::IconDescriptor{
					.name = u"transcribe_loading"_q,
					.color = &st::attentionButtonFg, // Any contrast.
					.sizeOverride = Size(st::historyTranscribeLoadingSize),
					.colorizeUsingAlpha = true,
				}
				: Lottie::IconDescriptor();
			auto text = (entry.requestId || !entry.shown)
				? TextWithEntities()
				: entry.toolong
				? tr::italic(tr::lng_audio_transcribe_long(tr::now))
				: entry.failed
				? tr::italic(tr::lng_attach_failed(tr::now))
				: entry.unrecognized
				? tr::italic(tr::lng_dictation_no_words(tr::now))
				: TextWithEntities{ entry.result }.append(
					pending
						? Ui::Text::LottieEmoji(descriptor)
						: TextWithEntities());
			voice->transcribe->setOpened(
				!text.empty(),
				creating ? Fn<void()>() : update);
			if (text.empty()) {
				voice->transcribeText = {};
			} else {
				setTranscribeText(
					text,
					(pending
						? Ui::Text::LottieEmojiContext(std::move(descriptor))
						: Ui::Text::MarkedContext()));
				timedTranscribe = !entry.units.empty() && !entry.failed;
			}
		}
		resetTranscribeHighlight(timedTranscribe);
	}

	auto thumbed = Get<HistoryDocumentThumbed>();
	const auto &st = fileLayout(thumbed != nullptr);
	if (thumbed) {
		const auto &location = _data->thumbnailLocation();
		auto tw = style::ConvertScale(location.width());
		auto th = style::ConvertScale(location.height());
		if (tw > th) {
			thumbed->thumbw = (tw * st.thumbSize) / th;
		} else {
			thumbed->thumbw = st.thumbSize;
		}
	}

	auto maxWidth = st::msgFileMinWidth;

	const auto tleft = st.padding.left() + st.thumbSize + st.thumbSkip;
	const auto tright = st.padding.right();
	if (thumbed) {
		accumulate_max(maxWidth, tleft + MaxStatusWidth(_data) + tright);
	} else {
		auto unread = (_data->isVoiceMessage() || _transcribedRound)
			? (st::mediaUnreadSkip + st::mediaUnreadSize)
			: 0;
		accumulate_max(maxWidth, tleft + MaxStatusWidth(_data) + unread + _parent->skipBlockWidth() + _parent->bubblePadding().right());
	}

	if (const auto named = Get<HistoryDocumentNamed>()) {
		accumulate_max(maxWidth, tleft + named->name.maxWidth() + tright);
		accumulate_min(maxWidth, st::msgMaxWidth);
	}
	if (voice) {
		const auto maxWaveformWidth = ::Media::Player::kWaveformSamplesCount *
			(st::msgWaveformBar + st::msgWaveformSkip);
		const auto button = voice->transcribeCollapsed
			? nullptr
			: voice->transcribe.get();
		const auto transcribeWidth = button
			? (button->size().width() + st::historyTranscribeSkip)
			: 0;
		accumulate_max(
			maxWidth,
			maxWaveformWidth
				+ rect::m::sum::h(st.padding)
				+ st.thumbSize
				+ st.thumbSkip
				+ transcribeWidth);
	}

	auto minHeight = st.padding.top() + st.thumbSize + st.padding.bottom();
	if (isBubbleBottom() && !hasTranscribe) {
		if (const auto link = thumbedLinkMaxWidth()) {
			accumulate_max(
				maxWidth,
				(tleft
					+ link
					+ st.thumbSkip
					+ _parent->bottomInfoFirstLineWidth()
					+ tright));
		}
	}
	minHeight -= countTopMinus();

	if (hasTranscribe) {
		const auto &padding = _parent->bubblePadding();
		auto captionw = maxWidth - rect::m::sum::h(padding);
		validateTranscribeLayout(voice, captionw);
		minHeight += transcribeSkip() + voice->transcribeHeight;
		if (isBubbleBottom()) {
			minHeight += padding.bottom();
		}
	}
	return { maxWidth, minHeight + nameWrapExtraHeight(maxWidth, st) };
}

QSize Document::countCurrentSize(int newWidth) {
	const auto captioned = Get<HistoryDocumentCaptioned>();
	const auto voice = Get<HistoryDocumentVoice>();
	const auto hasTranscribe = voice && !voice->transcribeText.isEmpty();
	const auto thumbed = Get<HistoryDocumentThumbed>();
	const auto &st = fileLayout(thumbed != nullptr);
	const auto hostedInstantView = IsHostedInstantViewMedia(_parent);
	if (!captioned && !hasTranscribe) {
		auto result = File::countCurrentSize(newWidth);
		if (hostedInstantView) {
			result.setWidth(std::max(newWidth, result.width()));
		}
		result.setHeight(result.height()
			+ nameWrapExtraHeight(result.width(), st)
			- nameWrapExtraHeight(maxWidth(), st));
		if (isBubbleBottom()) {
			const auto thumbedWidth = thumbedLinkMaxWidth();
			const auto statusWidth = thumbedWidth
				? 0
				: st::normalFont->width(_statusText);
			if (thumbedWidth || statusWidth) {
				const auto needed = st.padding.left()
					+ (thumbedWidth
						? st.thumbSize + st.thumbSkip
						: st::msgFileLayout.thumbSize
							+ st::mediaUnreadSkip)
					+ (thumbedWidth + statusWidth)
					+ st.thumbSkip
					+ (_realParent->isUnreadMedia()
						? st::mediaUnreadSkip + st::mediaUnreadSize
						: 0)
					+ _parent->bottomInfoFirstLineWidth()
					+ st.padding.right();
				if (result.width() < needed) {
					result.setHeight(result.height()
						+ st::msgDateFont->height
						- st::msgDateDelta.y());
				}
			}
		}
		return result;
	}

	if (!hostedInstantView) {
		accumulate_min(newWidth, std::max(maxWidth(), bubbleWidthLimit()));
	}
	auto newHeight = st.padding.top()
		+ st.thumbSize
		+ st.padding.bottom()
		+ nameWrapExtraHeight(newWidth, st);
	newHeight -= countTopMinus();
	const auto &padding = _parent->bubblePadding();
	auto captionw = newWidth - rect::m::sum::h(padding);
	if (hasTranscribe) {
		validateTranscribeLayout(voice, captionw);
		newHeight += transcribeSkip() + voice->transcribeHeight;
		if (captioned) {
			newHeight += st::mediaCaptionSkip;
		} else if (isBubbleBottom()) {
			newHeight += padding.bottom();
		}
	}
	if (captioned) {
		newHeight += captioned->caption.countHeight(captionw);
		if (isBubbleBottom()) {
			newHeight += padding.bottom();
		}
	}

	return { newWidth, newHeight };
}

QMargins Document::paddingForGrouping() const {
	const auto thumbed = Has<HistoryDocumentThumbed>();
	return fileLayout(thumbed, LayoutMode::Grouped).padding;
}

QSize Document::sizeForGroupingOptimal(int maxWidth, bool last) const {
	const auto thumbed = Get<HistoryDocumentThumbed>();
	const auto &st = fileLayout(thumbed != nullptr, LayoutMode::Grouped);
	auto height = st.padding.top() + st.thumbSize + st.padding.bottom()
		+ nameWrapExtraHeight(maxWidth, st);
	if (const auto captioned = Get<HistoryDocumentCaptioned>()) {
		auto captionw = maxWidth
			- rect::m::sum::h(_parent->bubblePadding());
		height += captioned->caption.countHeight(captionw);
	}
	return { maxWidth, height };
}

QSize Document::sizeForGrouping(int width) const {
	const auto thumbed = Get<HistoryDocumentThumbed>();
	const auto &st = fileLayout(thumbed != nullptr, LayoutMode::Grouped);
	auto height = st.padding.top() + st.thumbSize + st.padding.bottom()
		+ nameWrapExtraHeight(width, st);
	if (const auto captioned = Get<HistoryDocumentCaptioned>()) {
		auto captionw = width
			- rect::m::sum::h(_parent->bubblePadding());
		height += captioned->caption.countHeight(captionw);
	}
	return { maxWidth(), height };
}

} // namespace HistoryView

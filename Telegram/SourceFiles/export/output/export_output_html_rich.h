/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "export/data/export_data_types.h"

namespace Export::Output::details {

class HtmlContext;

struct MediaData {
	QByteArray title;
	QByteArray description;
	QByteArray status;
	QByteArray classes;
	QString thumb;
	QString link;
};

struct RichMediaCallbacks {
	Fn<QByteArray(const Data::Photo*)> photo = {};
	Fn<QByteArray(const Data::Document*)> video = {};
	Fn<QByteArray(const Data::Document*)> audio = {};
	Fn<QByteArray(const Data::Document*)> file = {};
	Fn<QByteArray(const MediaData&)> generic = {};
	Fn<QByteArray(const MediaData&, const Data::Photo*)> photoCard = {};
};

[[nodiscard]] QByteArray SerializeString(const QByteArray &value);
[[nodiscard]] QByteArray RichFileDescription(const Data::File *file);
[[nodiscard]] std::optional<QByteArray> SafeMessageHref(const QByteArray &value);
[[nodiscard]] QByteArray RenderRichMessage(
	HtmlContext &context,
	const Data::RichMessage &message,
	int messageId,
	const QString &internalLinksDomain,
	const QByteArray &relativeBase,
	const RichMediaCallbacks &media);

} // namespace Export::Output::details

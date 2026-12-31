/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "menu/menu_item_download_files.h"

#include "base/flat_set.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_utilities.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_download_manager.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "history/view/history_view_list_widget.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "storage/storage_account.h"
#include "ui/toast/toast.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include "styles/style_chat_helpers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Menu {
namespace {

using Documents = std::vector<std::pair<not_null<DocumentData*>, FullMsgId>>;
using Photos = std::vector<std::pair<not_null<PhotoData*>, FullMsgId>>;

struct Files {
	Documents documents;
	Photos photos;
};

enum class Action { Download, SaveAs };

[[nodiscard]] Data::Media *SaveableMedia(HistoryItem *item) {
	return item
		&& item->computeUnavailableReason().isEmpty()
		&& !item->forbidsSaving()
		&& item->allowsMediaDownloadControls()
		? item->media()
		: nullptr;
}

[[nodiscard]] std::optional<Files> CollectFiles(
		not_null<Main::Session*> session,
		const std::vector<FullMsgId> &ids) {
	auto result = Files();
	for (const auto id : ids) {
		const auto media = SaveableMedia(session->data().message(id));
		if (!media) {
			return std::nullopt;
		} else if (const auto photo = media->photo()) {
			result.photos.emplace_back(photo, id);
		} else if (const auto document = media->document(); document
			&& !document->forbidsFileSave()) {
			result.documents.emplace_back(document, id);
		} else {
			return std::nullopt;
		}
	}
	return result;
}

[[nodiscard]] bool NeedsDownload(not_null<DocumentData*> document) {
	return !document->loading() && document->filepath(true).isEmpty();
}

[[nodiscard]] QString NameKey(const QString &path) {
	return QFileInfo(path).fileName().normalized(
		QString::NormalizationForm_C).toCaseFolded();
}

struct Destination {
	QDir directory;
	base::flat_set<QString> names;
	Fn<void()> failed;

	void reserveLoading(const QString &path) {
		if (!path.isEmpty() && QFileInfo(path).absoluteDir() == directory) {
			names.emplace(NameKey(path));
		}
	}

	[[nodiscard]] QString reserve(QString path) {
		if (path.isEmpty()) {
			return {};
		}
		const auto suffix = QFileInfo(path).suffix();
		const auto extension = suffix.isEmpty() ? QString() : ('.' + suffix);
		const auto prefix = path.chopped(extension.size());
		for (auto i = 2; QFileInfo::exists(path) || names.contains(NameKey(path)); ++i) {
			path = prefix + u" (%1)"_q.arg(i) + extension;
		}
		names.emplace(NameKey(path));
		return path;
	}
};

void SaveDocument(
		not_null<DocumentData*> document,
		FullMsgId id,
		const std::shared_ptr<Destination> &to) {
	const auto item = document->owner().message(id);
	const auto media = SaveableMedia(item);
	if (!media || media->document() != document || document->forbidsFileSave()) {
		to->failed();
		return;
	} else if (document->loading()) {
		// 不改写在途下载的目标；缓存或首份副本到齐后再另存。
		const auto view = document->createMediaView();
		document->owner().documentLoadProgress(
		) | rpl::filter([=](not_null<DocumentData*> updated) {
			return (updated == document) && !document->loading();
		}) | rpl::take(1) | rpl::on_next([=] {
			if (view->loaded(true)) {
				SaveDocument(document, id, to);
			} else {
				to->failed();
			}
		}, document->session().lifetime());
		return;
	}
	const auto path = to->reserve(DocumentFileNameForSave(
		document, false, QString(), to->directory));
	if (path.isEmpty()) {
		to->failed();
		return;
	}
	document->save(id, path);
	auto &manager = Core::App().downloadManager();
	if (document->loading() && document->loadingFilePath() == path) {
		manager.addLoading({ item, document });
	} else if (document->filepath(true) == path) {
		manager.addLoaded({ item, document }, path, manager.computeNextStartDate());
	} else {
		to->failed();
	}
}

void SaveImages(
		not_null<Window::SessionController*> controller,
		const Photos &photos,
		const std::shared_ptr<Destination> &to,
		bool notify) {
	struct Target {
		std::shared_ptr<Data::PhotoMedia> view;
		FullMsgId id;
	};
	auto targets = std::vector<Target>();
	for (const auto &[photo, id] : photos) {
		auto view = photo->createMediaView();
		view->wanted(Data::PhotoSize::Large, id);
		targets.push_back({ std::move(view), id });
	}
	const auto ready = [targets] {
		return ranges::none_of(targets, [](const Target &target) {
			const auto photo = target.view->owner();
			return !target.view->loaded() && photo->loading()
				&& !photo->failed(Data::PhotoSize::Large) && !photo->cancelled();
		});
	};
	const auto weak = base::make_weak(controller);
	const auto finish = [=, targets = std::move(targets)] {
		const auto controller = weak.get();
		if (!controller) {
			return;
		}
		auto lastPath = QString();
		auto count = 0;
		for (const auto &[view, id] : targets) {
			const auto item = controller->session().data().message(id);
			const auto media = SaveableMedia(item);
			if (!media || media->photo() != view->owner() || !view->loaded()) {
				continue;
			}
			const auto path = to->reserve(filedialogDefaultName(
				u"photo_"_q + QString::number(count + 1),
				u".jpg"_q,
				to->directory.absolutePath()));
			if (!view->saveToFile(path)) {
				continue;
			}
			++count;
			lastPath = path;
			const auto date = view->owner()->date();
			const auto when = base::unixtime::parse(date ? date : item->date());
			auto file = QFile(path);
			if (file.open(QIODevice::ReadWrite)) {
				file.setFileTime(when, QFileDevice::FileModificationTime);
				file.setFileTime(when, QFileDevice::FileAccessTime);
			}
		}
		if (count != targets.size()) {
			to->failed();
		} else if (notify) {
			controller->showToast({
				.text = (count > 1
						? tr::lng_mediaview_saved_images_to
						: tr::lng_mediaview_saved_to)(
					tr::now,
					lt_downloads,
					tr::link(tr::lng_mediaview_downloads(tr::now), "internal:show_saved_message"),
					tr::marked),
				.filter = [lastPath](const auto ...) {
					File::ShowInFolder(lastPath);
					return false;
				},
				.iconLottie = u"toast/save_to_gallery"_q,
				.iconLottieSize = st::toastLottieIconSize,
				.st = &st::defaultToast,
			});
		}
	};
	if (ready()) {
		finish();
	} else {
		controller->session().data().photoLoadProgress(
		) | rpl::filter([=] { return ready(); }) | rpl::take(1)
			| rpl::on_next(finish, controller->session().lifetime());
	}
}

void AddAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		const Files &files,
		Fn<void()> done,
		Action action) {
	const auto saveAs = (action == Action::SaveAs);
	const auto imagesOnly = files.documents.empty();
	const auto text = saveAs
		? tr::lng_context_save_file(tr::now)
		: imagesOnly
		? tr::lng_context_save_images_selected(tr::now)
		: tr::lng_context_save_documents_selected(tr::now);
	const auto weak = base::make_weak(controller);
	const auto save = [=](const QString &folder) {
		const auto controller = weak.get();
		if (!controller || folder.isEmpty()) {
			return;
		}
		const auto to = std::make_shared<Destination>();
		to->directory = QDir(folder);
		to->failed = [weak, shown = false]() mutable {
			if (const auto controller = weak.get(); controller && !shown) {
				shown = true;
				controller->showToast(tr::lng_attach_failed(tr::now));
			}
		};
		if (!to->directory.mkpath(u"."_q)) {
			to->failed();
			return;
		}
		for (const auto entry : Core::App().downloadManager().loadingList()) {
			if (!entry->done) {
				to->reserveLoading(entry->path);
			}
		}
		for (const auto &[document, id] : files.documents) {
			to->reserveLoading(document->loadingFilePath());
		}
		for (const auto &[document, id] : files.documents) {
			if (saveAs || NeedsDownload(document)) {
				SaveDocument(document, id, to);
			}
		}
		if (!files.photos.empty()) {
			SaveImages(controller, files.photos, to, imagesOnly);
		}
		done();
	};
	menu->addAction(text, [=] {
		const auto controller = weak.get();
		if (!controller) {
			return;
		}
		const auto &settings = Core::App().settings();
		const auto path = settings.downloadPath();
		if (saveAs || settings.askDownloadPath()) {
			FileDialog::GetFolder(
				controller->window().widget().get(),
				saveAs ? text : tr::lng_download_path_choose(tr::now),
				path == FileDialog::Tmp() ? QString() : QDir::cleanPath(path),
				crl::guard(&controller->session(), save));
		} else {
			const auto session = &controller->session();
			save(path.isEmpty()
				? File::DefaultDownloadPath(session)
				: path == FileDialog::Tmp()
				? session->local().tempDirectory()
				: path);
		}
	}, imagesOnly ? &st::menuIconSaveImage : &st::menuIconDownload);
}

void AddActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		std::vector<FullMsgId> ids,
		Fn<void()> done,
		bool onlySaveAs) {
	if (ids.empty()) {
		return;
	}
	std::sort(ids.begin(), ids.end());
	const auto files = CollectFiles(&controller->session(), ids);
	if (!files) {
		return;
	}
	if (!onlySaveAs && (files->documents.empty()
		|| ranges::any_of(files->documents, [](const auto &entry) {
			return NeedsDownload(entry.first);
		}))) {
		AddAction(menu, controller, *files, done, Action::Download);
	}
	if (ids.size() > 1) {
		AddAction(menu, controller, *files, done, Action::SaveAs);
	}
}

} // namespace

void AddDownloadFilesAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		const std::vector<HistoryView::SelectedItem> &items,
		not_null<HistoryView::ListWidget*> list) {
	auto ids = std::vector<FullMsgId>();
	ids.reserve(items.size());
	for (const auto &item : items) {
		ids.push_back(item.msgId);
	}
	const auto done = [weak = base::make_weak(list)] {
		if (const auto strong = weak.get()) {
			strong->cancelSelection();
		}
	};
	AddActions(menu, controller, std::move(ids), done, false);
}

void AddDownloadFilesAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		const std::vector<not_null<HistoryItem*>> &items,
		not_null<HistoryInner*> list) {
	auto ids = std::vector<FullMsgId>();
	ids.reserve(items.size());
	for (const auto &item : items) {
		ids.push_back(item->fullId());
	}
	const auto done = [weak = base::make_weak(list)] {
		if (const auto strong = weak.get()) {
			strong->clearSelected();
		}
	};
	AddActions(menu, controller, std::move(ids), done, false);
}

void AddSaveSelectedFilesAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		std::vector<FullMsgId> ids,
		Fn<void()> done) {
	AddActions(menu, controller, std::move(ids), std::move(done), true);
}

} // namespace Menu

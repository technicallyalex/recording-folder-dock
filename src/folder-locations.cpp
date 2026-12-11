// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include "filename-prefix.hpp"
#include "preset-inspector.hpp"
#include "settings-store.hpp"
#include <QAccessible>
#include <QComboBox>
#include <QPixmap>
#include <QStyle>
#include <QLineEdit>
#include <QAbstractItemView>
#include <QCompleter>
#include <QMenu>
#include <QPersistentModelIndex>
#include <QTimer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QListView>
#include <QVBoxLayout>
#include <QSaveFile>
#include <QTemporaryDir>
#include <obs.h>

void FolderDock::loadLocations()
{
	if (settings_) {
		presetGeometry_ = settings_->value("presetGeometry").toByteArray();
		presetSplitter_ = settings_->value("presetSplitter").toByteArray();
		QSignalBlocker block(automatic_);
		automatic_->setChecked(settings_->value("autoStop", false).toBool());
		QSignalBlocker resumeBlock(resumeRecording_);
		resumeRecording_->setChecked(settings_->value("autoResumeRecording", false).toBool());
		QSignalBlocker gameBlock(gameAuto_);
		gameAuto_->setChecked(settings_->value("autoGame", false).toBool());
		prefixPreset_ = settings_->value("filenamePreset", false).toBool();
		prefixFallback_ = settings_->value("filenameFallback", false).toBool();
		recentPaths_ = settings_->value("recentPaths").toStringList();
		recentPaths_.removeDuplicates();
		while (recentPaths_.size() > 10)
			recentPaths_.removeLast();
		const int count = settings_->beginReadArray("presets");
		for (int index = 0; index < count && index < 50; ++index) {
			settings_->setArrayIndex(index);
			const auto name = settings_->value("name").toString();
			const auto path = settings_->value("path").toString();
			if (!name.isEmpty() && !path.isEmpty())
				locations_.append({name, path});
			games_.insert(name, settings_->value("game").toString());
			filenameLabels_.insert(name, settings_->value("filenameLabel").toString());
			const FolderVolume volume{QByteArray::fromBase64(settings_->value("device").toByteArray()),
						  settings_->value("volumeRoot").toString()};
			if (volume.known())
				volumes_.insert(normalizedFolder(path), volume);
		}
		settings_->endArray();
		if (settings_->status() != QSettings::NoError)
			notice_ = tr("Could not read saved dock preferences.");
	}
}

bool FolderDock::saveLocations(const QList<QPair<QString, QString>> *candidate,
			       const QHash<QString, FolderVolume> *bindings, const QHash<QString, QString> *games,
			       const QHash<QString, QString> *labels)
{
	if (!settings_)
		return true;
	const auto &entries = candidate ? *candidate : locations_;
	const auto &volumes = bindings ? *bindings : volumes_;
	const auto &gameEntries = games ? *games : games_;
	const auto &labelEntries = labels ? *labels : filenameLabels_;
	const bool saved = saveSettingsAtomically(
		settings_->fileName(),
		[&](QSettings &settings) {
			settings.setValue("autoStop", automatic_->isChecked());
			settings.setValue("autoResumeRecording", resumeRecording_->isChecked());
			settings.setValue("autoGame", gameAuto_->isChecked());
			settings.setValue("filenamePreset", prefixPreset_);
			settings.setValue("filenameFallback", prefixFallback_);
			settings.setValue("presetGeometry", presetGeometry_);
			settings.setValue("presetSplitter", presetSplitter_);
			settings.setValue("recentPaths", recentPaths_);
			settings.beginWriteArray("presets", static_cast<int>(entries.size()));
			for (int index = 0; index < entries.size(); ++index) {
				settings.setArrayIndex(index);
				settings.setValue("name", entries[index].first);
				settings.setValue("path", entries[index].second);
				settings.setValue("game", gameEntries.value(entries[index].first));
				settings.setValue("filenameLabel", labelEntries.value(entries[index].first));
				const auto volume = volumes.value(normalizedFolder(entries[index].second));
				settings.setValue("device", volume.device.toBase64());
				settings.setValue("volumeRoot", volume.root);
			}
			settings.endArray();
		},
		{"presets"});
	if (!saved) {
		notice_ = tr("Could not save dock preferences. Changes may be lost when OBS closes.");
		blog(LOG_WARNING, "[recording-folder-dock] Failed to save preferences atomically");
		return false;
	}
	return true;
}

void FolderDock::updatePresetMenu()
{
	presetMenu_->clear();
	for (const auto &location : locations_) {
		const QString path = location.second;
		auto *action = presetMenu_->addAction(QString(location.first).replace("&", "&&"));
		action->setData(path);
		action->setToolTip(QDir::toNativeSeparators(path));
		action->setEnabled(unavailableReason(automatic_->isChecked()).isEmpty());
		connect(action, &QAction::triggered, this, [this, path] { chooseFolder(path, true); });
	}
	if (locations_.isEmpty())
		presetMenu_->addAction(tr("No presets — use + to add one"))->setEnabled(false);
}

void FolderDock::updateLocations()
{
	recentMenu_->clear();
	for (const auto &path : recentPaths_) {
		auto *action = recentMenu_->addAction(QDir::toNativeSeparators(path).replace("&", "&&"));
		action->setData(path);
		action->setEnabled(unavailableReason(automatic_->isChecked()).isEmpty());
		connect(action, &QAction::triggered, this, [this, path] { chooseFolder(path); });
	}
	if (recentPaths_.isEmpty())
		recentMenu_->addAction(tr("No recent folders"))->setEnabled(false);
	recentMenu_->addSeparator();
	auto *clear = recentMenu_->addAction(DockIcons::icon(DockIcons::Trash), tr("Clear recents"));
	clear->setEnabled(!recentPaths_.isEmpty());
	connect(clear, &QAction::triggered, this, [this] {
		recentPaths_.clear();
		saveLocations();
		refresh();
	});
}

void FolderDock::rememberFolder(const QString &folder)
{
	const QString normalized = QDir::cleanPath(QDir::fromNativeSeparators(folder));
#ifdef Q_OS_WIN
	constexpr auto sensitivity = Qt::CaseInsensitive;
#else
	constexpr auto sensitivity = Qt::CaseSensitive;
#endif
	for (int i = static_cast<int>(recentPaths_.size()) - 1; i >= 0; --i)
		if (recentPaths_[i].compare(normalized, sensitivity) == 0)
			recentPaths_.removeAt(i);
	recentPaths_.prepend(normalized);
	while (recentPaths_.size() > 10)
		recentPaths_.removeLast();
	saveLocations();
}

void FolderDock::editPresets()
{
	if (editor_ || picker_ || operation_ != Operation::Idle)
		return;
	auto *dialog = new QDialog(this);
	dialog->setWindowFlags(dialog->windowFlags() & ~Qt::WindowContextHelpButtonHint);
	editor_ = dialog;
	dialog->setObjectName("presetEditor");
	PluginUi::apply(dialog, PluginUi::appearance(this));
	dialog->setWindowTitle(tr("Recording folder presets"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->resize(960, 480);
	dialog->setMinimumSize(720, 420);
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(12);
	auto *management = new QHBoxLayout;
	auto *inspector = new PresetInspector(static_cast<int>(locations_.size()), dialog);
	for (int row = 0; row < locations_.size(); ++row) {
		inspector->setItem(row, 0, new QStandardItem(locations_[row].first));
		inspector->setItem(row, 1, new QStandardItem(locations_[row].second));
		inspector->setItem(row, 2, new QStandardItem(games_.value(locations_[row].first)));
		inspector->setItem(row, 3, new QStandardItem(filenameLabels_.value(locations_[row].first)));
	}
	layout->addWidget(inspector, 1);
	auto *add = new PluginUi::StableButton(tr("Add preset"), dialog);
	add->setObjectName("addPreset");
	add->setProperty("presetQuietAction", true);
	DockIcons::set(add, DockIcons::Plus);
	auto *remove = new PluginUi::StableButton(tr("Remove selected"), dialog);
	remove->setObjectName("removePreset");
	remove->setProperty("presetQuietAction", true);
	remove->setAccessibleName(tr("Remove selected preset"));
	DockIcons::set(remove, DockIcons::Trash);
	remove->setToolTip(tr("Remove this preset from the list. Its folder and recordings are kept."));
	management->addWidget(add);
	management->addWidget(remove);
	auto *browse = inspector->browseButton();
	auto *linkGame = inspector->linkButton();
	linkGame->setToolTip(
		tr("Link the game executable, not its launcher. You can also type the executable filename directly."));
	auto *filenames = inspector->filenameButton();
	connect(filenames, &QPushButton::clicked, this, &FolderDock::editFilenames);
	management->addStretch();
	layout->addLayout(management);
	connect(linkGame, &QPushButton::clicked, dialog, [this, dialog, inspector] {
		const int row = inspector->currentRow();
		if (row < 0)
			return;
		const QPersistentModelIndex cell(inspector->model()->index(row, 2));
		auto *picker = new QDialog(dialog);
		picker->setObjectName("runningGamePicker");
		PluginUi::apply(picker, PluginUi::appearance(this));
		picker->setWindowTitle(tr("Link a running game"));
		picker->setAttribute(Qt::WA_DeleteOnClose);
		picker->resize(480, 180);
		auto *layout = new QVBoxLayout(picker);
		auto *help = new QLabel(
			tr("Choose the game, not its launcher. Can't find it? Enter its executable filename in the Linked game field."),
			picker);
		help->setWordWrap(true);
		layout->addWidget(help);
		auto *list = new QComboBox(picker);
		list->setObjectName("runningGameList");
		list->setAccessibleName(tr("Running game executable"));
		list->setEditable(true);
		list->setInsertPolicy(QComboBox::NoInsert);
		list->setMinimumContentsLength(28);
		list->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		list->setMaxVisibleItems(12);
		list->setIconSize(QSize(18, 18));
		list->view()->setTextElideMode(Qt::ElideMiddle);
		list->lineEdit()->setPlaceholderText(tr("Loading running applications…"));
		list->completer()->setCaseSensitivity(Qt::CaseInsensitive);
		list->setEnabled(false);
		layout->addWidget(list);
		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, picker);
		auto *link = buttons->button(QDialogButtonBox::Ok);
		link->setText(tr("Link game"));
		link->setEnabled(false);
		layout->addWidget(buttons);
		connect(list, &QComboBox::currentTextChanged, picker, [list, link](const QString &text) {
			link->setEnabled(list->findText(text, Qt::MatchExactly | Qt::MatchCaseSensitive) >= 0);
		});
		connect(buttons, &QDialogButtonBox::rejected, picker, &QDialog::reject);
		connect(buttons, &QDialogButtonBox::accepted, picker, [picker, list, inspector, cell] {
			if (!cell.isValid() ||
			    list->findText(list->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive) < 0)
				return;
			inspector->model()->setData(
				cell, list->itemText(list->findText(list->currentText(),
								    Qt::MatchExactly | Qt::MatchCaseSensitive)));
			picker->accept();
		});
		const QPointer<QDialog> guard(picker);
		const auto iconProgram = editorProbe_->program();
		const auto populate = [guard, list, help, link, cell, iconProgram](const GameSnapshot &snapshot) {
			if (!guard || (guard->parentWidget() && !guard->parentWidget()->isVisible()))
				return;
			QHash<QString, RunningGame> applications;
			for (const auto &process : snapshot.processes) {
				if (!selectableGameApplication(process))
					continue;
				const auto key = gameExecutableKey(process.executable);
				if (!applications.contains(key) || process.foreground)
					applications.insert(key, process);
			}
			auto keys = applications.keys();
			keys.sort(Qt::CaseInsensitive);
#ifdef Q_OS_WIN
			QList<QPair<int, QString>> iconRequests;
#endif
			int selected = -1;
			for (const auto &key : keys) {
				const auto process = applications.value(key);
				QIcon icon;
#ifndef Q_OS_WIN
				icon = QIcon::fromTheme(QFileInfo(process.executable).baseName());
#endif
				if (icon.isNull())
					icon = DockIcons::icon(DockIcons::Gamepad);
				list->addItem(icon, process.executable);
#ifdef Q_OS_WIN
				if (!process.imagePath.isEmpty())
					iconRequests.append({list->count() - 1, process.imagePath});
#endif
				list->setItemData(list->count() - 1,
						  "<qt>" + process.executable.toHtmlEscaped() + "</qt>",
						  Qt::ToolTipRole);
				if ((cell.isValid() && gameExecutableKey(cell.data().toString()) == key) ||
				    (selected < 0 && process.foreground))
					selected = list->count() - 1;
			}
			if (list->count() == 1)
				selected = 0;
			list->setEnabled(list->count() > 0);
			list->lineEdit()->setPlaceholderText(tr("Type to find a running application…"));
			list->setCurrentIndex(selected);
			if (selected < 0)
				list->clearEditText();
			link->setEnabled(
				list->findText(list->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive) >= 0);
			if (keys.isEmpty())
				help->setText(tr(
					"No selectable applications found. Start the game and reopen this picker, or enter its executable filename in the Linked game field."));
#ifdef Q_OS_WIN
			// Shell icon lookup may touch disconnected paths; only the bounded helper performs it.
			auto *icons = new FilesystemProbe(guard.data(), iconProgram);
			QObject::connect(guard.data(), &QDialog::finished, icons, [icons] { icons->cancel(); });
			if (auto *parentDialog = qobject_cast<QDialog *>(guard->parentWidget()))
				QObject::connect(parentDialog, &QDialog::finished, icons, [icons] { icons->cancel(); });
			auto next = std::make_shared<std::function<void(int)>>();
			const std::weak_ptr<std::function<void(int)>> weak = next;
			*next = [guard, list, icons, iconRequests, weak](int index) {
				if (!guard || index >= iconRequests.size())
					return;
				const auto entry = iconRequests[index];
				auto continuation = weak.lock();
				icons->request({entry.second, false, false, false, {}, true},
					       [guard, list, entry, index, continuation](FolderHealth result) {
						       if (!guard)
							       return;
						       QPixmap pixmap;
						       if (result.accessible &&
							   pixmap.loadFromData(result.iconPng, "PNG"))
							       list->setItemIcon(entry.first, QIcon(pixmap));
						       if (continuation)
							       (*continuation)(index + 1);
					       });
			};
			(*next)(0);
#else
			Q_UNUSED(iconProgram);
#endif
		};
		if (gameProbe_)
			populate(gameProbe_());
		else
			gamePool_.start([this, populate] {
				const auto snapshot = runningGames(true);
				QMetaObject::invokeMethod(
					this, [populate, snapshot] { populate(snapshot); }, Qt::QueuedConnection);
			});
		picker->open();
	});
	connect(browse, &QPushButton::clicked, dialog, [dialog, inspector] {
		const int row = inspector->currentRow();
		if (row < 0)
			return;
		const QPersistentModelIndex cell(inspector->model()->index(row, 1));
		auto *picker = new QFileDialog(dialog, tr("Choose preset folder"), cell.data().toString());
		picker->setObjectName("presetFolderPicker");
		picker->setAttribute(Qt::WA_DeleteOnClose);
		picker->setFileMode(QFileDialog::Directory);
		picker->setOption(QFileDialog::ShowDirsOnly);
		connect(picker, &QDialog::accepted, dialog, [picker, inspector, cell] {
			if (cell.isValid() && !picker->selectedFiles().isEmpty())
				inspector->model()->setData(cell,
							    QDir::toNativeSeparators(picker->selectedFiles().first()));
		});
		picker->open();
	});
	connect(add, &QPushButton::clicked, dialog, [inspector] {
		if (inspector->rowCount() >= 50)
			return;
		const int row = inspector->rowCount();
		inspector->insertRow(row);
		inspector->setItem(row, 0, new QStandardItem);
		inspector->setItem(row, 1, new QStandardItem);
		inspector->setItem(row, 2, new QStandardItem);
		inspector->setItem(row, 3, new QStandardItem);
		inspector->selectPreset(row, 0);
		inspector->focusField(0);
	});
	connect(remove, &QPushButton::clicked, dialog, [inspector] {
		const int row = inspector->currentRow();
		if (row >= 0)
			inspector->removeRow(row);
	});
	auto *error = inspector->errorLabel();
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
	auto *use = buttons->addButton(tr("Save and use selected"), QDialogButtonBox::ActionRole);
	use->setObjectName("usePreset");
	buttons->button(QDialogButtonBox::Save)->setToolTip(tr("Save all preset changes and create missing folders."));
	use->setToolTip(tr("Save all preset changes, then switch to the selected preset’s folder."));
	auto selectionChanged = [this, inspector, browse, remove, use, linkGame, add] {
		const bool selected = inspector->currentRow() >= 0;
		add->setEnabled(inspector->rowCount() < 50);
		browse->setEnabled(selected);
		remove->setEnabled(selected);
		use->setEnabled(selected);
		linkGame->setEnabled(selected && (gameDetectionSupported() || bool(gameProbe_)));
	};
	connect(inspector, &PresetInspector::selectionChanged, dialog, selectionChanged);
	if (inspector->rowCount())
		inspector->selectPreset(0, 0);
	selectionChanged();
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	const auto reportError = [inspector, error](int row, int column, const QString &message) {
		if (row >= 0)
			inspector->selectPreset(row, column);
		inspector->showValidation(row >= 0 ? column : -1, message);
		QAccessibleEvent event(error, QAccessible::Alert);
		QAccessible::updateAccessibility(&event);
	};
	const auto save = [this, dialog, inspector, reportError](bool apply) {
		QList<QPair<QString, QString>> entries;
		QStringList names;
		QHash<QString, QString> gameEntries;
		QHash<QString, QString> labelEntries;
		QStringList gameKeys;
		for (int row = 0; row < inspector->rowCount(); ++row) {
			const QString name = inspector->item(row, 0) ? inspector->item(row, 0)->text().trimmed()
								     : QString();
			const QString path = inspector->item(row, 1) ? inspector->item(row, 1)->text() : QString();
			if (name.isEmpty()) {
				reportError(row, 0, tr("Preset %1 needs a name.").arg(row + 1));
				return;
			}
			if (names.contains(name, Qt::CaseInsensitive)) {
				reportError(row, 0,
					    tr("The name '%1' is already used. Choose a unique name.").arg(name));
				return;
			}
			if (path.isEmpty() || !QDir::isAbsolutePath(path)) {
				reportError(row, 1, tr("%1 needs a full folder path.").arg(name));
				return;
			}
			const QString game = inspector->item(row, 2) ? inspector->item(row, 2)->text().trimmed()
								     : QString();
			const auto gameKey = gameExecutableKey(game);
			if (!game.isEmpty() && (game.contains('/') || game.contains('\\') || game.contains(':') ||
						game == "." || game == ".." || gameKeys.contains(gameKey))) {
				reportError(
					row, 2,
					tr("Use a unique executable filename, such as Game.exe, without a folder path."));
				return;
			}
			if (!gameKey.isEmpty()) {
				gameKeys.append(gameKey);
				gameEntries.insert(name, game);
			}
			const auto label = inspector->item(row, 3) ? inspector->item(row, 3)->text().trimmed()
								   : QString();
			if (!label.isEmpty() && filenameLabel(label) != label) {
				reportError(
					row, 3,
					tr("Use up to 80 characters without filename separators, trailing dots, or % formatting tokens."));
				return;
			}
			labelEntries.insert(name, label);
			names.append(name);
			entries.append({name, QDir::toNativeSeparators(QDir::cleanPath(path))});
		}
		auto bindings = std::make_shared<QHash<QString, FolderVolume>>(volumes_);
		const auto revision = profileRevision_;
		const auto generation = ++selectionGeneration_;
		const int selectedRow = inspector->currentRow();
		const QPointer<QDialog> guard(dialog);
		const auto originalDestination = destinationIdentity();
		const auto valid = [this, guard, inspector, reportError, revision, generation, originalDestination] {
			if (!guard || revision != profileRevision_ || generation != selectionGeneration_ ||
			    shuttingDown_)
				return false;
			if (originalDestination != destinationIdentity()) {
				editorProbe_->cancel();
				++selectionGeneration_;
				inspector->setEnabled(true);
				for (auto *button : guard->findChildren<QPushButton *>())
					button->setEnabled(true);
				reportError(-1, 0, tr("OBS output settings changed. Please save the presets again."));
				return false;
			}
			return true;
		};
		auto finish = [this, guard, inspector, reportError, entries, bindings, gameEntries, labelEntries, apply,
			       selectedRow, revision, generation, valid] {
			if (!valid())
				return;
			auto *dialog = guard.data();
			inspector->setEnabled(true);
			for (auto *button : dialog->findChildren<QPushButton *>())
				button->setEnabled(true);
			const bool saved = saveLocations(&entries, bindings.get(), &gameEntries, &labelEntries);

			if (!saved) {
				reportError(-1, 0, notice_);
				return;
			}
			locations_ = entries;
			games_ = gameEntries;
			filenameLabels_ = labelEntries;
			gameApplied_.clear();
			gameCandidate_.clear();
			volumes_ = *bindings;
			invalidateFolderHealth();
			const QString selected = apply && selectedRow >= 0 ? entries[selectedRow].second : QString();
			dialog->accept();
			if (!selected.isEmpty())
				QTimer::singleShot(0, this, [this, selected, revision] {
					if (revision == profileRevision_ && !shuttingDown_)
						chooseFolder(selected, true);
				});
		};
		inspector->setEnabled(false);
		for (auto *button : dialog->findChildren<QPushButton *>())
			button->setEnabled(false);
		// Cancel stays available; destroying the dialog cancels its helper.
		if (auto *box = dialog->findChild<QDialogButtonBox *>())
			box->button(QDialogButtonBox::Cancel)->setEnabled(true);
		auto next = std::make_shared<std::function<void(int)>>();
		const std::weak_ptr<std::function<void(int)>> weak = next;
		*next = [this, guard, inspector, reportError, entries, bindings, finish, revision, generation, weak,
			 valid](int row) {
			if (!valid())
				return;
			if (row >= entries.size()) {
				finish();
				return;
			}
			const auto entry = entries[row];
			bool known = false;
			for (const auto &existing : locations_)
				if (existing.second == entry.second)
					known = true;
			auto continuation = weak.lock();
			const auto done = [this, guard, inspector, reportError, entry, row, known, bindings,
					   continuation, revision, generation, valid](FolderHealth h) {
				if (!valid())
					return;
				if (!known && !h.accessible) {
					inspector->setEnabled(true);
					for (auto *button : guard->findChildren<QPushButton *>())
						button->setEnabled(true);
					reportError(row, 1, h.error);
					return;
				}
				if (h.accessible && h.volume.known() &&
				    !bindings->value(normalizedFolder(entry.second)).known())
					bindings->insert(normalizedFolder(entry.second), h.volume);
				if (continuation)
					(*continuation)(row + 1);
			};
			FolderRequest request{entry.second, !known, false, !known,
					      bindings->value(normalizedFolder(entry.second))};
			if (synchronousChecks_)
				done(prepareFolder(request));
			else
				editorProbe_->request(request, done);
		};
		(*next)(0);
	};
	connect(buttons, &QDialogButtonBox::accepted, dialog, [save] { save(false); });
	connect(use, &QPushButton::clicked, dialog, [save] { save(true); });
	connect(dialog, &QDialog::finished, this, [this, dialog, inspector] {
		editorProbe_->cancel();
		++selectionGeneration_;
		presetGeometry_ = dialog->saveGeometry();
		presetSplitter_ = inspector->splitterState();
		saveLocations();
	});
	connect(dialog, &QObject::destroyed, this, [this] {
		editor_.clear();
		refresh();
	});
	PluginUi::apply(dialog, PluginUi::appearance(this));
	inspector->restoreSplitter(presetSplitter_);
	if (!presetGeometry_.isEmpty())
		dialog->restoreGeometry(presetGeometry_);
	dialog->open();
	inspector->listView()->setFocus(Qt::OtherFocusReason);
	refresh();
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include "filename-prefix.hpp"
#include "preset-inspector.hpp"
#include "preset-dialog.hpp"
#include "filename-workspace.hpp"
#include "settings-store.hpp"
#include <QAccessible>
#include <QComboBox>
#include <QButtonGroup>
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
#include <QGroupBox>
#include <QTabWidget>
#include <QAction>
#include <QRadioButton>
#include <util/config-file.h>
#include <QScrollArea>
#include <QSplitter>
#include <QScrollBar>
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
		unmatchedExpanded_ = settings_->value("unmatchedExpanded", true).toBool();
		presetGeometry_ = settings_->value("presetGeometry").toByteArray();
		presetSplitter_ = settings_->value("presetSplitter").toByteArray();
		const QSignalBlocker choicesBlock(recordingChoices_);
		const int legacyBehavior = settings_->value("autoStop", false).toBool()
						   ? (settings_->value("autoResumeRecording", false).toBool() ? 2 : 1)
						   : 0;
		const int savedMode = settings_->value("recordingBehavior", legacyBehavior).toInt();
		recordingMode_ = static_cast<RecordingMode>(savedMode >= 0 && savedMode <= 2 ? savedMode : 0);
		recordingChoices_->button(static_cast<int>(recordingMode_))->setChecked(true);
		compactMode_ = settings_->value("dockCompact", false).toBool();
		QSignalBlocker gameBlock(gameAuto_);
		gameAuto_->setChecked(settings_->value("autoGame", false).toBool());
		filenameMode_ =
			settings_->contains("filenameMode")
				? filenameNamingModeFromValue(settings_->value("filenameMode").toInt())
				: filenameNamingModeFromLegacy(settings_->value("filenamePreset", false).toBool(),
							       settings_->value("filenameFallback", false).toBool());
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
		obsFolders_ = settings_->value("obsRecordingFolders").toMap();
		pluginFolders_ = settings_->value("pluginRecordingFolders").toMap();
		filenameSettings_ = Filenames::Settings::decode(settings_->value("filenameConfig").toByteArray());
		const FolderVolume unmatchedVolume{
			QByteArray::fromBase64(settings_->value("unmatchedVolumeDevice").toByteArray()),
			settings_->value("unmatchedVolumeRoot").toString()};
		if (unmatchedVolume.known() && !filenameSettings_.unmatchedFolder.isEmpty())
			volumes_.insert(normalizedFolder(filenameSettings_.unmatchedFolder), unmatchedVolume);
		filenameCounter_->store(qMax<quint64>(1, settings_->value("filenameCounter", 1).toULongLong()));
		persistedFilenameCounter_ = filenameCounter_->load();
		const bool legacy = !settings_->contains("filenameConfig");
		for (const auto &entry : locations_) {
			auto id = filenameSettings_.ids.value(entry.first);
			if (id.isEmpty()) {
				id = Filenames::newId();
				filenameSettings_.ids.insert(entry.first, id);
			}
			if (!filenameSettings_.presets.contains(id)) {
				Filenames::Preset p;
				if (legacy && filenameMode_ != FilenameNamingMode::Off)
					p.recording = {"custom", "{game}_{obs_filename}"};
				filenameSettings_.presets.insert(id, p);
			}
		}
		if (!settings_->value("presetOnlyFilenames", false).toBool()) {
			const auto original = settings_->fileName();
			const auto backup = original + ".before-1.17.0";
			if (QFileInfo(original).isFile() && !QFileInfo::exists(backup) &&
			    !QFile::copy(original, backup))
				notice_ = tr(
					"Could not back up the previous filename settings. Keep a copy of the settings file before saving changes.");
		}
		// v1.17 removes global overrides and shared templates. Preserve assigned
		// patterns as independent preset rules, without affecting arbitrary folders.
		filenameSettings_ = Filenames::presetOnly(filenameSettings_);
		if (!filenameSettings_.unmatchedConfigured) {
			filenameSettings_.unmatchedConfigured = true;
			if (filenameMode_ == FilenameNamingMode::UnmatchedGame)
				filenameSettings_.unmatched = {{"auto", {}}, {"auto", {}}};
		}
		if (!settings_->value("presetOnlyFilenames", false).toBool() &&
		    filenameMode_ == FilenameNamingMode::Off)
			for (auto &preset : filenameSettings_.presets)
				preset = {};
		filenameMode_ = filenameMode_ == FilenameNamingMode::UnmatchedGame ? FilenameNamingMode::UnmatchedGame
										   : FilenameNamingMode::Presets;
		if (settings_->status() != QSettings::NoError)
			notice_ = tr("Could not read saved dock preferences.");
	}
}

bool FolderDock::saveLocations(const QList<QPair<QString, QString>> *candidate,
			       const QHash<QString, FolderVolume> *bindings, const QHash<QString, QString> *games,
			       const QHash<QString, QString> *labels, const Filenames::Settings *filenames,
			       const bool *compact)
{
	if (!settings_)
		return true;
	const auto &entries = candidate ? *candidate : locations_;
	const auto &volumes = bindings ? *bindings : volumes_;
	const auto &gameEntries = games ? *games : games_;
	const auto &labelEntries = labels ? *labels : filenameLabels_;
	const auto &naming = filenames ? *filenames : filenameSettings_;
	const bool saved = saveSettingsAtomically(
		settings_->fileName(),
		[&](QSettings &settings) {
			settings.setValue("autoStop", recordingMode_ != RecordingMode::Keep);
			settings.setValue("recordingBehavior", static_cast<int>(recordingMode_));
			settings.setValue("dockCompact", compact ? *compact : compactMode_);
			settings.setValue("autoResumeRecording", recordingMode_ == RecordingMode::Continue);
			settings.setValue("autoGame", gameAuto_->isChecked());
			settings.setValue("filenameMode", static_cast<int>(filenameMode_));
			settings.setValue("filenameConfig", naming.encode());
			settings.setValue("obsRecordingFolders", obsFolders_);
			settings.setValue("pluginRecordingFolders", pluginFolders_);
			const auto unmatchedVolume = volumes.value(normalizedFolder(naming.unmatchedFolder));
			settings.setValue("unmatchedVolumeDevice", unmatchedVolume.device.toBase64());
			settings.setValue("unmatchedVolumeRoot", unmatchedVolume.root);
			settings.setValue("presetOnlyFilenames", true);
			settings.setValue("filenameCounter", filenameCounter_->load());
			// Preserve compatible preferences when rolling back to a two-toggle build.
			settings.setValue("filenamePreset", filenameMode_ != FilenameNamingMode::Off);
			settings.setValue("filenameFallback", filenameMode_ == FilenameNamingMode::UnmatchedGame);
			settings.setValue("unmatchedExpanded", unmatchedExpanded_);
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
		action->setEnabled(unavailableReason(true).isEmpty());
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
		action->setEnabled(unavailableReason(true).isEmpty());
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
	auto *dialog = new PresetDialog(this);
	dialog->setWindowFlags(dialog->windowFlags() & ~Qt::WindowContextHelpButtonHint);
	editor_ = dialog;
	dialog->setObjectName("presetEditor");
	PluginUi::apply(dialog, PluginUi::appearance(this));
	dialog->setWindowTitle(tr("Recording Folder settings"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->resize(1040, 660);
	dialog->setMinimumSize(760, 620);
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(12);
	auto *inspector = new PresetInspector(static_cast<int>(locations_.size()), dialog);
	layout->addWidget(inspector, 1);
	inspector->setMinimumHeight(qMax(210, dialog->fontMetrics().height() * 10));
	for (int row = 0; row < locations_.size(); ++row) {
		inspector->setItem(row, 0, new QStandardItem(locations_[row].first));
		inspector->setItem(row, 1, new QStandardItem(locations_[row].second));
		inspector->setItem(row, 2, new QStandardItem(games_.value(locations_[row].first)));
		inspector->setItem(row, 3, new QStandardItem(filenameLabels_.value(locations_[row].first)));
	}
	for (int row = 0; row < locations_.size(); ++row) {
		const auto id = filenameSettings_.ids.value(locations_[row].first);
		const auto preset = filenameSettings_.presets.value(id);
		const QStringList values{id, preset.recording.source, preset.recording.pattern, preset.replay.source,
					 preset.replay.pattern};
		for (int column = 4; column < 9; ++column)
			inspector->setItem(row, column, new QStandardItem(values[column - 4]));
	}
	auto *windowSizer = new PresetWindowSizer(dialog, inspector);
	auto *add = new PluginUi::StableButton(tr("New preset"), inspector);
	add->setObjectName("addPreset");
	add->setProperty("presetQuietAction", true);
	DockIcons::set(add, DockIcons::Plus);
	inspector->sidebarLayout()->addWidget(add);
	QWidget::setTabOrder(inspector->listView(), add);
	auto *presetMenu = new QMenu(dialog);
	auto *remove = presetMenu->addAction(DockIcons::icon(DockIcons::Trash), tr("Delete preset"));
	remove->setObjectName("removePreset");
	remove->setToolTip(tr("Remove this preset. Its folder and recordings are kept."));
	connect(inspector, &PresetInspector::presetMenuRequested, dialog,
		[presetMenu](const QPoint &position) { presetMenu->popup(position); });
	auto *browse = inspector->browseButton();
	auto *linkGame = inspector->linkButton();
	linkGame->setToolTip(
		tr("Link the game executable, not its launcher. You can also type the executable filename directly."));
	auto *filenamePanel =
		new FilenameWorkspace(inspector, filenameSettings_, static_cast<int>(filenameMode_), dialog);
	inspector->setGlobalWidget(filenamePanel);
	filenamePanel->setUnmatchedExpanded(unmatchedExpanded_);
	connect(filenamePanel, &FilenameWorkspace::disclosureChanged, dialog,
		[this, filenamePanel, windowSizer](bool expanded) {
			const bool previous = unmatchedExpanded_;
			unmatchedExpanded_ = expanded;
			if (!saveLocations()) {
				unmatchedExpanded_ = previous;
				const QSignalBlocker blocker(filenamePanel);
				filenamePanel->setUnmatchedExpanded(previous);
			}
			windowSizer->requestFit(true);
		});
	connect(filenamePanel, &FilenameWorkspace::changed, windowSizer, [windowSizer] { windowSizer->requestFit(); });
	connect(inspector, &PresetInspector::selectionChanged, windowSizer,
		[windowSizer] { windowSizer->requestFit(); });
	connect(inspector->findChild<QSplitter *>("presetSplitter"), &QSplitter::splitterMoved, windowSizer,
		[windowSizer](int, int) { windowSizer->requestFit(); });
	filenamePanel->setDetectedExecutable(now() - fallbackObservedAt_ <= 6000 ? fallbackExecutable_ : QString());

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
		inspector->setItem(row, 4, new QStandardItem(Filenames::newId()));
		inspector->setItem(row, 5, new QStandardItem("obs"));
		inspector->setItem(row, 7, new QStandardItem("obs"));
		inspector->selectPreset(row, 0);
		inspector->focusField(0);
	});
	connect(remove, &QAction::triggered, dialog, [inspector] {
		const int row = inspector->currentRow();
		if (row >= 0)
			inspector->removeRow(row);
	});
	auto *error = inspector->errorLabel();
	auto *footer = new QWidget(dialog);
	auto *footerRow = new QHBoxLayout(footer);
	footerRow->setContentsMargins(0, 0, 0, 0);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, footer);
	buttons->setObjectName("presetActions");
	buttons->button(QDialogButtonBox::Save)->setText(tr("Save changes"));
	buttons->button(QDialogButtonBox::Save)->setObjectName("presetSaveChanges");
	buttons->button(QDialogButtonBox::Save)->setAutoDefault(false);
	auto *saveUse = inspector->useButton();
	saveUse->setDefault(false);
	buttons->addButton(saveUse, QDialogButtonBox::ActionRole);
	footerRow->addStretch();
	footerRow->addWidget(buttons);
	layout->addWidget(footer);
	connect(buttons, &QDialogButtonBox::rejected, dialog, [dialog] { dialog->done(QDialog::Rejected); });
	auto selectionChanged = [this, inspector, browse, remove, linkGame, add] {
		const bool selected = inspector->currentRow() >= 0;
		add->setEnabled(inspector->rowCount() < 50);
		browse->setEnabled(selected);
		remove->setEnabled(selected);
		linkGame->setEnabled(selected && (gameDetectionSupported() || bool(gameProbe_)));
	};
	connect(inspector, &PresetInspector::selectionChanged, dialog, selectionChanged);
	if (inspector->rowCount()) {
		int selected = 0;
		const auto activeName = activeFilenamePreset();
		for (int row = 0; row < inspector->rowCount(); ++row)
			if (inspector->item(row, 0) && inspector->item(row, 0)->text() == activeName)
				selected = row;
		inspector->selectPreset(selected, 0);
	}
	selectionChanged();
	auto snapshot = [inspector] {
		QList<QStringList> values;
		for (int row = 0; row < inspector->rowCount(); ++row) {
			QStringList fields;
			for (int column = 0; column < 9; ++column)
				fields.append(inspector->item(row, column) ? inspector->item(row, column)->text()
									   : QString());
			values.append(fields);
		}
		return values;
	};
	auto baseline = std::make_shared<QList<QStringList>>(snapshot());
	auto baselineMode = std::make_shared<int>(filenamePanel->mode());
	auto baselineNaming = std::make_shared<QByteArray>(filenamePanel->snapshot().encode());
	dialog->hasUnsavedChanges = [snapshot, baseline, baselineMode, baselineNaming, filenamePanel] {
		return snapshot() != *baseline || filenamePanel->mode() != *baselineMode ||
		       filenamePanel->snapshot().encode() != *baselineNaming;
	};
	auto updateActive = [this, inspector] {
		auto *config = obs_frontend_get_profile_config();
		QString active;

		if (config) {
			const bool advanced = QString::fromUtf8(config_get_string(config, "Output", "Mode")) ==
					      "Advanced";
			const bool ffmpeg = advanced && QString::fromUtf8(config_get_string(config, "AdvOut",
											    "RecType")) == "FFmpeg";
			const auto folder = normalizedFolder(
				QString::fromUtf8(config_get_string(config, advanced ? "AdvOut" : "SimpleOutput",
								    ffmpeg     ? "FFFilePath"
								    : advanced ? "RecFilePath"
									       : "FilePath")));
			int matches = 0;
			for (const auto &preset : locations_)
				if (normalizedFolder(preset.second) == folder) {
					active = filenameSettings_.ids.value(preset.first);

					++matches;
				}
			if (matches != 1 || (ffmpeg && !config_get_bool(config, "AdvOut", "FFOutputToFile"))) {
				active.clear();
			}
		}
		inspector->setActivePresetId(active);
	};
	auto updateActions = [this, dialog, buttons, saveUse, inspector, selectionChanged, updateActive] {
		selectionChanged();
		updateActive();
		const bool busy = dialog->property("savingPresets").toBool() || operation_ != Operation::Idle;
		buttons->button(QDialogButtonBox::Save)->setEnabled(dialog->hasUnsavedChanges() && !busy);
		const auto row = inspector->currentRow();
		const auto name = row >= 0 && inspector->item(row, 0) ? inspector->item(row, 0)->text() : QString();
		saveUse->setText(tr("Use %1 and close").arg(QString(name).replace("&", "&&")));
		const auto reason = unavailableReason(true);
		saveUse->setEnabled(row >= 0 && !busy && reason.isEmpty());
		saveUse->setToolTip(tr("Save all settings edits, activate %1, and close this window.").arg(name));
	};
	connect(inspector->model(), &QStandardItemModel::itemChanged, dialog, updateActions);
	connect(inspector, &PresetInspector::selectionChanged, dialog, updateActions);
	connect(filenamePanel, &FilenameWorkspace::changed, dialog, updateActions);
	auto finishActivation = [this, dialog, inspector] {
		if (!dialog->property("activatingPreset").toBool() || operation_ != Operation::Idle)
			return;
		dialog->setProperty("activatingPreset", false);
		if (!notice_.isEmpty())
			inspector->showValidation(-1, notice_);
		else if (dialog->property("closeAfterActivation").toBool())
			dialog->done(QDialog::Accepted);
	};
	auto *activeTimer = new QTimer(dialog);
	activeTimer->setObjectName("activePresetPoll");
	activeTimer->setInterval(200);
	connect(activeTimer, &QTimer::timeout, dialog, [this, filenamePanel, updateActions, finishActivation] {
		filenamePanel->setDetectedExecutable(now() - fallbackObservedAt_ <= 6000 ? fallbackExecutable_
											 : QString());
		updateActions();
		finishActivation();
	});
	activeTimer->start();
	updateActions();
	const auto reportError = [inspector, error](int row, int column, const QString &message) {
		if (row >= 0)
			inspector->selectPreset(row, column);
		inspector->showValidation(row >= 0 ? column : -1, message);
		QAccessibleEvent event(error, QAccessible::Alert);
		QAccessible::updateAccessibility(&event);
	};
	const auto save = [this, dialog, inspector, reportError, baseline, baselineMode, baselineNaming, snapshot,
			   filenamePanel, updateActions, finishActivation](bool activateSelected) {
		const int selectedRow = inspector->currentRow();
		const auto draftMode = filenameNamingModeFromValue(filenamePanel->mode());
		const auto draftNaming = filenamePanel->snapshot();
		const auto namingError = Filenames::validate(draftNaming);
		if (!namingError.isEmpty()) {
			reportError(-1, 0, namingError);
			return;
		}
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
		const QPointer<QDialog> guard(dialog);
		const auto originalDestination = destinationIdentity();
		const auto valid = [this, guard, inspector, reportError, revision, generation, originalDestination,
				    updateActions] {
			if (!guard || revision != profileRevision_ || generation != selectionGeneration_ ||
			    shuttingDown_)
				return false;
			if (originalDestination != destinationIdentity()) {
				editorProbe_->cancel();
				++selectionGeneration_;
				guard->setProperty("savingPresets", false);
				inspector->setEnabled(true);
				if (auto *mode = guard->findChild<FilenameWorkspace *>("filenameSettingsPanel"))
					mode->setEnabled(true);
				for (auto *button : guard->findChildren<QPushButton *>())
					button->setEnabled(true);
				updateActions();
				reportError(-1, 0, tr("OBS output settings changed. Please save the presets again."));
				return false;
			}
			return true;
		};
		auto finish = [this, guard, inspector, reportError, entries, bindings, gameEntries, labelEntries,
			       activateSelected, selectedRow, revision, generation, valid, baseline, baselineMode,
			       baselineNaming, draftNaming, snapshot, draftMode, updateActions, finishActivation] {
			if (!valid())
				return;
			auto *dialog = guard.data();
			guard->setProperty("savingPresets", false);
			inspector->setEnabled(true);
			if (auto *mode = guard->findChild<FilenameWorkspace *>("filenameSettingsPanel"))
				mode->setEnabled(true);
			for (auto *button : dialog->findChildren<QPushButton *>())
				button->setEnabled(true);
			const auto previousMode = filenameMode_;
			filenameMode_ = draftMode;
			const bool saved =
				saveLocations(&entries, bindings.get(), &gameEntries, &labelEntries, &draftNaming);

			if (!saved) {
				filenameMode_ = previousMode;
				updateActions();
				reportError(-1, 0, notice_);
				return;
			}
			locations_ = entries;
			games_ = gameEntries;
			filenameLabels_ = labelEntries;
			filenameSettings_ = draftNaming;
			gameApplied_.clear();
			gameCandidate_.clear();
			volumes_ = *bindings;
			if (needsGameNames() || gameAuto_->isChecked()) {
				gameTimer_->start();
				scanGames();
			} else
				gameTimer_->stop();
			invalidateFolderHealth();
			for (int row = 0; row < entries.size(); ++row) {
				inspector->item(row, 0)->setText(entries[row].first);
				inspector->item(row, 1)->setText(entries[row].second);
				inspector->item(row, 2)->setText(gameEntries.value(entries[row].first));
				inspector->item(row, 3)->setText(labelEntries.value(entries[row].first));
			}
			*baseline = snapshot();
			*baselineMode = static_cast<int>(filenameMode_);
			*baselineNaming = filenameSettings_.encode();
			updateLocations();
			updateActions();
			if (activateSelected && selectedRow >= 0) {
				dialog->setProperty("activatingPreset", true);
				chooseFolder(entries[selectedRow].second, true);
				updateActions();
				finishActivation();
			}
		};
		dialog->setProperty("savingPresets", true);
		inspector->setEnabled(false);
		filenamePanel->setEnabled(false);
		for (auto *button : dialog->findChildren<QPushButton *>())
			button->setEnabled(false);
		// Cancel and title-bar close remain available while folder checks run.
		if (auto *actions = dialog->findChild<QDialogButtonBox *>("presetActions"))
			actions->button(QDialogButtonBox::Cancel)->setEnabled(true);

		auto probeEntries = entries;
		if (draftNaming.unmatchedCustomFolder)
			probeEntries.append({tr("Without a preset"), draftNaming.unmatchedFolder});
		auto next = std::make_shared<std::function<void(int)>>();
		const std::weak_ptr<std::function<void(int)>> weak = next;
		*next = [this, guard, inspector, reportError, entries, probeEntries, bindings, finish, revision,
			 generation, weak, valid, updateActions](int row) {
			if (!valid())
				return;
			if (row >= probeEntries.size()) {
				finish();
				return;
			}
			const auto entry = probeEntries[row];
			const bool unmatched = row >= entries.size();
			bool known = unmatched && filenameSettings_.unmatchedCustomFolder &&
				     normalizedFolder(filenameSettings_.unmatchedFolder) ==
					     normalizedFolder(entry.second);
			for (const auto &existing : locations_)
				if (existing.second == entry.second)
					known = true;
			auto continuation = weak.lock();
			const auto done = [this, guard, inspector, reportError, entry, row, known, unmatched, bindings,
					   continuation, revision, generation, valid, updateActions](FolderHealth h) {
				if (!valid())
					return;
				if (!known && !h.accessible) {
					guard->setProperty("savingPresets", false);
					inspector->setEnabled(true);
					if (auto *mode = guard->findChild<FilenameWorkspace *>("filenameSettingsPanel"))
						mode->setEnabled(true);
					for (auto *button : guard->findChildren<QPushButton *>())
						button->setEnabled(true);
					updateActions();
					reportError(unmatched ? -1 : row, 1, h.error);
					if (unmatched)
						guard->findChild<QLineEdit *>("unmatchedFolderPath")->setFocus();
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
	auto activate = [this, dialog, inspector, save, updateActions, finishActivation](bool close) {
		dialog->setProperty("closeAfterActivation", close);
		if (dialog->hasUnsavedChanges()) {
			save(true);
			return;
		}
		const auto row = inspector->currentRow();
		if (row < 0)
			return;
		dialog->setProperty("activatingPreset", true);
		chooseFolder(inspector->item(row, 1)->text(), true);
		updateActions();
		finishActivation();
	};
	connect(saveUse, &QPushButton::clicked, dialog, [activate] { activate(true); });
	connect(inspector, &PresetInspector::activationRequested, dialog, [saveUse, activate](int) {
		if (saveUse->isEnabled())
			activate(false);
	});
	connect(dialog, &QDialog::finished, this, [this, dialog, inspector] {
		editorProbe_->cancel();
		if (dialog->property("activatingPreset").toBool())
			cancelRecordingHandoff();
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
	windowSizer->fit();
	dialog->show();
	inspector->listView()->setFocus(Qt::OtherFocusReason);
	refresh();
}

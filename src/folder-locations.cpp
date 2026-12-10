// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include "filename-prefix.hpp"
#include "preset-cell-delegate.hpp"
#include "preset-table.hpp"
#include <QAccessible>
#include <QComboBox>
#include <QFileIconProvider>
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
#include <QTableWidget>
#include <QVBoxLayout>
#include <QSaveFile>
#include <QTemporaryDir>
#include <obs.h>

void FolderDock::loadLocations()
{
	if (settings_) {
		presetGeometry_ = settings_->value("presetGeometry").toByteArray();
		QSignalBlocker block(automatic_);
		automatic_->setChecked(settings_->value("autoStop", false).toBool());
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
			if (volume.known()) volumes_.insert(normalizedFolder(path), volume);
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
	QTemporaryDir staging;
	bool saved = staging.isValid();
	if (saved) {
		const QString stagedFile = staging.filePath("settings.ini");
		QSettings settings(stagedFile, QSettings::IniFormat);
		settings.setValue("autoStop", automatic_->isChecked());
		settings.setValue("autoGame", gameAuto_->isChecked());
		settings.setValue("filenamePreset", prefixPreset_);
		settings.setValue("filenameFallback", prefixFallback_);
		settings.setValue("presetGeometry", presetGeometry_);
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
		settings.sync();
		QFile input(stagedFile);
		QSaveFile output(settings_->fileName());
		saved = settings.status() == QSettings::NoError && input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly);
		if (saved) {
			const QByteArray bytes = input.readAll();
			saved = output.write(bytes) == bytes.size() && output.commit();
		}
	}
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
	dialog->resize(960, 420);
	dialog->setMinimumSize(720, 360);
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(12);
	auto *management = new QHBoxLayout;
	auto *table = new PresetTable(static_cast<int>(locations_.size()), 4, dialog);
	table->setObjectName("presetTable");
	table->setAccessibleName(tr("Recording folder presets"));
	table->setHorizontalHeaderLabels({tr("Name"), tr("Folder path"), tr("Linked game (optional)"), tr("Filename label (optional)")});
	table->verticalHeader()->hide();
	table->setShowGrid(true);
	table->verticalHeader()->setDefaultSectionSize(qMax(32, table->fontMetrics().height() + 12));
	table->horizontalHeaderItem(1)->setToolTip(tr("Full recording folder path. Saving creates missing folders."));
	table->horizontalHeaderItem(2)->setToolTip(tr("Game executable filename for automatic preset switching. Leave blank for manual selection."));
	table->setCornerButtonEnabled(false);
	table->horizontalHeader()->setStretchLastSection(false);
	table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	table->setColumnWidth(0, 130);
	table->setColumnWidth(3, 180);
	table->horizontalHeaderItem(3)->setToolTip(tr("Literal name placed before OBS’s filename. Enable it in Filenames. Leave blank to use executable fallback or the original filename."));
	table->setColumnWidth(2, 200);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setSelectionMode(QAbstractItemView::SingleSelection);
	table->setItemDelegate(new PresetCellDelegate(table));
	table->setMouseTracking(true);
	table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
			       QAbstractItemView::AnyKeyPressed);
	for (int row = 0; row < locations_.size(); ++row) {
		table->setItem(row, 0, new QTableWidgetItem(locations_[row].first));
		table->setItem(row, 1, new QTableWidgetItem(locations_[row].second));
		table->setItem(row, 2, new QTableWidgetItem(games_.value(locations_[row].first)));
		table->setItem(row, 3, new QTableWidgetItem(filenameLabels_.value(locations_[row].first)));
	}
	auto *gridArea = new QWidget(dialog);
	auto *gridLayout = new QVBoxLayout(gridArea);
	gridLayout->setContentsMargins(0, 0, 0, 0);
	gridLayout->setSpacing(10);
	gridLayout->addWidget(table, 1);
	gridLayout->setAlignment(Qt::AlignTop);
	layout->addWidget(gridArea, 1);
	auto updateTooltips = [table] {
		for (int row = 0; row < table->rowCount(); ++row)
			for (int column = 0; column < table->columnCount(); ++column)
				if (auto *item = table->item(row, column))
					item->setToolTip("<qt>" + item->text().toHtmlEscaped() + "</qt>");
	};
	updateTooltips();
	connect(table, &QTableWidget::itemChanged, dialog, [table](QTableWidgetItem *item) {
		const QSignalBlocker block(table);
		item->setToolTip("<qt>" + item->text().toHtmlEscaped() + "</qt>");
	});
	auto *add = new PluginUi::StableButton(tr("Add preset"), dialog);
	add->setObjectName("addPreset");
	DockIcons::set(add, DockIcons::Plus);
	auto *remove = new PluginUi::StableButton(tr("Remove"), dialog);
	remove->setAccessibleName(tr("Remove selected preset"));
	DockIcons::set(remove, DockIcons::Trash);
	remove->setToolTip(tr("Remove this preset from the list. Its folder and recordings are kept."));
	management->addWidget(add);
	management->addWidget(remove);
	auto *browse = new PluginUi::StableButton(tr("Choose folder…"), dialog);
	browse->setObjectName("browsePreset");
	DockIcons::set(browse, DockIcons::Folder);
	auto *tools = new QHBoxLayout;
	tools->addWidget(browse);
	auto *linkGame = new PluginUi::StableButton(tr("Link running game…"), dialog);
	linkGame->setObjectName("linkRunningGame");
	DockIcons::set(linkGame, DockIcons::Gamepad);
	linkGame->setToolTip(
		tr("Link the game executable, not its launcher. You can also type the executable name in the table."));
	tools->addWidget(linkGame);
	tools->addStretch();
	auto *filenames = new PluginUi::StableButton(tr("Filenames…"), dialog);
	filenames->setObjectName("filenameSettings");
	filenames->setToolTip(tr("Configure filename prefixes. Save preset edits first to include them in the preview."));
	tools->addWidget(filenames);
	connect(filenames, &QPushButton::clicked, this, &FolderDock::editFilenames);
	auto *toolbar = new PluginUi::ScrollContent;
	toolbar->setObjectName("presetGridToolbar");
	toolbar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	auto *toolbarLayout = new QHBoxLayout(toolbar);
	toolbarLayout->setContentsMargins(0, 0, 0, 0);
	toolbarLayout->setSpacing(12);
	auto *managementGroup = new QWidget(toolbar);
	management->setContentsMargins(0, 0, 0, 0);
	managementGroup->setLayout(management);
	auto *toolsGroup = new QWidget(toolbar);
	tools->setContentsMargins(0, 0, 0, 0);
	toolsGroup->setLayout(tools);
	toolbarLayout->addWidget(managementGroup);
	toolbarLayout->addWidget(toolsGroup, 1);
	gridLayout->addWidget(toolbar);
	new PluginUi::ResponsiveActions(toolbar, toolbarLayout, managementGroup, toolsGroup);
	connect(linkGame, &QPushButton::clicked, dialog, [this, dialog, table] {
		const int row = table->currentRow();
		if (row < 0)
			return;
		const QPersistentModelIndex cell(table->model()->index(row, 2));
		auto *picker = new QDialog(dialog);
		picker->setObjectName("runningGamePicker");
		PluginUi::apply(picker, PluginUi::appearance(this));
		picker->setWindowTitle(tr("Link a running game"));
		picker->setAttribute(Qt::WA_DeleteOnClose);
		picker->resize(480, 180);
		auto *layout = new QVBoxLayout(picker);
		auto *help = new QLabel(
			tr("Choose the game, not its launcher. Can't find it? Enter its executable filename in the preset table."),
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
		connect(buttons, &QDialogButtonBox::accepted, picker, [picker, list, table, cell] {
			if (!cell.isValid() ||
			    list->findText(list->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive) < 0)
				return;
			table->model()->setData(
				cell, list->itemText(list->findText(list->currentText(),
								    Qt::MatchExactly | Qt::MatchCaseSensitive)));
			picker->accept();
		});
		const QPointer<QDialog> guard(picker);
		const auto populate = [guard, list, help, link, cell](const GameSnapshot &snapshot) {
			if (!guard)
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
			QFileIconProvider provider;
			int selected = -1;
			for (const auto &key : keys) {
				const auto process = applications.value(key);
				QIcon icon;
#ifndef Q_OS_WIN
				icon = QIcon::fromTheme(QFileInfo(process.executable).baseName());
#endif
				if (icon.isNull() && !process.imagePath.isEmpty() &&
				    !QDir::fromNativeSeparators(process.imagePath).startsWith("//"))
					icon = provider.icon(QFileInfo(process.imagePath));
				if (icon.isNull())
					icon = DockIcons::icon(DockIcons::Gamepad);
				list->addItem(icon, process.executable);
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
					"No selectable applications found. Start the game and reopen this picker, or enter its executable filename in the preset table."));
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
	connect(browse, &QPushButton::clicked, dialog, [dialog, table] {
		const int row = table->currentRow();
		if (row < 0) return;
		const QPersistentModelIndex cell(table->model()->index(row, 1));
		auto *picker = new QFileDialog(dialog, tr("Choose preset folder"), cell.data().toString());
		picker->setObjectName("presetFolderPicker");
		picker->setAttribute(Qt::WA_DeleteOnClose);
		picker->setFileMode(QFileDialog::Directory);
		picker->setOption(QFileDialog::ShowDirsOnly);
		connect(picker, &QDialog::accepted, dialog, [picker, table, cell] {
			if (cell.isValid() && !picker->selectedFiles().isEmpty())
				table->model()->setData(cell, QDir::toNativeSeparators(picker->selectedFiles().first()));
		});
		picker->open();
	});
	connect(add, &QPushButton::clicked, dialog, [table] {
		if (table->rowCount() >= 50)
			return;
		const int row = table->rowCount();
		table->insertRow(row);
		table->setItem(row, 0, new QTableWidgetItem);
		table->setItem(row, 1, new QTableWidgetItem);
		table->setItem(row, 2, new QTableWidgetItem);
		table->setItem(row, 3, new QTableWidgetItem);
		table->setCurrentCell(row, 0);
		table->editItem(table->item(row, 0));
	});
	connect(remove, &QPushButton::clicked, dialog, [table] {
		for (int row = table->rowCount() - 1; row >= 0; --row)
			if (table->selectionModel()->isRowSelected(row, {}))
				table->removeRow(row);
	});
	auto *error = new QLabel(dialog);
	error->setObjectName("presetError");
	error->setTextFormat(Qt::PlainText);
	error->setWordWrap(true);
	error->setStyleSheet(dialog->palette().color(QPalette::Window).lightness() < 128 ? "color: #ffb2b7;"
											 : "color: #a01924;");
	layout->addWidget(error);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
	auto *use = buttons->addButton(tr("Save and use selected"), QDialogButtonBox::ActionRole);
	use->setObjectName("usePreset");
	buttons->button(QDialogButtonBox::Save)->setToolTip(tr("Save all preset changes and create missing folders."));
	use->setToolTip(tr("Save all preset changes, then switch to the selected preset’s folder."));
	auto selectionChanged = [this, table, browse, remove, use, linkGame] {
		const bool selected = table->currentRow() >= 0;
		browse->setEnabled(selected);
		remove->setEnabled(selected);
		use->setEnabled(selected);
		linkGame->setEnabled(selected && (gameDetectionSupported() || bool(gameProbe_)));
	};
	connect(table, &QTableWidget::itemSelectionChanged, dialog, selectionChanged);
	if (table->rowCount()) table->setCurrentCell(0, 0);
	selectionChanged();
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	const auto reportError = [table, error](int row, int column, const QString &message) {
		error->setText(message);
		error->setAccessibleName(message);
		if (row >= 0) {
			table->setCurrentCell(row, column);
			table->setFocus(Qt::OtherFocusReason);
		}
		QAccessibleEvent event(error, QAccessible::Alert);
		QAccessible::updateAccessibility(&event);
	};
	connect(table, &QTableWidget::itemChanged, dialog, [error] {
		error->clear();
		error->setAccessibleName({});
	});
	const auto save = [this, dialog, table, error, reportError](bool apply) {
		QList<QPair<QString, QString>> entries;
		QStringList names;
		QHash<QString, QString> gameEntries;
		QHash<QString, QString> labelEntries;
		QStringList gameKeys;
		for (int row = 0; row < table->rowCount(); ++row) {
			const QString name = table->item(row, 0) ? table->item(row, 0)->text().trimmed() : QString();
			const QString path = table->item(row, 1) ? table->item(row, 1)->text() : QString();
			if (name.isEmpty()) {
				reportError(row, 0, tr("Preset %1 needs a name.").arg(row + 1));
				return;
			}
			if (names.contains(name, Qt::CaseInsensitive)) {
				reportError(row, 0,
					    tr("The name '%1' is already used. Choose a unique name.").arg(name));
				return;
			}
			if (path.isEmpty() || !QFileInfo(path).isAbsolute()) {
				reportError(row, 1, tr("%1 needs a full folder path.").arg(name));
				return;
			}
			const QString game = table->item(row, 2) ? table->item(row, 2)->text().trimmed() : QString();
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
			const auto label = table->item(row, 3) ? table->item(row, 3)->text().trimmed() : QString();
			if (!label.isEmpty() && filenameLabel(label) != label) {
				reportError(row, 3, tr("Use up to 80 characters without filename separators, trailing dots, or % formatting tokens."));
				return;
			}
			labelEntries.insert(name, label);
			names.append(name);
			entries.append({name, QDir::toNativeSeparators(QDir::cleanPath(path))});
		}
		// Validate every row before creating anything. Unchanged presets may be offline.
		for (const auto &entry : entries) {
			bool knownPath = false;
			for (const auto &existing : locations_)
				if (existing.second == entry.second)
					knownPath = true;
			if (!knownPath && !QFileInfo(entry.second).isDir() && !QDir().mkpath(entry.second)) {
				reportError(
					entries.indexOf(entry), 1,
					tr("Could not create folder for preset '%1': %2\nCheck the path, drive availability, and permissions.")
						.arg(entry.first, entry.second));
				return;
			}
		}
		auto bindings = volumes_;
		for (const auto &entry : entries) {
			const auto key = normalizedFolder(entry.second);
			if (!bindings.value(key).known() && QFileInfo(entry.second).isDir())
				bindings.insert(key, folderVolume(entry.second));
		}
		const bool saved = saveLocations(&entries, &bindings, &gameEntries, &labelEntries);

		if (!saved) {
			reportError(-1, 0, notice_);
			return;
		}
		locations_ = entries;
		games_ = gameEntries;
		filenameLabels_ = labelEntries;
		gameApplied_.clear();
		gameCandidate_.clear();
		volumes_ = bindings;
		invalidateFolderHealth();
		const QString selected = apply && table->currentRow() >= 0 ? entries[table->currentRow()].second : QString();
		const auto revision = profileRevision_;
		dialog->accept();
		if (!selected.isEmpty())
			QTimer::singleShot(0, this, [this, selected, revision] {
				if (revision == profileRevision_ && !shuttingDown_) chooseFolder(selected, true);
			});
	};
	connect(buttons, &QDialogButtonBox::accepted, dialog, [save] { save(false); });
	connect(use, &QPushButton::clicked, dialog, [save] { save(true); });
	connect(dialog, &QDialog::finished, this, [this, dialog] {
		presetGeometry_ = dialog->saveGeometry();
		saveLocations();
	});
	connect(dialog, &QObject::destroyed, this, [this] {
		editor_.clear();
		refresh();
	});
	if (!presetGeometry_.isEmpty()) dialog->restoreGeometry(presetGeometry_);
	dialog->open();
	table->setFocus(Qt::OtherFocusReason);
	refresh();
}

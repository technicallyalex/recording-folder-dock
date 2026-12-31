// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "about-updates.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include "filename-prefix.hpp"
#include "preset-inspector.hpp"
#include "preset-dialog.hpp"
#include "filename-workspace.hpp"
#include "settings-store.hpp"
#include "draft-state-cache.hpp"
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
#include <QListWidget>
#include <QGroupBox>
#include <QGridLayout>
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
#include <QStackedWidget>
#include <QSet>
#include <obs.h>
#include <utility>
#include <algorithm>

namespace {
class DialogTextSizer final : public QObject {
public:
	DialogTextSizer(QDialog *dialog, QList<QLabel *> labels, QListWidget *list)
		: QObject(dialog),
		  dialog_(dialog),
		  labels_(std::move(labels)),
		  list_(list)
	{
		timer_.setSingleShot(true);
		connect(&timer_, &QTimer::timeout, this, [this] {
			const auto margins = dialog_->layout()->contentsMargins();
			const auto width = qMax(1, dialog_->width() - margins.left() - margins.right());
			for (auto *label : labels_)
				label->setMinimumHeight(
					qMax(label->fontMetrics().height(), label->heightForWidth(width)));
			if (list_)
				list_->setMinimumHeight(list_->fontMetrics().height() * 3 + list_->frameWidth() * 2 +
							8);
			dialog_->layout()->activate();
			dialog_->setMinimumHeight(dialog_->layout()->minimumSize().height());
		});
		dialog_->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		if ((event->type() == QEvent::Show || event->type() == QEvent::Resize ||
		     event->type() == QEvent::LayoutRequest || event->type() == QEvent::FontChange) &&
		    !timer_.isActive())
			timer_.start(0);
		return false;
	}

private:
	QDialog *dialog_;
	QList<QLabel *> labels_;
	QListWidget *list_;
	QTimer timer_;
};

QList<RunningGame> applicationChoices(const GameSnapshot &snapshot)
{
	QMap<QString, RunningGame> applications;
	for (const auto &process : snapshot.processes) {
		if (!selectableGameApplication(process))
			continue;
		const auto key = gameExecutableKey(process.executable);
		if (!applications.contains(key) || process.foreground)
			applications.insert(key, process);
	}
	auto choices = applications.values();
	std::sort(choices.begin(), choices.end(), [](const RunningGame &a, const RunningGame &b) {
		return a.executable.compare(b.executable, Qt::CaseInsensitive) < 0;
	});
	return choices;
}

QIcon applicationIcon(const QString &executable)
{
	QIcon icon;
#ifndef Q_OS_WIN
	icon = QIcon::fromTheme(QFileInfo(executable).baseName());
#else
	Q_UNUSED(executable);
#endif
	return icon.isNull() ? DockIcons::icon(DockIcons::Gamepad) : icon;
}

void loadApplicationIcons(QDialog *dialog, const QString &program, const QList<RunningGame> &choices,
			  std::function<void(int, const QIcon &)> apply)
{
#ifdef Q_OS_WIN
	// Shell icon lookup can touch disconnected paths; keep it in the bounded helper.
	auto *icons = new FilesystemProbe(dialog, program);
	QObject::connect(dialog, &QDialog::finished, icons, [icons] { icons->cancel(); });
	if (auto *parent = qobject_cast<QDialog *>(dialog->parentWidget()))
		QObject::connect(parent, &QDialog::finished, icons, [icons] { icons->cancel(); });
	const QPointer<QDialog> guard(dialog);
	auto next = std::make_shared<std::function<void(int)>>();
	const std::weak_ptr<std::function<void(int)>> weak = next;
	*next = [guard, icons, choices, apply, weak](int index) {
		if (!guard)
			return;
		while (index < choices.size() && choices[index].imagePath.isEmpty())
			++index;
		if (index >= choices.size())
			return;
		auto continuation = weak.lock();
		icons->request({choices[index].imagePath, false, false, false, {}, true},
			       [guard, apply, index, continuation](FolderHealth result) {
				       if (!guard)
					       return;
				       QPixmap pixmap;
				       if (result.accessible && pixmap.loadFromData(result.iconPng, "PNG"))
					       apply(index, QIcon(pixmap));
				       if (continuation)
					       (*continuation)(index + 1);
			       });
	};
	(*next)(0);
#else
	Q_UNUSED(dialog);
	Q_UNUSED(program);
	Q_UNUSED(choices);
	Q_UNUSED(apply);
#endif
}
} // namespace

void FolderDock::loadLocations()
{
	if (settings_) {
		presetGeometry_ = settings_->value("presetGeometry").toByteArray();
		presetSplitter_ = settings_->value("presetSplitter").toByteArray();
		const int legacyBehavior = settings_->value("autoStop", false).toBool()
						   ? (settings_->value("autoResumeRecording", false).toBool() ? 2 : 1)
						   : 0;
		const int savedMode = settings_->value("recordingBehavior", legacyBehavior).toInt();
		recordingMode_ = static_cast<RecordingMode>(savedMode >= 0 && savedMode <= 2 ? savedMode : 0);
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
		const auto unmatchedPath = filenameSettings_.unmatchedGameFolders
						   ? filenameSettings_.unmatchedGameParent
						   : filenameSettings_.unmatchedFolder;
		if (unmatchedVolume.known() && !unmatchedPath.isEmpty())
			volumes_.insert(normalizedFolder(unmatchedPath), unmatchedVolume);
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
			if (candidate)
				about_->writePreferences(settings);
			settings.setValue("autoResumeRecording", recordingMode_ == RecordingMode::Continue);
			settings.setValue("autoGame", gameAuto_->isChecked());
			settings.setValue("filenameMode", static_cast<int>(filenameMode_));
			settings.setValue("filenameConfig", naming.encode());
			settings.setValue("obsRecordingFolders", obsFolders_);
			settings.setValue("pluginRecordingFolders", pluginFolders_);
			const auto unmatchedVolume = volumes.value(normalizedFolder(
				naming.unmatchedGameFolders ? naming.unmatchedGameParent : naming.unmatchedFolder));
			settings.setValue("unmatchedVolumeDevice", unmatchedVolume.device.toBase64());
			settings.setValue("unmatchedVolumeRoot", unmatchedVolume.root);
			settings.setValue("presetOnlyFilenames", true);
			settings.setValue("filenameCounter", filenameCounter_->load());
			// Preserve compatible preferences when rolling back to a two-toggle build.
			settings.setValue("filenamePreset", filenameMode_ != FilenameNamingMode::Off);
			settings.setValue("filenameFallback", filenameMode_ == FilenameNamingMode::UnmatchedGame);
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
		presetMenu_->addAction(tr("No presets — open Settings to add one"))->setEnabled(false);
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

void FolderDock::scanApplications(QDialog *receiver, std::function<void(const GameSnapshot &)> populate)
{
	const QPointer<QDialog> guard(receiver);
	const auto canceled = std::make_shared<std::atomic_bool>(false);
	connect(receiver, &QDialog::finished, receiver, [canceled] { canceled->store(true); });
	if (auto *parent = qobject_cast<QDialog *>(receiver->parentWidget()))
		connect(parent, &QDialog::finished, receiver, [canceled] { canceled->store(true); });
	if (gameProbe_)
		populate(gameProbe_());
	else
		gamePool_.start([this, guard, populate, canceled] {
			if (canceled->load())
				return;
			const auto snapshot = runningGames(true);
			if (canceled->load())
				return;
			QMetaObject::invokeMethod(
				this,
				[guard, populate, snapshot, canceled] {
					if (guard && !canceled->load())
						populate(snapshot);
				},
				Qt::QueuedConnection);
		});
}

void FolderDock::pickIgnoredApplications(QDialog *parent, const QStringList &current,
					 std::function<void(const QStringList &)> chosen)
{
	auto *picker = new QDialog(parent);
	picker->setObjectName("ignoredApplicationsSelection");
	picker->setAttribute(Qt::WA_DeleteOnClose);
	picker->setWindowTitle(tr("Choose applications to ignore"));
	PluginUi::apply(picker, PluginUi::appearance(this));
	picker->resize(500, 380);
	auto *layout = new QVBoxLayout(picker);
	auto *help = new QLabel(tr("Choose apps to ignore when switching folders or naming recordings and replays."),
				picker);
	help->setWordWrap(true);
	layout->addWidget(help);
	auto *status = new QLabel(tr("Loading running applications…"), picker);
	status->setObjectName("ignoredApplicationsSelectionStatus");
	status->setWordWrap(true);
	layout->addWidget(status);
	auto *list = new QListWidget(picker);
	list->setObjectName("ignoredApplicationsChoices");
	list->setAccessibleName(tr("Running applications to ignore"));
	list->setSelectionMode(QAbstractItemView::SingleSelection);
	list->setTextElideMode(Qt::ElideMiddle);
	list->setIconSize(QSize(18, 18));
	layout->addWidget(list, 1);
	auto *saveHint = new QLabel(tr("Select Save changes in Settings to apply this list."), picker);
	saveHint->setWordWrap(true);
	saveHint->setProperty("secondaryText", true);
	layout->addWidget(saveHint);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, picker);
	auto *use = buttons->button(QDialogButtonBox::Ok);
	use->setText(tr("Use selection"));
	use->setEnabled(false);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, picker, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, picker, [picker, list, current, chosen] {
		if (!picker->parentWidget() || !picker->parentWidget()->isVisible())
			return;
		auto names = current;
		for (int row = 0; row < list->count(); ++row) {
			const auto *item = list->item(row);
			for (int i = names.size() - 1; i >= 0; --i)
				if (gameExecutableKey(names[i]) == gameExecutableKey(item->text()))
					names.removeAt(i);
			if (item->checkState() == Qt::Checked)
				names.append(item->text());
		}
		picker->accept();
		chosen(names);
	});
	new DialogTextSizer(picker, {help, status, saveHint}, list);
	const QPointer<QDialog> guard(picker);
	const auto iconProgram = editorProbe_->program();
	scanApplications(picker, [guard, list, status, use, current, iconProgram](const GameSnapshot &snapshot) {
		if (!guard || !guard->parentWidget() || !guard->parentWidget()->isVisible())
			return;
		const auto choices = applicationChoices(snapshot);
		for (const auto &process : choices) {
			auto *item = new QListWidgetItem(applicationIcon(process.executable), process.executable, list);
			item->setToolTip("<qt>" + process.executable.toHtmlEscaped() + "</qt>");
			const auto key = gameExecutableKey(process.executable);
			const bool ignored = std::any_of(current.cbegin(), current.cend(), [&key](const QString &name) {
				return gameExecutableKey(name) == key;
			});
			item->setCheckState(ignored ? Qt::Checked : Qt::Unchecked);
		}
		status->setText(
			!snapshot.supported
				? tr("Couldn't read running applications. You can add an application by executable name later.")
			: choices.isEmpty()
				? tr("No selectable apps are running. You can add an application by executable name later.")
			: current.isEmpty() ? tr("Nothing is selected automatically.")
					    : tr("Saved apps that aren't running stay in your list."));
		use->setEnabled(true);
		loadApplicationIcons(guard.data(), iconProgram, choices,
				     [list](int index, const QIcon &icon) { list->item(index)->setIcon(icon); });
	});
	picker->open();
}

void FolderDock::pickApplication(QDialog *parent, const QString &initial, bool ignore,
				 std::function<void(const QString &)> chosen)
{
	auto *picker = new QDialog(parent);
	picker->setObjectName(ignore ? "ignoredApplicationPicker" : "runningGamePicker");
	PluginUi::apply(picker, PluginUi::appearance(this));
	picker->setWindowTitle(ignore ? tr("Ignore an application") : tr("Link a running game"));
	picker->setAttribute(Qt::WA_DeleteOnClose);
	picker->resize(480, 180);
	auto *layout = new QVBoxLayout(picker);
	auto *help = new QLabel(
		ignore ? tr("Choose a running application or type its executable filename, such as browser.exe.")
		       : tr("Choose the game, not its launcher. Can't find it? Enter its executable filename in the Linked game field."),
		picker);
	help->setWordWrap(true);
	layout->addWidget(help);
	auto *list = new QComboBox(picker);
	list->setObjectName("runningGameList");
	list->setAccessibleName(ignore ? tr("Application executable to ignore") : tr("Running game executable"));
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
	QLabel *validation = nullptr;
	if (ignore) {
		validation = new QLabel(tr("Enter the executable name without a folder path."), picker);
		validation->setObjectName("ignoredApplicationValidation");
		validation->setProperty("secondaryText", true);
		validation->setWordWrap(true);
		auto policy = validation->sizePolicy();
		policy.setRetainSizeWhenHidden(true);
		validation->setSizePolicy(policy);
		validation->hide();
		layout->addWidget(validation);
		new DialogTextSizer(picker, {help, validation}, nullptr);
	}
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, picker);
	auto *link = buttons->button(QDialogButtonBox::Ok);
	link->setText(ignore ? tr("Ignore application") : tr("Link game"));
	link->setEnabled(false);
	layout->addWidget(buttons);
	connect(list, &QComboBox::currentTextChanged, picker, [list, link, ignore, validation](const QString &text) {
		link->setEnabled(ignore ? validGameExecutable(text.trimmed())
					: list->findText(text, Qt::MatchExactly | Qt::MatchCaseSensitive) >= 0);
		if (validation) {
			const bool invalid = !text.trimmed().isEmpty() && !validGameExecutable(text.trimmed());
			const bool announce = invalid && validation->isHidden();
			validation->setVisible(invalid);
			list->setAccessibleDescription(invalid ? validation->text() : QString());
			if (announce) {
				QAccessibleEvent event(validation, QAccessible::Alert);
				QAccessible::updateAccessibility(&event);
			}
		}
	});
	connect(buttons, &QDialogButtonBox::rejected, picker, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, picker, [picker, list, ignore, chosen] {
		const auto name = list->currentText().trimmed();
		if (!picker->parentWidget() || !picker->parentWidget()->isVisible() ||
		    (ignore ? !validGameExecutable(name)
			    : list->findText(name, Qt::MatchExactly | Qt::MatchCaseSensitive) < 0))
			return;
		picker->accept();
		chosen(name);
	});
	const QPointer<QDialog> guard(picker);
	const auto iconProgram = editorProbe_->program();
	const auto populate = [guard, list, help, link, initial, ignore, iconProgram](const GameSnapshot &snapshot) {
		if (!guard || (guard->parentWidget() && !guard->parentWidget()->isVisible()))
			return;
		const auto choices = applicationChoices(snapshot);
		int selected = -1;
		for (const auto &process : choices) {
			list->addItem(applicationIcon(process.executable), process.executable);
			list->setItemData(list->count() - 1, "<qt>" + process.executable.toHtmlEscaped() + "</qt>",
					  Qt::ToolTipRole);
			if ((!initial.isEmpty() &&
			     gameExecutableKey(initial) == gameExecutableKey(process.executable)) ||
			    (selected < 0 && process.foreground))
				selected = list->count() - 1;
		}
		if (list->count() == 1)
			selected = 0;
		list->setEnabled(ignore || list->count() > 0);
		list->lineEdit()->setPlaceholderText(tr("Type to find a running application…"));
		list->setCurrentIndex(selected);
		if (selected < 0)
			list->clearEditText();
		link->setEnabled(
			ignore ? validGameExecutable(list->currentText().trimmed())
			       : list->findText(list->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive) >= 0);
		if (choices.isEmpty() && !ignore)
			help->setText(tr(
				"No selectable applications found. Start the game and reopen this picker, or enter its executable filename in the Linked game field."));
		loadApplicationIcons(guard.data(), iconProgram, choices,
				     [list](int index, const QIcon &icon) { list->setItemIcon(index, icon); });
	};
	scanApplications(picker, populate);
	picker->open();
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
	dialog->resize(1040, 660);
	dialog->setMinimumSize(760, 620);
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(12);
	auto *inspector = new PresetInspector(static_cast<int>(locations_.size()), dialog);
	auto *tabs = new QTabWidget(dialog);
	tabs->setObjectName("settingsTabs");
	layout->addWidget(tabs, 1);
	tabs->addTab(inspector, tr("Presets"));
	auto *autoSwitch = new PluginUi::SwitchButton(tr("Automatically Switch Folders by Game"), inspector);
	autoSwitch->setObjectName("settingsAutoGame");
	autoSwitch->setAutoDefault(false);
	autoSwitch->setChecked(gameAuto_->isChecked());
	autoSwitch->setEnabled(gameDetectionSupported() || bool(gameProbe_));
	autoSwitch->setToolTip(gameAuto_->toolTip());
	inspector->setHeaderWidget(autoSwitch);
	auto *switching = new QWidget(tabs);
	tabs->addTab(switching, tr("General"));
	auto *switchLayout = new QVBoxLayout(switching);
	switchLayout->setContentsMargins(16, 16, 16, 16);
	switchLayout->setSpacing(4);
	auto *heading = new QLabel(tr("When a folder changes during recording"), switching);
	heading->setObjectName("presetSelectionHeading");
	heading->setWordWrap(true);
	switchLayout->addWidget(heading);
	auto *switchHint =
		new QLabel(tr("Your choice applies to manual and automatic switches. The replay buffer stays running."),
			   switching);
	switchHint->setWordWrap(true);
	switchHint->setProperty("secondaryText", true);
	switchLayout->addWidget(switchHint);
	auto *behavior = new QButtonGroup(switching);
	auto addOption = [&](RecordingMode mode, const QString &name, const QString &title, const QString &summary) {
		switchLayout->addSpacing(12);
		auto *choice = new QRadioButton(title, switching);
		choice->setObjectName(name);
		choice->setProperty("switchOption", true);
		choice->setAccessibleDescription(summary);
		behavior->addButton(choice, static_cast<int>(mode));
		switchLayout->addWidget(choice);
		auto *description = new QLabel(summary, switching);
		description->setObjectName(name + "Summary");
		description->setProperty("secondaryText", true);
		description->setWordWrap(true);
		description->setIndent(22);
		description->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
		switchLayout->addWidget(description);
	};
	addOption(RecordingMode::Keep, "keepRecording", tr("Keep recording in the current file"),
		  tr("OBS switches folders after you stop recording."));
	addOption(RecordingMode::Stop, "automaticFolderChange", tr("Stop recording"),
		  tr("OBS saves the current file and switches folders. You start the next recording manually."));
	addOption(RecordingMode::Continue, "autoResumeRecording", tr("Continue in a new file"),
		  tr("OBS saves the current file and automatically starts a new recording in the new folder."));
	behavior->button(static_cast<int>(recordingMode_))->setChecked(true);
	switchLayout->addSpacing(12);
	auto *divider = new QFrame(switching);
	divider->setFrameShape(QFrame::HLine);
	switchLayout->addWidget(divider);
	switchLayout->addSpacing(8);
	auto *options = new QGridLayout;
	options->setHorizontalSpacing(14);
	options->setVerticalSpacing(8);
	options->setColumnStretch(2, 1);
	auto *ignoredLabel = new QLabel(tr("Ignored applications"), switching);
	options->addWidget(ignoredLabel, 0, 0);
	auto *ignored = new PluginUi::StableButton(tr("Manage…"), switching);
	ignored->setObjectName("ignoredApplications");
	ignored->setAccessibleName(tr("Manage ignored applications"));
	ignored->setToolTip(tr("Choose apps to ignore when switching folders or naming recordings and replays."));
	ignoredLabel->setBuddy(ignored);
	options->addWidget(ignored, 0, 1, Qt::AlignLeft);
	auto *displayRow = new QHBoxLayout;
	options->addWidget(new QLabel(tr("Dock appearance"), switching), 1, 0);
	auto *display = new QButtonGroup(switching);
	for (int id : {1, 0}) {
		auto *choice = new PluginUi::StableButton(id ? tr("Compact") : tr("Full"), switching);
		choice->setObjectName(id ? "dockDisplayCompact" : "dockDisplayFull");
		choice->setCheckable(true);
		choice->setAutoDefault(false);
		choice->setMinimumWidth(80);
		choice->setToolTip(id ? tr("Show icons only. Hover to see labels.") : tr("Show icons and labels."));
		choice->setAccessibleDescription(choice->toolTip());
		display->addButton(choice, id);
		choice->setChecked(id == int(compactMode_));
		displayRow->addWidget(choice);
	}
	options->addLayout(displayRow, 1, 1);
	switchLayout->addLayout(options);
	switchLayout->addStretch();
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
	auto *windowSizer = new PresetWindowSizer(dialog, inspector, tabs);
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
	tabs->insertTab(1, filenamePanel, tr("Without a preset"));
	about_->resetPreferences();
	const int aboutIndex = tabs->addTab(about_, tr("About && Updates"));
	const auto markUpdate = [tabs, aboutIndex](bool available) {
		tabs->setTabIcon(aboutIndex, available ? DockIcons::icon(DockIcons::LogoBadge) : QIcon());
		tabs->setTabToolTip(aboutIndex, available ? tr("Update available") : QString());
	};
	connect(about_, &AboutUpdates::updateAvailable, tabs, markUpdate);
	markUpdate(about_->hasUpdate());
	filenamePanel->setFolderContext(path_->text(), obsFolders_.value(obsFolderKey_).toString());
	const auto appIcons = std::make_shared<QHash<QString, QIcon>>();
	const auto populateIcons = [this, appIcons](QDialog *manager, QListWidget *list) {
		const QPointer<QDialog> guard(manager);
		const auto program = editorProbe_->program();
		scanApplications(manager, [guard, list, appIcons, program](const GameSnapshot &snapshot) {
			if (!guard || !guard->isVisible())
				return;
			auto choices = applicationChoices(snapshot);
			QSet<QString> ignored;
			for (int row = 0; row < list->count(); ++row)
				ignored.insert(gameExecutableKey(list->item(row)->text()));
			choices.erase(std::remove_if(choices.begin(), choices.end(),
						     [&ignored](const RunningGame &process) {
							     return !ignored.contains(
								     gameExecutableKey(process.executable));
						     }),
				      choices.end());
			const auto apply = [list, appIcons](const QString &key, const QIcon &icon) {
				appIcons->insert(key, icon);
				for (int row = 0; row < list->count(); ++row)
					if (gameExecutableKey(list->item(row)->text()) == key)
						list->item(row)->setIcon(icon);
			};
			for (const auto &process : choices)
				if (!appIcons->contains(gameExecutableKey(process.executable)))
					apply(gameExecutableKey(process.executable),
					      applicationIcon(process.executable));
			loadApplicationIcons(guard.data(), program, choices,
					     [choices, apply](int index, const QIcon &icon) {
						     apply(gameExecutableKey(choices[index].executable), icon);
					     });
		});
	};
	connect(ignored, &QPushButton::clicked, dialog, [this, dialog, filenamePanel, appIcons, populateIcons] {
		const bool firstUse = !filenamePanel->snapshot().ignoredApplicationsConfigured;
		auto *manager = new QDialog(dialog);
		manager->setObjectName("ignoredApplicationsEditor");
		manager->setAttribute(Qt::WA_DeleteOnClose);
		manager->setWindowTitle(tr("Ignored applications"));
		PluginUi::apply(manager, PluginUi::appearance(this));
		manager->resize(500, 380);
		auto *layout = new QVBoxLayout(manager);
		auto *help = new QLabel(
			tr("These apps won’t switch folders or supply names for recordings and replays. You can still select presets manually."),
			manager);
		help->setWordWrap(true);
		layout->addWidget(help);
		auto *content = new QStackedWidget(manager);
		auto *list = new QListWidget(content);
		list->setObjectName("ignoredApplicationsList");
		list->setAccessibleName(tr("Ignored application executables"));
		list->setTextElideMode(Qt::ElideMiddle);
		list->setSelectionMode(QAbstractItemView::ExtendedSelection);
		list->setIconSize(QSize(18, 18));
		content->addWidget(list);
		auto *empty = new QLabel(
			tr("No applications are ignored.\nAdd an app or choose from running applications."), content);
		empty->setObjectName("ignoredApplicationsEmpty");
		empty->setWordWrap(true);
		empty->setAlignment(Qt::AlignCenter);
		content->addWidget(empty);
		layout->addWidget(content, 1);
		const auto discoverIcons = [populateIcons, manager, list] {
			populateIcons(manager, list);
		};
		const auto refresh = [list, filenamePanel, content, empty, appIcons, discoverIcons,
				      manager](const QString &selected = QString()) {
			list->clear();
			list->addItems(filenamePanel->ignoredApplications());
			list->sortItems();
			content->setCurrentWidget(list->count() ? static_cast<QWidget *>(list)
								: static_cast<QWidget *>(empty));
			for (int row = 0; row < list->count(); ++row) {
				auto *item = list->item(row);
				item->setIcon(appIcons->value(gameExecutableKey(item->text()),
							      applicationIcon(item->text())));
				item->setToolTip(item->text());
				if (gameExecutableKey(item->text()) == gameExecutableKey(selected)) {
					list->setCurrentItem(item);
					list->scrollToItem(item);
					QTimer::singleShot(0, manager,
							   [list] { list->setFocus(Qt::OtherFocusReason); });
				}
			}
			if (!selected.isEmpty() && !appIcons->contains(gameExecutableKey(selected)))
				discoverIcons();
		};
		refresh();
		auto *actions = new QHBoxLayout;
		auto *add = new PluginUi::StableButton(tr("Add application…"), manager);
		add->setObjectName("addIgnoredApplication");
		DockIcons::set(add, DockIcons::Plus);
		auto *remove = new PluginUi::StableButton(tr("Remove selected"), manager);
		remove->setObjectName("removeIgnoredApplication");
		remove->setEnabled(false);
		auto *choose = new PluginUi::StableButton(tr("Choose running applications…"), manager);
		choose->setObjectName("chooseIgnoredApplications");
		actions->addWidget(choose);
		actions->addWidget(add);
		actions->addWidget(remove);
		actions->addStretch();
		layout->addLayout(actions);
		connect(list, &QListWidget::itemSelectionChanged, manager,
			[list, remove] { remove->setEnabled(!list->selectedItems().isEmpty()); });
		connect(list->model(), &QAbstractItemModel::modelReset, manager,
			[remove] { remove->setEnabled(false); });
		connect(add, &QPushButton::clicked, manager, [this, manager, filenamePanel, refresh] {
			pickApplication(manager, {}, true, [filenamePanel, refresh](const QString &name) {
				auto names = filenamePanel->ignoredApplications();
				for (const auto &existing : names)
					if (gameExecutableKey(existing) == gameExecutableKey(name)) {
						refresh(existing);
						return;
					}
				names.append(name);
				filenamePanel->setIgnoredApplications(names);
				refresh(name);
			});
		});
		connect(remove, &QPushButton::clicked, manager, [list, filenamePanel, refresh] {
			const auto row = list->currentRow();
			auto names = filenamePanel->ignoredApplications();
			for (const auto *item : list->selectedItems())
				names.removeAll(item->text());
			filenamePanel->setIgnoredApplications(names);
			refresh();
			if (list->count()) {
				list->setCurrentRow(qBound(0, row, list->count() - 1));
				list->setFocus(Qt::OtherFocusReason);
			}
		});
		auto *saveHint = new QLabel(tr("Select Save changes in Settings to apply this list."), manager);
		saveHint->setObjectName("ignoredApplicationsSaveHint");
		saveHint->setProperty("secondaryText", true);
		saveHint->setWordWrap(true);
		layout->addWidget(saveHint);
		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, manager);

		connect(choose, &QPushButton::clicked, manager, [this, manager, filenamePanel, refresh] {
			pickIgnoredApplications(manager, filenamePanel->ignoredApplications(),
						[filenamePanel, refresh](const QStringList &names) {
							filenamePanel->setIgnoredApplications(names);
							refresh();
						});
		});
		connect(buttons, &QDialogButtonBox::rejected, manager, &QDialog::reject);
		layout->addWidget(buttons);
		new DialogTextSizer(manager, {help, saveHint}, list);
		manager->open();
		if (list->count())
			discoverIcons();
		if (firstUse) {
			pickIgnoredApplications(manager, filenamePanel->ignoredApplications(),
						[filenamePanel, refresh, discoverIcons](const QStringList &names) {
							filenamePanel->setIgnoredApplications(names);
							refresh();
							if (!names.isEmpty())
								discoverIcons();
						});
			auto *selection = manager->findChild<QDialog *>("ignoredApplicationsSelection");
			connect(selection, &QDialog::finished, manager, [manager, list, add] {
				QTimer::singleShot(0, manager, [list, add] {
					if (list->isVisible())
						list->setFocus(Qt::OtherFocusReason);
					else
						add->setFocus(Qt::OtherFocusReason);
				});
			});
		}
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
		pickApplication(dialog, cell.data().toString(), false, [inspector, cell](const QString &name) {
			if (cell.isValid())
				inspector->model()->setData(cell, name);
		});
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
	const auto dirtyCheck =
		std::make_shared<DraftStateCache>([snapshot, baseline, baselineMode, baselineNaming, filenamePanel] {
			return snapshot() != *baseline || filenamePanel->mode() != *baselineMode ||
			       filenamePanel->snapshot().encode() != *baselineNaming;
		});
	dialog->hasUnsavedChanges = [this, dirtyCheck, autoSwitch, behavior, display] {
		return about_->preferencesChanged() || display->checkedId() != int(compactMode_) ||
		       autoSwitch->isChecked() != gameAuto_->isChecked() ||
		       behavior->checkedId() != static_cast<int>(recordingMode_) || dirtyCheck->dirty();
	};
	const auto invalidateDraft = [dirtyCheck] {
		dirtyCheck->invalidate();
	};
	connect(filenamePanel, &FilenameWorkspace::changed, dialog, invalidateDraft);
	connect(inspector->model(), &QAbstractItemModel::rowsInserted, dialog, invalidateDraft);
	connect(inspector->model(), &QAbstractItemModel::rowsRemoved, dialog, invalidateDraft);
	connect(inspector->model(), &QAbstractItemModel::rowsMoved, dialog, invalidateDraft);
	connect(inspector->model(), &QAbstractItemModel::modelReset, dialog, invalidateDraft);
	connect(inspector->model(), &QAbstractItemModel::layoutChanged, dialog, invalidateDraft);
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
	auto updateActions = [this, dialog, buttons, saveUse, tabs, inspector, selectionChanged, updateActive] {
		selectionChanged();
		updateActive();
		const bool busy = dialog->property("savingPresets").toBool() || operation_ != Operation::Idle;
		const bool dirty = dialog->hasUnsavedChanges();
		buttons->button(QDialogButtonBox::Save)->setEnabled(dirty && !busy);
		buttons->button(QDialogButtonBox::Cancel)->setText(dirty ? tr("Cancel") : tr("Close"));
		buttons->button(QDialogButtonBox::Cancel)
			->setMinimumWidth(qMax(dialog->fontMetrics().horizontalAdvance(tr("Cancel")),
					       dialog->fontMetrics().horizontalAdvance(tr("Close"))) +
					  28);
		const auto row = inspector->currentRow();
		const auto name = row >= 0 && inspector->item(row, 0) ? inspector->item(row, 0)->text() : QString();
		saveUse->setVisible(row >= 0 && tabs->currentIndex() == 0);
		const auto action = dirty ? tr("Save all && use %1") : tr("Use %1 and close");
		const auto label = name.trimmed().isEmpty() ? tr("selected preset") : name;
		const auto shortName = saveUse->fontMetrics().elidedText(label, Qt::ElideMiddle, 180);
		saveUse->setText(action.arg(QString(shortName).replace("&", "&&")));
		saveUse->setAccessibleName(QString(action).replace("&&", "&").arg(label));
		const auto reason = unavailableReason(true);
		saveUse->setEnabled(row >= 0 && !busy && reason.isEmpty());
		saveUse->setToolTip((dirty ? tr("Save changes from all tabs, use %1 and close Settings.")
					   : tr("Use %1 and close Settings."))
					    .arg(label));
	};
	connect(behavior, &QButtonGroup::idClicked, dialog, updateActions);
	connect(display, &QButtonGroup::idClicked, dialog, updateActions);
	about_->hasPendingEdits = [dialog] {
		return dialog->property("savingPresets").toBool() || dialog->hasUnsavedChanges();
	};
	connect(about_, &AboutUpdates::preferencesEdited, dialog, updateActions);
	connect(autoSwitch, &QPushButton::toggled, dialog, updateActions);
	connect(tabs, &QTabWidget::currentChanged, dialog, updateActions);
	connect(inspector->model(), &QStandardItemModel::itemChanged, dialog, updateActions);
	connect(inspector, &PresetInspector::selectionChanged, dialog, updateActions);
	connect(filenamePanel, &FilenameWorkspace::changed, dialog, updateActions);
	connect(inspector->model(), &QAbstractItemModel::rowsInserted, dialog, updateActions);
	connect(inspector->model(), &QAbstractItemModel::rowsRemoved, dialog, updateActions);
	connect(inspector->model(), &QAbstractItemModel::modelReset, dialog, updateActions);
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
		filenamePanel->setFolderContext(path_->text(), obsFolders_.value(obsFolderKey_).toString());
		filenamePanel->setDetectedExecutable(now() - fallbackObservedAt_ <= 6000 ? fallbackExecutable_
											 : QString());
		updateActions();
		finishActivation();
	});
	activeTimer->start();
	updateActions();
	constexpr int unmatchedRow = -2;
	auto *unmatchedError = filenamePanel->findChild<QLabel *>("unmatchedError");
	const auto reportError = [tabs, inspector, error, unmatchedError](int row, int column, const QString &message) {
		if (row == unmatchedRow) {
			tabs->setCurrentIndex(1);
			unmatchedError->setText(message);
			unmatchedError->show();
			QAccessibleEvent event(unmatchedError, QAccessible::Alert);
			QAccessible::updateAccessibility(&event);
			return;
		}
		tabs->setCurrentIndex(0);
		if (row >= 0)
			inspector->selectPreset(row, column);
		inspector->showValidation(row >= 0 ? column : -1, message);
		QAccessibleEvent event(error, QAccessible::Alert);
		QAccessible::updateAccessibility(&event);
	};
	const auto save = [this, dialog, inspector, reportError, baseline, baselineMode, baselineNaming, dirtyCheck,
			   snapshot, filenamePanel, updateActions, finishActivation, autoSwitch, behavior, display,
			   tabs](bool activateSelected) {
		const int selectedRow = inspector->currentRow();
		const auto draftMode = filenameNamingModeFromValue(filenamePanel->mode());
		const auto draftNaming = filenamePanel->snapshot();
		Filenames::InvalidRule invalid;
		const auto namingError = Filenames::validate(draftNaming, &invalid);
		if (!namingError.isEmpty()) {
			reportError(Filenames::validateUnmatched(draftNaming).isEmpty() ? -1 : unmatchedRow, 0,
				    namingError);
			if (!invalid.presetId.isEmpty())
				filenamePanel->focusInvalidRule(invalid);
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
		const QPointer<QDialog> guard(dialog);
		const auto originalDestination = destinationIdentity();
		const auto setSaving = [dialog, tabs, updateActions](bool saving) {
			dialog->setProperty("savingPresets", saving);
			tabs->setEnabled(!saving);
			updateActions();
		};
		const auto valid = [this, guard, reportError, revision, originalDestination, setSaving] {
			if (!guard || guard != editor_ || revision != profileRevision_ || shuttingDown_)
				return false;
			if (originalDestination != destinationIdentity()) {
				editorProbe_->cancel();
				setSaving(false);
				reportError(-1, 0, tr("OBS output settings changed. Please save the presets again."));
				return false;
			}
			return true;
		};
		auto finish = [this, guard, setSaving, autoSwitch, behavior, display, inspector, reportError, entries,
			       bindings, gameEntries, labelEntries, activateSelected, selectedRow, valid, baseline,
			       baselineMode, baselineNaming, dirtyCheck, draftNaming, snapshot, draftMode,
			       updateActions, finishActivation] {
			if (!valid())
				return;
			auto *dialog = guard.data();
			setSaving(false);
			const auto previousMode = filenameMode_;
			const auto previousBehavior = recordingMode_;
			const bool compact = display->checkedId() == 1;
			const bool previousAuto = gameAuto_->isChecked();
			const QSignalBlocker blockAuto(gameAuto_);
			gameAuto_->setChecked(autoSwitch->isChecked());
			recordingMode_ = static_cast<RecordingMode>(behavior->checkedId());
			filenameMode_ = draftMode;
			const bool saved = saveLocations(&entries, bindings.get(), &gameEntries, &labelEntries,
							 &draftNaming, &compact);

			if (!saved) {
				filenameMode_ = previousMode;
				recordingMode_ = previousBehavior;
				gameAuto_->setChecked(previousAuto);
				updateActions();
				reportError(-1, 0, notice_);
				return;
			}
			about_->resetPreferences();
			if (compact != compactMode_)
				applyDisplayMode(compact);
			locations_ = entries;
			games_ = gameEntries;
			filenameLabels_ = labelEntries;
			filenameSettings_ = draftNaming;
			++gameScanGeneration_;
			gameRetryAt_ = 0;
			fallbackExecutable_.clear();
			fallbackObservedAt_ = 0;
			updateReplayFilename();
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
			dirtyCheck->invalidate();
			updateLocations();
			updateActions();
			if (activateSelected && selectedRow >= 0) {
				dialog->setProperty("activatingPreset", true);
				chooseFolder(entries[selectedRow].second, true);
				updateActions();
				finishActivation();
			}
		};
		setSaving(true);

		auto probeEntries = entries;
		if (draftNaming.unmatchedCustomFolder || draftNaming.unmatchedGameFolders)
			probeEntries.append({tr("Without a preset"), draftNaming.unmatchedGameFolders
									     ? draftNaming.unmatchedGameParent
									     : draftNaming.unmatchedFolder});
		auto next = std::make_shared<std::function<void(int)>>();
		const std::weak_ptr<std::function<void(int)>> weak = next;
		*next = [this, guard, reportError, entries, probeEntries, bindings, finish, weak, valid,
			 setSaving](int row) {
			if (!valid())
				return;
			if (row >= probeEntries.size()) {
				finish();
				return;
			}
			const auto entry = probeEntries[row];
			const bool unmatched = row >= entries.size();
			bool known =
				unmatched &&
				(filenameSettings_.unmatchedCustomFolder || filenameSettings_.unmatchedGameFolders) &&
				normalizedFolder(filenameSettings_.unmatchedGameFolders
							 ? filenameSettings_.unmatchedGameParent
							 : filenameSettings_.unmatchedFolder) ==
					normalizedFolder(entry.second);
			for (const auto &existing : locations_)
				if (existing.second == entry.second)
					known = true;
			auto continuation = weak.lock();
			const auto done = [guard, reportError, entry, row, known, unmatched, bindings, continuation,
					   valid, setSaving](FolderHealth h) {
				if (!valid())
					return;
				if (!known && !h.accessible) {
					setSaving(false);
					reportError(unmatched ? unmatchedRow : row, 1, h.error);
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
	connect(dialog, &QDialog::finished, this, [this, dialog, inspector, activeTimer] {
		if (editor_ != dialog)
			return;
		// Release controls now. Deferred deletion can happen after a new editor opens.
		activeTimer->stop();
		about_->hasPendingEdits = {};
		disconnect(about_, nullptr, dialog, nullptr);
		about_->hide();
		about_->setParent(this);
		about_->resetPreferences();
		editor_.clear();
		dialog->deleteLater();
		editorProbe_->cancel();
		if (dialog->property("activatingPreset").toBool())
			cancelRecordingHandoff();
		presetGeometry_ = dialog->saveGeometry();
		presetSplitter_ = inspector->splitterState();
		saveLocations();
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

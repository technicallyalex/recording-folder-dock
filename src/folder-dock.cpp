// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "game-folders.hpp"
#include "dock-icons.hpp"
#include "about-updates.hpp"
#include "plugin-ui.hpp"
#include "dock-controls.hpp"
#include <QButtonGroup>
#include "preset-inspector.hpp"
#include <QAccessible>
#include <QResizeEvent>
#include <QStyleOptionButton>

#include <util/config-file.h>
#include <util/bmem.h>
#include <QCryptographicHash>
#include <QApplication>
#include <QFrame>
#include <QScrollArea>
#include <QMenu>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <obs.h>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
// Keep full labels when space allows and explicit short labels in narrow OBS docks.
class FolderActionButton final : public PluginUi::StableButton {
public:
	FolderActionButton(const QString &full, const QString &compact, QWidget *parent)
		: PluginUi::StableButton(full, parent),
		  full_(full),
		  compact_(compact)
	{
		setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		setAccessibleName(full);
		setToolTip(full);
	}
	void setLabels(const QString &full, const QString &compact)
	{
		full_ = full;
		compact_ = compact;
		setText(full);
		updateGeometry();
	}
	QSize sizeHint() const override
	{
		if (property("rfdCompact").toBool())
			return PluginUi::StableButton::sizeHint();
		auto result = PluginUi::StableButton::sizeHint();
		result.setWidth(fontMetrics().size(Qt::TextShowMnemonic, full_).width() +
				(icon().isNull() ? 0 : iconSize().width() + 6) + 28);
		return result;
	}
	QSize minimumSizeHint() const override
	{
		if (property("rfdCompact").toBool())
			return PluginUi::StableButton::minimumSizeHint();
		auto result = QPushButton::minimumSizeHint();
		result.setWidth(fontMetrics().horizontalAdvance(compact_) + (icon().isNull() ? 0 : iconSize().width()) +
				28);
		return result;
	}

protected:
	void resizeEvent(QResizeEvent *event) override
	{
		QPushButton::resizeEvent(event);
		if (property("rfdCompact").toBool())
			return;
		QStyleOptionButton option;
		initStyleOption(&option);
		const auto content = style()->subElementRect(QStyle::SE_PushButtonContents, &option, this);
		const int room = content.width() - (icon().isNull() ? 0 : iconSize().width() + 14);
		const auto label = fontMetrics().horizontalAdvance(full_) <= room ? full_ : compact_;
		if (text() != label)
			setText(label);
	}

private:
	QString full_, compact_;
};
struct Destination {
	const char *section;
	const char *key;
	bool local;
};

QString value(config_t *config, const char *section, const char *key)
{
	const char *text = config_get_string(config, section, key);
	return QString::fromUtf8(text ? text : "");
}

Destination destination(config_t *config)
{
	if (value(config, "Output", "Mode").compare("Advanced", Qt::CaseInsensitive) != 0)
		return {"SimpleOutput", "FilePath", true};
	if (value(config, "AdvOut", "RecType").compare("FFmpeg", Qt::CaseInsensitive) == 0)
		return {"AdvOut", "FFFilePath", config_get_bool(config, "AdvOut", "FFOutputToFile")};
	return {"AdvOut", "RecFilePath", true};
}
} // namespace

FolderDock::FolderDock(QWidget *parent, const QString &settingsFile, std::function<qint64()> clock,
		       bool synchronousChecks, std::function<GameSnapshot()> gameProbe, const QString &probeProgram)
	: QWidget(parent),
	  gameProbe_(std::move(gameProbe)),
	  clock_(std::move(clock)),
	  synchronousChecks_(synchronousChecks)
{
	if (!settingsFile.isEmpty())
		settings_ = std::make_unique<QSettings>(settingsFile, QSettings::IniFormat);
	PluginUi::apply(this, 0);
	new PluginUi::ThemeWatcher(this);
	lifetime_.start();
	healthProbe_ = new FilesystemProbe(this, probeProgram);
	selectionProbe_ = new FilesystemProbe(this, probeProgram);
	editorProbe_ = new FilesystemProbe(this, probeProgram);
	gamePool_.setMaxThreadCount(1);
	setMinimumWidth(260);
	setMinimumHeight(180);
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *scroll = new QScrollArea(this);
	scroll->setObjectName("dockScrollArea");
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	auto *content = new PluginUi::ScrollContent;
	dockContent_ = content;
	content->setObjectName("dockContent");
	scroll->setWidget(content);
	outer->addWidget(scroll);
	auto *layout = new QVBoxLayout(content);
	layout->setContentsMargins(6, 6, 6, 6);
	layout->setSpacing(4);
	path_ = new QLineEdit(this);
	path_->setObjectName("recordingFolderPath");
	path_->setReadOnly(true);
	path_->setAccessibleName(tr("Current recording folder"));
	auto *pathRow = new QHBoxLayout;
	pathRow->addWidget(path_, 1);
	folderAccess_ = new QLabel(this);
	folderAccess_->setObjectName("folderAccess");
	folderAccess_->setAlignment(Qt::AlignCenter);
	folderAccess_->setMinimumWidth(24);
	pathRow->addWidget(folderAccess_);
	layout->addLayout(pathRow);
	auto *buttons = new QHBoxLayout;
	folderRow_ = buttons;
	choose_ = new FolderActionButton(tr("Choose folder…"), tr("Choose…"), this);
	choose_->setObjectName("chooseFolder");
	DockIcons::set(choose_, DockIcons::Choose);

	open_ = new FolderActionButton(tr("Open folder"), tr("Open"), this);
	open_->setObjectName("openFolder");
	DockIcons::set(open_, DockIcons::Open);

	buttons->addWidget(choose_);
	buttons->addWidget(open_);
	layout->addLayout(buttons);
	// Full mode stacks actions when the dock is narrow.
	new PluginUi::DockMinimum(this, content);
	presets_ = new PluginUi::MenuField(tr("Presets"), this, Qt::ElideRight);
	presets_->setObjectName("presets");
	DockIcons::set(presets_, DockIcons::Bookmark);
	presets_->setAccessibleName(tr("Presets"));
	presets_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	presetMenu_ = new QMenu(presets_);
	presets_->setMenu(presetMenu_);
	editPresets_ = new PluginUi::StableButton({}, this);
	editPresets_->setObjectName("editPresets");
	DockIcons::set(editPresets_, DockIcons::Plus);
	editPresets_->setAccessibleName(tr("Configure presets"));
	editPresets_->setToolTip(tr("Add or edit preset folders"));
	// Let the active OBS theme include its padding in the button's size hint.
	editPresets_->setMinimumWidth(40);
	editPresets_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
	recents_ = new PluginUi::MenuField(tr("Recents"), this, Qt::ElideRight);
	recents_->setObjectName("recents");
	DockIcons::set(recents_, DockIcons::History);
	recents_->setAccessibleName(tr("Recent folders"));
	recents_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	recentMenu_ = new QMenu(recents_);
	recents_->setMenu(recentMenu_);
	auto *locationsRow = new QHBoxLayout;
	presetRow_ = locationsRow;
	locationsRow->addWidget(presets_, 1);
	locationsRow->addWidget(editPresets_);
	layout->addSpacing(2);
	layout->addLayout(locationsRow);
	layout->addSpacing(2);
	layout->addWidget(recents_);
	layout->addSpacing(4);
	gameAuto_ = new PluginUi::StableButton(tr("Auto"), this);
	gameAuto_->setObjectName("autoGamePreset");
	gameAuto_->setCheckable(true);
	DockIcons::set(gameAuto_, DockIcons::MechanicalSwitch);
	gameAuto_->setAccessibleName(tr("Auto-switch preset by game"));
	gameAuto_->setAccessibleDescription(tr(
		"Link a game to a preset in Presets (+). Its folder becomes the recording destination when that game runs. Matching uses the executable, not the preset name."));
	gameAuto_->setEnabled(gameDetectionSupported() || bool(gameProbe_));
	gameAuto_->setToolTip(
		gameAuto_->isEnabled()
			? QStringLiteral("<qt>%1</qt>").arg(gameAuto_->accessibleDescription().toHtmlEscaped())
			: QStringLiteral("<qt>%1</qt>")
				  .arg(tr("Game detection is unavailable in this sandbox. Use native Windows or Linux OBS; manual presets still work.")
					       .toHtmlEscaped()));
	locationsRow->insertWidget(1, gameAuto_);
	gameSetup_ = new QLabel(
		tr("No games linked. Open Presets (+), select a preset, then choose ‘Link running game…’."), this);
	gameSetup_->setObjectName("gameSetupHelp");
	gameSetup_->setWordWrap(true);
	gameSetup_->setTextFormat(Qt::PlainText);
	gameSetup_->hide();
	layout->addWidget(gameSetup_);
	gameTimer_ = new QTimer(this);
	gameTimer_->setInterval(2000);
	gameTimer_->setObjectName("gamePoll");
	connect(gameTimer_, &QTimer::timeout, this, &FolderDock::scanGames);
	connect(gameAuto_, &QPushButton::toggled, this, [this](bool enabled) {
		++gameScanGeneration_;
		gameApplied_.clear();
		gameCandidate_.clear();
		gameRetryAt_ = 0;
		saveLocations();
		if ((enabled && gameAuto_->isEnabled()) || needsGameNames()) {
			gameTimer_->start();
			scanGames();
		} else
			gameTimer_->stop();
		refresh();
	});
	connect(editPresets_, &QPushButton::clicked, this, &FolderDock::editPresets);
	connect(recentMenu_, &QMenu::aboutToShow, this, &FolderDock::updateLocations);
	connect(presetMenu_, &QMenu::aboutToShow, this, &FolderDock::updatePresetMenu);
	recordingScope_ = new QLabel(tr("When changing folders during recording"), this);
	recordingScope_->setAlignment(Qt::AlignCenter);
	layout->addWidget(recordingScope_);
	auto *recordingRow = new QHBoxLayout;
	recordingRow_ = recordingRow;
	recordingRow->setSpacing(3);
	recordingChoices_ = new QButtonGroup(this);
	recordingChoices_->setExclusive(true);
	const QStringList titles{tr("Keep recording"), tr("Stop recording"), tr("Continue in new folder")};
	const QStringList descriptions{tr("Switch after recording stops"), tr("End this file, then switch"),
				       tr("Switch and start a new file")};
	const char *names[]{"keepRecording", "automaticFolderChange", "autoResumeRecording"};
	const DockIcons::Kind icons[]{DockIcons::WaitRecording, DockIcons::StopRecording, DockIcons::ResumeRecording};
	for (int i = 0; i < 3; ++i) {
		auto *choice = new PluginUi::RecordingChoice(titles[i], descriptions[i], this);
		choice->setObjectName(names[i]);
		DockIcons::set(choice, icons[i]);
		choice->setToolTip(
			QStringLiteral("<qt>%1<br>%2</qt>")
				.arg(descriptions[i].toHtmlEscaped(),
				     tr("Only affects a recording already running. The replay buffer stays running. Canceling a picker after recording stopped leaves recording stopped.")
					     .toHtmlEscaped()));
		recordingChoices_->addButton(choice, i);
		recordingRow->addWidget(choice, 1);
		if (i == 0)
			keepRecording_ = choice;
		else if (i == 1)
			automatic_ = choice;
		else
			resumeRecording_ = choice;
	}
	keepRecording_->setChecked(true);
	connect(recordingChoices_, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
		if (!checked)
			return;
		recordingMode_ = static_cast<RecordingMode>(id);
		notice_.clear();
		dismissedNotice_.clear();
		saveLocations();
		refresh();
	});
	layout->addLayout(recordingRow);
	noticePanel_ = new QWidget(this);
	noticePanel_->setObjectName("dockNotice");
	auto *noticeLayout = new QVBoxLayout(noticePanel_);
	noticeLayout->setContentsMargins(8, 8, 8, 8);
	noticeLabel_ = new QLabel(noticePanel_);
	noticeLabel_->setObjectName("dockNoticeText");
	noticeLabel_->setTextFormat(Qt::PlainText);
	noticeLabel_->setWordWrap(true);
	noticeLayout->addWidget(noticeLabel_);
	auto *dismiss = new QPushButton(tr("Dismiss"), noticePanel_);
	dismiss->setObjectName("dismissNotice");
	dismiss->setAccessibleName(tr("Dismiss dock message"));
	noticeLayout->addWidget(dismiss, 0, Qt::AlignLeft);
	connect(dismiss, &QPushButton::clicked, this, [this] {
		dismissedNotice_ = notice_;
		noticePanel_->hide();
		automatic_->setFocus(Qt::OtherFocusReason);
	});
	noticePanel_->hide();
	layout->addWidget(noticePanel_);
	changePoll_ = new QTimer(this);
	changePoll_->setInterval(250);
	changePoll_->setObjectName("operationPoll");
	connect(changePoll_, &QTimer::timeout, this, [this] {
		if (operation_ == Operation::Stopping && now() - stopStartedAt_ >= 30000) {
			cancelRecordingHandoff();
			blog(LOG_WARNING, "[recording-folder-dock] Output stop timed out");
			if (gameChange_) {
				gameApplied_.clear();
				gameChange_ = false;
				gameRetryAt_ = now() + 10000;
			}
			notice_ = tr(
				"OBS has not finished stopping. No folder was changed; try again once outputs stop.");
		} else {
			continueFolderChange();
		}
		continueRecordingResume();
		if (operation_ != Operation::Stopping && operation_ != Operation::Resuming)
			changePoll_->stop();
		refresh();
	});
	auto *about = new AboutUpdates(this, settingsFile, [this] {
		return operation_ != Operation::Idle || picker_ || editor_ || recordingBusy_ || replayBusy_ ||
		       obs_frontend_recording_active() || obs_frontend_replay_buffer_active() ||
		       obs_frontend_streaming_active() || obs_frontend_virtualcam_active();
	});
	about->dockDisplayChanged = [this](bool compact) {
		if (!saveLocations(nullptr, nullptr, nullptr, nullptr, nullptr, &compact))
			return false;
		applyDisplayMode(compact);
		return true;
	};
	auto *aboutButton = new FolderActionButton(tr("About && Updates"), tr("About"), this);
	aboutAction_ = aboutButton;
	aboutButton->setObjectName("aboutUpdatesButton");
	aboutButton->setAccessibleName(tr("About & Updates"));
	aboutButton->setFlat(true);

	about->updateAvailable = [aboutButton](bool available) {
		aboutButton->setLabels(available ? tr("Update available") : tr("About && Updates"),
				       available ? tr("Update") : tr("About"));
	};
	auto *footerLine = new QFrame(this);
	footerLine->setFrameShape(QFrame::HLine);
	footerLine->setFrameShadow(QFrame::Plain);
	layout->addWidget(footerLine);
	auto *footer = new QHBoxLayout;
	footer->setContentsMargins(2, 4, 2, 0);
	DockIcons::set(aboutButton, DockIcons::LogoBadge);
	aboutButton->setIconSize(QSize(24, 24));
	aboutButton->setMinimumHeight(32);
	footer->addWidget(aboutButton, 1);
	layout->addLayout(footer);
	layout->addStretch();
	connect(aboutButton, &QPushButton::clicked, about, [about] {
		about->show();
		about->raise();
		about->activateWindow();
	});
	loadLocations();
	observeObsFolder();
	applyDisplayMode(compactMode_);
	if ((gameAuto_->isChecked() && gameAuto_->isEnabled()) || needsGameNames()) {
		gameTimer_->start();
		QTimer::singleShot(0, this, &FolderDock::scanGames);
	}
	connect(choose_, &QPushButton::clicked, this, [this] { chooseFolder(); });
	connect(open_, &QPushButton::clicked, this, [this] {
		if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path_->text())))
			QMessageBox::warning(this, tr("Recording Folder"), tr("Could not open this folder."));
	});
	recordingBusy_ = obs_frontend_recording_active();
	replayBusy_ = obs_frontend_replay_buffer_active();
	obs_frontend_add_event_callback(onEvent, this);
	// OBS has no frontend event for Output Settings being applied.
	auto *timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, &FolderDock::refresh);
	timer->start(1000);
	refresh();
}

void FolderDock::applyDisplayMode(bool compact)
{
	compactMode_ = compact;
	setProperty("rfdCompactDock", compact);
	if (!dockContent_ || !recordingChoices_ || !aboutAction_)
		return;
	for (auto *button : {choose_, open_, presets_, gameAuto_, editPresets_, recents_, aboutAction_, keepRecording_,
			     automatic_, resumeRecording_}) {
		button->setProperty("rfdCompact", compact);
		button->setFont(font());
		button->setMinimumHeight(0);
		button->setMaximumHeight(QWIDGETSIZE_MAX);
		button->setMinimumWidth(0);
		button->setMaximumWidth(QWIDGETSIZE_MAX);
		button->updateGeometry();
		button->update();
		if (compact)
			button->setFixedHeight(qMax(30, fontMetrics().height() + 10));
	}
	gameAuto_->setMinimumWidth(compact ? 0 : 72);
	editPresets_->setMinimumWidth(compact ? 0 : 40);
	presetRow_->setSpacing(compact ? 3 : 6);
	presetRow_->setStretch(0, 1);
	presetRow_->setStretch(1, compact ? 1 : 0);
	presetRow_->setStretch(2, compact ? 1 : 0);
	path_->setFont(font());
	recordingScope_->setFont(font());
	recordingScope_->setVisible(!compact);
	if (!compact) {
		int required = 0;
		for (auto *button : {keepRecording_, automatic_, resumeRecording_})
			required = qMax(required, button->sizeHint().width());
		for (auto *button : {keepRecording_, automatic_, resumeRecording_})
			button->setMinimumWidth(required);
	}
	// Measure the narrow layout so a horizontal row cannot lock the dock wide.
	folderRow_->setDirection(QBoxLayout::TopToBottom);
	recordingRow_->setDirection(QBoxLayout::TopToBottom);
	dockContent_->layout()->invalidate();
	setMinimumWidth(qMax(260, dockContent_->layout()->minimumSize().width()));
	updateDockLayout();
}

void FolderDock::updateDockLayout()
{
	if (updatingDockLayout_ || !recordingRow_ || !aboutAction_)
		return;
	updatingDockLayout_ = true;
	const int available = width() - 12;
	auto direction = [available, this](QBoxLayout *row) {
		int needed = (row->count() - 1) * row->spacing();
		for (int i = 0; i < row->count(); ++i)
			needed += qMax(row->itemAt(i)->minimumSize().width(), row->itemAt(i)->sizeHint().width());
		row->setDirection(compactMode_ || available >= needed ? QBoxLayout::LeftToRight
								      : QBoxLayout::TopToBottom);
	};
	direction(folderRow_);
	direction(recordingRow_);
	dockContent_->layout()->invalidate();
	dockContent_->layout()->activate();
	setMinimumHeight(qMax(180, dockContent_->layout()->minimumSize().height()));
	// Changing the minimum during OBS layout restoration can resize this widget
	// reentrantly. Refit the outer layout to the final rect, not the old resize event.
	layout()->invalidate();
	layout()->activate();
	updateGeometry();
	updatingDockLayout_ = false;
}

void FolderDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	updateDockLayout();
}

void FolderDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// OBS restores the dock's saved geometry after registering its contents.
	QTimer::singleShot(0, this, [this] { updateDockLayout(); });
}

void FolderDock::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange && aboutAction_)
		QTimer::singleShot(0, this, [this] { applyDisplayMode(compactMode_); });
}

FolderDock::~FolderDock()
{
	shuttingDown_ = true;
	replayFilenames_.reset();
	updateReplayFilename();
	restoreRecordingFilename();
	gamePool_.clear();
	gamePool_.waitForDone();
	healthProbe_->cancel();
	selectionProbe_->cancel();
	editorProbe_->cancel();
	obs_frontend_remove_event_callback(onEvent, this);
	// Close dialogs while our state still exists; their destruction callbacks refresh the dock.
	if (picker_) {
		disconnect(picker_, nullptr, this, nullptr);
		delete picker_.data();
	}
	if (editor_) {
		presetGeometry_ = editor_->saveGeometry();
		if (auto *inspector = editor_->findChild<PresetInspector *>("presetInspector"))
			presetSplitter_ = inspector->splitterState();
		saveLocations();
		disconnect(editor_, nullptr, this, nullptr);
		delete editor_.data();
	}
}

void FolderDock::observeObsFolder()
{
	auto *config = obs_frontend_get_profile_config();
	if (!config || profileChanging_ || shuttingDown_)
		return;
	const auto target = destination(config);
	if (!target.local)
		return;
	char *profile = obs_frontend_get_current_profile_path();
	if (!profile || !*profile) {
		bfree(profile);
		obsFolderKey_.clear();
		return;
	}
	const QByteArray identity = QByteArray(profile) + '/' + target.section + '/' + target.key;
	bfree(profile);
	obsFolderKey_ = QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
	const auto current = value(config, target.section, target.key);
	if (current.isEmpty())
		return;
	if (!obsFolders_.contains(obsFolderKey_) ||
	    normalizedFolder(current) != normalizedFolder(pluginFolders_.value(obsFolderKey_).toString())) {
		obsFolders_.insert(obsFolderKey_, current);
		pluginFolders_.remove(obsFolderKey_);
	}
}

QString FolderDock::unmatchedDestination(const QString &executable) const
{
	if (filenameSettings_.unmatchedGameFolders)
		return executable.isEmpty() ? filenameSettings_.unmatchedGameParent
					    : gameFolderPath(filenameSettings_.unmatchedGameParent, executable);
	if (filenameSettings_.unmatchedCustomFolder)
		return filenameSettings_.unmatchedFolder;
	if (filenameSettings_.unmatchedKeepCurrent)
		return {};
	return obsFolders_.value(obsFolderKey_).toString();
}

bool FolderDock::isAutomaticGameFolder(const QString &folder) const
{
	return filenameSettings_.unmatchedGameFolders &&
	       isGameFolderPath(filenameSettings_.unmatchedGameParent, folder);
}

FolderVolume FolderDock::expectedVolume(const QString &folder) const
{
	const auto known = volumes_.value(normalizedFolder(folder));
	return !known.known() && isAutomaticGameFolder(folder)
		       ? volumes_.value(normalizedFolder(filenameSettings_.unmatchedGameParent))
		       : known;
}

QString FolderDock::destinationIdentity() const
{
	auto *config = obs_frontend_get_profile_config();
	if (!config)
		return {};
	const auto target = destination(config);
	return QString::fromUtf8(target.section) + '\n' + QString::fromUtf8(target.key) + '\n' +
	       (target.local ? "local\n" : "remote\n") + value(config, target.section, target.key);
}

QString FolderDock::unavailableReason(bool ignoreOutputs) const
{
	if (shuttingDown_ || profileChanging_)
		return tr("Waiting for OBS...");
	if (!ignoreOutputs && (recordingBusy_ || obs_frontend_recording_active()))
		return tr("Stop recording before changing the folder.");
	if (replayStarting_ || replayStopping_ || (replayBusy_ && !obs_frontend_replay_buffer_active()))
		return tr("Wait for the replay buffer to finish starting or stopping.");
	if (obs_frontend_replay_buffer_active()) {
		std::unique_ptr<obs_output_t, decltype(&obs_output_release)> output(
			obs_frontend_get_replay_buffer_output(), obs_output_release);
		if (!output || QString::fromUtf8(obs_output_get_id(output.get())) != "replay_buffer")
			return tr(
				"This replay output cannot change folders while running. Stop replay before changing the folder.");
	}
	auto *config = obs_frontend_get_profile_config();
	if (!config)
		return tr("No OBS profile is available.");
	if (!destination(config).local)
		return tr("Custom FFmpeg output is using a URL. Select output to a file in OBS Settings first.");
	if (auto *modal = QApplication::activeModalWidget(); modal && modal != picker_.data())
		return tr("Close the OBS dialog before changing the folder.");
	return {};
}

void FolderDock::refresh()
{
	updateReplayFilename();
	if (!queuedFolder_.isEmpty() && !queuedApplyScheduled_ && !recordingBusy_ && !obs_frontend_recording_active() &&
	    !picker_ && operation_ == Operation::Idle && !shuttingDown_ && !profileChanging_) {
		queuedApplyScheduled_ = true;
		QTimer::singleShot(0, this, &FolderDock::applyQueuedFolder);
	}
	if (shuttingDown_ || profileChanging_)
		return;
	observeObsFolder();
	QString folder;
	if (auto *config = obs_frontend_get_profile_config()) {
		const auto target = destination(config);
		if (target.local)
			folder = QDir::toNativeSeparators(value(config, target.section, target.key));
	}
	if (operation_ == Operation::Checking && normalizedFolder(folder) != normalizedFolder(handoffFolder_)) {
		cancelRecordingHandoff();
		notice_ = tr("OBS output settings changed. Recording was not resumed; choose the folder again.");
	}
	maintainPresetFolder(folder);
	if (path_->text() != folder) {
		path_->setText(folder);
		path_->setCursorPosition(0);
		path_->setToolTip(folder);
	}
	path_->setToolTip(queuedFolder_.isEmpty() ? folder
						  : tr("%1\nAfter recording stops: %2").arg(folder, queuedFolder_));
	const QString reason = unavailableReason(true);
	choose_->setEnabled(reason.isEmpty() && !picker_ && operation_ == Operation::Idle);
	editPresets_->setEnabled(!picker_ && operation_ == Operation::Idle && !editor_);
	recents_->setEnabled(!picker_ && operation_ == Operation::Idle && !editor_);
	presets_->setEnabled(!picker_ && operation_ == Operation::Idle && !editor_);
	automatic_->setEnabled(!picker_ && operation_ == Operation::Idle);
	resumeRecording_->setEnabled(!picker_ && operation_ == Operation::Idle);
	keepRecording_->setEnabled(!picker_ && operation_ == Operation::Idle);
	gameAuto_->setEnabled((gameDetectionSupported() || bool(gameProbe_)) && !picker_ && !editor_ &&
			      operation_ == Operation::Idle);
	bool hasGameLink = false;
	for (const auto &game : games_)
		if (!game.trimmed().isEmpty()) {
			hasGameLink = true;
			break;
		}
	gameSetup_->hide();
	gameAuto_->setToolTip(
		QStringLiteral("<qt>%1</qt>")
			.arg((!hasGameLink && unmatchedDestination().isEmpty()
				      ? tr("Link a game executable in Presets (+) to switch presets automatically.")
			      : !unmatchedDestination().isEmpty()
				      ? tr("Switch to a linked preset for its game, or the Without a preset folder for an unlinked game.")
				      : gameAuto_->accessibleDescription())
				     .toHtmlEscaped()));
	QString presetCaption =
		(isAutomaticGameFolder(folder) ||
		 (filenameSettings_.unmatchedCustomFolder && !filenameSettings_.unmatchedFolder.isEmpty() &&
		  normalizedFolder(filenameSettings_.unmatchedFolder) == normalizedFolder(folder)))
			? tr("Without a preset")
			: tr("Presets");
	for (const auto &preset : locations_)
		if (normalizedFolder(preset.second) == normalizedFolder(folder)) {
			presetCaption = tr("Preset: %1").arg(preset.first);
			break;
		}
	presets_->setText(QString(presetCaption).replace("&", "&&"));
	presets_->setToolTip(presetCaption);
	recents_->setText(tr("Recents"));
	recents_->setToolTip(tr("Recently used recording folders"));
	const bool checking = normalizedFolder(health_.path) != normalizedFolder(folder);
	const bool accessible = !checking && health_.accessible;
	folderAccess_->setProperty("available", accessible);
	folderAccess_->setProperty("checking", checking);
	const auto glyph = checking ? DockIcons::Pending : (accessible ? DockIcons::Confirmed : DockIcons::Cross);
	folderAccess_->setPixmap(DockIcons::icon(glyph, palette()).pixmap(QSize(20, 20), devicePixelRatioF()));
	const QString accessDescription = checking ? tr("Checking folder…")
						   : (accessible ? tr("Folder available (read/write access reported).")
								 : tr("Folder unavailable or access is restricted."));
	folderAccess_->setToolTip(accessDescription);
	folderAccess_->setAccessibleName(accessDescription);
	open_->setEnabled(normalizedFolder(health_.path) == normalizedFolder(folder) && health_.exists);
	setToolTip(!notice_.isEmpty() ? notice_ : reason);
	if (notice_.isEmpty())
		dismissedNotice_.clear();
	const bool showNotice = !notice_.isEmpty() && notice_ != dismissedNotice_;
	const bool announce = showNotice && (noticeLabel_->text() != notice_ || noticePanel_->isHidden());
	noticeLabel_->setText(notice_);
	noticePanel_->setVisible(showNotice);
	const bool dark = palette().color(QPalette::Window).lightness() < 128;
	if (noticePanel_->property("darkAppearance").isNull() ||
	    noticePanel_->property("darkAppearance").toBool() != dark) {
		noticePanel_->setProperty("darkAppearance", dark);
		noticePanel_->setStyleSheet(
			dark ? "#dockNotice { background: #422b2e; border: 1px solid #bd747b; border-radius: 4px; } #dockNoticeText { color: #ffe3e5; }"
			     : "#dockNotice { background: #fff0f1; border: 1px solid #a01924; border-radius: 4px; } #dockNoticeText { color: #75121c; }");
	}
	if (announce) {
		QAccessibleEvent event(noticeLabel_, QAccessible::Alert);
		QAccessible::updateAccessibility(&event);
	}
}

qint64 FolderDock::now() const
{
	return clock_ ? clock_() : lifetime_.elapsed();
}

void FolderDock::invalidateFolderHealth()
{
	healthProbe_->cancel();
	healthPending_ = false;
	nextHealthCheck_ = 0;
}

void FolderDock::maintainPresetFolder(const QString &folder)
{
	if (healthPending_) {
		if (healthPath_ == folder)
			return;
		healthProbe_->cancel();
		healthPending_ = false;
	}
	if (!synchronousChecks_ && healthPath_ == folder && now() < nextHealthCheck_)
		return;
	if (healthPath_ != folder)
		healthFailures_ = 0;
	healthPath_ = folder;
	bool preset = isAutomaticGameFolder(folder) ||
		      (filenameSettings_.unmatchedCustomFolder && !filenameSettings_.unmatchedFolder.isEmpty() &&
		       normalizedFolder(filenameSettings_.unmatchedFolder) == normalizedFolder(folder));
	for (const auto &location : locations_)
		if (normalizedFolder(location.second) == normalizedFolder(folder))
			preset = true;
	const auto expected = expectedVolume(folder);
	if (synchronousChecks_) {
		acceptFolderHealth(checkFolder(folder, preset, expected), profileRevision_);
	} else {
		healthPending_ = true;
		const auto revision = profileRevision_;
		healthProbe_->request({folder, false, preset, false, expected}, [this, revision](FolderHealth result) {
			healthPending_ = false;
			acceptFolderHealth(result, revision);
			refresh();
		});
	}
}

void FolderDock::acceptFolderHealth(const FolderHealth &health, unsigned long long revision)
{
	if (shuttingDown_ || profileChanging_ || revision != profileRevision_ || health.canceled) {
		nextHealthCheck_ = 0;
		return;
	}
	auto *config = obs_frontend_get_profile_config();
	if (!config || normalizedFolder(value(config, destination(config).section, destination(config).key)) !=
			       normalizedFolder(health.path))
		return;
	const bool changedPath = normalizedFolder(health_.path) != normalizedFolder(health.path);
	health_ = health;
	healthFailures_ = health.error.isEmpty() ? 0 : qMin(healthFailures_ + 1, 5);
	nextHealthCheck_ = now() + (health.error.isEmpty() ? 1000 : (1000 << healthFailures_));
	if (!health.error.isEmpty()) {
		if (recoveryError_ != health.error || changedPath)
			blog(LOG_WARNING, "[recording-folder-dock] Folder check: %s (%s)", qUtf8Printable(health.error),
			     qUtf8Printable(health.path));
		recoveryError_ = health.error;
		notice_ = recoveryError_;
	} else {
		if (notice_ == recoveryError_)
			notice_.clear();
		recoveryError_.clear();
		if (health.recovered)
			blog(LOG_INFO, "[recording-folder-dock] Recreated active preset folder: %s",
			     qUtf8Printable(health.path));
		const auto unmatchedKey = normalizedFolder(filenameSettings_.unmatchedFolder);
		if (filenameSettings_.unmatchedCustomFolder && unmatchedKey == normalizedFolder(health.path) &&
		    !volumes_.value(unmatchedKey).known() && health.volume.known()) {
			volumes_.insert(unmatchedKey, health.volume);
			saveLocations();
		}
		for (const auto &location : locations_) {
			const auto key = normalizedFolder(location.second);
			if (key == normalizedFolder(health.path) && !volumes_.value(key).known() &&
			    health.volume.known()) {
				volumes_.insert(key, health.volume);
				saveLocations();
			}
		}
	}
	// All destinations use bounded helper polling; GUI watches can themselves block.
}

bool FolderDock::applyFolder(const QString &folder, QString &error)
{
	error = unavailableReason();
	if (!error.isEmpty())
		return false;
	FolderHealth prepared = validatedSelection_;
	if (synchronousChecks_)
		prepared = prepareFolder({folder, false, false, true, {}});
	if (!prepared.accessible || normalizedFolder(prepared.path) != normalizedFolder(folder)) {
		error = prepared.error.isEmpty() ? tr("Choose an existing folder using an absolute path.")
						 : prepared.error;
		return false;
	}
	const QString normalized = QDir::cleanPath(folder);
	auto *config = obs_frontend_get_profile_config();
	const auto target = destination(config);
	// Hold a reference across profile persistence. Only the standard OBS replay output
	// reads its directory at save time. Never reconfigure encoders or its packet queue.
	std::unique_ptr<obs_output_t, decltype(&obs_output_release)> replayOutput(
		obs_frontend_replay_buffer_active() ? obs_frontend_get_replay_buffer_output() : nullptr,
		obs_output_release);
	if (obs_frontend_replay_buffer_active() &&
	    (!replayOutput || QString::fromUtf8(obs_output_get_id(replayOutput.get())) != "replay_buffer")) {
		error = tr("Replay output changed. Please choose the folder again.");
		return false;
	}
	observeObsFolder();
	const bool hadValue = config_has_user_value(config, target.section, target.key);
	const QByteArray previous = value(config, target.section, target.key).toUtf8();
	const QByteArray encoded = QDir::toNativeSeparators(normalized).toUtf8();
	config_set_string(config, target.section, target.key, encoded.constData());
	if (config_save_safe(config, "tmp", "bak") != CONFIG_SUCCESS) {
		if (hadValue)
			config_set_string(config, target.section, target.key, previous.constData());
		else
			config_remove_value(config, target.section, target.key);
		blog(LOG_WARNING,
		     "[recording-folder-dock] Failed to save recording destination; restored previous setting");
		error = tr("Could not save the OBS profile. The recording folder has not been changed.");
		return false;
	}
	if (!obsFolderKey_.isEmpty())
		pluginFolders_.insert(obsFolderKey_, QDir::toNativeSeparators(normalized));
	if (replayOutput) {
		auto *patch = obs_data_create();
		obs_data_set_string(patch, "directory", encoded.constData());
		obs_output_update(replayOutput.get(), patch);
		obs_data_release(patch);
		blog(LOG_INFO, "[recording-folder-dock] Updated live replay destination without stopping the buffer");
	}
	for (const auto &location : locations_)
		if (normalizedFolder(location.second) == normalizedFolder(normalized))
			volumes_.insert(normalizedFolder(normalized), prepared.volume);
	if (isAutomaticGameFolder(normalized) ||
	    (filenameSettings_.unmatchedCustomFolder &&
	     normalizedFolder(filenameSettings_.unmatchedFolder) == normalizedFolder(normalized)))
		volumes_.insert(normalizedFolder(normalized), prepared.volume);
	rememberFolder(normalized);
	invalidateFolderHealth();
	refresh();
	return true;
}

void FolderDock::chooseFolder(const QString &folder, bool createMissing, bool gameSelection)
{
	if (!unavailableReason(true).isEmpty() || picker_ || operation_ != Operation::Idle)
		return;
	notice_.clear();
	dismissedNotice_.clear();
	auto *config = obs_frontend_get_profile_config();
	const auto target = destination(config);
	resumeAfterSwitch_ = false;
	resumeRequested_ = false;
	handoffRevision_ = profileRevision_;
	handoffFolder_ = value(config, target.section, target.key);
	handoffKey_ = QString::fromUtf8(target.key);
	gameChange_ = gameSelection;
	selectionCreate_ = createMissing;
	pendingFolder_ = folder;
	const auto ready = [this] {
		// A selected preset may be the current destination with a deleted directory.
		// Complete preflight before treating this as an unchanged destination.
		auto *current = obs_frontend_get_profile_config();
		if (!pendingFolder_.isEmpty() && current &&
		    normalizedFolder(pendingFolder_) ==
			    normalizedFolder(value(current, destination(current).section, destination(current).key))) {
			pendingFolder_.clear();
			queuedFolder_.clear();
			gameChange_ = false;
			refresh();
			return;
		}
		if (recordingMode_ == RecordingMode::Keep) {
			selectDestination();
			return;
		}
		operation_ = Operation::Stopping;
		stopRecordingRequested_ = false;
		stopStartedAt_ = now();
		changePoll_->start();
		// Recording stop is asynchronous; leave the replay packet queue running.
		continueFolderChange();
		refresh();
	};
	if (folder.isEmpty())
		ready();
	else
		preflight(folder, createMissing, ready);
}

void FolderDock::continueFolderChange()
{
	if (operation_ != Operation::Stopping)
		return;
	auto *config = obs_frontend_get_profile_config();
	if (!config || handoffRevision_ != profileRevision_ ||
	    QString::fromUtf8(destination(config).key) != handoffKey_ ||
	    normalizedFolder(value(config, destination(config).section, destination(config).key)) !=
		    normalizedFolder(handoffFolder_)) {
		cancelRecordingHandoff();
		notice_ = tr("OBS output settings changed. Recording was not resumed; choose the folder again.");
		return;
	}
	// A second stop request during finalization can force-stop/truncate a recording.
	if (!stopRecordingRequested_ && !recordingStopping_ && obs_frontend_recording_active()) {
		stopRecordingRequested_ = true;
		resumeAfterSwitch_ = recordingMode_ == RecordingMode::Continue;
		obs_frontend_recording_stop();
	}
	if (recordingBusy_ || obs_frontend_recording_active())
		return;
	operation_ = Operation::Idle;
	const auto reason = unavailableReason();
	if (!reason.isEmpty()) {
		cancelRecordingHandoff();
		notice_ = reason;
		refresh();
		return;
	}
	selectDestination();
}

void FolderDock::selectDestination()
{
	if (pendingFolder_.isEmpty())
		openPicker();
	else {
		const QString folder = pendingFolder_;
		pendingFolder_.clear();
		finishSelection(folder);
	}
}

void FolderDock::preflight(const QString &folder, bool createMissing, std::function<void()> ready)
{
	const auto generation = ++selectionGeneration_;
	const auto revision = profileRevision_;
	auto *config = obs_frontend_get_profile_config();
	const auto key = config ? QString::fromUtf8(destination(config).key) : QString();
	const auto original = config ? value(config, destination(config).section, destination(config).key) : QString();
	operation_ = Operation::Checking;
	const auto done = [this, generation, revision, original, key, ready](FolderHealth h) {
		if (generation != selectionGeneration_ || revision != profileRevision_ || shuttingDown_ ||
		    profileChanging_)
			return;
		auto *current = obs_frontend_get_profile_config();
		operation_ = Operation::Idle;
		if (!current || key != QString::fromUtf8(destination(current).key) ||
		    original != value(current, destination(current).section, destination(current).key)) {
			cancelRecordingHandoff();
			refresh();
			return;
		}
		if (!h.accessible) {
			notice_ = h.error;
			cancelRecordingHandoff();
			refresh();
			return;
		}
		const auto reason = unavailableReason(true);
		if (!reason.isEmpty()) {
			cancelRecordingHandoff();
			notice_ = reason;
			refresh();
			return;
		}
		validatedSelection_ = h;
		ready();
	};
	FolderRequest request{folder, createMissing, false, true,
			      createMissing ? expectedVolume(folder) : FolderVolume{}};
	if (synchronousChecks_)
		done(prepareFolder(request));
	else
		selectionProbe_->request(request, done);
	refresh();
}

void FolderDock::finishSelection(const QString &folder)
{
	if (!synchronousChecks_ && (!validatedSelection_.accessible ||
				    normalizedFolder(validatedSelection_.path) != normalizedFolder(folder))) {
		preflight(folder, false, [this, folder] { finishSelection(folder); });
		return;
	}
	if (auto *config = obs_frontend_get_profile_config()) {
		const auto current = destination(config);
		if ((recordingMode_ == RecordingMode::Keep || !resumeAfterSwitch_) &&
		    normalizedFolder(folder) == normalizedFolder(value(config, current.section, current.key))) {
			queuedFolder_.clear();
			resumeAfterSwitch_ = false;
			gameChange_ = false;
			refresh();
			return;
		}
	}
	if (recordingMode_ == RecordingMode::Keep && (recordingBusy_ || obs_frontend_recording_active())) {
		queuedFolder_ = folder;
		queuedIdentity_ = destinationIdentity();
		queuedRevision_ = profileRevision_;
		queuedCreate_ = selectionCreate_;
		resumeAfterSwitch_ = false;
		gameChange_ = false;
		refresh();
		return;
	}
	queuedFolder_.clear();
	QString error;
	if (!applyFolder(folder, error)) {
		resumeAfterSwitch_ = false;
		notice_ = error;
		if (gameChange_) {
			gameApplied_.clear();
			gameRetryAt_ = now() + 10000;
		}
	}
	if (error.isEmpty() && resumeAfterSwitch_)
		beginRecordingResume();
	gameChange_ = false;
	refresh();
}

void FolderDock::applyQueuedFolder()
{
	queuedApplyScheduled_ = false;
	if ((editor_ && editor_->property("savingPresets").toBool()) || queuedFolder_.isEmpty() || recordingBusy_ ||
	    obs_frontend_recording_active() || picker_ || operation_ != Operation::Idle || shuttingDown_ ||
	    profileChanging_)
		return;
	if (queuedRevision_ != profileRevision_ || queuedIdentity_ != destinationIdentity()) {
		queuedFolder_.clear();
		notice_ = tr("Pending folder change canceled because OBS output settings changed.");
		refresh();
		return;
	}
	if (!unavailableReason(true).isEmpty())
		return;
	if (queuedCreate_) {
		bool exists = isAutomaticGameFolder(queuedFolder_) ||
			      (filenameSettings_.unmatchedCustomFolder &&
			       normalizedFolder(filenameSettings_.unmatchedFolder) == normalizedFolder(queuedFolder_));
		for (const auto &preset : locations_)
			if (normalizedFolder(preset.second) == normalizedFolder(queuedFolder_))
				exists = true;
		if (!exists) {
			queuedFolder_.clear();
			notice_ = tr("Pending folder change canceled because its preset was removed.");
			refresh();
			return;
		}
	}
	const auto folder = queuedFolder_;
	// The explicit queued destination wins over the currently detected game.
	gameApplied_ = gameCandidate_;
	const bool create = queuedCreate_;
	queuedFolder_.clear();
	chooseFolder(folder, create);
}

void FolderDock::cancelRecordingHandoff()
{
	if (gameChange_) {
		gameApplied_.clear();
		gameRetryAt_ = now() + 10000;
		gameChange_ = false;
	}
	queuedFolder_.clear();
	++selectionGeneration_;
	selectionProbe_->cancel();
	validatedSelection_ = {};
	operation_ = Operation::Idle;
	resumeAfterSwitch_ = false;
	resumeRequested_ = false;
	pendingFolder_.clear();
}

void FolderDock::beginRecordingResume()
{
	resumeAfterSwitch_ = false;
	auto *config = obs_frontend_get_profile_config();
	if (!config || shuttingDown_ || profileChanging_)
		return;
	operation_ = Operation::Resuming;
	handoffRevision_ = profileRevision_;
	handoffKey_ = QString::fromUtf8(destination(config).key);
	handoffFolder_ = value(config, destination(config).section, destination(config).key);
	resumeStartedAt_ = now();
	resumeRequested_ = false;
	changePoll_->start();
	QTimer::singleShot(0, this, &FolderDock::continueRecordingResume);
}

void FolderDock::continueRecordingResume()
{
	if (operation_ != Operation::Resuming)
		return;
	auto *config = obs_frontend_get_profile_config();
	if (!config || shuttingDown_ || profileChanging_ || handoffRevision_ != profileRevision_ ||
	    QString::fromUtf8(destination(config).key) != handoffKey_ ||
	    normalizedFolder(value(config, destination(config).section, destination(config).key)) !=
		    normalizedFolder(handoffFolder_)) {
		cancelRecordingHandoff();
		return;
	}
	if (obs_frontend_recording_active()) {
		cancelRecordingHandoff();
		return;
	}
	if (now() - resumeStartedAt_ >= 10000) {
		recordingBusy_ = false;
		recordingStopping_ = false;
		cancelRecordingHandoff();
		notice_ = tr("Recording did not resume. Check the OBS output error and start recording manually.");
		blog(LOG_WARNING, "[recording-folder-dock] Recording resume timed out; no automatic retry");
		return;
	}
	if (resumeRequested_ || picker_ || QApplication::activeModalWidget() || recordingBusy_ || recordingStopping_ ||
	    !unavailableReason().isEmpty())
		return;
	// Exactly one request: retrying could create extra files or override a user's stop.
	resumeRequested_ = true;
	blog(LOG_INFO, "[recording-folder-dock] Starting new recording after folder switch");
	obs_frontend_recording_start();
}

void FolderDock::openPicker()
{
	validatedSelection_ = {};
	if (!unavailableReason(true).isEmpty() || picker_)
		return;
	const auto revision = profileRevision_;
	auto *config = obs_frontend_get_profile_config();
	const auto target = destination(config);
	const QString original = value(config, target.section, target.key);
	operation_ = Operation::Choosing;
	auto *dialog = new QFileDialog(this, tr("Choose recording folder"), original);
	picker_ = dialog;
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setFileMode(QFileDialog::Directory);
	dialog->setOption(QFileDialog::ShowDirsOnly);
	// Use the platform's native folder picker (Windows Explorer on Windows).
	connect(dialog, &QFileDialog::accepted, this, [this, dialog, revision, target, original] {
		if (shuttingDown_ || revision != profileRevision_)
			return;
		auto *currentConfig = obs_frontend_get_profile_config();
		if (!currentConfig)
			return;
		const auto current = destination(currentConfig);
		if (QString::fromUtf8(current.key) != QString::fromUtf8(target.key) ||
		    value(currentConfig, current.section, current.key) != original) {
			QMessageBox::information(
				this, tr("Recording Folder"),
				tr("OBS output settings changed while choosing a folder. Please choose again."));
			return;
		}
		const auto selected = dialog->selectedFiles();
		if (!selected.isEmpty())
			finishSelection(selected.first());
	});
	connect(dialog, &QFileDialog::rejected, this, [this] { resumeAfterSwitch_ = false; });
	connect(dialog, &QObject::destroyed, this, [this] {
		if (operation_ == Operation::Choosing)
			operation_ = Operation::Idle;
		refresh();
	});
	dialog->open();
	refresh();
}

void FolderDock::onEvent(obs_frontend_event event, void *data)
{
	auto *dock = static_cast<FolderDock *>(data);
	switch (event) {
	case OBS_FRONTEND_EVENT_THEME_CHANGED:
		if (PluginUi::appearance(dock) == 0) {
			PluginUi::apply(dock, 0);
			for (auto *dialog : dock->findChildren<QDialog *>())
				PluginUi::apply(dialog, 0);
			dock->applyDisplayMode(dock->compactMode_);
		}
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTING:
		if (dock->operation_ == Operation::Checking || dock->operation_ == Operation::Stopping ||
		    (dock->operation_ == Operation::Resuming && !dock->resumeRequested_))
			dock->cancelRecordingHandoff();
		dock->prepareRecordingFilename();
		dock->recordingStopping_ = false;
		dock->recordingBusy_ = true;
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		if (dock->operation_ == Operation::Checking || dock->operation_ == Operation::Resuming)
			dock->cancelRecordingHandoff();
		dock->restoreRecordingFilename();
		dock->recordingStopping_ = false;
		dock->recordingBusy_ = true;
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPING:
		if (dock->operation_ == Operation::Resuming)
			dock->cancelRecordingHandoff();
		dock->recordingStopping_ = true;
		dock->recordingBusy_ = true;
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		if (dock->operation_ == Operation::Resuming) {
			dock->cancelRecordingHandoff();
			dock->notice_ = tr(
				"Recording did not resume. Check the OBS output error and start recording manually.");
		}
		dock->recordingStopping_ = false;
		dock->recordingBusy_ = false;
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
		dock->replayStarting_ = event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING;
		dock->replayStopping_ = false;
		dock->replayBusy_ = true;
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPING:
		dock->replayStarting_ = false;
		dock->replayStopping_ = true;
		dock->replayBusy_ = true;
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED:
		dock->replayStarting_ = false;
		dock->replayStopping_ = false;
		dock->replayBusy_ = false;
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGING:
		dock->replayFilenames_.reset();
		dock->restoreRecordingFilename();
		dock->fallbackExecutable_.clear();
		dock->invalidateFolderHealth();
		dock->editorProbe_->cancel();
		if (dock->editor_)
			dock->editor_->done(QDialog::Rejected);
		dock->cancelRecordingHandoff();
		dock->gameChange_ = false;
		dock->notice_.clear();
		dock->profileChanging_ = true;
		++dock->profileRevision_;
		dock->gameApplied_.clear();
		dock->gameCandidate_.clear();
		if (dock->picker_)
			dock->picker_->reject();
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		dock->invalidateFolderHealth();
		dock->editorProbe_->cancel();
		if (dock->editor_)
			dock->editor_->done(QDialog::Rejected);
		dock->cancelRecordingHandoff();
		dock->profileChanging_ = false;
		++dock->profileRevision_;
		dock->gameApplied_.clear();
		dock->gameCandidate_.clear();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		dock->replayFilenames_.reset();
		dock->invalidateFolderHealth();
		dock->editorProbe_->cancel();
		dock->restoreRecordingFilename();
		dock->cancelRecordingHandoff();
		dock->shuttingDown_ = true;
		if (dock->picker_)
			dock->picker_->reject();
		break;
	default:
		break;
	}
	dock->refresh();
	if (dock->operation_ == Operation::Stopping)
		QTimer::singleShot(0, dock, &FolderDock::continueFolderChange);
}

bool FolderDock::needsGameNames() const
{
	if (!unmatchedDestination().isEmpty() && gameAuto_ && gameAuto_->isChecked())
		return true;
	if (filenameMode_ == FilenameNamingMode::Off)
		return false;
	if (filenameSettings_.unmatchedConfigured) {
		for (const auto &rule : {filenameSettings_.unmatched.recording, filenameSettings_.unmatched.replay})
			if (rule.source == "auto" || (rule.source == "custom" && (rule.pattern.contains("{game}") ||
										  rule.pattern.contains("{exe}"))))
				return true;
	} else if (filenameMode_ == FilenameNamingMode::UnmatchedGame)
		return true;
	for (const auto &preset : filenameSettings_.presets)
		if (preset.recording.source == "auto" || preset.replay.source == "auto")
			return true;
	return false;
}

void FolderDock::scanGames()
{
	if (shuttingDown_ || profileChanging_ || (!gameAuto_->isChecked() && !needsGameNames()) ||
	    (!gameAuto_->isEnabled() && !needsGameNames()) || gameScanPending_)
		return;
	bool linked = false;
	for (const auto &game : games_)
		if (!game.trimmed().isEmpty()) {
			linked = true;
			break;
		}
	if (!linked && !needsGameNames())
		return;
	if (gameProbe_) {
		applyGameSnapshot(gameProbe_());
		return;
	}
	gameScanPending_ = true;
	const auto revision = profileRevision_;
	const auto generation = gameScanGeneration_;
	gamePool_.start([this, revision, generation] {
		const auto snapshot = runningGames();
		QMetaObject::invokeMethod(
			this,
			[this, revision, generation, snapshot] {
				gameScanPending_ = false;
				if (!shuttingDown_ && revision == profileRevision_ &&
				    generation == gameScanGeneration_ && (gameAuto_->isChecked() || needsGameNames()))
					applyGameSnapshot(snapshot);
			},
			Qt::QueuedConnection);
	});
}

void FolderDock::applyGameSnapshot(const GameSnapshot &snapshot)
{
	if (!snapshot.supported)
		return;
	const auto allowed = filterGameApplications(snapshot, filenameSettings_.ignoredApplications);
	const auto match = matchGamePreset(allowed, locations_, games_);
	QString foreground;
	if (needsGameNames()) {
		foreground = detectedGameExecutable(allowed);
#ifndef Q_OS_WIN
		if (foreground.isEmpty() && match.preset >= 0)
			foreground = games_.value(locations_[match.preset].first);
#endif
		if (!foreground.isEmpty()) {
			fallbackExecutable_ = foreground;
			fallbackObservedAt_ = now();
		} else {
			bool stillRunning = false;
			for (const auto &process : allowed.processes)
				if (gameExecutableKey(process.executable) == gameExecutableKey(fallbackExecutable_))
					stillRunning = true;
			if (stillRunning)
				fallbackObservedAt_ = now();
			else
				fallbackExecutable_.clear();
		}
	}
	updateReplayFilename();
	if (!gameAuto_->isChecked())
		return;
	QPair<QString, QString> preset;
	QString identity;
	bool unmatchedForeground = !foreground.isEmpty();
	for (const auto &game : games_)
		if (!game.isEmpty() && gameExecutableKey(game) == gameExecutableKey(foreground))
			unmatchedForeground = false;
	unmatchedForeground = unmatchedForeground && !unmatchedDestination().isEmpty();
	if (match.preset < 0 || unmatchedForeground) {
		if ((unmatchedForeground || !match.anyRunning) && !unmatchedDestination().isEmpty() &&
		    !fallbackExecutable_.isEmpty() && now() - fallbackObservedAt_ <= 6000) {
			const auto folder = unmatchedDestination(fallbackExecutable_);
			if (folder.isEmpty())
				return;
			preset = {tr("Without a preset"), folder};
			identity = gameExecutableKey(fallbackExecutable_);
		} else {
			gameCandidate_.clear();
			if (!match.anyRunning)
				gameApplied_.clear();
			return;
		}
	} else
		preset = locations_[match.preset];
	const QString key = preset.first + QChar(0x1f) + normalizedFolder(preset.second) + identity;
	if (key != gameCandidate_) {
		gameCandidate_ = key;
		gameCandidateSince_ = now();
		return;
	}
	// Require two stable observations, honor recording stop consent, and respect manual override
	// until another detected game becomes active or all detected games have exited.
	if (now() - gameCandidateSince_ < 1500 || now() < gameRetryAt_ || key == gameApplied_ ||
	    (recordingMode_ == RecordingMode::Keep && (recordingBusy_ || obs_frontend_recording_active())) ||
	    operation_ != Operation::Idle || picker_ || editor_ || !queuedFolder_.isEmpty() ||
	    !unavailableReason(true).isEmpty())
		return;
	auto *config = obs_frontend_get_profile_config();
	if (!config)
		return;
	const auto target = destination(config);
	gameApplied_ = key;
	if (normalizedFolder(value(config, target.section, target.key)) == normalizedFolder(preset.second))
		return;
	chooseFolder(preset.second,
		     identity.isEmpty() || filenameSettings_.unmatchedCustomFolder ||
			     filenameSettings_.unmatchedGameFolders,
		     true);
	// Preflight failures happen before the asynchronous stop/apply workflow.
	if (operation_ == Operation::Idle &&
	    normalizedFolder(value(config, target.section, target.key)) != normalizedFolder(preset.second)) {
		gameApplied_.clear();
		gameRetryAt_ = now() + 10000;
	}
}

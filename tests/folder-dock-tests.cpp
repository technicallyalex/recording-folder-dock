// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include "update-release.hpp"
#include "filename-prefix.hpp"
#include "game-folders.hpp"
#include "about-updates.hpp"
#include <util/config-file.h>
#include <obs.h>
#include <QApplication>
#include <QAccessible>
#include <QMainWindow>
#include <QDockWidget>
#include <QFrame>
#include <QSettings>
#include <QComboBox>
#include <QTabWidget>
#include <QCheckBox>
#include <QButtonGroup>
#include "filename-workspace.hpp"
#include "draft-state-cache.hpp"
#include "replay-filenames.hpp"
#include <QAction>
#include <QToolButton>
#include <QRadioButton>
#include <QMenu>
#include <QDialogButtonBox>
#include "preset-inspector.hpp"
#include "preset-dialog.hpp"
#include <QListView>
#include <QListWidget>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QPushButton>
#include <QTimer>
#include <QEventLoop>
#include <QLineEdit>
#include <QLabel>
#include <QTemporaryDir>
#include <QToolTip>
#include <QKeyEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QSplitter>
#include <QAbstractItemView>
#include <cstdio>
#include <cstdlib>
#include <QThread>
#include <iostream>

namespace {
void setNamingMode(QWidget *editor, int mode)
{
	for (const auto &name : {"unmatchedRecordingRule", "unmatchedReplayRule"}) {
		auto *choice = editor->findChild<QComboBox *>(name);
		choice->setCurrentIndex(choice->findData(mode == 2 ? "auto" : "obs"));
	}
}
bool active(PresetInspector *inspector, int row)
{
	return inspector->item(row, 0)->data(Qt::UserRole + 1).toBool();
}
void closePresetEditor(QDialog *editor)
{
	editor->reject();
	if (auto *prompt = editor->findChild<QMessageBox *>("presetClosePrompt"))
		prompt->button(QMessageBox::Discard)->click();
}
config_t *profile = nullptr;
bool recording = false;
bool replay = false;
obs_data_t *replaySettings = nullptr;
signal_handler_t *replaySignals = nullptr;
obs_output_t *replayOutput = reinterpret_cast<obs_output_t *>(1);
bool replayOutputAvailable = true;
int replayOutputRequests = 0;
const char *replayOutputId = "replay_buffer";
obs_frontend_event_cb callback = nullptr;
void *callbackData = nullptr;
int checks = 0;
int stopRecordingCalls = 0;
int startRecordingCalls = 0;
QStringList recordingStartPaths;
int stopReplayCalls = 0;
int startReplayCalls = 0;
void check(bool condition, const char *message)
{
	++checks;
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}
QString recordingChoice(FolderDock &dock, const char *select = nullptr)
{
	dock.findChild<QPushButton *>("editPresets")->click();
	auto *editor = dock.findChild<QDialog *>("presetEditor");
	check(editor != nullptr, "open settings for recording behavior");
	editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(2);
	if (select) {
		auto *choice = editor->findChild<QRadioButton *>(select);
		if (!choice->isChecked()) {
			choice->click();
			auto *save = editor->findChild<QPushButton *>("presetSaveChanges");
			check(save->isEnabled(), "behavior change enables save");
			save->click();
			check(!save->isEnabled(), "behavior saved");
		}
	}
	QString result;
	for (const auto *id : {"keepRecording", "automaticFolderChange", "autoResumeRecording"}) {
		if (editor->findChild<QRadioButton *>(id)->isChecked()) {
			check(result.isEmpty(), "recording behavior is exclusive");
			result = id;
		}
	}
	editor->reject();
	QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	return result;
}
QString get(const char *section, const char *key)
{
	const char *result = config_get_string(profile, section, key);
	return QString::fromUtf8(result ? result : "");
}
void event(obs_frontend_event type)
{
	check(callback != nullptr, "event callback registered");
	callback(type, callbackData);
}
} // namespace

extern "C" {
char *obs_frontend_get_current_profile_path(void)
{
	return bstrdup(QString("fixture-profile-%1").arg(reinterpret_cast<quintptr>(profile)).toUtf8().constData());
}
config_t *obs_frontend_get_profile_config(void)
{
	return profile;
}
bool obs_frontend_streaming_active(void)
{
	return false;
}
bool obs_frontend_virtualcam_active(void)
{
	return false;
}
bool obs_frontend_recording_active(void)
{
	return recording;
}
bool obs_frontend_replay_buffer_active(void)
{
	return replay;
}
obs_output_t *obs_frontend_get_replay_buffer_output(void)
{
	++replayOutputRequests;
	if (!replayOutputAvailable)
		return nullptr;
	return replayOutput;
}
const char *obs_output_get_id(const obs_output_t *)
{
	return replayOutputId;
}
void obs_output_release(obs_output_t *) {}
signal_handler_t *obs_output_get_signal_handler(const obs_output_t *)
{
	return replaySignals;
}
obs_data_t *obs_output_get_settings(const obs_output_t *)
{
	obs_data_addref(replaySettings);
	return replaySettings;
}
void obs_output_update(obs_output_t *, obs_data_t *patch)
{
	obs_data_apply(replaySettings, patch);
}
void obs_frontend_recording_stop(void)
{
	++stopRecordingCalls;
}
void obs_frontend_recording_start(void)
{
	++startRecordingCalls;
	const bool advanced = get("Output", "Mode") == "Advanced";
	recordingStartPaths.append(get(advanced ? "AdvOut" : "SimpleOutput", advanced ? "RecFilePath" : "FilePath"));
}
void obs_frontend_replay_buffer_stop(void)
{
	++stopReplayCalls;
}
void obs_frontend_replay_buffer_start(void)
{
	++startReplayCalls;
}
void obs_frontend_add_event_callback(obs_frontend_event_cb cb, void *data)
{
	callback = cb;
	callbackData = data;
}
void obs_frontend_remove_event_callback(obs_frontend_event_cb cb, void *data)
{
	check(cb == callback && data == callbackData, "removes its own event callback");
	callback = nullptr;
	callbackData = nullptr;
}
}

// Widget and icon sizes are logical, but QImage addresses physical pixels.
static QColor logicalPixel(const QImage &image, int x, int y)
{
	const auto scale = image.devicePixelRatio();
	return image.pixelColor(int((x + 0.5) * scale), int((y + 0.5) * scale));
}

int main(int argc, char **argv)
{
	replaySignals = signal_handler_create();
	signal_handler_add(replaySignals, "void saving(ptr output)");

	QSize persistedPresetSize;
	if (qEnvironmentVariableIsSet("RFD_DOCK_PROBE_DELAY")) {
		QCoreApplication app(argc, argv);
		std::string line;
		if (!std::getline(std::cin, line))
			return 1;
		QThread::msleep(180);
		const auto response =
			folderHealthJson(prepareFolder(folderRequestFromJson(QByteArray::fromStdString(line))));
		std::cout << response.constData() << std::endl;
		return 0;
	}

	// Headless tests need Qt widgets; production uses the native platform picker.
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication app(argc, argv);
	{
		int evaluations = 0;
		bool modified = false;
		DraftStateCache cache([&] {
			++evaluations;
			return modified;
		});
		bool clean = true;
		for (int sample = 0; sample < 1000; ++sample)
			clean = clean && !cache.dirty();
		check(clean && evaluations == 1, "1000 idle draft checks evaluate the unchanged draft only once");
		modified = true;
		cache.invalidate();
		check(cache.dirty() && evaluations == 2, "editing invalidates the cached draft comparison");
		modified = false;
		cache.invalidate();
		check(!cache.dirty() && evaluations == 3, "saving or reverting resets cached dirty state");
	}
	PresetDialog::screenArea = [](const QWidget *) {
		return QRect(0, 0, 1920, 1080);
	};
	replaySettings = obs_data_create();
	obs_data_set_string(replaySettings, "format", "Replay %CCYY");

	for (int appearance : {0, 1, 2}) {
		QWidget root;
		root.resize(240, 60);
		PluginUi::StableButton button("Presets", &root);
		button.setObjectName("presets");
		button.setGeometry(10, 10, 200, 32);
		PluginUi::apply(&root, appearance);
		root.show();
		app.processEvents();
		const auto enabledFill = logicalPixel(button.grab().toImage(), 10, 4);
		button.setEnabled(false);
		app.processEvents();
		check(logicalPixel(button.grab().toImage(), 10, 4) == enabledFill,
		      "dock action background remains stable when preset editing disables it");
	}

	for (int appearance : {0, 1, 2}) {
		QWidget root;
		root.resize(320, 60);
		PluginUi::SwitchButton toggle("Test recording switch", &root);
		toggle.setGeometry(0, 0, 310, 42);
		PluginUi::apply(&root, appearance);
		root.show();
		app.processEvents();
		for (bool checked : {false, true}) {
			toggle.setChecked(checked);
			toggle.setAttribute(Qt::WA_UnderMouse, false);
			QEvent leave(QEvent::Leave);
			QApplication::sendEvent(&toggle, &leave);
			const auto track = logicalPixel(toggle.grab().toImage(), 28, toggle.height() / 2);
			toggle.setAttribute(Qt::WA_UnderMouse, true);
			QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), QPointF(5, 5));
			QApplication::sendEvent(&toggle, &enter);
			check(logicalPixel(toggle.grab().toImage(), 28, toggle.height() / 2) == track &&
				      toggle.isChecked() == checked,
			      "hover preserves the switch on/off indicator in both themes");
		}
	}

	{
		QTemporaryDir settingsFixture;
		const auto prefs = settingsFixture.filePath("display.ini");
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.setValue("dockCompact", true);
			saved.setValue("recordingBehavior", 2);
			saved.setValue("autoStop", false);
		}
		FolderDock dock(nullptr, prefs, {}, true);
		dock.show();
		app.processEvents();
		check(dock.property("rfdCompactDock").toBool(), "compact mode restores across OBS sessions");
		check(recordingChoice(dock) == "autoResumeRecording",
		      "explicit recording behavior wins over legacy toggles");

		for (bool save : {false, true}) {
			dock.findChild<QPushButton *>("editPresets")->click();
			auto *editor = dock.findChild<QDialog *>("presetEditor");
			auto *pages = editor->findChild<QTabWidget *>("settingsTabs");
			pages->setCurrentIndex(0);
			auto *toggle = editor->findChild<QPushButton *>("settingsAutoGame");
			check(!toggle->isChecked(), "cancel restores automatic switching");
			toggle->click();
			pages->setCurrentIndex(2);
			if (!save)
				editor->findChild<QPushButton *>("dockDisplayFull")->click();
			editor->findChild<QRadioButton *>("keepRecording")->click();
			pages->setCurrentIndex(0);
			check(toggle->isChecked() && !dock.findChild<QPushButton *>("autoGamePreset")->isChecked(),
			      "switching tabs keeps draft settings separate from the dock");
			if (save)
				editor->findChild<QPushButton *>("presetSaveChanges")->click();
			editor->findChild<QDialogButtonBox *>("presetActions")
				->button(QDialogButtonBox::Cancel)
				->click();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			check(dock.property("rfdCompactDock").toBool(),
			      "cancel preserves the previous dock appearance");
			check(dock.findChild<QPushButton *>("autoGamePreset")->isChecked() == save &&
				      QSettings(prefs, QSettings::IniFormat).value("recordingBehavior").toInt() ==
					      (save ? 0 : 2),
			      "save and cancel cover both settings tabs");
		}
		auto *preset = dock.findChild<QPushButton *>("presets");
		const auto checkSections = [&] {
			auto *folders = dock.findChild<QFrame *>("folderDivider");
			auto *footer = dock.findChild<QFrame *>("footerDivider");
			check(folders && !footer && folders->isVisible() &&
				      dock.findChild<QPushButton *>("openFolder")->geometry().bottom() < folders->y() &&
				      folders->y() < preset->y() &&
				      !dock.findChild<QPushButton *>("aboutUpdatesButton") &&
				      !dock.findChild<QAbstractButton *>("keepRecording"),
			      "dock ends at Recents without an About footer");
		};
		checkSections();
		auto *autoGame = dock.findChild<QPushButton *>("autoGamePreset");
		auto *edit = dock.findChild<QPushButton *>("editPresets");
		auto checkPresetRow = [&] {
			auto *recents = dock.findChild<QPushButton *>("recents");
			check(preset->width() == recents->width() && preset->geometry().bottom() < edit->y() &&
				      edit->y() == autoGame->y() && edit->geometry().right() < autoGame->x() &&
				      autoGame->geometry().bottom() < recents->y(),
			      "full-width selector above Settings and Auto, with Recents below");
		};
		checkPresetRow();
		check(qAbs(edit->width() - autoGame->width()) <= 1, "compact preset actions use equal widths");
		for (const auto &name :
		     {"chooseFolder", "openFolder", "presets", "editPresets", "recents", "autoGamePreset"}) {
			auto *button = dock.findChild<QPushButton *>(name);
			check(button->property("rfdCompact").toBool() && !button->accessibleName().isEmpty() &&
				      !button->toolTip().isEmpty(),
			      "all compact dock controls retain labels and explanations for accessibility");
		}
		for (int appearance : {0, 1, 2}) {
			PluginUi::apply(&dock, appearance);
			for (const auto &name :
			     {"chooseFolder", "openFolder", "presets", "editPresets", "recents", "autoGamePreset"}) {
				auto *button = dock.findChild<QPushButton *>(name);
				const bool enabled = button->isEnabled();
				button->setEnabled(true);
				button->clearFocus();
				button->setAttribute(Qt::WA_UnderMouse, false);
				QEvent leave(QEvent::Leave);
				QApplication::sendEvent(button, &leave);
				const auto normal = logicalPixel(button->grab().toImage(), 10, 4);
				const auto bounds = button->geometry();
				button->setAttribute(Qt::WA_UnderMouse, true);
				QEnterEvent enter(QPointF(5, 5), QPointF(5, 5),
						  QPointF(button->mapToGlobal(QPoint(5, 5))));
				QApplication::sendEvent(button, &enter);
				check(logicalPixel(button->grab().toImage(), 10, 4) != normal &&
					      button->geometry() == bounds,
				      "Compact hover is visible without moving controls in Follow OBS, dark and light");
				button->setAttribute(Qt::WA_UnderMouse, false);
				QApplication::sendEvent(button, &leave);
				button->setEnabled(enabled);
			}
		}
		PluginUi::apply(&dock, 0);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(2);
		auto *full = editor->findChild<QPushButton *>("dockDisplayFull");
		check(full && full->isVisible(), "Full display choice is available on General");
		full->click();
		check(dock.property("rfdCompactDock").toBool(), "display changes remain drafts before saving");
		editor->findChild<QPushButton *>("presetSaveChanges")->click();
		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		for (int i = 0; i < 4; ++i)
			app.processEvents();
		check(!dock.property("rfdCompactDock").toBool() &&
			      !QSettings(prefs, QSettings::IniFormat).value("dockCompact", true).toBool(),
		      "General saves and applies Full mode");
		dock.resize(dock.minimumWidth(), 600);
		app.processEvents();
		checkSections();
		checkPresetRow();
		check(edit->width() >= edit->sizeHint().width(), "Settings fits at minimum dock width");
		auto *choose = dock.findChild<QPushButton *>("chooseFolder");
		auto *open = dock.findChild<QPushButton *>("openFolder");
		check((open->y() > choose->y()) ==
			      (dock.width() - 12 < choose->sizeHint().width() + open->sizeHint().width() + 4),
		      "Full dock stacks folder actions when their full labels need more room");
		dock.resize(800, 600);
		app.processEvents();
		check(open->y() == choose->y(), "wide dock restores side-by-side folder actions");
		const int fullWidth = dock.minimumWidth();
		dock.setFont(QFont("Segoe UI", 15));
		for (int i = 0; i < 4; ++i)
			app.processEvents();
		check(dock.minimumWidth() > fullWidth, "minimum width adapts to larger fonts without wrapping");
		edit->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		auto *tabs = editor->findChild<QTabWidget *>("settingsTabs");
		tabs->setCurrentIndex(2);
		app.processEvents();
		for (const auto &name : {"keepRecording", "automaticFolderChange", "autoResumeRecording"}) {
			auto *button = editor->findChild<QRadioButton *>(name);
			auto *summary = editor->findChild<QLabel *>(QString(name) + "Summary");
			check(summary && summary->isVisible() && summary->wordWrap() &&
				      summary->text() == button->accessibleDescription() &&
				      summary->y() > button->geometry().bottom() &&
				      summary->height() >= summary->heightForWidth(summary->width()),
			      "each switching option has its own readable summary below the radio button");
			check(button->isVisible() && button->width() >= button->sizeHint().width() &&
				      button->height() >= button->sizeHint().height(),
			      "recording labels and descriptions fit at larger fonts");
		}
		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	check(filenameLabel("Battlefield 6") == "Battlefield 6", "friendly filename label preserved");
	check(filenameLabel("  bad/name:%CCYY?.  ") == "bad_name__CCYY_", "unsafe separators and OBS tokens removed");
	check(filenameLabel("...").isEmpty(), "empty filename label rejected");
	check(filenameNamingModeFromLegacy(false, false) == FilenameNamingMode::Off,
	      "disabled legacy modes migrate to Off");
	check(filenameNamingModeFromLegacy(true, false) == FilenameNamingMode::Presets,
	      "legacy preset naming migrates to Presets");
	check(filenameNamingModeFromLegacy(false, true) == FilenameNamingMode::UnmatchedGame &&
		      filenameNamingModeFromLegacy(true, true) == FilenameNamingMode::UnmatchedGame,
	      "either legacy automatic combination migrates to Global");
	check(filenameNamingModeFromValue(99) == FilenameNamingMode::Off, "invalid persisted modes fail closed");
	check(presetRecordingLabel("BF6", "Battlefield 6") == "Battlefield 6",
	      "custom preset label overrides display name");
	check(presetRecordingLabel("BF6", "") == "BF6", "empty custom label uses preset name");
	check(presetRecordingLabel("bad/name", "") == "bad_name", "preset display name is sanitized for filenames");

	{
		QJsonObject asset{
			{"name", "recording-folder-dock-9.0.0-windows-x64.zip"},
			{"browser_download_url",
			 "https://github.com/technicallyalex/recording-folder-dock/releases/download/v9.0.0/recording-folder-dock-9.0.0-windows-x64.zip"},
			{"digest", "sha256:" + QString(64, 'a')}};
		const auto now = QDateTime::currentDateTimeUtc();
		check(updateCheckDue({}, now), "first automatic update check is due without a saved timestamp");
		check(!updateCheckDue(now.addSecs(-60), now), "recent checks are throttled");
		check(updateCheckDue(now.addSecs(-86400), now), "daily automatic check becomes due");
		check(updateCheckDue(now.addSecs(3600), now), "clock changes cannot suppress checks indefinitely");
		QJsonObject release{{"tag_name", "v9.0.0"}, {"assets", QJsonArray{asset}}, {"body", "Release notes"}};
		check(parseUpdateRelease(release, "1.6.0", "windows-x64.zip").newer, "newer stable release detected");
		check(parseUpdateRelease(release, "9.0.0-rc.1", "windows-x64.zip").newer,
		      "stable release replaces a candidate of the same version");
		check(!parseUpdateRelease(release, "10.0.0", "windows-x64.zip").newer,
		      "development builds are never downgraded");
		check(!parseUpdateRelease(release, "1.6.0", "windows-x64.zip").url.isEmpty(),
		      "verified matching package accepted");
		check(parseUpdateRelease(release, "1.6.0", "linux-x86_64.tar.gz").url.isEmpty(),
		      "wrong platform package rejected");
		asset.remove("digest");
		release["assets"] = QJsonArray{asset};
		check(parseUpdateRelease(release, "1.6.0", "windows-x64.zip").url.isEmpty(),
		      "missing digest disables installation");
		asset["digest"] = "sha256:" + QString(64, 'a');
		asset["browser_download_url"] = "https://example.com/package.zip";
		release["assets"] = QJsonArray{asset};
		check(parseUpdateRelease(release, "1.6.0", "windows-x64.zip").url.isEmpty(),
		      "external download host rejected");
#ifdef Q_OS_WIN
		asset["browser_download_url"] =
			"https://github.com/technicallyalex/recording-folder-dock/releases/download/v9.0.0/recording-folder-dock-9.0.0-windows-x64.zip";
		release["assets"] = QJsonArray{asset};
		AboutUpdates about(nullptr, {}, [] { return true; });
		about.preview(release);
		check(about.findChild<QPushButton *>("installUpdate")->isEnabled(),
		      "verified release offers installation");
		auto *reopen = about.findChild<QCheckBox *>("reopenAfterUpdate");
		auto *install = about.findChild<QPushButton *>("installUpdate");
		reopen->setChecked(false);
		check(install->text() == "Close OBS and update", "update does not promise a restart when disabled");
		reopen->setChecked(true);
		check(install->text() == "Update and restart OBS", "update reflects restart preference");
		about.hasPendingEdits = [] {
			return true;
		};
		install->click();
		check(about.findChild<QLabel *>("updateDetail")->text().contains("Save or discard"),
		      "an update cannot restart OBS with unsaved settings");
		about.hasPendingEdits = {};
		install->click();
		check(about.findChild<QLabel *>("updateStatus")->text().contains("available"),
		      "busy OBS never starts an update download");
#endif

		release["prerelease"] = true;
		check(parseUpdateRelease(release, "1.6.0", "windows-x64.zip").version.isEmpty(), "prerelease excluded");
		release["prerelease"] = false;
		release["tag_name"] = "v1.6.0-rc1";
		check(parseUpdateRelease(release, "1.6.0", "windows-x64.zip").version.isEmpty(),
		      "malformed stable version rejected");
	}

	QTemporaryDir temp;
	check(temp.isValid(), "temporary directory");
	const QString ini = temp.filePath("profile.ini");
	check(config_open(&profile, ini.toUtf8().constData(), CONFIG_OPEN_ALWAYS) == CONFIG_SUCCESS, "open profile");
	const QString folder = temp.filePath(QString::fromUtf8("Recordings with spaces â€” æ—¥æœ¬èªž"));
	check(QDir().mkpath(folder), "create Unicode folder");
	const QString expected = QDir::toNativeSeparators(folder);
	QString error;
	{
		replay = true;
		FolderDock dock(nullptr, temp.filePath("obs-only-replay-efficiency.ini"), {}, true);
		const auto requests = replayOutputRequests;
		for (int sample = 0; sample < 20; ++sample)
			dock.refresh();
		check(replayOutputRequests - requests == 20,
		      "OBS-only replay performs 20 compatibility checks without extra naming lookups");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
	}
	{
		FolderDock dock(nullptr, {}, {}, true);
		config_set_string(profile, "AdvOut", "RecFilePath", "unchanged advanced");
		check(dock.applyFolder(folder, error), "simple path saved");
		check(get("SimpleOutput", "FilePath") == expected, "Unicode path preserved");
		check(get("AdvOut", "RecFilePath") == "unchanged advanced", "inactive mode unchanged");
		check(dock.findChild<QLineEdit *>("recordingFolderPath")->text() == expected,
		      "dock displays saved path");
		auto *access = dock.findChild<QLabel *>("folderAccess");
		check(access && access->property("available").toBool(), "available folder shows checkmark");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.filePath("offline").toUtf8().constData());
		dock.refresh();
		check(!access->property("available").toBool() && !access->property("checking").toBool(),
		      "missing folder shows cross");
		check(QDir().mkpath(temp.filePath("offline")), "restore folder");
		dock.refresh();
		check(access->property("available").toBool(), "availability recovers without changing path");
		config_set_string(profile, "SimpleOutput", "FilePath", expected.toUtf8().constData());
		dock.refresh();
		config_t *saved = nullptr;
		check(config_open(&saved, ini.toUtf8().constData(), CONFIG_OPEN_EXISTING) == CONFIG_SUCCESS,
		      "reopen profile");
		check(QString::fromUtf8(config_get_string(saved, "SimpleOutput", "FilePath")) == expected,
		      "persisted on disk");
		config_close(saved);
		check(QDir(folder).entryList(QDir::Files | QDir::Hidden).isEmpty(), "write probe removed");
		check(!dock.applyFolder("", error) && !error.isEmpty(), "empty path rejected");
		check(!dock.applyFolder("relative", error), "relative path rejected");
		check(!dock.applyFolder(temp.filePath("missing"), error), "missing folder rejected");
		check(!dock.applyFolder(ini, error), "file path rejected");
		check(get("SimpleOutput", "FilePath") == expected, "invalid path leaves settings intact");
		recording = true;
		check(!dock.applyFolder(temp.path(), error), "active recording blocks change");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(!dock.applyFolder(temp.path(), error), "starting recording blocks change");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPING);
		check(!dock.applyFolder(temp.path(), error), "stopping recording blocks change");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		replay = true;
		check(dock.applyFolder(temp.path(), error), "active replay permits live folder change");
		auto *liveSettings = obs_output_get_settings(replayOutput);
		check(QString::fromUtf8(obs_data_get_string(liveSettings, "directory")) ==
			      QDir::toNativeSeparators(temp.path()),
		      "live replay destination updated");
		check(QString::fromUtf8(obs_data_get_string(liveSettings, "format")) == "Replay %CCYY",
		      "directory patch preserves filename settings");
		obs_data_release(liveSettings);
		const int preservedStops = stopReplayCalls, preservedStarts = startReplayCalls;
		check(!dock.applyFolder(temp.filePath("missing-live"), error), "invalid live destination rejected");
		check(QString::fromUtf8(obs_data_get_string(replaySettings, "directory")) ==
			      QDir::toNativeSeparators(temp.path()),
		      "failed selection preserves live replay directory");
		replayOutputId = "other_output";
		check(!dock.applyFolder(folder, error), "unsupported active output rejects live switching");
		replayOutputId = "replay_buffer";
		check(stopReplayCalls == preservedStops && startReplayCalls == preservedStarts,
		      "live switching and failures never stop or start replay");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING);
		check(!dock.applyFolder(folder, error), "STARTING blocks switching even if active flag is true");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		replayOutputAvailable = false;
		check(!dock.applyFolder(folder, error), "missing active replay output rejects change");
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(temp.path()),
		      "unsupported output leaves profile intact");
		replayOutputAvailable = true;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPING);
		check(!dock.applyFolder(folder, error), "stopping replay blocks change");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING);
		check(!dock.applyFolder(temp.path(), error), "starting replay blocks change");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		config_set_string(profile, "Output", "Mode", "Advanced");
		replay = true;
		check(dock.applyFolder(folder, error), "advanced standard saved with live replay");
		check(QString::fromUtf8(obs_data_get_string(replaySettings, "directory")) == expected,
		      "advanced live replay directory matches profile");
		replay = false;
		check(get("AdvOut", "RecFilePath") == expected, "advanced standard key");
		config_set_string(profile, "AdvOut", "RecType", "FFmpeg");
		config_set_bool(profile, "AdvOut", "FFOutputToFile", false);
		config_set_string(profile, "AdvOut", "FFURL", "rtmp://example.invalid/test");
		check(!dock.applyFolder(folder, error), "FFmpeg URL mode rejected");
		check(get("AdvOut", "FFURL") == "rtmp://example.invalid/test", "FFmpeg URL untouched");
		config_set_bool(profile, "AdvOut", "FFOutputToFile", true);
		check(dock.applyFolder(folder, error), "FFmpeg file mode saved");
		check(get("AdvOut", "FFFilePath") == expected, "FFmpeg file key");
		config_set_string(profile, "Output", "Mode", "Simple");
		auto *choose = dock.findChild<QPushButton *>("chooseFolder");
		check(recordingChoice(dock) == "keepRecording", "defaults to Keep recording");
		recording = replay = true;
		dock.refresh();
		check(choose->isEnabled(), "Keep recording allows a deferred folder selection while active");
		recordingChoice(dock, "automaticFolderChange");
		check(choose->isEnabled(), "automatic mode permits choosing while active");
		choose->click();
		check(stopRecordingCalls == 1 && stopReplayCalls == 0, "only recording asked to stop");
		check(!choose->isEnabled() && !dock.findChild<QPushButton *>("editPresets")->isEnabled(),
		      "operation cannot be duplicated or toggled halfway");
		QApplication::processEvents();
		check(!dock.findChild<QFileDialog *>(), "picker waits for stops");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		QApplication::processEvents();
		check(dock.findChild<QFileDialog *>(), "recording stop opens picker while replay keeps running");
		auto *picker = dock.findChild<QFileDialog *>();
		check(picker != nullptr, "picker opens with replay still active");
		picker->findChild<QLineEdit *>("fileNameEdit")->setText(temp.path());
		check(picker->selectedFiles().value(0) == temp.path(), "picker contains chosen directory");
		QMetaObject::invokeMethod(picker, "done", Qt::DirectConnection, Q_ARG(int, QDialog::Accepted));
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(temp.path()),
		      "picker saves selected path");
		check(startReplayCalls == 0 && stopReplayCalls == 0 && replay,
		      "successful selection keeps replay uninterrupted");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.refresh();
		choose->click();
		QApplication::processEvents();
		picker = dock.findChild<QFileDialog *>();
		check(picker != nullptr, "idle automatic mode opens picker without stop requests");
		check(stopRecordingCalls == 1 && stopReplayCalls == 0, "idle outputs are not stopped");
		picker->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QApplication::processEvents();
		check(startReplayCalls == 0, "cancel leaves inactive replay off even with auto-stop enabled");
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(temp.path()),
		      "cancel preserves recording folder");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		dock.refresh();
		replay = true;
		choose->click();
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGING);
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGED);
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		QApplication::processEvents();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(!dock.findChild<QFileDialog *>(), "profile change cancels pending picker");
		check(startReplayCalls == 0, "profile change does not start replay");
		recordingChoice(dock, "keepRecording");
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGING);
		check(!dock.applyFolder(temp.path(), error), "profile transition blocks changes");
		config_close(profile);
		check(config_open(&profile, temp.filePath("second.ini").toUtf8().constData(), CONFIG_OPEN_ALWAYS) ==
			      CONFIG_SUCCESS,
		      "second profile");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGED);
		check(dock.findChild<QLineEdit *>("recordingFolderPath")->text() ==
			      QDir::toNativeSeparators(temp.path()),
		      "switch profile refreshes dock");
		config_close(profile);
		profile = nullptr;
		check(!dock.applyFolder(folder, error), "missing profile rejected");
		// Remove our temporary profile's empty parent to make saving fail deterministically.
		const QString removedParent = temp.filePath("removed-parent");
		const QString unsavableIni = QDir(removedParent).filePath("profile.ini");
		check(QDir().mkpath(removedParent), "create temporary profile parent");
		profile = config_create(unsavableIni.toUtf8().constData());
		check(profile != nullptr, "create profile for save failure");
		check(QFile::remove(unsavableIni) && QDir().rmdir(removedParent), "remove temporary profile parent");
		config_set_string(profile, "SimpleOutput", "FilePath", "original");
		replay = true;
		obs_data_set_string(replaySettings, "directory", "unchanged-on-save-failure");
		check(!dock.applyFolder(folder, error), "save failure reported");
		check(get("SimpleOutput", "FilePath") == "original", "save failure restores previous value");
		check(QString::fromUtf8(obs_data_get_string(replaySettings, "directory")) ==
			      "unchanged-on-save-failure",
		      "profile save failure leaves live replay unchanged");
		config_set_default_string(profile, "SimpleOutput", "FilePath", "default");
		config_remove_value(profile, "SimpleOutput", "FilePath");
		check(!dock.applyFolder(folder, error), "default save failure reported");
		check(!config_has_user_value(profile, "SimpleOutput", "FilePath"),
		      "rollback preserves default inheritance");
		check(get("SimpleOutput", "FilePath") == "default", "rollback restores default path");
		replay = false;
		event(OBS_FRONTEND_EVENT_EXIT);
		check(!dock.applyFolder(folder, error), "shutdown blocks writes");
	}
	check(callback == nullptr, "callback removed on destruction");
	config_close(profile);
	check(config_open(&profile, temp.filePath("preferences-profile.ini").toUtf8().constData(),
			  CONFIG_OPEN_ALWAYS) == CONFIG_SUCCESS,
	      "open preference test profile");
	const QString preferences = temp.filePath("dock-settings.ini");
	{
		FolderDock dock(nullptr, preferences, {}, true);
		recordingChoice(dock, "automaticFolderChange");
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		check(editor != nullptr, "preset editor opens");
		editor->findChild<QPushButton *>("addPreset")->click();
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		table->item(0, 0)->setText("Game capture");
		editor->findChild<QPushButton *>("browsePreset")->click();
		auto *browser = editor->findChild<QFileDialog *>("presetFolderPicker");
		check(browser != nullptr, "preset browse opens folder picker");
		check(!browser->testOption(QFileDialog::DontUseNativeDialog), "preset browse permits native dialog");
		browser->findChild<QLineEdit *>("fileNameEdit")->setText(folder);
		QMetaObject::invokeMethod(browser, "done", Qt::DirectConnection, Q_ARG(int, QDialog::Accepted));
		check(table->item(0, 1)->text() == QDir::toNativeSeparators(folder), "browse fills preset path");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		editor->findChild<QPushButton *>("addPreset")->click();
		table->item(1, 0)->setText("New folder");
		table->item(1, 1)->setText(ini);
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		check(editor->isVisible(), "file collision keeps editor open");
		const QString newPresetPath = temp.filePath("new-parent/new-recordings");
		table->item(1, 1)->setText(newPresetPath);
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		check(QFileInfo(newPresetPath).isDir(), "saving preset creates missing parents and folder");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(QSettings(preferences, QSettings::IniFormat).value("presets/1/name").toString() == "Game capture",
		      "named preset saved");
		check(dock.applyFolder(folder, error), "history records valid folder");
		check(dock.applyFolder(folder, error), "reusing folder succeeds");
		check(QSettings(preferences, QSettings::IniFormat).value("recentPaths").toStringList().size() == 1,
		      "history deduplicates paths");
		check(!dock.applyFolder(temp.filePath("absent"), error), "invalid history path rejected");
		check(QSettings(preferences, QSettings::IniFormat).value("recentPaths").toStringList().size() == 1,
		      "failed selection excluded from history");
	}
	{
		const int startsBefore = startReplayCalls;
		FolderDock dock(nullptr, preferences, {}, true);
		check(recordingChoice(dock) == "automaticFolderChange", "automatic toggle survives restart");
		check(startReplayCalls == startsBefore, "loading enabled toggle does not start replay");
		check(QSettings(preferences, QSettings::IniFormat).value("presets/1/name").toString() == "Game capture",
		      "presets survive restart");
		check(QSettings(preferences, QSettings::IniFormat).value("recentPaths").toStringList().value(0) ==
			      folder,
		      "history survives restart");
		recording = replay = true;
		dock.refresh();
		auto *presets = dock.findChild<QPushButton *>("presets")->menu();
		QMetaObject::invokeMethod(presets, "aboutToShow");
		check(presets->actions().first()->text() == "Game capture", "preset menu shows saved name");
		check(QDir().rmdir(folder), "delete saved preset folder");
		presets->actions().first()->trigger();
		check(QFileInfo(folder).isDir(), "selecting preset recreates deleted folder");
		QApplication::processEvents();
		check(startReplayCalls == startsBefore, "preset waits for output stops");
		recording = replay = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		QApplication::processEvents();
		check(startReplayCalls == startsBefore, "preset does not start inactive replay");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		check(!dock.findChild<QFileDialog *>(), "preset bypasses picker");
		check(QDir().rmdir(folder), "delete current preset between recordings");
		QEventLoop recoveryWait;
		QTimer recoveryPoll;
		QObject::connect(&recoveryPoll, &QTimer::timeout, &recoveryWait, [&] {
			if (QFileInfo(folder).isDir())
				recoveryWait.quit();
		});
		recoveryPoll.start(10);
		QTimer::singleShot(2000, &recoveryWait, &QEventLoop::quit);
		recoveryWait.exec();
		recoveryPoll.stop();
		check(QFileInfo(folder).isDir(), "watcher restores active preset without selecting it");
		check(startReplayCalls == startsBefore, "folder recovery does not start outputs");
		check(QDir().rmdir(folder), "delete active preset during replay use");
		replay = true;
		dock.refresh();
		check(QFileInfo(folder).isDir(), "periodic recovery works while replay buffer is active");
		replay = false;
		const QString ordinaryFolder = temp.filePath("not-a-preset");
		config_set_string(profile, "SimpleOutput", "FilePath", ordinaryFolder.toUtf8().constData());
		dock.refresh();
		check(!QFileInfo(ordinaryFolder).exists(), "automatic recovery only creates configured presets");
		config_set_string(profile, "SimpleOutput", "FilePath", folder.toUtf8().constData());
		dock.refresh();
		recordingChoice(dock, "keepRecording");
		check(QDir().rmdir(folder), "remove preset folder for collision test");
		QFile collision(folder);
		check(collision.open(QIODevice::WriteOnly), "create file blocking preset directory");
		collision.close();
		const QString previousFolder = get("SimpleOutput", "FilePath");
		const int startsBeforeFailure = startReplayCalls;
		presets->actions().first()->trigger();
		check(get("SimpleOutput", "FilePath") == previousFolder && startReplayCalls == startsBeforeFailure,
		      "failed recreation leaves recording settings and outputs unchanged");
		check(QFile::remove(folder), "remove collision fixture");
		for (int i = 0; i < 12; ++i) {
			const QString path = temp.filePath(QString("history-%1").arg(i));
			check(QDir().mkpath(path) && dock.applyFolder(path, error), "history folder applied");
		}
		check(QSettings(preferences, QSettings::IniFormat).value("recentPaths").toStringList().size() == 10,
		      "history is limited to ten entries");
		auto *recent = dock.findChild<QPushButton *>("recents")->menu();
		QMetaObject::invokeMethod(recent, "aboutToShow");
		check(recent->actions().size() == 12, "flyout contains ten folders, separator and clear action");
		const auto chosen = recent->actions()[3]->data().toString();
		recent->actions()[3]->trigger();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(chosen), "recent path can be reused");
		QMetaObject::invokeMethod(recent, "aboutToShow");
		check(recent->actions().first()->data().toString() == chosen, "reused path moves to top");
		check(recent->actions().last()->text() == "Clear recents", "clear action is at bottom");
		recent->actions().last()->trigger();
	}
	{
		FolderDock dock(nullptr, preferences, {}, true);
		check(recordingChoice(dock) != "automaticFolderChange", "disabled toggle survives restart");
		check(QSettings(preferences, QSettings::IniFormat).value("recentPaths").toStringList().value(0).isEmpty(),
		      "history clearing persists");
	}
	{
		FolderDock dock(nullptr, preferences, {}, true);
		auto *presets = dock.findChild<QPushButton *>("presets")->menu();
		QMetaObject::invokeMethod(presets, "aboutToShow");
		const int starts = startReplayCalls, stops = stopReplayCalls;
		for (bool autoStop : {false, true}) {
			recordingChoice(dock, autoStop ? "automaticFolderChange" : "keepRecording");
			for (bool active : {false, true}) {
				replay = active;
				event(active ? OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED
					     : OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
				presets->actions().first()->trigger();
				QApplication::processEvents();
				check(startReplayCalls == starts && stopReplayCalls == stops && replay == active,
				      "preset preserves replay on/off state with either recording toggle setting");
				check(dock.findChild<QPushButton *>("presets")->isEnabled(),
				      "no replay startup wait locks the dock");
			}
		}
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
	}
	{
		FolderDock dock(nullptr, preferences, {}, true);
		auto *choose = dock.findChild<QPushButton *>("chooseFolder");
		recordingChoice(dock, "automaticFolderChange");
		const QString original = get("SimpleOutput", "FilePath");
		obs_data_set_string(replaySettings, "directory", original.toUtf8().constData());
		const int before = startReplayCalls;
		const int recordStops = stopRecordingCalls;
		replay = true;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		const int replayStops = stopReplayCalls;
		choose->click();
		QApplication::processEvents();
		auto *picker = dock.findChild<QFileDialog *>();
		check(picker != nullptr, "cancel test opens picker with live replay");
		picker->close();
		QApplication::processEvents();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(startReplayCalls == before && stopReplayCalls == replayStops && replay,
		      "closing folder dialog keeps active replay uninterrupted");
		replay = false;
		check(get("SimpleOutput", "FilePath") == original, "closing dialog preserves original destination");
		check(QString::fromUtf8(obs_data_get_string(replaySettings, "directory")) == original,
		      "cancel leaves live replay destination unchanged");
		check(stopRecordingCalls == recordStops, "cancel recovery does not affect recording");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		recordingChoice(dock, "keepRecording");
		choose->click();
		picker = dock.findChild<QFileDialog *>();
		check(picker != nullptr, "manual cancel opens picker");
		picker->reject();
		QApplication::processEvents();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(startReplayCalls == before, "manual-mode cancel does not start replay");
		recordingChoice(dock, "automaticFolderChange");
		choose->click();
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGING);
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGED);
		QApplication::processEvents();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(startReplayCalls == before, "profile-triggered dialog rejection does not resume replay");
	}
	{
		FolderDock dock(nullptr, preferences, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		const QString original = table->item(0, 0)->text();
		table->item(0, 0)->setText("Unsaved edit");
		const QString backup = preferences + ".backup";
		check(QFile::rename(preferences, backup) && QDir().mkdir(preferences), "block settings destination");
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		check(editor->isVisible(), "failed preferences save keeps editor open");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		auto *menu = dock.findChild<QPushButton *>("presets")->menu();
		QMetaObject::invokeMethod(menu, "aboutToShow");
		check(menu->actions().first()->text() == original, "failed save does not change live presets");
		check(QDir().rmdir(preferences) && QFile::rename(backup, preferences), "restore settings destination");
		recordingChoice(dock, recordingChoice(dock) == "automaticFolderChange" ? "keepRecording"
										       : "automaticFolderChange");
		check(QSettings(preferences, QSettings::IniFormat).value("presets/1/name").toString() == original,
		      "later save does not leak canceled preset edits");
	}
	{
		const QString guarded = temp.filePath("guarded/preset");
		const auto volume = folderVolume(temp.path());
		check(volume.known(), "resolve temporary folder backing volume");
		auto wrongVolume = volume;
		wrongVolume.device += "-different-volume";
		const auto blocked = checkFolder(guarded, true, wrongVolume);
		check(!blocked.error.isEmpty() && !QFileInfo(guarded).exists(),
		      "volume mismatch never creates fallback directories");
		const auto unbound = checkFolder(guarded, true, {});
		check(!unbound.error.isEmpty() && !QFileInfo(guarded).exists(),
		      "unbound missing legacy preset is not recreated blindly");
		const auto recovered = checkFolder(guarded, true, volume);
		check(recovered.recovered && QFileInfo(guarded).isDir(), "matching backing volume allows recovery");
		const QString canceledPath = temp.filePath("canceled/preset");
		const auto cancel = std::make_shared<std::atomic_bool>(true);
		check(checkFolder(canceledPath, true, volume, cancel).canceled && !QFileInfo(canceledPath).exists(),
		      "obsolete background check does not create directories");
	}
	{
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		FolderDock dock;
		QEventLoop loop;
		QTimer poll;
		QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
			if (dock.findChild<QLabel *>("folderAccess")->property("available").toBool())
				loop.quit();
		});
		poll.start(10);
		QTimer::singleShot(3000, &loop, &QEventLoop::quit);
		loop.exec();
		check(dock.findChild<QLabel *>("folderAccess")->property("available").toBool(),
		      "background health check updates dock asynchronously");
	}
	{
		// Exercise actual dock callbacks with a delayed child rather than synchronousChecks.
		qputenv("RFD_DOCK_PROBE_DELAY", "1");
		const auto wait = [] {
			QEventLoop loop;
			QTimer::singleShot(900, &loop, &QEventLoop::quit);
			loop.exec();
		};
		const QString settingsPath = temp.filePath("async-handoff.ini");
		const QString validTarget = temp.filePath("async-valid");
		check(QDir().mkpath(validTarget), "create delayed valid destination");
		const auto preset = [&](const QString &path) {
			QSettings settings(settingsPath, QSettings::IniFormat);
			settings.clear();
			settings.setValue("autoStop", true);
			settings.beginWriteArray("presets", 1);
			settings.setArrayIndex(0);
			settings.setValue("name", "Delayed destination");
			settings.setValue("path", path);
			settings.endArray();
			settings.sync();
		};
		const auto choose = [](FolderDock &dock) {
			auto *menu = dock.findChild<QPushButton *>("presets")->menu();
			QMetaObject::invokeMethod(menu, "aboutToShow");
			menu->actions().first()->trigger();
		};
		preset(ini);
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		recording = true;
		int before = stopRecordingCalls;
		{
			FolderDock dock(nullptr, settingsPath, {}, false, {}, QCoreApplication::applicationFilePath());
			choose(dock);
			check(stopRecordingCalls == before, "preflight never stops recording before result");
			wait();
			check(stopRecordingCalls == before, "failed asynchronous preflight preserves recording");
			check(get("SimpleOutput", "FilePath") == temp.path(), "failed preflight preserves destination");
		}
		preset(validTarget);
		{
			FolderDock dock(nullptr, settingsPath, {}, false, {}, QCoreApplication::applicationFilePath());
			auto *manage = dock.findChild<QPushButton *>("editPresets");
			manage->click();
			QPointer<QDialog> editor = dock.findChild<QDialog *>("presetEditor");
			editor->close();
			check(manage->isEnabled(), "title-bar close immediately releases preset controls");
			manage->click();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			check(!editor, "native close disposes the preset manager");
			auto *reopened = dock.findChild<QDialog *>("presetEditor");
			check(reopened && reopened->isVisible() && !manage->isEnabled(),
			      "old dialog deletion leaves a newly opened manager in control");
			reopened->reject();
			check(manage->isEnabled(), "closing the replacement editor unlocks the dock");
		}
		{
			recording = false;
			FolderDock dock(nullptr, settingsPath, {}, false, {}, QCoreApplication::applicationFilePath());
			auto *manage = dock.findChild<QPushButton *>("editPresets");
			manage->click();
			auto *editor = dock.findChild<QDialog *>("presetEditor");
			choose(dock);
			editor->reject();
			// Wait for the independent probe, including helper startup on slow hosts.
			QEventLoop loop;
			QTimer poll;
			QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
				if (normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(validTarget))
					loop.quit();
			});
			poll.start(10);
			QTimer::singleShot(4000, &loop, &QEventLoop::quit);
			loop.exec();
			check(manage->isEnabled() && dock.findChild<QPushButton *>("chooseFolder")->isEnabled(),
			      "closing the manager cannot strand an independent folder check");
			check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(validTarget),
			      "independent folder check completes after manager closes");
			config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
			recording = true;
		}
		{
			FolderDock dock(nullptr, settingsPath, {}, false, {}, QCoreApplication::applicationFilePath());
			choose(dock);
			event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
			wait();
			check(stopRecordingCalls == before, "manual recording start discards pending preflight");
		}
		{
			FolderDock dock(nullptr, settingsPath, {}, false, {}, QCoreApplication::applicationFilePath());
			choose(dock);
			config_set_string(profile, "SimpleOutput", "FilePath", folder.toUtf8().constData());
			dock.refresh();
			wait();
			check(stopRecordingCalls == before, "external destination change discards pending preflight");
		}
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		recording = false;
		{
			FolderDock dock(nullptr, settingsPath, {}, false, {}, QCoreApplication::applicationFilePath());
			dock.findChild<QPushButton *>("editPresets")->click();
			auto *editor = dock.findChild<QDialog *>("presetEditor");
			auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
			inspector->item(0, 0)->setText("Canceled draft");
			editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
			check(!inspector->isEnabled(), "editor draft locks during asynchronous validation");
			closePresetEditor(editor);
			wait();
			check(QSettings(settingsPath, QSettings::IniFormat).value("presets/1/name").toString() ==
				      "Delayed destination",
			      "canceling asynchronous editor validation never commits draft");
		}
		qunsetenv("RFD_DOCK_PROBE_DELAY");
	}
	{
		const QString path = temp.filePath("async-rebind");
		check(QDir().mkpath(path), "create async rebind destination");
		const QString settingsPath = temp.filePath("async-rebind.ini");
		{
			QSettings settings(settingsPath, QSettings::IniFormat);
			settings.beginWriteArray("presets", 1);
			settings.setArrayIndex(0);
			settings.setValue("name", "Async rebind");
			settings.setValue("path", path);
			settings.setValue("device", QByteArray("wrong-drive").toBase64());
			settings.setValue("volumeRoot", folderVolume(path).root);
			settings.endArray();
			settings.sync();
		}
		config_set_string(profile, "SimpleOutput", "FilePath", path.toUtf8().constData());
		FolderDock dock(nullptr, settingsPath);
		dock.findChild<QPushButton *>("chooseFolder")->click();
		auto *picker = dock.findChild<QFileDialog *>();
		check(picker != nullptr, "manual rebind opens picker");
		picker->selectFile(path);
		QMetaObject::invokeMethod(picker, "accept");
		QEventLoop loop;
		QTimer poll;
		QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
			if (dock.findChild<QLabel *>("folderAccess")->property("available").toBool())
				loop.quit();
		});
		poll.start(10);
		QTimer::singleShot(4000, &loop, &QEventLoop::quit);
		loop.exec();
		check(dock.findChild<QLabel *>("folderAccess")->property("available").toBool(),
		      "old background result cannot override updated preset drive binding");
		check(!dock.toolTip().contains("original drive is unavailable"), "obsolete drive warning is discarded");
	}
	{
		FolderDock dock(nullptr, {}, {}, true);
		check(dock.findChild<QWidget *>("dockNotice")->isHidden(), "normal dock has no status panel");
		check(!dock.findChild<QPushButton *>("chooseFolder")->accessibleName().isEmpty(),
		      "choose folder keeps an explicit accessible action name");
		check(dock.findChild<QPushButton *>("editPresets")->text() == "Settings",
		      "preset management has a descriptive label");
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		editor->findChild<QPushButton *>("addPreset")->click();
		table->setItem(0, 0, new QStandardItem("Tutorials"));
		table->setItem(0, 1, new QStandardItem("relative/path"));
		check(!editor->findChild<QPushButton *>("usePreset"), "preset activation stays in the dock");
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		check(table->currentRow() == 0 && table->currentField() == 1,
		      "validation selects the invalid path cell");
		auto *errorLabel = editor->findChild<QLabel *>("presetError");
		check(errorLabel->text().contains("Tutorials needs a full folder path"),
		      "validation identifies the preset and correction");
		table->item(0, 1)->setText(temp.path());
		check(errorLabel->text().isEmpty(), "editing clears obsolete validation feedback");
		closePresetEditor(editor);
	}
	{
		FolderDock dock(nullptr, {}, {}, false);
		check(dock.findChild<QLabel *>("folderAccess")->property("checking").toBool(),
		      "new asynchronous check starts in a neutral pending state");
	}
	{
		const auto observed = runningGames();
		check(!observed.supported || gameDetectionSupported(),
		      "process collector requires an available backend; denied host permissions fail safely");
		if (observed.supported)
			check(!observed.processes.isEmpty(), "native process collector can enumerate executables");
		const QList<QPair<QString, QString>> presets{{"A", "pathA"}, {"B", "pathB"}};
		const QHash<QString, QString> games{{"A", "GameA.exe"}, {"B", "GameB.exe"}};
		check(matchGamePreset({{{"Other.exe", true}}, true}, presets, games).preset == -1,
		      "unlinked applications do not select presets");
		check(matchGamePreset({{{"GameA.exe", false}}, true}, presets, games).preset == 0,
		      "one linked running game is selected");
		check(matchGamePreset({{{"GameA.exe", false}, {"GameB.exe", false}}, true}, presets, games).preset ==
			      -1,
		      "ambiguous games never select an arbitrary preset");
		check(matchGamePreset({{{"GameA.exe", false}, {"GameB.exe", true}}, true}, presets, games).preset == 1,
		      "foreground linked game wins");
		check(matchGamePreset({{{"GameA.exe", false}, {"GameA.exe", false}}, true}, presets, games).preset == 0,
		      "duplicate process instances are one match");
		check(matchGamePreset({{{"GameA.exe", true}}, false}, presets, games).preset == -1,
		      "unsupported sandbox detection never matches");
	}
	{
		const auto confirmed = DockIcons::icon(DockIcons::Confirmed).pixmap(24, 24).toImage();
		check(logicalPixel(confirmed, 12, 5).alpha() > 240, "confirmation indicator has a solid circle");
		check(PluginUi::contrastRatio(QColor("#1d1f26"),
					      PluginUi::readableLink(QColor("#1d1f26"), Qt::blue, Qt::white)) >= 4.5,
		      "dark About links meet text contrast");
		check(PluginUi::contrastRatio(Qt::white,
					      PluginUi::readableLink(Qt::white, QColor("#78b7ff"), Qt::black)) >= 4.5,
		      "light About links meet text contrast");
		check(logicalPixel(confirmed, 10, 15).alpha() == 0, "confirmation check is a transparent cutout");
		const auto small = DockIcons::icon(DockIcons::LogoBadge).pixmap(24, 24).toImage();
		const auto large = DockIcons::icon(DockIcons::LogoBadge).pixmap(48, 48).toImage();
		check(logicalPixel(small, 1, 12).alpha() > 0 && logicalPixel(large, 2, 24).alpha() > 0,
		      "logo badge uses the same proportional surface at both sizes");
	}
	{
		QMainWindow host;
		auto *panel = new QDockWidget("Recording Folder", &host);
		panel->setObjectName("restoredRecordingFolderDock");
		auto *dock = new FolderDock(nullptr, temp.filePath("restored-dock.ini"), {}, true);
		panel->setWidget(dock);
		host.addDockWidget(Qt::RightDockWidgetArea, panel);
		host.resize(1040, 720);
		host.show();
		for (int i = 0; i < 6; ++i)
			app.processEvents();
		const auto saved = host.saveState();
		host.hide();
		dock->setFont(QFont("Segoe UI", 12));
		check(host.restoreState(saved), "restore the OBS-style host dock layout");
		host.show();
		for (int i = 0; i < 8; ++i)
			app.processEvents();
		auto *scroll = dock->findChild<QScrollArea *>("dockScrollArea");
		check(scroll->geometry() == dock->contentsRect(),
		      "restored dock scroll area fills the final dock bounds");
		check(scroll->verticalScrollBar()->maximum() == 0,
		      "restored dock fits recording choices and footer without truncation");
	}
	const QString gamePreferences = temp.filePath("game-settings.ini");
	{
		FolderDock dock(nullptr, temp.filePath("unlinked-game.ini"), {}, true,
				[] { return GameSnapshot{{}, true}; });
		auto *button = dock.findChild<QPushButton *>("autoGamePreset");
		auto *help = dock.findChild<QLabel *>("gameSetupHelp");
		check(help->isHidden(), "game setup instructions stay hidden when automatic switching is off");
		button->setChecked(true);
		check(help->isHidden() && button->toolTip().contains("Link a game"),
		      "missing links are explained in the game-auto tooltip without dock clutter");
		button->setChecked(false);
		check(help->isHidden(), "turning automatic switching off hides setup instructions");
		dock.show();
		for (const QSize size : {QSize(240, 180), QSize(300, 650), QSize(600, 450), QSize(240, 300)}) {
			dock.resize(size);
			for (int pass = 0; pass < 3; ++pass)
				QApplication::processEvents();
			auto *scroll = dock.findChild<QScrollArea *>("dockScrollArea");
			check(scroll->horizontalScrollBar()->maximum() == 0,
			      "dock never requires horizontal scrolling");
			const auto textHeight = button->fontMetrics()
							.boundingRect(QRect(0, 0, button->width() - 84, 1000),
								      Qt::TextWordWrap, button->text())
							.height();
			check(textHeight <= button->height() - 8, "switch label fits after live resize");
		}
		dock.resize(240, 180);
		for (int pass = 0; pass < 3; ++pass)
			QApplication::processEvents();
		auto *scroll = dock.findChild<QScrollArea *>("dockScrollArea");
		check(dock.width() >= 260 && dock.height() >= 180, "dock rejects unusably small dimensions");
		check(scroll->verticalScrollBar()->maximum() == 0,
		      "normal dock minimum size exposes every main control");
		auto *lastAction = dock.findChild<QPushButton *>("recents");
		check(scroll->viewport()->rect().contains(
			      lastAction->mapTo(scroll->viewport(), lastAction->rect().bottomRight())),
		      "minimum-size dock keeps Recents reachable without scrolling");
		dock.resize(300, 700);
		for (int pass = 0; pass < 3; ++pass)
			QApplication::processEvents();
		auto geometrySnapshot = [&dock] {
			QList<QRect> result;
			for (auto *widget : dock.findChildren<QPushButton *>())
				if (widget->isVisibleTo(&dock))
					result.append(QRect(widget->mapTo(&dock, QPoint()), widget->size()));
			return result;
		};
		const auto stableGeometry = geometrySnapshot();
		auto labelInk = [](QPushButton *target) {
			QList<QPoint> pixels;
			const auto image = target->grab().toImage().convertToFormat(QImage::Format_ARGB32);
			const auto ink = target->palette().color(QPalette::ButtonText).rgba();
			for (int y = 4; y < image.height() - 4; ++y)
				for (int x = 8; x < image.width() - 8; ++x)
					if (image.pixel(x, y) == ink)
						pixels.append(QPoint(x, y));
			return pixels;
		};
		for (const auto &name : {"chooseFolder", "presets", "autoGamePreset"}) {
			auto *target = dock.findChild<QPushButton *>(name);
			const auto normalInk = labelInk(target);
			target->setAttribute(Qt::WA_UnderMouse, true);
			QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), QPointF(target->mapToGlobal(QPoint(5, 5))));
			QApplication::sendEvent(target, &enter);
			for (int pass = 0; pass < 3; ++pass)
				QApplication::processEvents();
			check(geometrySnapshot() == stableGeometry, "hover does not move or resize dock controls");
			check(labelInk(target) == normalInk, "hover keeps label and icon ink in identical positions");
			target->setAttribute(Qt::WA_UnderMouse, false);
			QEvent leave(QEvent::Leave);
			QApplication::sendEvent(target, &leave);
			for (int pass = 0; pass < 3; ++pass)
				QApplication::processEvents();
			check(geometrySnapshot() == stableGeometry, "leaving hover preserves dock geometry");
			target->setFocus();
			for (int pass = 0; pass < 3; ++pass)
				QApplication::processEvents();
			check(geometrySnapshot() == stableGeometry, "keyboard focus preserves dock geometry");
		}

		for (int appearance : {0, 1, 2}) {
			PluginUi::apply(&dock, appearance);
			for (const auto &name :
			     {"chooseFolder", "openFolder", "editPresets", "presets", "recents", "autoGamePreset"}) {
				auto *target = dock.findChild<QPushButton *>(name);
				const bool enabled = target->isEnabled();
				target->setEnabled(true);
				target->clearFocus();
				target->setAttribute(Qt::WA_UnderMouse, false);
				QEvent leave(QEvent::Leave);
				QApplication::sendEvent(target, &leave);
				const auto pixel = [target] {
					return logicalPixel(target->grab().toImage(), 10, 4);
				};
				const auto normal = pixel();
				const auto normalImage = target->grab().toImage();
				const auto ink = labelInk(target);
				const auto bounds = target->geometry();
				target->setAttribute(Qt::WA_UnderMouse, true);
				QEnterEvent enter(QPointF(5, 5), QPointF(5, 5),
						  QPointF(target->mapToGlobal(QPoint(5, 5))));
				QApplication::sendEvent(target, &enter);
				check(pixel() != normal,
				      "every enabled dock action has visible hover feedback in both themes");
				check(target->isChecked() || pixel().name() == PluginUi::interactionFill(target).name(),
				      "dock actions and switches share the hover fill");
				// Antialiased edges can round to the exact text color on just one fill.
				const auto retainsInk = [target](const QImage &image, const QList<QPoint> &points) {
					const auto color = target->palette().color(QPalette::ButtonText);
					for (const auto &point : points) {
						const auto actual = image.pixelColor(point);
						if (qAbs(color.red() - actual.red()) > 2 ||
						    qAbs(color.green() - actual.green()) > 2 ||
						    qAbs(color.blue() - actual.blue()) > 2)
							return false;
					}
					return true;
				};
				check(target->geometry() == bounds && retainsInk(target->grab().toImage(), ink) &&
					      retainsInk(normalImage, labelInk(target)),
				      "hover does not indent dock content");
				target->setDown(true);
				check(target->isChecked() ||
					      pixel().name() == PluginUi::interactionFill(target, true).name(),
				      "pressed feedback differs from hover for every dock control");
				target->setDown(false);
				target->setAttribute(Qt::WA_UnderMouse, false);
				QApplication::sendEvent(target, &leave);
				check(pixel() == normal, "leaving restores the normal fill");
				target->setEnabled(false);
				const auto disabled = pixel();
				target->setAttribute(Qt::WA_UnderMouse, true);
				QApplication::sendEvent(target, &enter);
				check(pixel() == disabled, "disabled dock controls do not suggest hover interactivity");
				target->setAttribute(Qt::WA_UnderMouse, false);
				QApplication::sendEvent(target, &leave);
				target->setEnabled(enabled);
			}
		}
		PluginUi::apply(&dock, 0);

		dock.findChild<QPushButton *>("editPresets")->click();
		auto *settingsWindow = dock.findChild<QDialog *>("presetEditor");
		auto *pages = settingsWindow->findChild<QTabWidget *>("settingsTabs");
		auto *about = settingsWindow->findChild<AboutUpdates *>();
		pages->setCurrentWidget(about);
		check(about && !about->isWindow() && about->isVisible() && pages->currentIndex() == 3,
		      "About and Updates is a page of Settings");
		check(!about->findChild<QComboBox *>("appearanceChoice"),
		      "appearance always follows OBS; no independent selector");
		check(about->findChildren<QDialogButtonBox *>().isEmpty(),
		      "About has no duplicate footer close button");
		check(!dock.findChild<QPushButton *>("chooseFolder")->icon().isNull(), "dock icons remain available");
		const auto originalHostPalette = QApplication::palette();
		auto hostPalette = originalHostPalette;
		hostPalette.setColor(QPalette::Window, QColor("#31363b"));
		hostPalette.setColor(QPalette::Base, QColor("#232629"));
		hostPalette.setColor(QPalette::Button, QColor("#454f58"));
		hostPalette.setColor(QPalette::Highlight, QColor("#2f6b89"));
		QApplication::setPalette(hostPalette);
		event(OBS_FRONTEND_EVENT_THEME_CHANGED);
		check(dock.palette().color(QPalette::Window) == hostPalette.color(QPalette::Window),
		      "Follow OBS uses exact host background");
		check(dock.styleSheet().contains("#454f58") && dock.styleSheet().contains("#232629"),
		      "Follow OBS uses host button and input colors");
		check(dock.palette().color(QPalette::Highlight) == hostPalette.color(QPalette::Highlight),
		      "Follow OBS uses host accent");
		hostPalette.setColor(QPalette::Window, QColor("#101010"));
		QApplication::setPalette(hostPalette);
		event(OBS_FRONTEND_EVENT_THEME_CHANGED);
		check(dock.palette().color(QPalette::Window) == QColor("#101010"),
		      "OBS theme event updates dock immediately");
		QApplication::setPalette(originalHostPalette);
		event(OBS_FRONTEND_EVENT_THEME_CHANGED);
		check(dock.palette().color(QPalette::Window) == originalHostPalette.color(QPalette::Window),
		      "host theme restoration updates dock");

		settingsWindow->reject();
		check(button->isEnabled(), "closing the About tab restores dock keyboard access");
		button->setFocus();
		QKeyEvent spaceDown(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
		QKeyEvent spaceUp(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
		QApplication::sendEvent(button, &spaceDown);
		QApplication::sendEvent(button, &spaceUp);
		check(button->isChecked(), "custom switch retains keyboard toggle behavior");
	}
	{
		const auto path = temp.filePath("about-tab.ini");
		FolderDock dock(nullptr, path, {}, true);
		auto *settingsButton = dock.findChild<QPushButton *>("editPresets");
		auto *page = dock.findChild<AboutUpdates *>();
		auto *automatic = page->findChild<QCheckBox *>("checkAutomatically");
		for (bool save : {false, true}) {
			settingsButton->click();
			auto *editor = dock.findChild<QDialog *>("presetEditor");
			auto *tabs = editor->findChild<QTabWidget *>("settingsTabs");
			tabs->setCurrentWidget(page);
			auto *buttons = editor->findChild<QDialogButtonBox *>();
			check(automatic->isChecked(), "closing Settings discards pending update preferences");
			automatic->click();
			check(buttons->button(QDialogButtonBox::Save)->isEnabled() && page->hasPendingEdits(),
			      "update preferences participate in the Settings draft");
			if (save) {
				buttons->button(QDialogButtonBox::Save)->click();
				check(!page->hasPendingEdits() && !QSettings(path, QSettings::IniFormat)
									   .value("checkUpdates", true)
									   .toBool(),
				      "Save changes commits update preferences with the other tabs");
			}
			editor->done(QDialog::Rejected);
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			check(dock.findChild<AboutUpdates *>() == page && page->isHidden() &&
				      settingsButton->isEnabled(),
			      "the update checker survives Settings closing and the dock unlocks");
		}
		settingsButton->click();
		check(!automatic->isChecked(), "reopening Settings restores saved update preferences");
		dock.findChild<QDialog *>("presetEditor")->reject();
	}
	const QString gameA = temp.filePath("auto/Game A");
	const QString gameB = temp.filePath("auto/Game B");
	{
		QSettings settings(gamePreferences, QSettings::IniFormat);
		settings.beginWriteArray("presets", 2);
		settings.setArrayIndex(0);
		settings.setValue("name", "A");
		settings.setValue("path", gameA);
		settings.setValue("game", "GameA.exe");
		settings.setArrayIndex(1);
		settings.setValue("name", "B");
		settings.setValue("path", gameB);
		settings.setValue("game", "GameB.exe");
		settings.endArray();
		settings.sync();
	}
	{
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath",
				  QDir::toNativeSeparators(temp.path()).toUtf8().constData());
		GameSnapshot snapshot{{{"GameA.exe", false}}, true};
		qint64 tick = 0;
		recording = false;
		replay = false;
		FolderDock dock(
			nullptr, gamePreferences, [&tick] { return tick; }, true, [&snapshot] { return snapshot; });
		auto *automaticGame = dock.findChild<QPushButton *>("autoGamePreset");
		dock.show();
		auto *accessible = QAccessible::queryAccessibleInterface(automaticGame);
		check(accessible && accessible->text(QAccessible::Name) == "Automatically Switch Folders by Game" &&
			      accessible->state().checkable &&
			      accessible->state().checked == automaticGame->isChecked(),
		      "Auto exposes its purpose and checked state to assistive technology");
		QToolTip::showText(dock.mapToGlobal(QPoint(0, 0)), automaticGame->toolTip(), automaticGame);
		QWidget *tip = nullptr;
		for (auto *window : QApplication::topLevelWidgets())
			if (window->windowType() == Qt::ToolTip)
				tip = window;
		check(tip && tip->width() < 800 && tip->height() > automaticGame->fontMetrics().height() * 2,
		      "game help renders as a compact multiline tooltip");
		check(automaticGame->accessibleDescription().contains("Filename detection works independently."),
		      "game help distinguishes filename detection from folder switching");
		QToolTip::hideText();
		auto scan = [&] {
			tick += 2000;
			QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		};
		check(!automaticGame->isChecked(), "game auto mode defaults off");
		automaticGame->setChecked(true);
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(temp.path()),
		      "game match must stabilize before switching");
		const int stopBefore = stopRecordingCalls;
		scan();
		check(QDir(gameA).exists() && get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(gameA),
		      "linked game creates and selects its preset folder");
		check(stopRecordingCalls == stopBefore, "game selection does not stop recordings");
		check(dock.applyFolder(temp.path(), error), "manual output override succeeds");
		scan();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(temp.path()),
		      "same game does not undo a manual override");
		recording = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		recordingChoice(dock, "automaticFolderChange");
		snapshot = {{{"GameB.exe", true}}, true};
		scan();
		scan();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(temp.path()) &&
			      stopRecordingCalls == stopBefore + 1,
		      "new game requests recording stop when auto-stop is enabled");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		app.processEvents();
		scan();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(gameB),
		      "pending game is selected after recording stops");
		replay = true;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		recordingChoice(dock, "keepRecording");
		snapshot = {{{"GameA.exe", true}}, true};
		scan();
		scan();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(gameA),
		      "game switches with replay running and auto-stop off");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		scan();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(gameA),
		      "auto game switches once replay is stopped");
		QSettings saved(gamePreferences, QSettings::IniFormat);
		check(saved.value("autoGame").toBool(), "game auto mode persists");
		saved.beginReadArray("presets");
		saved.setArrayIndex(0);
		check(saved.value("game").toString() == "GameA.exe", "unrelated preference saves retain game bindings");
		saved.endArray();
		// Editor changes remain staged until Save, including a link from the detected list.
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		check(table->columnCount() == 9 && table->item(0, 2)->text() == "GameA.exe",
		      "editor displays saved game associations");
		table->selectPreset(1, 2);
		editor->findChild<QPushButton *>("linkRunningGame")->click();
		auto *picker = editor->findChild<QDialog *>("runningGamePicker");
		check(picker && picker->findChild<QComboBox *>("runningGameList")->count() == 1,
		      "running game picker lists injected executable");
		picker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		check(table->item(1, 2)->text() == "GameA.exe",
		      "linking a detected executable updates the selected preset row");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		check(table->currentRow() == 1 && table->currentField() == 2 &&
			      !editor->findChild<QLabel *>("presetError")->text().isEmpty(),
		      "duplicate game association focuses executable cell");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		automaticGame->setChecked(false);
		snapshot = {{{"GameB.exe", true}}, true};
		scan();
		scan();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(gameA),
		      "disabled auto mode does not change paths");
	}
	{
		config_set_string(profile, "SimpleOutput", "FilePath",
				  QDir::toNativeSeparators(temp.path()).toUtf8().constData());
		recording = false;
		replay = true;
		GameSnapshot snapshot{{{"GameA.exe", true}}, true};
		qint64 tick = 0;
		FolderDock dock(
			nullptr, gamePreferences, [&tick] { return tick; }, true, [&snapshot] { return snapshot; });
		recordingChoice(dock, "automaticFolderChange");
		const int beforeStopRecord = stopRecordingCalls, beforeStopReplay = stopReplayCalls;
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(true);
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(stopReplayCalls == beforeStopReplay, "game switch preserves replay when auto-stop is enabled");
		recording = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("operationPoll"), "timeout");
		check(stopRecordingCalls == beforeStopRecord &&
			      get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(gameA),
		      "new recording after live game switch is never stopped");
		recording = false;
		replay = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(false);
	}
	{
		check(!selectableGameApplication({"[System Process]", false}), "picker excludes system placeholders");
		check(!selectableGameApplication({"svchost.exe", false}), "picker excludes Windows service hosts");
		check(!selectableGameApplication({"Game.exe", false, {}, false}),
		      "picker respects non-application metadata");
		check(selectableGameApplication({"Game.exe", false}), "picker retains normal game executables");
		GameSnapshot snapshot{{{"[System Process]", false}, {"svchost.exe", false}, {"Game.exe", false}}, true};
		FolderDock dock(nullptr, {}, {}, true, [&snapshot] { return snapshot; });
		auto *gameButton = dock.findChild<QPushButton *>("autoGamePreset");
		check(gameButton && gameButton->isCheckable() && !gameButton->icon().isNull(),
		      "game auto is a checkable button with a controller icon");
		dock.resize(250, 320);
		dock.show();
		QApplication::processEvents();
		auto *choose = dock.findChild<QPushButton *>("chooseFolder");
		check(!choose->text().isEmpty() && choose->accessibleName().contains("folder"),
		      "narrow folder action retains its full accessible label");
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<QPushButton *>("addPreset")->click();
		editor->findChild<QPushButton *>("linkRunningGame")->click();
		auto *picker = editor->findChild<QDialog *>("runningGamePicker");
		auto *list = picker->findChild<QComboBox *>("runningGameList");
		check(list->count() == 1 && list->itemText(0) == "Game.exe",
		      "picker lists applications without system entries");
		check(!list->itemIcon(0).isNull(), "picker supplies an application or fallback icon");
		check(picker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled(),
		      "filtered single application is linkable");
		picker->reject();
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		PresetDialog::screenArea = [](const QWidget *) {
			return QRect(0, 0, 2560, 1800);
		};
		const auto prefs = temp.filePath("collapsible-window.ini");
		Filenames::Settings naming;
		naming.ids.insert("Game", "g");
		naming.presets.insert("g", {{"custom", "{game}_{obs_filename}"}, {"custom", "Clip_{obs_filename}"}});
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.setValue("filenameMode", 1);
			saved.setValue("filenameConfig", naming.encode());
			saved.setValue("presetOnlyFilenames", true);
			saved.beginWriteArray("presets", 1);
			saved.setArrayIndex(0);
			saved.setValue("name", "Game");
			saved.setValue("path", temp.path());
			saved.endArray();
		}
		auto settle = [&] {
			for (int i = 0; i < 8; ++i)
				app.processEvents();
		};
		{
			FolderDock dock(nullptr, prefs, {}, true);
			dock.findChild<QPushButton *>("editPresets")->click();
			auto *editor = dock.findChild<QDialog *>("presetEditor");
			auto *section = editor->findChild<FilenameWorkspace *>("filenameSettingsPanel");
			auto *tabs = editor->findChild<QTabWidget *>("settingsTabs");
			auto *scroll = editor->findChild<QScrollArea *>("presetDetailsScroll");
			settle();
			check(scroll->verticalScrollBar()->maximum() == 0, "preset editor fits at startup");
			const auto snapshot = section->snapshot().encode();
			tabs->setCurrentIndex(1);
			settle();
			check(section->isVisible() && !scroll->isVisible(), "fallback rules have a dedicated page");
			tabs->setCurrentIndex(0);
			settle();
			check(section->snapshot().encode() == snapshot, "switching pages preserves filename rules");
			for (const int points : {10, 15}) {
				editor->setFont(QFont("Segoe UI", points));
				settle();
				for (const int width : {1040, 760}) {
					editor->resize(width, 1);
					settle();
					check(scroll->verticalScrollBar()->maximum() == 0 &&
						      !scroll->verticalScrollBar()->isVisible(),
					      "minimum window size fits custom preset controls at normal and large fonts");
					check(scroll->widget()->width() <= scroll->viewport()->width(),
					      "minimum width keeps preset fields within the viewport");
					auto *last = editor->findChild<QLabel *>("replayFilenamePreview");
					const auto bottom = last->mapTo(scroll->viewport(), QPoint(0, last->height()));
					check(bottom.y() <= scroll->viewport()->height(),
					      "last preset control remains within the editor viewport at minimum size");
				}
			}
			for (const auto &name : {"unmatchedRecordingRule", "unmatchedReplayRule"}) {
				auto *choice = editor->findChild<QComboBox *>(name);
				choice->setCurrentIndex(choice->findData("custom"));
			}
			settle();
			check(scroll->verticalScrollBar()->maximum() == 0,
			      "expanded custom fallback options grow the window instead of hiding preset controls");
			editor->findChild<QDialogButtonBox *>("presetActions")
				->button(QDialogButtonBox::Cancel)
				->click();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		}
		PresetDialog::screenArea = [](const QWidget *) {
			return QRect(0, 0, 1920, 1080);
		};
	}
	{
		const auto prefs = temp.filePath("fresh-defaults.ini");
		for (int pass = 0; pass < 2; ++pass) {
			FolderDock dock(nullptr, prefs, {}, true);
			dock.findChild<QPushButton *>("editPresets")->click();
			auto *editor = dock.findChild<QDialog *>("presetEditor");
			app.processEvents();
			editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(1);
			auto *folder = editor->findChild<QComboBox *>("unmatchedFolderSource");
			auto *recording = editor->findChild<QComboBox *>("unmatchedRecordingRule");
			auto *replay = editor->findChild<QComboBox *>("unmatchedReplayRule");
			auto *presetRule = editor->findChild<QComboBox *>("presetRecordingRule");
			const auto removedChoices = std::make_shared<int>(0);
			QObject::connect(presetRule->model(), &QAbstractItemModel::rowsRemoved, editor,
					 [removedChoices] { ++*removedChoices; });
			editor->findChild<FilenameWorkspace *>()->setDetectedExecutable("PreviewGame.exe");
			editor->findChild<FilenameWorkspace *>()->setDetectedExecutable("AnotherPreview.exe");
			check(presetRule->count() == 4 && *removedChoices == 0,
			      "preview refreshes preserve filename choices instead of rebuilding their model");
			check(folder->currentData() == "current" && recording->currentData() == "obs" &&
				      replay->currentData() == "obs",
			      "fresh and reopened settings match Keep current folder / OBS recording / OBS replay defaults");
			check(editor->findChild<QLineEdit *>("unmatchedFolderPath")->isVisible() &&
				      !editor->findChild<QLineEdit *>("unmatchedFolderPath")->isEnabled() &&
				      !editor->findChild<QLineEdit *>("unmatchedRecordingPattern")->isVisible() &&
				      !editor->findChild<QLineEdit *>("unmatchedReplayPattern")->isVisible(),
			      "default section disables the visible path and hides unused pattern editors");
			for (const int points : {10, 15}) {
				editor->setFont(QFont("Segoe UI", points));
				// Let queued font and layout changes finish before comparing control geometry.
				for (int settle = 0; settle < 5; ++settle)
					app.processEvents();
				check(folder->x() == recording->x() && folder->x() == replay->x() &&
					      folder->width() == recording->width() &&
					      folder->width() == replay->width(),
				      "default dropdowns stay aligned at normal and large text sizes");
				const auto windowSize = editor->size();
				const auto folderGeometry = folder->geometry();
				const auto recordingGeometry = recording->geometry();
				const auto replayGeometry = replay->geometry();
				for (int destination = 0; destination < folder->count(); ++destination) {
					folder->setCurrentIndex(destination);
					check(editor->findChild<QLineEdit *>("unmatchedFolderPath")->isVisible() &&
						      editor->findChild<QLineEdit *>("unmatchedFolderPath")
								      ->isEnabled() ==
							      (folder->currentData() == "custom" ||
							       folder->currentData() == "game"),
					      "folder path remains visible and is editable only for custom and game folders");
					for (int recordMode = 0; recordMode < recording->count(); ++recordMode) {
						recording->setCurrentIndex(recordMode);
						for (int replayMode = 0; replayMode < replay->count(); ++replayMode) {
							replay->setCurrentIndex(replayMode);
							for (int settle = 0; settle < 5; ++settle)
								app.processEvents();
							if (editor->size() != windowSize ||
							    folder->geometry() != folderGeometry ||
							    recording->geometry() != recordingGeometry ||
							    replay->geometry() != replayGeometry)
								fprintf(stderr,
									"layout %d %d %d %d, size %dx%d to %dx%d; y %d %d %d -> %d %d %d\n",
									points, destination, recordMode, replayMode,
									windowSize.width(), windowSize.height(),
									editor->width(), editor->height(),
									folderGeometry.y(), recordingGeometry.y(),
									replayGeometry.y(), folder->y(), recording->y(),
									replay->y());
							check(editor->size() == windowSize &&
								      folder->geometry() == folderGeometry &&
								      recording->geometry() == recordingGeometry &&
								      replay->geometry() == replayGeometry,
							      "without-preset choices keep window and dropdown geometry stable");
						}
					}
				}
				folder->setCurrentIndex(folder->findData("current"));
				recording->setCurrentIndex(recording->findData("obs"));
				replay->setCurrentIndex(replay->findData("obs"));
			}
			editor->findChild<QDialogButtonBox *>("presetActions")
				->button(QDialogButtonBox::Cancel)
				->click();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		}
	}
	{
		const auto prefs = temp.filePath("unmatched-output-rules.ini");
		const auto a = temp.filePath("named-output-A"), b = temp.filePath("named-output-B");
		check(QDir().mkpath(a) && QDir().mkpath(b), "create matched folders for unmatched naming boundary");
		Filenames::Settings naming;
		naming.unmatchedConfigured = true;
		naming.unmatched = {{"custom", "Loose_{obs_filename}"}, {"obs", {}}};
		naming.ids = {{"A", "a"}, {"B", "b"}};
		naming.presets.insert("a", {});
		naming.presets.insert("b", {});
		QSettings saved(prefs, QSettings::IniFormat);
		saved.setValue("filenameMode", 2);
		saved.setValue("filenameConfig", naming.encode());
		saved.setValue("presetOnlyFilenames", true);
		saved.beginWriteArray("presets", 2);
		for (int row = 0; row < 2; ++row) {
			saved.setArrayIndex(row);
			saved.setValue("name", row ? "B" : "A");
			saved.setValue("path", row ? b : a);
		}
		saved.endArray();
		saved.sync();
		recording = replay = false;
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		config_set_string(profile, "Output", "FilenameFormatting", "Original");
		FolderDock dock(nullptr, prefs, {}, true);
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Loose_Original",
		      "unmatched custom recording works without game detection");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Original",
		      "unmatched custom rule never overrides a preset OBS rule");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		auto *recordingChoice = editor->findChild<QComboBox *>("unmatchedRecordingRule");
		auto *replayChoice = editor->findChild<QComboBox *>("unmatchedReplayRule");
		auto *pattern = editor->findChild<QLineEdit *>("unmatchedRecordingPattern");
		check(recordingChoice->count() == 3 && replayChoice->count() == 3,
		      "unmatched section has exactly three choices per output");
		inspector->selectPreset(1);
		check(recordingChoice->currentData() == "custom" && pattern->text() == "Loose_{obs_filename}",
		      "unmatched settings do not follow selected preset");
		pattern->setText("../escape");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		auto *unmatchedError = editor->findChild<QLabel *>("unmatchedError");
		check(editor->isVisible() && unmatchedError->isVisible() && !unmatchedError->text().isEmpty() &&
			      pattern->isVisible(),
		      "invalid unmatched pattern opens the correct page with inline validation");
		pattern->setText("General_{obs_filename}");
		check(unmatchedError->isHidden(), "editing fallback rules clears their validation");
		auto *folderSource = editor->findChild<QComboBox *>("unmatchedFolderSource");
		check(folderSource->currentData() == "current",
		      "unmatched folders default to keeping the current directory");
		folderSource->setCurrentIndex(folderSource->findData("custom"));
		const auto looseFolder = temp.filePath("unmatched-created/new-folder");
		editor->findChild<QLineEdit *>("unmatchedFolderPath")->setText(looseFolder);
		replayChoice->setCurrentIndex(replayChoice->findData("auto"));
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		auto committed = Filenames::Settings::decode(
			QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray());
		check(editor->isVisible() && committed.unmatched.recording.pattern == "General_{obs_filename}" &&
			      committed.unmatched.replay.source == "auto",
		      "Save persists independent unmatched rules and leaves editor open");
		check(committed.unmatchedCustomFolder &&
			      normalizedFolder(committed.unmatchedFolder) == normalizedFolder(looseFolder) &&
			      QDir(looseFolder).exists(),
		      "Save creates and persists a valid unmatched custom folder");
		replayChoice->setCurrentIndex(replayChoice->findData("obs"));
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		committed = Filenames::Settings::decode(
			QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray());
		check(committed.unmatched.replay.source == "auto",
		      "Cancel preserves last saved unmatched output choice");
	}

	{
		const auto prefs = temp.filePath("unmatched-folder-auto.ini");
		const auto looseFolder = temp.filePath("automatic-unmatched-folder");
		const auto knownFolder = temp.filePath("automatic-known-folder");
		check(QDir().mkpath(knownFolder), "create linked game folder for auto fallback routing");
		Filenames::Settings naming;
		naming.unmatchedConfigured = true;
		naming.unmatchedCustomFolder = true;
		naming.unmatchedFolder = looseFolder;
		naming.ids.insert("Known", "known");
		naming.presets.insert("known", {});
		QSettings saved(prefs, QSettings::IniFormat);
		saved.setValue("filenameMode", 1);
		saved.setValue("filenameConfig", naming.encode());
		saved.setValue("presetOnlyFilenames", true);
		saved.beginWriteArray("presets", 1);
		saved.setArrayIndex(0);
		saved.setValue("name", "Known");
		saved.setValue("path", knownFolder);
		saved.setValue("game", "Known.exe");
		saved.endArray();
		saved.sync();
		recording = replay = false;
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		GameSnapshot snapshot{{{"Unknown.exe", true}, {"Known.exe", false}}, true};
		qint64 tick = 100;
		FolderDock dock(nullptr, prefs, [&tick] { return tick; }, true, [&snapshot] { return snapshot; });
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(temp.path()),
		      "disabled Auto never routes unlinked games");
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(true);
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(looseFolder) &&
			      QDir(looseFolder).exists(),
		      "unlinked foreground game uses custom folder even with a linked game in the background");
		dock.refresh();
		check(dock.findChild<QPushButton *>("presets")->text() == "Presets",
		      "an unmatched custom folder leaves the preset selector neutral");
		snapshot = {{{"Known.exe", true}}, true};
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(knownFolder),
		      "linked foreground game still selects its preset");
		const int replayStopsBefore = stopReplayCalls, replayStartsBefore = startReplayCalls;
		recording = replay = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		snapshot = {{{"Unknown.exe", true}}, true};
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(knownFolder),
		      "Keep recording defers an automatic unmatched folder change");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(looseFolder),
		      "unmatched automatic switch proceeds after recording stops");
		check(replay && stopReplayCalls == replayStopsBefore && startReplayCalls == replayStartsBefore,
		      "unmatched folder routing preserves the replay buffer");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		QString resetError;
		check(dock.applyFolder(knownFolder, resetError), "reset through the dock preserves OBS base tracking");

		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *source = editor->findChild<QComboBox *>("unmatchedFolderSource");
		source->setCurrentIndex(source->findData("current"));
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		snapshot = {{{"Unknown.exe", true}}, true};
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(knownFolder),
		      "Keep current folder leaves the output directory unchanged");
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		source = editor->findChild<QComboBox *>("unmatchedFolderSource");
		check(source->count() == 4,
		      "folder selector offers current, OBS, custom and per-game folders independently");
		source->setCurrentIndex(source->findData("obs"));
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(temp.path()),
		      "OBS mode restores original profile directory after plugin preset switches");
		snapshot = {{{"Known.exe", true}}, true};
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(knownFolder),
		      "linked preset switch does not replace the stored OBS base folder");
	}

	{
		const auto prefs = temp.filePath("ignored-applications-first-open.ini");
		GameSnapshot snapshot{{{"Browser.exe", true},
				       {"Browser.exe", false},
				       {"Editor.exe", false},
				       {"svchost.exe", false},
				       {"[System Process]", false}},
				      true};
		FolderDock dock(nullptr, prefs, {}, true, [&snapshot] { return snapshot; });
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *workspace = editor->findChild<FilenameWorkspace *>();
		const auto openSelection = [&] {
			editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(2);
			editor->findChild<QPushButton *>("ignoredApplications")->click();
			return editor->findChild<QDialog *>("ignoredApplicationsSelection");
		};
		auto *selection = openSelection();
		auto *choices = selection->findChild<QListWidget *>("ignoredApplicationsChoices");
		check(choices->count() == 2 && !choices->item(0)->icon().isNull() &&
			      choices->item(0)->checkState() == Qt::Unchecked &&
			      choices->item(1)->checkState() == Qt::Unchecked,
		      "first-open checklist filters system processes, deduplicates apps and checks nothing automatically");
		choices->item(0)->setCheckState(Qt::Checked);
		selection->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(workspace->ignoredApplications().isEmpty() &&
			      !workspace->snapshot().ignoredApplicationsConfigured,
		      "canceling first-open selection leaves the draft and setup state unchanged");
		auto *manager = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		for (int settle = 0; settle < 5; ++settle)
			app.processEvents();
		check(manager && manager->isVisible() && editor->isVisible() &&
			      manager->focusWidget() == manager->findChild<QPushButton *>("addIgnoredApplication"),
		      "canceling first-use selection reveals the full empty panel and focuses Add application");
		manager->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		selection = openSelection();
		choices = selection->findChild<QListWidget *>("ignoredApplicationsChoices");
		choices->item(0)->setCheckState(Qt::Checked);
		choices->item(1)->setCheckState(Qt::Checked);
		selection->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(workspace->ignoredApplications().size() == 2 &&
			      workspace->snapshot().ignoredApplicationsConfigured &&
			      !QSettings(prefs, QSettings::IniFormat).contains("filenameConfig"),
		      "multi-app selection updates only the settings draft until Save changes");
		manager = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		for (int settle = 0; settle < 5; ++settle)
			app.processEvents();
		check(manager && manager->isVisible() &&
			      manager->findChild<QListWidget *>("ignoredApplicationsList")->count() == 2 &&
			      manager->focusWidget() == manager->findChild<QListWidget *>("ignoredApplicationsList"),
		      "confirming first-use selection reveals the full populated panel with list focus");
		manager->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		workspace->setIgnoredApplications({"Browser.exe", "OfflineApp.exe"});
		editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(2);
		editor->findChild<QPushButton *>("ignoredApplications")->click();
		manager = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		manager->findChild<QPushButton *>("chooseIgnoredApplications")->click();
		selection = manager->findChild<QDialog *>("ignoredApplicationsSelection");
		choices = selection->findChild<QListWidget *>("ignoredApplicationsChoices");
		check(choices->item(0)->checkState() == Qt::Checked && choices->item(1)->checkState() == Qt::Unchecked,
		      "returning chooser checks only saved running apps rather than selecting every open app");
		choices->item(0)->setCheckState(Qt::Unchecked);
		selection->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		check(workspace->ignoredApplications() == QStringList{"OfflineApp.exe"},
		      "unchecking an app removes it while saved apps that are not running remain ignored");
		manager->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		workspace = editor->findChild<FilenameWorkspace *>();
		snapshot = {};
		selection = openSelection();
		check(selection != nullptr && workspace->ignoredApplications().isEmpty(),
		      "discarding main settings restores first-open setup instead of silently keeping choices");
		check(selection->findChild<QListWidget *>("ignoredApplicationsChoices")->count() == 0 &&
			      selection->findChild<QLabel *>("ignoredApplicationsSelectionStatus")
				      ->text()
				      .contains("No selectable") &&
			      selection->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled(),
		      "empty application scans explain the next step and allow explicitly choosing no apps");
		selection->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		manager = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		check(manager && manager->isVisible() &&
			      manager->findChild<QLabel *>("ignoredApplicationsEmpty")->isVisible(),
		      "confirming an empty first-use selection reveals the full panel's empty state");
		manager->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		const auto saved = Filenames::Settings::decode(
			QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray());
		check(saved.ignoredApplicationsConfigured && saved.ignoredApplications.isEmpty(),
		      "explicitly choosing no ignored apps is saved as a completed setup");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(2);
		editor->findChild<QPushButton *>("ignoredApplications")->click();
		check(editor->findChild<QDialog *>("ignoredApplicationsEditor") != nullptr &&
			      editor->findChild<QDialog *>("ignoredApplicationsSelection") == nullptr,
		      "saved empty lists reopen normally without repeating the first-open chooser");
		editor->findChild<QDialog *>("ignoredApplicationsEditor")->reject();
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		const auto prefs = temp.filePath("ignored-auto-applications.ini");
		const auto before = get("SimpleOutput", "FilePath");
		const auto originalFormat = get("Output", "FilenameFormatting");
		const auto parent = temp.filePath("filtered-game-folders");
		const auto manualPreset = temp.filePath("manual-browser-tutorials");
		check(QDir().mkpath(manualPreset), "create the manual browser tutorial destination");
		Filenames::Settings naming;
		naming.ignoredApplications = {"Browser.exe"};
		naming.ignoredApplicationsConfigured = true;
		naming.unmatchedConfigured = true;
		naming.unmatchedGameFolders = true;
		naming.unmatchedGameParent = parent;
		naming.unmatched = {{"auto", {}}, {"auto", {}}};
		naming.ids.insert("Browser tutorial", "browser");
		naming.presets.insert("browser", {{"custom", "Tutorial_{obs_filename}"}, {"obs", {}}});
		QSettings saved(prefs, QSettings::IniFormat);
		saved.setValue("filenameConfig", naming.encode());
		saved.setValue("filenameMode", 2);
		saved.setValue("presetOnlyFilenames", true);
		saved.setValue("autoGame", true);
		saved.beginWriteArray("presets", 1);
		saved.setArrayIndex(0);
		saved.setValue("name", "Browser tutorial");
		saved.setValue("path", manualPreset);
		saved.setValue("game", naming.ignoredApplications.first());
		saved.endArray();
		saved.sync();
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		config_set_string(profile, "Output", "FilenameFormatting", "Base");
		recording = replay = false;
		qint64 tick = 100;
		const auto browser = naming.ignoredApplications.first();
		GameSnapshot snapshot{{{browser, true, {}, true, true}}, true};
		FolderDock dock(nullptr, prefs, [&tick] { return tick; }, true, [&snapshot] { return snapshot; });
		const auto poll = [&] {
			tick += 2000;
			QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		};
		poll();
		poll();
		check(!QDir(parent).exists() &&
			      normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(temp.path()),
		      "a user-ignored browser never creates a game folder or changes the destination");
		replay = true;
		const auto previousReplayFormat = QString::fromUtf8(obs_data_get_string(replaySettings, "format"));
		obs_data_set_string(replaySettings, "directory", temp.path().toUtf8().constData());
		obs_data_set_string(replaySettings, "format", "ReplayBase");
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		calldata_t saving = {};
		calldata_set_ptr(&saving, "output", replayOutput);
		signal_handler_signal(replaySignals, "saving", &saving);
		check(QString::fromUtf8(obs_data_get_string(replaySettings, "format")) == "ReplayBase",
		      "saving a replay over an ignored browser keeps the original replay filename");
		calldata_free(&saving);
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		obs_data_set_string(replaySettings, "format", previousReplayFormat.toUtf8().constData());
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Base",
		      "recording started over a browser keeps OBS naming");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		snapshot = {{{browser, false, {}, true, true}, {"ActualGame.exe", true, {}, true, true}}, true};
		poll();
		poll();
		check(!QDir(parent).exists(), "detecting an unlinked game does not create its recording folder");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(normalizedFolder(get("SimpleOutput", "FilePath")) ==
			      normalizedFolder(gameFolderPath(parent, "ActualGame.exe")),
		      "starting a recording selects the real game while an ignored browser runs in the background");
		check(get("Output", "FilenameFormatting").contains("ActualGame") &&
			      !get("Output", "FilenameFormatting").contains(browser),
		      "new recordings use the game rather than the background browser name");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(2);
		editor->findChild<QPushButton *>("ignoredApplications")->click();
		auto *manager = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		check(manager && manager->findChild<QListWidget *>("ignoredApplicationsList")->count() ==
					 naming.ignoredApplications.size(),
		      "ignored application manager displays the saved application choices");
		check(!manager->findChild<QListWidget *>("ignoredApplicationsList")->item(0)->icon().isNull(),
		      "saved ignored applications show icons even when the application is not running");
		manager->findChild<QPushButton *>("addIgnoredApplication")->click();
		auto *picker = manager->findChild<QDialog *>("ignoredApplicationPicker");
		auto *choices = picker->findChild<QComboBox *>("runningGameList");
		check(choices->count() == 2 && !choices->itemIcon(0).isNull(),
		      "ignore picker reuses application choices and icons");
		choices->setEditText("C:/Apps/Tool.exe");
		for (int settle = 0; settle < 5; ++settle)
			app.processEvents();
		check(picker->findChild<QLabel *>("ignoredApplicationValidation")->isVisible(),
		      "invalid executable paths explain how to correct the input");
		const auto invalidPickerSize = picker->size();
		const auto invalidInputGeometry = choices->geometry();
		check(!picker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled(),
		      "ignore picker rejects a full path rather than silently creating an ineffective filter");
		choices->setEditText("BackgroundTool.exe");
		for (int settle = 0; settle < 5; ++settle)
			app.processEvents();
		check(!picker->findChild<QLabel *>("ignoredApplicationValidation")->isVisible() &&
			      picker->size() == invalidPickerSize && choices->geometry() == invalidInputGeometry,
		      "validating the input preserves the picker size and input position");
		picker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		check(editor->findChild<FilenameWorkspace *>()->ignoredApplications().contains("BackgroundTool.exe") &&
			      !Filenames::Settings::decode(
				       QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray())
				       .ignoredApplications.contains("BackgroundTool.exe"),
		      "typed ignore entries are staged until settings are saved");
		for (int settle = 0; settle < 5; ++settle)
			app.processEvents();
		auto *ignoredList = manager->findChild<QListWidget *>("ignoredApplicationsList");
		// Check the dialog's intended focus without requiring foreground window activation.
		check(ignoredList->currentItem() && ignoredList->currentItem()->text() == "BackgroundTool.exe" &&
			      !ignoredList->selectedItems().isEmpty() && manager->focusWidget() == ignoredList,
		      "adding an exclusion selects it and returns keyboard focus to the list");
		const auto ignoredCount = ignoredList->count();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		manager->findChild<QPushButton *>("addIgnoredApplication")->click();
		picker = manager->findChild<QDialog *>("ignoredApplicationPicker");
		picker->findChild<QComboBox *>("runningGameList")->setEditText("BackgroundTool.exe");
		picker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		for (int settle = 0; settle < 5; ++settle)
			app.processEvents();
		check(ignoredList->count() == ignoredCount &&
			      ignoredList->currentItem()->text() == "BackgroundTool.exe" &&
			      !ignoredList->selectedItems().isEmpty(),
		      "duplicate exclusions highlight their existing entry without adding duplicate data");
		ignoredList->selectAll();
		manager->findChild<QPushButton *>("removeIgnoredApplication")->click();
		check(manager->findChild<QLabel *>("ignoredApplicationsEmpty")->isVisible() &&
			      !ignoredList->isVisible(),
		      "removing every exclusion shows a useful empty state");
		manager->findChild<QPushButton *>("chooseIgnoredApplications")->click();
		auto *selection = manager->findChild<QDialog *>("ignoredApplicationsSelection");
		auto *runningApps = selection->findChild<QListWidget *>("ignoredApplicationsChoices");
		check(runningApps->count() == 2 && runningApps->item(0)->checkState() == Qt::Unchecked,
		      "running-application chooser starts unchecked after all exclusions are removed");
		runningApps->item(0)->setCheckState(Qt::Checked);
		selection->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		check(ignoredList->count() == 1 && ignoredList->isVisible() &&
			      !manager->findChild<QLabel *>("ignoredApplicationsEmpty")->isVisible(),
		      "choosing a running application replaces the empty state with the chosen entry");
		manager->setFont(QFont("Segoe UI", 15));
		for (auto *child : manager->findChildren<QWidget *>())
			child->setFont(QFont("Segoe UI", 15));
		manager->resize(383, 240);
		for (int settle = 0; settle < 8; ++settle)
			app.processEvents();
		for (auto *label : manager->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly))
			if (label->wordWrap())
				check(label->height() >= label->heightForWidth(label->width()),
				      "large-text manager minimum size keeps all instructions and save guidance readable");
		// Preserve the custom exclusion for the save/routing checks below.
		auto restored = editor->findChild<FilenameWorkspace *>()->ignoredApplications();
		restored.append("BackgroundTool.exe");
		editor->findChild<FilenameWorkspace *>()->setIgnoredApplications(restored);
		manager->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		check(Filenames::Settings::decode(
			      QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray())
			      .ignoredApplications.contains("BackgroundTool.exe"),
		      "saving persists the ignore list");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		snapshot = {{{"BackgroundTool.exe", true, {}, true, true}}, true};
		poll();
		poll();
		check(!QDir(gameFolderPath(parent, "BackgroundTool.exe")).exists(),
		      "custom ignored app cannot create a game folder");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Base",
		      "excluded app cannot leak through the cached detected-game name");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		QString manualError;
		check(dock.applyFolder(manualPreset, manualError),
		      "ignored apps still allow manual preset destinations");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Tutorial_Base",
		      "manual preset filename rules remain available for intentionally recorded ignored apps");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		config_set_string(profile, "SimpleOutput", "FilePath", before.toUtf8().constData());
		config_set_string(profile, "Output", "FilenameFormatting", originalFormat.toUtf8().constData());
	}
	{
		const auto prefs = temp.filePath("automatic-game-subfolders.ini");
		const auto previousPath = get("SimpleOutput", "FilePath");
		const bool previousRecording = recording, previousReplay = replay;
		const auto parent = temp.filePath("games-parent");
		const auto manual = temp.filePath("manual-game-override");
		const auto linked = temp.filePath("linked-game-destination");
		check(QDir().mkpath(manual), "create manual override fixture");
		Filenames::Settings naming;
		naming.unmatchedConfigured = true;
		naming.unmatchedGameFolders = true;
		naming.unmatchedKeepCurrent = false;
		naming.unmatchedGameParent = parent;
		naming.ids.insert("Linked", "linked");
		naming.presets.insert("linked", {});
		QSettings saved(prefs, QSettings::IniFormat);
		saved.setValue("filenameMode", 0);
		saved.setValue("presetOnlyFilenames", true);
		saved.setValue("filenameConfig", naming.encode());
		saved.beginWriteArray("presets", 1);
		saved.setArrayIndex(0);
		saved.setValue("name", "Linked");
		saved.setValue("path", linked);
		saved.setValue("game", "Linked.exe");
		saved.endArray();
		saved.sync();
		recording = replay = false;
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		GameSnapshot snapshot{{{"First Game.exe", true}}, true};
		qint64 tick = 100;
		FolderDock dock(nullptr, prefs, [&tick] { return tick; }, true, [&snapshot] { return snapshot; });
		const auto poll = [&] {
			QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
			tick += 2000;
			QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		};
		poll();
		check(!QDir(parent).exists(), "disabled Auto creates no game folders");
#ifdef Q_OS_WIN
		snapshot = {{{"SearchHost.exe", true}}, true};
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(true);
		poll();
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(!QDir(parent).exists() &&
			      normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(temp.path()),
		      "Windows Search cannot create a game folder or redirect a recording");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		const auto stale = gameFolderPath(parent, "SearchHost.exe");
		config_set_string(profile, "SimpleOutput", "FilePath", stale.toUtf8().constData());
		dock.refresh();
		check(!QDir(stale).exists(), "deleted Windows Search folders stay deleted");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		snapshot = {{{"First Game.exe", true}}, true};
#endif
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(true);
		poll();
		const auto unrelated = gameFolderPath(parent, "Background App.exe");
		snapshot = {{{"Background App.exe", true}}, true};
		poll();
		snapshot = {{{"First Game.exe", true}}, true};
		poll();
		const auto first = gameFolderPath(parent, "First Game.exe");
		check(!QDir(parent).exists() &&
			      normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(temp.path()),
		      "idle detection neither creates folders nor changes the OBS destination");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(QDir(first).exists() &&
			      normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(first) &&
			      !QDir(unrelated).exists(),
		      "only the current game's folder is created before OBS opens the recording");
		dock.refresh();
		check(dock.findChild<QPushButton *>("presets")->text() == "Presets",
		      "automatic game folders do not display a substitute preset");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		QString error;
		check(dock.applyFolder(manual, error), "manual folder override succeeds for automatic game folder");
		poll();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(manual),
		      "same detected game respects the manual folder override");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(manual),
		      "starting another recording in the same game honors the manual override");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		const auto replayStopsBefore = stopReplayCalls;
		snapshot = {{{"Next Game.exe", true}}, true};
		replay = recording = true;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		poll();
		const auto next = gameFolderPath(parent, "Next Game.exe");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(manual) &&
			      !QDir(next).exists(),
		      "Keep recording waits before creating or selecting the next game's folder");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		poll();
		check(!QDir(next).exists(), "stopping a recording does not create the next game's folder");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(QDir(next).exists() &&
			      normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(next),
		      "starting the next recording creates the new game's subfolder and releases the manual override");
		check(replay && stopReplayCalls == replayStopsBefore,
		      "automatic game folders never stop active replay");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		check(QDir(parent).rmdir(QFileInfo(next).fileName()), "remove empty active game subfolder");
		tick += 10000;
		dock.refresh();
		check(QDir(next).exists(), "active automatic game folder is recreated after deletion");
		snapshot = {{{"Linked.exe", true}}, true};
		poll();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(linked) &&
			      !QDir(gameFolderPath(parent, "Linked.exe")).exists(),
		      "a linked game's preset takes priority over automatic game subfolders");
		dock.refresh();
		check(dock.findChild<QPushButton *>("presets")->text() == "Linked",
		      "the active saved preset is still named in the selector");
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *source = editor->findChild<QComboBox *>("unmatchedFolderSource");
		check(source->currentData() == "game" &&
			      normalizedFolder(editor->findChild<QLineEdit *>("unmatchedFolderPath")->text()) ==
				      normalizedFolder(parent),
		      "editor restores game folder mode and parent");
		source->setCurrentIndex(source->findData("custom"));
		editor->findChild<QLineEdit *>("unmatchedFolderPath")->setText(manual);
		source->setCurrentIndex(source->findData("game"));
		check(normalizedFolder(editor->findChild<QLineEdit *>("unmatchedFolderPath")->text()) ==
			      normalizedFolder(parent),
		      "switching folder modes preserves the independent parent path");
		auto *workspace = editor->findChild<FilenameWorkspace *>();
		workspace->setFolderContext(manual, linked);
		for (const auto &mode : {QString("current"), QString("obs"), QString("custom"), QString("game")}) {
			source->setCurrentIndex(source->findData(mode));
			auto *path = editor->findChild<QLineEdit *>("unmatchedFolderPath");
			const auto expected = mode == "obs" ? linked : mode == "game" ? parent : manual;
			check(normalizedFolder(path->text()) == normalizedFolder(expected) &&
				      path->isEnabled() == (mode == "custom" || mode == "game"),
			      "each folder mode displays its own effective path with the correct editability");
		}
		check(normalizedFolder(workspace->snapshot().unmatchedFolder) == normalizedFolder(manual) &&
			      normalizedFolder(workspace->snapshot().unmatchedGameParent) == normalizedFolder(parent),
		      "displaying current and OBS paths does not overwrite either saved draft path");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		check(Filenames::Settings::decode(
			      QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray())
			      .unmatchedGameFolders,
		      "Save persists game-folder mode without closing or activating a preset");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		config_set_string(profile, "SimpleOutput", "FilePath", previousPath.toUtf8().constData());
		recording = previousRecording;
		replay = previousReplay;
	}

	{
		GameSnapshot snapshot{{{"Unknown.exe", true}}, true};
		qint64 tick = 100;
		FolderDock dock(
			nullptr, temp.filePath("unmatched-folder-auto.ini"), [&tick] { return tick; }, true,
			[&snapshot] { return snapshot; });
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(temp.path()),
		      "stored OBS base survives restart while a plugin-selected folder is active");
		const auto external = temp.filePath("external-obs-folder");
		check(QDir().mkpath(external), "create external OBS settings fixture directory");
		config_set_string(profile, "SimpleOutput", "FilePath", external.toUtf8().constData());
		dock.refresh();
		snapshot = {{{"Known.exe", true}}, true};
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		snapshot = {{{"Unknown.exe", true}}, true};
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(external),
		      "external OBS directory edits update the remembered OBS folder");
	}
	{
		const auto prefs = temp.filePath("auto-preset-name.ini");
		Filenames::Settings naming;
		naming.ids.insert("Nickname", "auto-id");
		naming.presets.insert("auto-id", {{"auto", {}}, {"auto", {}}});
		QSettings saved(prefs, QSettings::IniFormat);
		saved.setValue("filenameMode", 1);
		saved.setValue("filenameConfig", naming.encode());
		saved.setValue("presetOnlyFilenames", true);
		saved.beginWriteArray("presets", 1);
		saved.setArrayIndex(0);
		saved.setValue("name", "Nickname");
		saved.setValue("path", temp.path());
		saved.endArray();
		saved.sync();
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		config_set_string(profile, "Output", "FilenameFormatting", "Original");
		GameSnapshot snapshot{{{"DetectedGame.exe", true}}, true};
		qint64 tick = 100;
		FolderDock dock(nullptr, prefs, [&tick] { return tick; }, true, [&snapshot] { return snapshot; });
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "DetectedGame_Original",
		      "per-preset Auto detects an unlinked executable with global fallback disabled");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		snapshot.processes.clear();
		tick += 7000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Original", "Auto rejects stale detection");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		for (const auto &name : {"presetRecordingRule", "presetReplayRule"})
			check(editor->findChild<QComboBox *>(name)->currentData() == "auto",
			      "Auto rule persists for both outputs");
		editor->findChild<QPushButton *>("addPreset")->click();
		for (const auto &name : {"presetRecordingRule", "presetReplayRule"})
			check(editor->findChild<QComboBox *>(name)->currentData() == "obs",
			      "new presets default to OBS naming");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
	for (const auto mode :
	     {FilenameNamingMode::Off, FilenameNamingMode::Presets, FilenameNamingMode::UnmatchedGame}) {
		const auto folder = temp.filePath("mode-preset-name");
		check(QDir().mkpath(folder), "create mode naming fixture folder");
		const auto prefs = temp.filePath(QString("mode-%1.ini").arg(static_cast<int>(mode)));
		{
			QSettings settings(prefs, QSettings::IniFormat);
			settings.setValue("filenameMode", static_cast<int>(mode));
			// Deliberately contradictory legacy flags: the explicit mode must win.
			settings.setValue("filenamePreset", true);
			settings.setValue("filenameFallback", true);
			settings.beginWriteArray("presets", 1);
			settings.setArrayIndex(0);
			settings.setValue("name", "Preset without exe");
			settings.setValue("path", folder);
			settings.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", folder.toUtf8().constData());
		config_set_string(profile, "Output", "FilenameFormatting", "mode-original");
		FolderDock dock(nullptr, prefs, {}, true, [] { return GameSnapshot{}; });
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") ==
			      (mode != FilenameNamingMode::Off ? "Preset without exe_mode-original" : "mode-original"),
		      "explicit mode governs real recording naming; preset name needs neither custom label nor executable");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
	}

	{
		const auto prefs = temp.filePath("preset-only-output.ini");
		const auto folder = temp.filePath("preset-only-output");
		const auto outside = temp.filePath("preset-only-outside");
		QDir().mkpath(folder);
		QDir().mkpath(outside);
		Filenames::Settings naming;
		naming.ids.insert("Nickname", "p");
		naming.presets.insert("p", {{"custom", "Fixed_{obs_filename}"}, {"game", {}}});
		{
			QSettings stored(prefs, QSettings::IniFormat);
			stored.setValue("presetOnlyFilenames", true);
			stored.setValue("filenameMode", 2);
			stored.setValue("filenameConfig", naming.encode());
			stored.beginWriteArray("presets", 1);
			stored.setArrayIndex(0);
			stored.setValue("name", "Nickname");
			stored.setValue("path", folder);
			stored.setValue("game", "Linked.exe");
			stored.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "Output", "FilenameFormatting", "Original");
		config_set_string(profile, "SimpleOutput", "FilePath", folder.toUtf8().constData());
		FolderDock dock(nullptr, prefs, {}, true, [] { return GameSnapshot{{{"Unlinked.exe", true}}}; });
		app.processEvents();
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Fixed_Original",
		      "fallback cannot override active preset recording pattern");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		config_set_string(profile, "SimpleOutput", "FilePath", outside.toUtf8().constData());
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Unlinked_Original",
		      "unmatched game outside presets uses optional fallback");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
	}

	{
		const auto prefs = temp.filePath("filenames.ini");
		const auto folder = temp.filePath("recording-name-test");
		QDir().mkpath(folder);
		{
			QSettings settings(prefs, QSettings::IniFormat);
			settings.setValue("filenameMode", 1);
			settings.beginWriteArray("presets", 1);
			settings.setArrayIndex(0);
			settings.setValue("name", "BF6");
			settings.setValue("path", folder);
			settings.setValue("filenameLabel", "Battlefield 6");
			settings.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", folder.toUtf8().constData());
		config_set_string(profile, "Output", "FilenameFormatting", "%CCYY-%MM-%DD %hh-%mm-%ss");
		FolderDock dock(nullptr, prefs, {}, true);
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Battlefield 6_%CCYY-%MM-%DD %hh-%mm-%ss",
		      "migration preserves preset recording prefix");
		app.processEvents();
		check(get("Output", "FilenameFormatting") == "%CCYY-%MM-%DD %hh-%mm-%ss",
		      "recording override restored after failed start");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		auto *tabs = editor->findChild<QTabWidget *>("settingsTabs");
		check(tabs && tabs->count() == 4 && tabs->tabText(0) == "Presets" &&
			      tabs->tabText(1) == "Without a preset" && tabs->tabText(2) == "General" &&
			      tabs->tabText(3) == "About && Updates",
		      "four distinct settings pages");
		auto *autoSwitch = editor->findChild<QPushButton *>("settingsAutoGame");
		check(autoSwitch->isVisible() && autoSwitch->text() == "Automatically Switch Folders by Game",
		      "automatic folder switch is clearly labeled on Presets");
		tabs->setCurrentIndex(2);
		check(editor->findChild<QPushButton *>("ignoredApplications")->isVisible() &&
			      !inspector->useButton()->isVisible(),
		      "General exposes ignore settings without preset activation");
		tabs->setCurrentIndex(0);
		check(editor->findChild<QComboBox *>("unmatchedRecordingRule") &&
			      !editor->findChild<QComboBox *>("globalFilenamePreset"),
		      "one fallback toggle replaces global filename overrides");
		check(editor->findChild<QDialogButtonBox *>("presetActions")->buttons().size() == 3,
		      "footer groups save, use and close, and cancel");
		check(inspector->useButton()->text() == "Use BF6 and close" && inspector->useButton()->isEnabled(),
		      "active preset can be used and closed from the footer");
		inspector->fieldEditor(3)->setText("Renamed game");
		check(inspector->useButton()->text().startsWith("Save all && use "),
		      "dirty activation explicitly saves all settings");
		check(editor->findChild<QLabel *>("filenamePreview")->text().contains("Renamed game"),
		      "preview uses live preset draft");
		inspector->fieldEditor(3)->setText("bad%name");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		check(editor->isVisible() && !inspector->errorLabel()->text().isEmpty(),
		      "unsafe filename label prevents save");
		inspector->fieldEditor(3)->setText("Renamed game");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		inspector = editor->findChild<PresetInspector *>("presetInspector");
		check(inspector->fieldEditor(3)->text() == "Renamed game", "preset naming edits persist");
		check(editor->isVisible(), "Save changes leaves the preset manager open");
		setNamingMode(editor, 2);
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(QSettings(prefs, QSettings::IniFormat).value("filenameMode").toInt() == 1,
		      "Cancel discards global naming edits");
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<PresetInspector *>("presetInspector")->fieldEditor(0)->setText("Unsaved name");
		editor->close();
		check(editor->findChild<QMessageBox *>("presetClosePrompt") != nullptr, "native close protects drafts");
		editor->findChild<QMessageBox *>("presetClosePrompt")->button(QMessageBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(editor->isVisible(), "cancel close keeps edits");
		editor->resize(760, 620);
		app.processEvents();
		persistedPresetSize = editor->size();
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		FolderDock dock(nullptr, temp.filePath("filenames.ini"), {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		for (int pass = 0; pass < 8; ++pass)
			app.processEvents();
		check(editor->size() == persistedPresetSize, "preset window size survives a new dock instance");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		PresetInspector inspector(2);
		for (int row = 0; row < 2; ++row)
			for (int field = 0; field < 4; ++field)
				inspector.setItem(row, field,
						  new QStandardItem(QString("row%1-field%2").arg(row).arg(field)));
		inspector.selectPreset(0);
		inspector.fieldEditor(0)->setText("Alpha edited");
		inspector.fieldEditor(1)->setText("/alpha/path");
		inspector.fieldEditor(2)->setText("Alpha.exe");
		inspector.fieldEditor(3)->setText("Alpha prefix");
		inspector.showValidation(1, "Alpha folder needs attention");
		inspector.selectPreset(1);
		check(inspector.errorLabel()->isHidden(), "validation never appears under a different preset");
		inspector.selectPreset(0);
		check(!inspector.errorLabel()->isHidden(), "validation reappears for its owning preset");
		inspector.fieldEditor(3)->setText("Other prefix edit");
		check(!inspector.errorLabel()->isHidden(), "unrelated field edit does not dismiss validation");
		inspector.fieldEditor(1)->setText("/corrected/alpha");
		check(inspector.errorLabel()->text().isEmpty(), "editing the invalid field clears its validation");
		inspector.fieldEditor(3)->setText("Alpha prefix");
		inspector.selectPreset(1);
		check(inspector.fieldEditor(0)->text() == "row1-field0",
		      "switching presets does not overwrite the other draft");
		inspector.selectPreset(0);
		check(inspector.fieldEditor(0)->text() == "Alpha edited" &&
			      inspector.fieldEditor(3)->text() == "Alpha prefix",
		      "unsaved inspector edits survive changing selection");
		inspector.fieldEditor(2)->clear();
		check(inspector.item(0, 2)->text().isEmpty() && inspector.fieldEditor(2)->text().isEmpty(),
		      "Clear removes only the selected draft game link");
		check(inspector.item(1, 2)->text() == "row1-field2", "clearing a game leaves other presets unchanged");
		inspector.listView()->clearSelection();
		check(inspector.currentRow() == -1 && !inspector.fieldEditor(0)->isEnabled(),
		      "current index without selection cannot edit a preset");
		inspector.removeRow(0);
		check(inspector.rowCount() == 1 && inspector.currentRow() == 0,
		      "removing a preset selects its nearest neighbor");
		inspector.removeRow(0);
		check(inspector.currentRow() == -1 && inspector.fieldEditor(1)->text().isEmpty(),
		      "removing final preset clears stale inspector values");
	}
	{
		const auto prefs = temp.filePath("inspector-transactions.ini");
		const auto chosen = temp.filePath("chosen-inspector-folder");
		QDir().mkpath(chosen);
		{
			QSettings settings(prefs, QSettings::IniFormat);
			settings.beginWriteArray("presets", 2);
			for (int row = 0; row < 2; ++row) {
				settings.setArrayIndex(row);
				settings.setValue("name", row ? "Beta" : "Alpha");
				settings.setValue("path", temp.path());
			}
			settings.endArray();
		}
		FolderDock dock(nullptr, prefs, {}, true, [] { return GameSnapshot{{{"GameX.exe", true}}}; });
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		inspector->selectPreset(0);
		inspector->fieldEditor(3)->setText("Unsaved prefix");
		auto *naming = editor;
		setNamingMode(naming, 1);
		inspector->setItem(0, 5, new QStandardItem("custom"));
		inspector->setItem(0, 6, new QStandardItem("{game}_{obs_filename}"));
		check(naming->findChild<QLabel *>("filenamePreview")->text().contains("Unsaved prefix"),
		      "filename preview reads selected inspector draft before saving presets");

		QSettings stored(prefs, QSettings::IniFormat);
		stored.beginReadArray("presets");
		stored.setArrayIndex(0);
		check(stored.value("filenameLabel").toString().isEmpty(),
		      "changing global mode does not commit preset drafts before shared Save");
		stored.endArray();
		editor->findChild<QPushButton *>("browsePreset")->click();
		auto *folderPicker = editor->findChild<QFileDialog *>("presetFolderPicker");
		inspector->selectPreset(1);
		folderPicker->findChild<QLineEdit *>("fileNameEdit")->setText(chosen);
		QMetaObject::invokeMethod(folderPicker, "done", Qt::DirectConnection, Q_ARG(int, QDialog::Accepted));
		check(inspector->item(0, 1)->text() == QDir::toNativeSeparators(chosen) &&
			      inspector->item(1, 1)->text() == temp.path(),
		      "folder picker updates original draft even after selection changes");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		inspector->selectPreset(0);
		editor->findChild<QPushButton *>("linkRunningGame")->click();
		auto *gamePicker = editor->findChild<QDialog *>("runningGamePicker");
		inspector->selectPreset(1);
		gamePicker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		check(inspector->item(0, 2)->text() == "GameX.exe" && inspector->item(1, 2)->text().isEmpty(),
		      "game picker keeps original draft identity after selection changes");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		const auto notCreated = temp.filePath("must-not-create-before-validation");
		inspector->item(0, 1)->setText(notCreated);
		inspector->item(1, 1)->setText("relative/path");
		inspector->selectPreset(0);
		editor->activateWindow();
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		app.processEvents();
		check(editor->focusWidget() == inspector->fieldEditor(1),
		      "validation gives keyboard focus to the invalid inspector field");
		for (int mode : {1, 2}) {
			PluginUi::apply(editor, mode);
			app.processEvents();
			auto *error = inspector->errorLabel();
			error->ensurePolished();
			check(PluginUi::contrastRatio(error->palette().color(QPalette::WindowText),
						      editor->palette().color(QPalette::Window)) >= 4.5,
			      "validation text stays readable after switching appearance");
			const auto match = QRegularExpression("QLineEdit:focus[^}]*border-color: (#[0-9a-fA-F]{6})")
						   .match(editor->styleSheet());
			check(match.hasMatch() &&
				      PluginUi::contrastRatio(QColor(match.captured(1)),
							      editor->palette().color(QPalette::Base)) >= 3.0,
			      "keyboard focus outline has sufficient contrast in light and dark modes");
		}
		check(inspector->currentRow() == 1 && inspector->currentField() == 1 && !QFileInfo::exists(notCreated),
		      "invalid unselected draft receives field focus before any folder creation");
		inspector->fieldEditor(1)->setText(temp.path());
		inspector->fieldEditor(0)->setText("Beta while typing");
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QSettings saved(prefs, QSettings::IniFormat);
		saved.beginReadArray("presets");
		saved.setArrayIndex(1);
		check(saved.value("name").toString() == "Beta while typing",
		      "Save includes focused inspector text without requiring focus loss");
		saved.endArray();
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		inspector = editor->findChild<PresetInspector *>("presetInspector");
		inspector->selectPreset(0);
		editor->findChild<QPushButton *>("browsePreset")->click();
		folderPicker = editor->findChild<QFileDialog *>("presetFolderPicker");
		const auto betaPath = inspector->item(1, 1)->text();
		inspector->removeRow(0);
		folderPicker->findChild<QLineEdit *>("fileNameEdit")->setText(chosen);
		QMetaObject::invokeMethod(folderPicker, "done", Qt::DirectConnection, Q_ARG(int, QDialog::Accepted));
		check(inspector->rowCount() == 1 && inspector->item(0, 1)->text() == betaPath,
		      "picker result for deleted preset does not modify its neighbor");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		inspector->listView()->clearSelection();
		check(inspector->findChild<QLabel *>("presetEmptyState")->text().startsWith("Select a preset"),
		      "no-selection hint does not ask users to add a duplicate preset");
		inspector->selectPreset(0, 3);
		check(inspector->fieldEditor(3)->isEnabled(),
		      "filename field tab order survives clear/reselect reparenting");
		inspector->listView()->clearSelection();
		check(!editor->findChild<QAction *>("removePreset")->isEnabled() &&
			      !editor->findChild<QPushButton *>("usePreset"),
		      "row actions require actual list selection");
		auto *add = editor->findChild<QPushButton *>("addPreset");
		while (inspector->rowCount() < 50)
			add->click();
		check(!add->isEnabled(), "preset limit disables Add at fifty drafts");
		editor->findChild<QAction *>("removePreset")->trigger();
		check(inspector->rowCount() == 49 && add->isEnabled(),
		      "Remove deletes exactly one preset and re-enables Add");
		while (inspector->rowCount())
			editor->findChild<QAction *>("removePreset")->trigger();
		check(!editor->findChild<QPushButton *>("usePreset") &&
			      editor->findChild<QComboBox *>("unmatchedRecordingRule")->isEnabled(),
		      "empty editor keeps global filename settings available and disables use");
		check(inspector->findChild<QLabel *>("presetEmptyState")->isVisible(),
		      "empty inspector explains how to add a preset");
		add->click();
		check(inspector->fieldEditor(3)->isEnabled(),
		      "filename tab order survives deleting final preset and adding first");
		check(!editor->findChild<QComboBox *>("unmatchedRecordingRule")->currentText().isEmpty(),
		      "global filename options scope is exposed without hovering");

		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		const auto prefs = temp.filePath("preview-no-selection.ini");
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.setValue("filenamePreset", true);
			saved.beginWriteArray("presets", 1);
			saved.setArrayIndex(0);
			saved.setValue("name", "Saved preset");
			saved.setValue("path", temp.path());
			saved.setValue("filenameLabel", "STALE_LABEL");
			saved.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		inspector->removeRow(0);
		auto *options = editor;
		check(!options->findChild<QLabel *>("filenamePreview")->text().contains("STALE_LABEL"),
		      "preview never resurrects a deleted draft's saved label");
		check(!inspector->findChild<QWidget *>("presetFilenameRules")->isEnabled(),
		      "preview scope matches empty draft selection");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
	{
		const auto prefs = temp.filePath("single-save.ini");
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		auto *mode = editor->findChild<QComboBox *>("unmatchedRecordingRule");
		auto *save = editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save);
		check(!save->isEnabled(), "save disabled when clean");
		auto *dismiss =
			editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel);
		check(dismiss->text() == "Close", "clean preset editor offers Close");
		editor->findChild<QPushButton *>("addPreset")->click();
		inspector->fieldEditor(0)->setText("Draft preset");
		inspector->fieldEditor(1)->setText(temp.path());
		mode->setCurrentIndex(mode->findData("auto"));
		check(dismiss->text() == "Cancel", "unsaved preset and filename edits offer Cancel");
		check(!QSettings(prefs, QSettings::IniFormat).contains("filenameMode"),
		      "mode stays a draft until Save changes");
		check(QDir().mkpath(prefs), "block preferences destination");
		save->click();
		check(editor->isVisible() && save->isEnabled() && !inspector->errorLabel()->text().isEmpty(),
		      "failed save keeps drafts for retry");
		check(dismiss->text() == "Cancel", "failed save retains Cancel for unsaved edits");
		check(QDir().rmdir(prefs), "remove preferences blocker");
		save->click();
		check(editor->isVisible() && !save->isEnabled() &&
			      QSettings(prefs, QSettings::IniFormat).value("filenameMode").toInt() == 2,
		      "Save changes commits drafts and keeps the clean editor open");
		check(dismiss->text() == "Close", "successful save restores Close without closing the editor");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		setNamingMode(editor, 1);
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(QSettings(prefs, QSettings::IniFormat).value("filenameMode").toInt() == 2,
		      "close discards filename draft");
	}
	{
		const auto prefs = temp.filePath("active-badge.ini");
		const auto a = temp.filePath("active-A"), b = temp.filePath("active-B");
		QDir().mkpath(a);
		QDir().mkpath(b);
		recording = replay = false;
		QSettings stored(prefs, QSettings::IniFormat);
		stored.beginWriteArray("presets", 2);
		for (int row = 0; row < 2; ++row) {
			stored.setArrayIndex(row);
			stored.setValue("name", row ? "B" : "A");
			stored.setValue("path", row ? b : a);
		}
		stored.endArray();
		stored.sync();
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		inspector->selectPreset(1);
		check(inspector->item(0, 0)->data(Qt::UserRole + 1).toBool() &&
			      !inspector->item(1, 0)->data(Qt::UserRole + 1).toBool(),
		      "editing another preset never moves Active badge");
		check(inspector->item(0, 0)->data(Qt::AccessibleTextRole).toString().contains("Active"),
		      "Active badge is announced without relying on color");
		inspector->selectPreset(0);
		check(active(inspector, 0) && !inspector->findChild<QRadioButton *>("presetActivation"),
		      "preset activations reflect actual active destination and saved eligibility");
		QMetaObject::invokeMethod(inspector->listView(), "doubleClicked", Qt::DirectConnection,
					  Q_ARG(QModelIndex, inspector->model()->index(1, 0)));
		check(editor->isVisible() && inspector->currentRow() == 1,
		      "preset activation activates without changing editing selection or closing editor");
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(b),
		      "double-click uses radio activation workflow while editor remains open");
		check(inspector->useButton()->text().endsWith(" and close"), "footer names the active saved preset");
		QMetaObject::invokeMethod(editor->findChild<QTimer *>("activePresetPoll"), "timeout",
					  Qt::DirectConnection);
		check(!inspector->item(0, 0)->data(Qt::UserRole + 1).toBool() &&
			      inspector->item(1, 0)->data(Qt::UserRole + 1).toBool(),
		      "Active badge follows actual destination changes");
		inspector->item(0, 1)->setText(b);
		check(!inspector->item(0, 0)->data(Qt::UserRole + 1).toBool() &&
			      inspector->item(1, 0)->data(Qt::UserRole + 1).toBool(),
		      "draft folder edits do not change confirmed active preset identity");
		inspector->showValidation(2, "Bad game");
		check(!editor->findChild<QToolButton *>("presetOptionsToggle") &&
			      inspector->fieldEditor(2)->isVisible(),
		      "game and filename fields are always visible without disclosure");
		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
	{
		const auto prefs = temp.filePath("save-use-panel.ini");
		const auto target = temp.filePath("saved-and-used/new-folder");
		recording = replay = false;
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		editor->findChild<QPushButton *>("addPreset")->click();
		inspector->fieldEditor(0)->setText("New game");
		inspector->fieldEditor(1)->setText(target);
		check(inspector->useButton()->isEnabled(), "unsaved preset offers explicit save and use");
		check(editor->findChild<QDialogButtonBox *>("presetActions")->buttons().contains(inspector->useButton()),
		      "Use and close is grouped with Save changes and Cancel");
		inspector->useButton()->click();
		check(!editor->isVisible(), "successful dirty activation closes the manager");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		for (int pass = 0; pass < 8; ++pass)
			app.processEvents();
		check(QDir(target).exists() && get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(target),
		      "Save & Use creates saves and activates selected folder");
		check(QSettings(prefs, QSettings::IniFormat).value("presets/1/name").toString() == "New game",
		      "Save & Use persists edits");
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<PresetInspector *>("presetInspector")->fieldEditor(0)->setText("Discarded");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		check(!editor->isVisible() && !editor->findChild<QMessageBox *>("presetClosePrompt"),
		      "Cancel closes without a prompt");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(QSettings(prefs, QSettings::IniFormat).value("presets/1/name").toString() == "New game",
		      "Cancel discards unsaved text");
	}
	{
		const auto prefs = temp.filePath("discard-and-fit.ini");
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		PresetDialog::screenArea = [](const QWidget *) {
			return QRect(100, 50, 1280, 720);
		};
		editor->setFont(QFont("Segoe UI", 15));
		editor->resize(2000, 1400);
		for (int pass = 0; pass < 8; ++pass)
			app.processEvents();
		check(editor->width() <= 1280 && editor->height() <= 720 && editor->minimumHeight() <= 720 &&
			      editor->minimumWidth() <= 1280,
		      "window and minimum dimensions respect available monitor space at large text size");
		check(editor->rect().contains(inspector->geometry()) &&
			      editor->rect().contains(QRect(
				      editor->findChild<QDialogButtonBox *>("presetActions")->mapTo(editor, QPoint()),
				      editor->findChild<QDialogButtonBox *>("presetActions")->size())),
		      "global filename controls and Close stay inside the monitor-bounded window");
		check(QRect(100, 50, 1280, 720).contains(editor->frameGeometry()),
		      "oversized or offscreen geometry is moved onto the available monitor");
		closePresetEditor(editor);
		check(!editor->isVisible(), "Close dismisses clean editor without a prompt");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		PresetDialog::screenArea = [](const QWidget *) {
			return QRect(0, 0, 1920, 1080);
		};
	}
	{
		const auto prefs = temp.filePath("preset activation-recording.ini");
		const auto a = temp.filePath("preset activation-recording-A"),
			   b = temp.filePath("preset activation-recording-B");
		QDir().mkpath(a);
		QDir().mkpath(b);
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.setValue("autoStop", true);
			saved.setValue("autoResumeRecording", true);
			saved.beginWriteArray("presets", 2);
			for (int row = 0; row < 2; ++row) {
				saved.setArrayIndex(row);
				saved.setValue("name", row ? "B" : "A");
				saved.setValue("path", row ? b : a);
			}
			saved.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		recording = replay = false;
		replayOutputAvailable = true;
		replayOutputId = "replay_buffer";
		qint64 tick = 0;
		FolderDock dock(nullptr, prefs, [&] { return tick; }, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		recording = replay = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		const int stops = stopRecordingCalls, starts = startRecordingCalls, replayStops = stopReplayCalls,
			  replayStarts = startReplayCalls;
		inspector->selectPreset(1);
		QPointer<QDialog> activationEditor(editor);
		inspector->useButton()->click();
		check(stopRecordingCalls == stops + 1 && active(inspector, 0) && !active(inspector, 1),
		      "preset activation waits for recording stop and retains confirmed active marker");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		for (int pass = 0; pass < 8; ++pass)
			app.processEvents();
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("operationPoll"), "timeout", Qt::DirectConnection);
		for (int pass = 0; pass < 8; ++pass)
			app.processEvents();
		check(startRecordingCalls == starts + 1 && recordingStartPaths.last() == QDir::toNativeSeparators(b),
		      "preset activation recording handoff resumes only in the new destination");
		recording = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("operationPoll"), "timeout", Qt::DirectConnection);
		if (activationEditor)
			QMetaObject::invokeMethod(activationEditor->findChild<QTimer *>("activePresetPoll"), "timeout",
						  Qt::DirectConnection);
		check(!activationEditor || !activationEditor->isVisible(),
		      "confirmed footer activation closes the preset manager");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		inspector = editor->findChild<PresetInspector *>("presetInspector");
		check(stopReplayCalls == replayStops && startReplayCalls == replayStarts && replay,
		      "preset activation switching never stops or starts replay buffer");
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		check(QDir().rmdir(a), "remove radio target folder for collision fixture");
		QFile collision(a);
		check(collision.open(QIODevice::WriteOnly), "create radio path file collision");
		collision.close();
		inspector->selectPreset(0);
		inspector->useButton()->click();
		check(active(inspector, 1) && !active(inspector, 0) && active(inspector, 1),
		      "failed preset switch retains actual checked state and footer");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
	{
		const QString a = temp.filePath("handoff-A"), b = temp.filePath("handoff-B");
		check(QDir().mkpath(a) && QDir().mkpath(b), "create handoff destinations");
		const QString prefs = temp.filePath("handoff.ini");
		{
			QSettings settings(prefs, QSettings::IniFormat);
			settings.setValue("autoStop", true);
			settings.setValue("autoResumeRecording", true);
			settings.beginWriteArray("presets", 2);
			for (int i = 0; i < 2; ++i) {
				settings.setArrayIndex(i);
				settings.setValue("name", i ? "B" : "A");
				settings.setValue("path", i ? b : a);
				settings.setValue("game", i ? "HandoffB.exe" : "HandoffA.exe");
			}
			settings.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		recording = replay = false;
		qint64 tick = 0;
		GameSnapshot snapshot{{{"HandoffB.exe", true}}, true};
		FolderDock dock(nullptr, prefs, [&] { return tick; }, true, [&] { return snapshot; });
		check(recordingChoice(dock) == "autoResumeRecording",
		      "saved handoff settings load without recording startup");
		auto select = [&](int index) {
			auto *menu = dock.findChild<QPushButton *>("presets")->menu();
			QMetaObject::invokeMethod(menu, "aboutToShow");
			menu->actions()[index]->trigger();
		};
		auto stopped = [&] {
			recording = false;
			event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
			for (int pass = 0; pass < 3; ++pass)
				app.processEvents();
		};
		auto started = [&] {
			recording = true;
			event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
			event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
			app.processEvents();
		};
		auto poll = [&] {
			QMetaObject::invokeMethod(dock.findChild<QTimer *>("operationPoll"), "timeout");
			app.processEvents();
		};
		int starts = startRecordingCalls, stops = stopRecordingCalls;
		const int replayStarts = startReplayCalls, replayStops = stopReplayCalls;
		started();
		replay = true;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED);
		select(1);
		check(stopRecordingCalls == stops + 1 && startRecordingCalls == starts &&
			      get("SimpleOutput", "FilePath") == a,
		      "handoff stops once and retains old directory until STOPPED");
		poll();
		check(stopRecordingCalls == stops + 1, "polling never duplicate-stops a finalizing file");
		stopped();
		check(get("SimpleOutput", "FilePath") == QDir::toNativeSeparators(b) &&
			      startRecordingCalls == starts + 1 &&
			      normalizedFolder(recordingStartPaths.last()) == normalizedFolder(b),
		      "new recording starts only in the committed new destination");
		check(!dock.findChild<QPushButton *>("presets")->isEnabled(),
		      "handoff locked until start is confirmed");
		started();
		poll();
		check(startRecordingCalls == starts + 1, "confirmed recording start is not retried");
		check(startReplayCalls == replayStarts && stopReplayCalls == replayStops && replay,
		      "recording handoff leaves replay running");
		stops = stopRecordingCalls;
		select(1);
		check(stopRecordingCalls == stops, "selecting the current destination does not split recording");
		stopped();
		starts = startRecordingCalls;
		select(0);
		app.processEvents();
		check(startRecordingCalls == starts, "switching while idle never starts recording");
		recordingChoice(dock, "automaticFolderChange");
		started();
		select(1);
		stopped();
		check(startRecordingCalls == starts, "stop-only mode never resumes");
		recordingChoice(dock, "autoResumeRecording");
		recordingChoice(dock, "keepRecording");
		check(recordingChoice(dock) == "keepRecording",
		      "recording choices are exclusive without hidden dependencies");
		started();
		stops = stopRecordingCalls;
		select(0);
		check(stopRecordingCalls == stops, "auto-stop off does not stop a recording");
		stopped();
		recordingChoice(dock, "autoResumeRecording");
		// Cancellation preserves the earlier stop-only picker behavior.
		started();
		dock.findChild<QPushButton *>("chooseFolder")->click();
		stopped();
		auto *picker = dock.findChild<QFileDialog *>();
		check(picker, "handoff picker opens after stop");
		picker->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		app.processEvents();
		poll();
		check(startRecordingCalls == starts, "cancel never resumes recording");
		// Profile changes revoke pending startup before the queued callback can run.
		started();
		select(0);
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGING);
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGED);
		app.processEvents();
		poll();
		check(startRecordingCalls == starts, "profile change cancels recording handoff");
		// Explicitly test one ignored start request, bounded wait and no retries.
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		started();
		select(1);
		stopped();
		check(startRecordingCalls == starts + 1, "resume issues exactly one start request");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		tick += 11000;
		poll();
		check(startRecordingCalls == starts + 1 && dock.toolTip().contains("did not resume"),
		      "resume timeout reports failure without retrying");
		starts = startRecordingCalls;
		recordingChoice(dock, "keepRecording");
		check(dock.findChild<QPushButton *>("chooseFolder")->isEnabled(),
		      "failed STARTING does not leave inactive recording locked");
		recordingChoice(dock, "autoResumeRecording");
		// A manual start while the old file is stopping cancels path mutation.
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		started();
		select(1);
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		poll();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(a) &&
			      startRecordingCalls == starts,
		      "manual recording startup cancels the in-flight folder handoff");
		stopped();
		// Manual picker startup waits for the native dialog's deferred destruction.
		started();
		dock.findChild<QPushButton *>("chooseFolder")->click();
		stopped();
		picker = dock.findChild<QFileDialog *>();
		check(picker, "resume picker opened after recording stop");
		QPointer<QFileDialog> closingPicker = picker;
		picker->findChild<QLineEdit *>("fileNameEdit")->setText(b);
		QMetaObject::invokeMethod(picker, "done", Qt::DirectConnection, Q_ARG(int, QDialog::Accepted));
		app.processEvents();
		check(!closingPicker || startRecordingCalls == starts,
		      "recording does not start while native picker still exists");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		for (int pass = 0; pass < 3; ++pass)
			app.processEvents();
		check(startRecordingCalls == starts + 1, "manual folder selection resumes after picker closes");
		started();
		stopped();
		starts = startRecordingCalls;
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		started();
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPING);
		select(1);
		stopped();
		check(startRecordingCalls == starts, "a recording already stopped by the user is not resumed");
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		// Game-driven handoff uses the same policy, including auto-resume.
		started();
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(true);
		tick += 2000;
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		stopped();
		check(startRecordingCalls == starts + 1 &&
			      normalizedFolder(recordingStartPaths.last()) == normalizedFolder(b),
		      "game switch resumes a stopped recording in its preset");
		started();
		stopped();
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(false);
		check(QSettings(prefs, QSettings::IniFormat).value("autoResumeRecording").toBool(),
		      "auto-resume preference persists");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
	}
	{
		config_t *savedProfile = profile;
		const QString parent = temp.filePath("handoff-unsavable");
		check(QDir().mkpath(parent), "create handoff failure profile parent");
		const QString ini = QDir(parent).filePath("profile.ini");
		profile = config_create(ini.toUtf8().constData());
		check(profile && QFile::remove(ini) && QDir().rmdir(parent), "make handoff profile save fail");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		recording = replay = false;
		{
			FolderDock dock(nullptr, temp.filePath("handoff.ini"), {}, true);
			auto *menu = dock.findChild<QPushButton *>("presets")->menu();
			QMetaObject::invokeMethod(menu, "aboutToShow");
			recording = true;
			event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
			const int starts = startRecordingCalls;
			menu->actions().first()->trigger();
			recording = false;
			event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
			for (int pass = 0; pass < 4; ++pass)
				app.processEvents();
			check(startRecordingCalls == starts && dock.toolTip().contains("Could not save"),
			      "profile-save failure never resumes into an uncommitted directory");
			check(get("SimpleOutput", "FilePath") == temp.path(),
			      "failed handoff restores original directory");
		}
		config_close(profile);
		profile = savedProfile;
	}
	check(startReplayCalls == 0 && stopReplayCalls == 0,
	      "all recording operations preserve replay start/stop control");
	{
		const auto prefs = temp.filePath("preset-only-workspace.ini");
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		editor->findChild<QPushButton *>("addPreset")->click();
		inspector->fieldEditor(0)->setText("Friendly nickname");
		inspector->fieldEditor(1)->setText(temp.path());
		auto *recordingRule = editor->findChild<QComboBox *>("presetRecordingRule");
		auto *replayRule = editor->findChild<QComboBox *>("presetReplayRule");
		check(recordingRule->count() == 4 && replayRule->count() == 4,
		      "each preset output offers OBS, linked game, Auto, and custom naming");
		recordingRule->setCurrentIndex(recordingRule->findData("game"));
		check(editor->findChild<QLabel *>("recordingPatternSource")->text().startsWith("Link a game"),
		      "linked-game mode explains its prerequisite inline");
		inspector->fieldEditor(2)->setText("ExampleGame.exe");
		check(editor->findChild<QLabel *>("filenamePreview")->text().contains("ExampleGame_"),
		      "linked-game name comes from executable rather than preset nickname");
		check(!editor->findChild<QPushButton *>("manageFilenameTemplates"),
		      "shared template manager is absent from the simplified workflow");
		check(replayRule->currentData() == "obs", "recording mode does not change replay rule");
		replayRule->setCurrentIndex(replayRule->findData("custom"));
		editor->findChild<QLineEdit *>("presetReplayPattern")->setText("Replay - {game}");
		check(recordingRule->currentData() == "game", "replay pattern does not change recording rule");
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Cancel)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(Filenames::Settings::decode(
			      QSettings(prefs, QSettings::IniFormat).value("filenameConfig").toByteArray())
			      .presets.isEmpty(),
		      "Cancel discards per-output rules and fallback drafts together");
	}

	{
		const auto prefs = temp.filePath("usability-qa.ini");
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.setValue("filenameMode", 1);
			saved.beginWriteArray("presets", 1);
			saved.setArrayIndex(0);
			saved.setValue("name", "QA preset");
			saved.setValue("path", temp.path());
			saved.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		inspector->setItem(0, 5, new QStandardItem("custom"));
		inspector->setItem(0, 6, new QStandardItem("{game}"));
		auto *customPattern = editor->findChild<QLineEdit *>("presetRecordingPattern");
		editor->activateWindow();
		customPattern->setFocus();
		app.processEvents();
		const auto rows = inspector->rowCount();
		QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
		QApplication::sendEvent(customPattern, &enter);
		check(inspector->rowCount() == rows && editor->isVisible(),
		      "Enter while editing must not create a preset, activate it, or close the manager");
		check(inspector->useButton()->text().startsWith("Save all && use "),
		      "Enter preserves the explicit activation action");
		auto *ruleChoice = editor->findChild<QComboBox *>("presetRecordingRule");
		ruleChoice->setCurrentIndex(ruleChoice->findData("obs"));
		check(!customPattern->isVisible(), "OBS filename choice hides custom editor");
		ruleChoice->setCurrentIndex(ruleChoice->findData("custom"));
		check(customPattern->isVisible(), "custom choice restores independent pattern editor");
		editor->setFont(QFont("Segoe UI", 15));
		app.processEvents();
		auto *caption = inspector->findChild<QLabel *>("presetFilenameLabelLabel");
		check(caption->minimumWidth() >=
			      caption->fontMetrics().horizontalAdvance(QString(caption->text()).remove('&')),
		      "field label widths adapt to large text");
		editor->setFont(QFont("Segoe UI", 10));
		app.processEvents();
		customPattern->setText("{game}");
		customPattern->setCursorPosition(customPattern->text().size());
		auto *insert = customPattern->parentWidget()->findChild<QPushButton *>();
		insert->click();
		app.processEvents();
		auto *menu = editor->findChild<QMenu *>("filenameTokenMenu");
		auto *search = menu->findChild<QLineEdit *>("filenameTokenSearch");
		search->setText("token-that-does-not-exist");
		QApplication::sendEvent(search, &enter);
		check(menu->isVisible() && menu->findChild<QLabel *>("filenameTokenEmpty")->isVisible(),
		      "no-match token search explains itself and Enter has no side effect");
		search->setText("four-digit year");
		QApplication::sendEvent(search, &enter);
		check(customPattern->text() == "{game}%CCYY",
		      "Return inserts the filtered token exactly once at the caret");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		config_set_string(profile, "SimpleOutput", "RecFormat2", "hybrid_mp4");
		config_set_string(profile, "Output", "FilenameFormatting", "Base %CCYY");
		config_set_string(profile, "SimpleOutput", "RecRBPrefix", "Replay");
		auto *replayRule = editor->findChild<QComboBox *>("presetReplayRule");
		replayRule->setCurrentIndex(replayRule->findData("custom"));
		editor->findChild<QLineEdit *>("presetReplayPattern")->setText("{obs_filename}");
		const auto example = editor->findChild<QLabel *>("replayFilenamePreview")->text();
		check(example.contains("Replay Base") && example.endsWith(".mp4"),
		      "preset replay preview uses actual container and replay context");
		auto *workspace = editor->findChild<FilenameWorkspace *>();
		auto *folder = editor->findChild<QComboBox *>("unmatchedFolderSource");
		folder->setCurrentIndex(folder->findData("game"));
		editor->findChild<QLineEdit *>("unmatchedFolderPath")->setText(temp.path());
		auto *timing = editor->findChild<QLabel *>("unmatchedFolderHint");
		check(timing->text().contains("recording starts") && !timing->text().contains(temp.path()),
		      "folder timing stays separate from the elided example path");
		auto *record = editor->findChild<QComboBox *>("unmatchedRecordingRule");
		record->setCurrentIndex(record->findData("auto"));
		auto *replay = editor->findChild<QComboBox *>("unmatchedReplayRule");
		replay->setCurrentIndex(replay->findData("custom"));
		editor->findChild<QLineEdit *>("unmatchedReplayPattern")->setText("{game}_{obs_filename}");
		editor->findChild<QTabWidget *>("settingsTabs")->setCurrentIndex(1);
		app.processEvents();
		const auto *pattern = editor->findChild<QLineEdit *>("unmatchedReplayPattern");
		const auto *preview = editor->findChild<QLabel *>("unmatchedReplayPreview");
		check(pattern->isVisible() &&
			      pattern->mapTo(editor, QPoint()).y() < preview->mapTo(editor, QPoint()).y(),
		      "custom replay pattern is above its preview on the fallback tab");
		for (const auto &exe : {QString(), QString("GameTest.exe")}) {
			workspace->setDetectedExecutable(exe);
			const auto expected = exe.isEmpty() ? "Marathon" : "GameTest";
			for (auto name :
			     {"unmatchedFolderExample", "unmatchedRecordingPreview", "unmatchedReplayPreview"})
				check(editor->findChild<QLabel *>(name)->text().contains(expected),
				      "folder and both filename examples use the same game");
		}

		closePresetEditor(editor);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		const auto prefs = temp.filePath("open-active-preset.ini");
		const auto other = temp.filePath("open-active-B");
		QDir().mkpath(other);
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.beginWriteArray("presets", 2);
			for (int i = 0; i < 2; ++i) {
				saved.setArrayIndex(i);
				saved.setValue("name", i ? "Active B" : "Other A");
				saved.setValue("path", i ? other : temp.path());
			}
			saved.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", other.toUtf8().constData());
		FolderDock dock(nullptr, prefs, {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *inspector = editor->findChild<PresetInspector *>("presetInspector");
		check(inspector->currentRow() == 1 && inspector->useButton()->text().endsWith(" and close"),
		      "opening the manager selects the actual active preset rather than an unrelated first entry");
		for (bool replay : {false, true}) {
			inspector->selectPreset(0);
			auto *choice =
				editor->findChild<QComboBox *>(replay ? "presetReplayRule" : "presetRecordingRule");
			choice->setCurrentIndex(choice->findData("custom"));
			auto *pattern = editor->findChild<QLineEdit *>(replay ? "presetReplayPattern"
									      : "presetRecordingPattern");
			pattern->setText("{invalid_token}");
			inspector->selectPreset(1);
			editor->findChild<QTabWidget *>()->setCurrentIndex(2);
			editor->findChild<QPushButton *>("presetSaveChanges")->click();
			app.processEvents();
			check(inspector->currentRow() == 0 && editor->focusWidget() == pattern && pattern->isVisible(),
			      "invalid pattern returns to the offending preset and output");
			choice->setCurrentIndex(choice->findData("obs"));
			inspector->selectPreset(1);
		}
		inspector->useButton()->click();
		check(!editor->isVisible(), "using the already active preset closes the manager");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		const auto prefs = temp.filePath("deferred-folder.ini");
		const auto a = temp.filePath("deferred-A"), b = temp.filePath("deferred-B"),
			   c = temp.filePath("deferred-C");
		for (const auto &path : {a, b, c})
			QDir().mkpath(path);
		{
			QSettings saved(prefs, QSettings::IniFormat);
			saved.setValue("recordingBehavior", 0);
			saved.beginWriteArray("presets", 3);
			for (int i = 0; i < 3; ++i) {
				saved.setArrayIndex(i);
				saved.setValue("name", QString("Deferred %1").arg(i));
				saved.setValue("path", QStringList{a, b, c}[i]);
				saved.setValue("game", QString("Deferred%1.exe").arg(i));
			}
			saved.endArray();
		}
		config_set_string(profile, "Output", "Mode", "Simple");
		config_set_string(profile, "SimpleOutput", "FilePath", a.toUtf8().constData());
		recording = true;
		replay = true;
		const int stops = stopRecordingCalls, starts = startRecordingCalls, rStops = stopReplayCalls,
			  rStarts = startReplayCalls;
		qint64 tick = 0;
		FolderDock dock(
			nullptr, prefs, [&] { return tick; }, true,
			[] { return GameSnapshot{{{"Deferred1.exe", true}}}; });
		auto scan = [&] {
			tick += 2000;
			QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		};
		auto select = [&](int i) {
			auto *menu = dock.findChild<QPushButton *>("presets")->menu();
			QMetaObject::invokeMethod(menu, "aboutToShow");
			menu->actions()[i]->trigger();
		};
		auto stopped = [&] {
			recording = false;
			event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
			for (int i = 0; i < 5; ++i)
				app.processEvents();
		};
		select(1);
		check(get("SimpleOutput", "FilePath") == a && stopRecordingCalls == stops &&
			      startRecordingCalls == starts,
		      "Keep recording queues a manual preset without stopping or moving its file");
		check(dock.findChild<QLineEdit *>("recordingFolderPath")->toolTip().contains(b),
		      "pending destination is explained in the path tooltip");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPING);
		check(get("SimpleOutput", "FilePath") == a, "deferred switch waits for full recording finalization");
		select(2);
		dock.findChild<QPushButton *>("autoGamePreset")->setChecked(true);
		scan();
		recording = false;
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		scan();
		for (int i = 0; i < 5; ++i)
			app.processEvents();
		scan();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(c),
		      "manual queued destination wins over game detection at stop and remains the manual override");
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(c) &&
			      startRecordingCalls == starts,
		      "last chosen folder applies after stop without starting a recording");
		recording = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		select(1);
		QDir().rmdir(b);
		QFile blocker(b);
		check(blocker.open(QIODevice::WriteOnly), "block queued destination after selection");
		blocker.close();
		stopped();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(c),
		      "queued destination is revalidated after recording stops");
		QFile::remove(b);
		QDir().mkpath(b);
		recording = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		select(1);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		editor->findChild<PresetInspector *>("presetInspector")->removeRow(1);
		editor->findChild<QDialogButtonBox *>("presetActions")->button(QDialogButtonBox::Save)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		stopped();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(c),
		      "removing a queued preset cancels its future folder creation");
		recording = true;
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		select(0);
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGING);
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGED);
		stopped();
		check(normalizedFolder(get("SimpleOutput", "FilePath")) == normalizedFolder(c),
		      "profile changes cancel a pending destination");
		check(stopReplayCalls == rStops && startReplayCalls == rStarts && replay,
		      "deferred switching preserves replay state");
		replay = false;
		event(OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED);
	}

	{
		check(obs_startup("en-US", nullptr, nullptr), "initialize libobs for native replay filename formatter");
		auto *s = replaySettings;
		obs_data_set_string(s, "directory", temp.path().toUtf8().constData());
		obs_data_set_string(s, "format", "Replay %CCYY-%MM-%DD %hh-%mm-%ss");
		obs_data_set_string(s, "extension", "mkv");
		obs_data_set_bool(s, "allow_spaces", true);
		Filenames::Settings naming;
		naming.ids.insert("Game", "g");
		naming.presets.insert("g", {{"obs", {}}, {"custom", "{game} - Clip - {counter}"}});
		auto counter = std::make_shared<std::atomic<quint64>>(1);
		{
			QFile existing(temp.filePath("My Game - Clip - 1.mkv"));
			check(existing.open(QIODevice::WriteOnly), "create replay collision fixture");
			existing.write("original");
			existing.close();
			const auto replayStopsBefore = stopReplayCalls, replayStartsBefore = startReplayCalls;
			ReplayFilenames adapter(replayOutput);
			adapter.update(1, naming, {{"g", temp.path(), {"Game", "My Game", {}}}}, {}, counter);
			calldata_t cd = {};
			calldata_set_ptr(&cd, "output", replayOutput);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")) == "My Game - Clip - 1 (2)",
			      "replay saving resolves current preset pattern before filename generation");
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")) == "My Game - Clip - 2",
			      "rapid saves advance output counter without compounding template");
			adapter.update(2, naming, {}, "OtherGame.exe", counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")).startsWith("OtherGame_Replay "),
			      "unmatched-game fallback preserves original replay prefix");
			adapter.update(2, naming, {{"g", temp.path(), {"Game", "My Game", "Linked.exe"}}},
				       "OtherGame.exe", counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")).startsWith("My Game - Clip - "),
			      "fallback cannot override an active replay preset");
			adapter.update(2, naming,
				       {{"g", temp.filePath("different"), {"Game", "My Game", "OtherGame.exe"}}},
				       "OtherGame.exe", counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")) == "Replay %CCYY-%MM-%DD %hh-%mm-%ss",
			      "a linked game outside its preset does not use unmatched fallback");

			naming.presets["g"].replay = {"auto", {}};
			adapter.update(1, naming, {{"g", temp.path(), {"Nickname", {}, {}}}}, "DetectedGame.exe",
				       counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")).startsWith("DetectedGame_Replay "),
			      "per-preset Auto replay naming uses detected executable without a link or global fallback");
			adapter.update(1, naming, {{"g", temp.path(), {"Nickname", {}, {}}}}, {}, counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")) == "Replay %CCYY-%MM-%DD %hh-%mm-%ss",
			      "Auto replay naming restores OBS format when detection is unavailable");

			naming.unmatchedConfigured = true;
			naming.unmatched = {{"obs", {}}, {"custom", "GeneralReplay_{counter}"}};
			adapter.update(1, naming, {}, {}, counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")).startsWith("GeneralReplay_"),
			      "unmatched custom replay applies without game detection");
			naming.presets["g"].replay = {};
			adapter.update(1, naming, {{"g", temp.path(), {"Game", {}, {}}}}, {}, counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")) == "Replay %CCYY-%MM-%DD %hh-%mm-%ss",
			      "unmatched replay cannot override an active preset OBS rule");
			adapter.update(0, naming, {}, {}, counter);
			signal_handler_signal(replaySignals, "saving", &cd);
			check(QString::fromUtf8(obs_data_get_string(s, "format")) == "Replay %CCYY-%MM-%DD %hh-%mm-%ss",
			      "OBS mode restores original replay format");
			check(stopReplayCalls == replayStopsBefore && startReplayCalls == replayStartsBefore,
			      "filename save hook never stops or starts replay");
			check(existing.open(QIODevice::ReadOnly) && existing.readAll() == "original",
			      "replay collision preserves original media");
			calldata_free(&cd);
		}
	}

	obs_shutdown();
	signal_handler_destroy(replaySignals);
	config_close(profile);
	obs_data_release(replaySettings);
	std::printf("PASS: %d checks\n", checks);
	return 0;
}

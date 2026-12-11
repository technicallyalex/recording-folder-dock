// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include "update-release.hpp"
#include "filename-prefix.hpp"
#include "about-updates.hpp"
#include <util/config-file.h>
#include <obs.h>
#include <QApplication>
#include <QSettings>
#include <QComboBox>
#include <QMenu>
#include <QDialogButtonBox>
#include "preset-inspector.hpp"
#include <QListView>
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
config_t *profile = nullptr;
bool recording = false;
bool replay = false;
obs_data_t *replaySettings = nullptr;
obs_output_t *replayOutput = reinterpret_cast<obs_output_t *>(1);
bool replayOutputAvailable = true;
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
	if (!replayOutputAvailable)
		return nullptr;
	return replayOutput;
}
const char *obs_output_get_id(const obs_output_t *)
{
	return replayOutputId;
}
void obs_output_release(obs_output_t *) {}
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

int main(int argc, char **argv)
{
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
	replaySettings = obs_data_create();
	obs_data_set_string(replaySettings, "format", "Replay %CCYY");

	for (int appearance : {1, 2}) {
		QWidget root;
		root.resize(240, 60);
		PluginUi::StableButton button("Presets", &root);
		button.setObjectName("presets");
		button.setGeometry(10, 10, 200, 32);
		PluginUi::apply(&root, appearance);
		root.show();
		app.processEvents();
		const auto enabledFill = button.grab().toImage().pixelColor(10, 4);
		button.setEnabled(false);
		app.processEvents();
		check(button.grab().toImage().pixelColor(10, 4) == enabledFill,
		      "dock action background remains stable when preset editing disables it");
	}

	check(filenameLabel("Battlefield 6") == "Battlefield 6", "friendly filename label preserved");
	check(filenameLabel("  bad/name:%CCYY?.  ") == "bad_name__CCYY_", "unsafe separators and OBS tokens removed");
	check(filenameLabel("...").isEmpty(), "empty filename label rejected");
	check(recordingFilenameFormat("%CCYY-%MM-%DD", "Battlefield 6", "bf6.exe", true, true) ==
		      "Battlefield 6_%CCYY-%MM-%DD",
	      "preset prefix wins and preserves OBS template");
	check(recordingFilenameFormat("custom/%hh-%mm", "", "bf6.EXE", true, true) == "custom/bf6_%hh-%mm",
	      "fallback preserves template subdirectories and strips executable suffix");
	check(recordingFilenameFormat("original", "Label", "bf6.exe", false, true) == "bf6_original",
	      "fallback works independently of preset mode");
	check(recordingFilenameFormat("original", "", "", true, true) == "original", "no match preserves template");
	check(recordingFilenameFormat("original", "Label", "bf6.exe", false, false) == "original",
	      "disabled preserves template");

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
		about.findChild<QPushButton *>("installUpdate")->click();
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
		auto *automatic = dock.findChild<QPushButton *>("automaticFolderChange");
		auto *choose = dock.findChild<QPushButton *>("chooseFolder");
		check(automatic && !automatic->isChecked(), "automatic mode defaults off");
		auto *resume = dock.findChild<QPushButton *>("autoResumeRecording");
		check(resume && !resume->isChecked() && !resume->isEnabled(),
		      "resume is off and depends on auto-stop by default");
		recording = replay = true;
		dock.refresh();
		check(!choose->isEnabled(), "manual mode remains locked while active");
		automatic->setChecked(true);
		check(choose->isEnabled(), "automatic mode permits choosing while active");
		choose->click();
		check(stopRecordingCalls == 1 && stopReplayCalls == 0, "only recording asked to stop");
		check(!choose->isEnabled() && !automatic->isEnabled(),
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
		automatic->setChecked(false);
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
		dock.findChild<QPushButton *>("automaticFolderChange")->setChecked(true);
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
		check(dock.findChild<QPushButton *>("automaticFolderChange")->isChecked(),
		      "automatic toggle survives restart");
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
		dock.findChild<QPushButton *>("automaticFolderChange")->setChecked(false);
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
		check(!dock.findChild<QPushButton *>("automaticFolderChange")->isChecked(),
		      "disabled toggle survives restart");
		check(QSettings(preferences, QSettings::IniFormat).value("recentPaths").toStringList().value(0).isEmpty(),
		      "history clearing persists");
	}
	{
		FolderDock dock(nullptr, preferences, {}, true);
		auto *automatic = dock.findChild<QPushButton *>("automaticFolderChange");
		check(automatic->text() == "Auto-stop recording", "toggle describes recording only");
		check(!automatic->toolTip().contains("start replay"), "tooltip does not promise replay startup");
		auto *presets = dock.findChild<QPushButton *>("presets")->menu();
		QMetaObject::invokeMethod(presets, "aboutToShow");
		const int starts = startReplayCalls, stops = stopReplayCalls;
		for (bool autoStop : {false, true}) {
			automatic->setChecked(autoStop);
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
		auto *automatic = dock.findChild<QPushButton *>("automaticFolderChange");
		auto *choose = dock.findChild<QPushButton *>("chooseFolder");
		automatic->setChecked(true);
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
		automatic->setChecked(false);
		choose->click();
		picker = dock.findChild<QFileDialog *>();
		check(picker != nullptr, "manual cancel opens picker");
		picker->reject();
		QApplication::processEvents();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		check(startReplayCalls == before, "manual-mode cancel does not start replay");
		automatic->setChecked(true);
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
		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		auto *menu = dock.findChild<QPushButton *>("presets")->menu();
		QMetaObject::invokeMethod(menu, "aboutToShow");
		check(menu->actions().first()->text() == original, "failed save does not change live presets");
		check(QDir().rmdir(preferences) && QFile::rename(backup, preferences), "restore settings destination");
		auto *automatic = dock.findChild<QPushButton *>("automaticFolderChange");
		automatic->setChecked(!automatic->isChecked());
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
			editor->reject();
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
		QTimer::singleShot(1000, &loop, &QEventLoop::quit);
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
		check(!dock.findChild<QPushButton *>("editPresets")->icon().isNull(),
		      "configure presets keeps a visible plus icon");
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		editor->findChild<QPushButton *>("addPreset")->click();
		table->setItem(0, 0, new QStandardItem("Tutorials"));
		table->setItem(0, 1, new QStandardItem("relative/path"));
		auto *use = editor->findChild<QPushButton *>("usePreset");
		check(use->text() == "Save and use selected", "preset action makes save scope explicit");
		use->click();
		check(table->currentRow() == 0 && table->currentField() == 1,
		      "validation selects the invalid path cell");
		auto *errorLabel = editor->findChild<QLabel *>("presetError");
		check(errorLabel->text().contains("Tutorials needs a full folder path"),
		      "validation identifies the preset and correction");
		table->item(0, 1)->setText(temp.path());
		check(errorLabel->text().isEmpty(), "editing clears obsolete validation feedback");
		editor->reject();
	}
	{
		FolderDock dock(nullptr, {}, {}, false);
		check(dock.findChild<QLabel *>("folderAccess")->property("checking").toBool(),
		      "new asynchronous check starts in a neutral pending state");
	}
	{
		const auto observed = runningGames();
		check(observed.supported == gameDetectionSupported(),
		      "native process collector reports sandbox support correctly");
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
		check(qAlpha(confirmed.pixel(12, 5)) > 240, "confirmation indicator has a solid circle");
		check(PluginUi::contrastRatio(QColor("#1d1f26"),
					      PluginUi::readableLink(QColor("#1d1f26"), Qt::blue, Qt::white)) >= 4.5,
		      "dark About links meet text contrast");
		check(PluginUi::contrastRatio(Qt::white,
					      PluginUi::readableLink(Qt::white, QColor("#78b7ff"), Qt::black)) >= 4.5,
		      "light About links meet text contrast");
		check(qAlpha(confirmed.pixel(10, 15)) == 0, "confirmation check is a transparent cutout");
		const auto small = DockIcons::icon(DockIcons::LogoBadge).pixmap(24, 24).toImage();
		const auto large = DockIcons::icon(DockIcons::LogoBadge).pixmap(48, 48).toImage();
		check(qAlpha(small.pixel(1, 12)) > 0 && qAlpha(large.pixel(2, 24)) > 0,
		      "logo badge uses the same proportional surface at both sizes");
	}
	const QString gamePreferences = temp.filePath("game-settings.ini");
	{
		FolderDock dock(nullptr, temp.filePath("unlinked-game.ini"), {}, true,
				[] { return GameSnapshot{{}, true}; });
		auto *button = dock.findChild<QPushButton *>("autoGamePreset");
		auto *help = dock.findChild<QLabel *>("gameSetupHelp");
		check(help->isHidden(), "game setup instructions stay hidden when automatic switching is off");
		button->setChecked(true);
		check(!help->isHidden() && help->text().contains("No games linked"),
		      "enabling automatic switching without links explains setup");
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
		check(dock.width() >= 260 && dock.height() >= 300, "dock rejects unusably small dimensions");
		check(scroll->verticalScrollBar()->maximum() == 0,
		      "normal dock minimum size exposes every main control");
		scroll->ensureWidgetVisible(dock.findChild<QPushButton *>("aboutUpdatesButton"));
		QApplication::processEvents();
		check(scroll->viewport()->rect().contains(
			      dock.findChild<QPushButton *>("aboutUpdatesButton")
				      ->mapTo(scroll->viewport(),
					      dock.findChild<QPushButton *>("aboutUpdatesButton")->rect().center())),
		      "minimum-size dock keeps footer reachable");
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
		for (const auto &name : {"chooseFolder", "presets", "autoGamePreset", "aboutUpdatesButton"}) {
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

		dock.findChild<QPushButton *>("aboutUpdatesButton")->click();
		auto *about = dock.findChild<QDialog *>("aboutUpdates");
		auto *appearance = about->findChild<QComboBox *>("appearanceChoice");
		check(about->findChildren<QDialogButtonBox *>().isEmpty(),
		      "About has no duplicate footer close button");
		for (int mode : {1, 2, 0}) {
			appearance->setCurrentIndex(mode);
			appearance->showPopup();
			QApplication::processEvents();
			auto *view = appearance->view();
			check(PluginUi::contrastRatio(view->palette().color(QPalette::Text),
						      view->palette().color(QPalette::Base)) >= 4.5,
			      "unselected appearance options remain readable in every mode");
			check(PluginUi::contrastRatio(view->palette().color(QPalette::HighlightedText),
						      view->palette().color(QPalette::Highlight)) >= 4.5,
			      "selected appearance option remains readable");
			appearance->hidePopup();
		}
		check(!dock.findChild<QPushButton *>("chooseFolder")->icon().isNull() &&
			      !dock.findChild<QPushButton *>("recents")->icon().isNull(),
		      "dock action and dropdown icons are restored");

		appearance->setCurrentIndex(2);
		check(dock.palette().color(QPalette::Window).lightness() > 128, "custom Light applies to dock");
		check(about->palette().color(QPalette::Window).lightness() > 128, "custom Light applies to dialog");
		appearance->setCurrentIndex(1);
		check(dock.palette().color(QPalette::Window).lightness() < 128,
		      "custom Dark applies independently of host");
		QSettings persisted(temp.filePath("unlinked-game.ini"), QSettings::IniFormat);
		check(persisted.value("appearance").toInt() == 1, "custom appearance persists");
		const auto originalHostPalette = QApplication::palette();
		auto hostPalette = originalHostPalette;
		hostPalette.setColor(QPalette::Window, QColor("#31363b"));
		hostPalette.setColor(QPalette::Base, QColor("#232629"));
		hostPalette.setColor(QPalette::Button, QColor("#454f58"));
		hostPalette.setColor(QPalette::Highlight, QColor("#2f6b89"));
		QApplication::setPalette(hostPalette);
		appearance->setCurrentIndex(0);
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
		appearance->setCurrentIndex(1);
		QApplication::setPalette(originalHostPalette);
		event(OBS_FRONTEND_EVENT_THEME_CHANGED);
		check(dock.palette().color(QPalette::Window).lightness() < 128,
		      "explicit Dark override survives host changes");

		button->setFocus();
		QKeyEvent spaceDown(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
		QKeyEvent spaceUp(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
		QApplication::sendEvent(button, &spaceDown);
		QApplication::sendEvent(button, &spaceUp);
		check(button->isChecked(), "custom switch retains keyboard toggle behavior");
		about->hide();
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
		QToolTip::showText(dock.mapToGlobal(QPoint(0, 0)), automaticGame->toolTip(), automaticGame);
		QWidget *tip = nullptr;
		for (auto *window : QApplication::topLevelWidgets())
			if (window->windowType() == Qt::ToolTip)
				tip = window;
		check(tip && tip->width() < 800 && tip->height() > automaticGame->fontMetrics().height() * 2,
		      "game help renders as a compact multiline tooltip");
		check(automaticGame->accessibleDescription().contains("waits until recording stops"),
		      "game help exposes recording safety to assistive technology");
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
		dock.findChild<QPushButton *>("automaticFolderChange")->setChecked(true);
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
		dock.findChild<QPushButton *>("automaticFolderChange")->setChecked(false);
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
		check(table->columnCount() == 4 && table->item(0, 2)->text() == "GameA.exe",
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
		editor->findChild<QPushButton *>("usePreset")->click();
		check(table->currentRow() == 1 && table->currentField() == 2 &&
			      !editor->findChild<QLabel *>("presetError")->text().isEmpty(),
		      "duplicate game association focuses executable cell");
		editor->reject();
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
		dock.findChild<QPushButton *>("automaticFolderChange")->setChecked(true);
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
		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}

	{
		const auto prefs = temp.filePath("filenames.ini");
		const auto folder = temp.filePath("recording-name-test");
		QDir().mkpath(folder);
		{
			QSettings settings(prefs, QSettings::IniFormat);
			settings.setValue("filenamePreset", true);
			settings.setValue("filenameFallback", true);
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
		GameSnapshot snapshot{{{"bf6.exe", true}}};
		FolderDock dock(nullptr, prefs, {}, true, [&snapshot] { return snapshot; });
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Battlefield 6_%CCYY-%MM-%DD %hh-%mm-%ss",
		      "recording starting supplies prefix with custom label before original format");
		app.processEvents();
		check(get("Output", "FilenameFormatting") == "%CCYY-%MM-%DD %hh-%mm-%ss",
		      "failed start restores original format on next event loop");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting").count("Battlefield 6_") == 1,
		      "repeated starts never compound prefix");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTED);
		check(get("Output", "FilenameFormatting") == "%CCYY-%MM-%DD %hh-%mm-%ss",
		      "started event restores saved format");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting").startsWith("bf6_"),
		      "unconfigured destination uses executable fallback");
		config_set_string(profile, "Output", "FilenameFormatting", "other-plugin-change");
		app.processEvents();
		check(get("Output", "FilenameFormatting") == "other-plugin-change",
		      "does not overwrite a later template edit");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		snapshot.processes.clear();
		QMetaObject::invokeMethod(dock.findChild<QTimer *>("gamePoll"), "timeout");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "other-plugin-change",
		      "exited executable leaves filename unchanged");
		event(OBS_FRONTEND_EVENT_RECORDING_STOPPED);
		config_set_string(profile, "SimpleOutput", "FilePath", folder.toUtf8().constData());
		config_set_default_string(profile, "Output", "FilenameFormatting", "default-format");
		config_remove_value(profile, "Output", "FilenameFormatting");
		event(OBS_FRONTEND_EVENT_RECORDING_STARTING);
		check(get("Output", "FilenameFormatting") == "Battlefield 6_default-format",
		      "default format gets prefix");
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGING);
		check(!config_has_user_value(profile, "Output", "FilenameFormatting") &&
			      get("Output", "FilenameFormatting") == "default-format",
		      "profile switch restores default without adding user override");
		event(OBS_FRONTEND_EVENT_PROFILE_CHANGED);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		check(table->columnCount() == 4 && table->item(0, 3)->text() == "Battlefield 6",
		      "filename label loads in fourth column");
		check(!editor->windowFlags().testFlag(Qt::FramelessWindowHint),
		      "preset manager uses native OBS-style window decoration");
		check(!editor->windowFlags().testFlag(Qt::WindowContextHelpButtonHint),
		      "preset manager omits titlebar context help like OBS dialogs");
		check(!editor->findChild<QWidget *>("presetTitleBar"),
		      "preset manager has no duplicate branded header");

		editor->findChild<QPushButton *>("filenameSettings")->click();
		auto *names = editor->findChild<QDialog *>("filenameEditor");
		check(names && names->findChild<QPushButton *>("filenamePresetToggle")->isChecked(),
		      "filename preferences persist");
		names->resize(440, 240);
		for (int pass = 0; pass < 3; ++pass)
			app.processEvents();
		for (auto *label : names->findChildren<QLabel *>())
			if (label->wordWrap() && !label->text().isEmpty())
				check(label->height() >= label->heightForWidth(label->width()),
				      "narrow filename dialog does not clip help text");

		names->findChild<QPushButton *>("filenamePresetToggle")->click();
		names->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		editor->findChild<QPushButton *>("filenameSettings")->click();
		names = editor->findChild<QDialog *>("filenameEditor");
		check(names->findChild<QPushButton *>("filenamePresetToggle")->isChecked(),
		      "cancel discards filename setting edits");
		names->reject();
		table->item(0, 3)->setText("bad%name");
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		check(editor->isVisible() && !editor->findChild<QLabel *>("presetError")->text().isEmpty(),
		      "unsafe label validation keeps editor open");
		table->item(0, 3)->setText("Renamed game");
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		QSettings persisted(prefs, QSettings::IniFormat);
		persisted.beginReadArray("presets");
		persisted.setArrayIndex(0);
		check(persisted.value("filenameLabel").toString() == "Renamed game",
		      "preset filename labels save atomically");
		persisted.endArray();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		check(editor != nullptr, "preset manager reopens after save");
		editor->findChild<PresetInspector *>("presetInspector")->item(0, 3)->setText("Unsaved edit");
		editor->close();
		check(!editor->isVisible(), "native close dismisses preset manager");
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		check(editor->findChild<PresetInspector *>("presetInspector")->item(0, 3)->text() == "Renamed game",
		      "native close discards unsaved preset edits");
		// The minimal Qt test platform has a tiny virtual screen; use the valid minimum
		// to test persistence without restoreGeometry intentionally clamping an oversized window.
		editor->resize(720, 420);
		app.processEvents();
		const auto rememberedSize = editor->size();
		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		dock.findChild<QPushButton *>("editPresets")->click();
		editor = dock.findChild<QDialog *>("presetEditor");
		check(editor->size() == rememberedSize, "preset window restores size after cancel and reopen");
		check(QSettings(prefs, QSettings::IniFormat).value("presetGeometry").toByteArray().size() > 0,
		      "preset window geometry is persisted to disk");

		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
	{
		FolderDock dock(nullptr, temp.filePath("filenames.ini"), {}, true);
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		check(editor->size() == QSize(720, 420), "preset window size survives a new dock instance");
		editor->reject();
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
		inspector.findChild<QPushButton *>("clearPresetGame")->click();
		check(inspector.item(0, 2)->text().isEmpty() &&
			      !inspector.findChild<QPushButton *>("clearPresetGame")->isEnabled(),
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
		editor->findChild<QPushButton *>("filenameSettings")->click();
		auto *naming = editor->findChild<QDialog *>("filenameEditor");
		naming->findChild<QPushButton *>("filenamePresetToggle")->setChecked(true);
		check(naming->findChild<QLineEdit *>("filenamePreview")->text().startsWith("Unsaved prefix_"),
		      "filename preview reads selected inspector draft before saving presets");
		naming->findChild<QPushButton *>("filenameSave")->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QSettings stored(prefs, QSettings::IniFormat);
		stored.beginReadArray("presets");
		stored.setArrayIndex(0);
		check(stored.value("filenameLabel").toString().isEmpty(),
		      "saving global filename settings does not commit preset drafts");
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
		check(inspector->fieldEditor(3)->nextInFocusChain() == inspector->filenameButton(),
		      "filename field tab order survives clear/reselect reparenting");
		inspector->listView()->clearSelection();
		check(!editor->findChild<QPushButton *>("removePreset")->isEnabled() &&
			      !editor->findChild<QPushButton *>("usePreset")->isEnabled(),
		      "row actions require actual list selection");
		auto *add = editor->findChild<QPushButton *>("addPreset");
		while (inspector->rowCount() < 50)
			add->click();
		check(!add->isEnabled(), "preset limit disables Add at fifty drafts");
		editor->findChild<QPushButton *>("removePreset")->click();
		check(inspector->rowCount() == 49 && add->isEnabled(),
		      "Remove deletes exactly one preset and re-enables Add");
		while (inspector->rowCount())
			editor->findChild<QPushButton *>("removePreset")->click();
		check(!editor->findChild<QPushButton *>("usePreset")->isEnabled() &&
			      editor->findChild<QPushButton *>("filenameSettings")->isEnabled(),
		      "empty editor keeps global filename settings available and disables use");
		check(inspector->findChild<QLabel *>("presetEmptyState")->isVisible(),
		      "empty inspector explains how to add a preset");
		add->click();
		check(inspector->fieldEditor(3)->nextInFocusChain() == inspector->filenameButton(),
		      "filename tab order survives deleting final preset and adding first");
		check(!inspector->filenameButton()->accessibleDescription().isEmpty(),
		      "global filename options scope is exposed without hovering");

		editor->reject();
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
		inspector->filenameButton()->click();
		auto *options = editor->findChild<QDialog *>("filenameEditor");
		check(!options->findChild<QLineEdit *>("filenamePreview")->text().contains("STALE_LABEL"),
		      "preview never resurrects a deleted draft's saved label");
		check(options->findChild<QLabel *>("filenamePreviewScope")->text().contains("no preset selected"),
		      "preview scope matches empty draft selection");
		options->reject();
		editor->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
	{
		PresetInspector inspector(1);
		inspector.setFont(QFont("Segoe UI", 20));
		for (int column = 0; column < 4; ++column)
			inspector.setItem(0, column, new QStandardItem("Long example value"));
		inspector.selectPreset(0);
		inspector.resize(540, 500);
		inspector.show();
		inspector.findChild<QSplitter *>("presetSplitter")->setSizes({150, 360});
		for (int pass = 0; pass < 4; ++pass)
			app.processEvents();
		auto *button = inspector.filenameButton();
		auto *field = inspector.fieldEditor(3);
		check(button->geometry().top() > field->geometry().bottom(),
		      "filename options stack only when narrow large-text fields need space");
		QFocusEvent focus(QEvent::FocusIn, Qt::TabFocusReason);
		QApplication::sendEvent(button, &focus);
		app.processEvents();
		auto *scroll = inspector.findChild<QScrollArea *>("presetDetailsScroll");
		const QRect visibleButton(button->mapTo(scroll->viewport(), QPoint()), button->size());
		check(scroll->viewport()->rect().contains(visibleButton),
		      "keyboard focus scrolls the complete filename button into view");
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
		auto *stop = dock.findChild<QPushButton *>("automaticFolderChange");
		auto *resume = dock.findChild<QPushButton *>("autoResumeRecording");
		check(stop->isChecked() && resume->isChecked() && resume->isEnabled(),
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
		resume->setChecked(false);
		started();
		select(1);
		stopped();
		check(startRecordingCalls == starts, "stop-only mode never resumes");
		resume->setChecked(true);
		stop->setChecked(false);
		check(!resume->isEnabled(), "resume requires auto-stop");
		started();
		stops = stopRecordingCalls;
		select(0);
		check(stopRecordingCalls == stops, "auto-stop off does not stop a recording");
		stopped();
		stop->setChecked(true);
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
		stop->setChecked(false);
		check(dock.findChild<QPushButton *>("chooseFolder")->isEnabled(),
		      "failed STARTING does not leave inactive recording locked");
		stop->setChecked(true);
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
	config_close(profile);
	obs_data_release(replaySettings);
	std::printf("PASS: %d checks\n", checks);
	return 0;
}

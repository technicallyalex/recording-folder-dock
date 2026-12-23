// SPDX-License-Identifier: GPL-2.0-or-later
// Capture the production widgets with isolated sample data, without changing OBS.
#include "folder-dock.hpp"
#include "about-updates.hpp"
#include "dock-icons.hpp"
#include <QJsonDocument>
#include <QFile>
#include <util/config-file.h>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QJsonArray>
#include <QJsonObject>
#include <QDir>
#include <QFont>
#include <QMenu>
#include <QLineEdit>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QSettings>
#include <QLabel>
#include "preset-inspector.hpp"
#include "preset-dialog.hpp"
#include <QListView>
#include <QComboBox>
#include <QTabWidget>
#include <QRadioButton>
#include "filename-workspace.hpp"
#include <QAbstractItemView>
#include <QTemporaryDir>
#include <QToolTip>
#include <QKeyEvent>
#include <QEnterEvent>
#include <QPainter>
#include <QTabWidget>
#include <QFocusEvent>
#include <QSplitter>
#include <QScrollArea>
#include <QScrollBar>
#include <cstdio>

namespace {
config_t *profile = nullptr;
}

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
	return false;
}
bool obs_frontend_replay_buffer_active(void)
{
	return false;
}
obs_output_t *obs_frontend_get_replay_buffer_output(void)
{
	return nullptr;
}
void obs_frontend_recording_stop(void) {}
void obs_frontend_recording_start(void) {}
void obs_frontend_replay_buffer_stop(void) {}
void obs_frontend_replay_buffer_start(void) {}
void obs_frontend_add_event_callback(obs_frontend_event_cb, void *) {}
void obs_frontend_remove_event_callback(obs_frontend_event_cb, void *) {}
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	PresetDialog::screenArea = [](const QWidget *) {
		return QRect(0, 0, 1920, 1080);
	};
	if (argc != 2) {
		std::fprintf(stderr, "Usage: folder-dock-screenshots OUTPUT_DIRECTORY\n");
		return 1;
	}
	app.setStyle("Fusion");
	if (qEnvironmentVariableIsSet("RFD_THEME_LOGO_PALETTES")) {
		QFile input(qEnvironmentVariable("RFD_THEME_LOGO_PALETTES"));
		if (!input.open(QIODevice::ReadOnly))
			return 1;
		const auto rows = QJsonDocument::fromJson(input.readAll()).array();
		QPixmap board(880, 120 + rows.size() * 100);
		board.fill(QColor("#f4f4f4"));
		QPainter painter(&board);
		painter.setFont(QFont("Segoe UI", 12));
		painter.setPen(QColor("#222222"));
		painter.drawText(24, 32, "OBS built-in theme palettes · original 28px logo · no outline");
		painter.setFont(QFont("Segoe UI", 10));
		painter.drawText(
			24, 58,
			"Colors from installed OBS 33 theme files. Palette comparison, not full OBS screenshots.");
		painter.drawText(350, 92, "Original charcoal");
		painter.drawText(610, 92, "Adaptive background");
		int y = 110;
		for (const auto &item : rows) {
			const auto row = item.toObject();
			auto color = [](QString value) {
				if (value.startsWith("rgb(")) {
					const auto values = value.mid(4, value.size() - 5).split(',');
					return QColor(values[0].toInt(), values[1].toInt(), values[2].toInt());
				}
				return QColor(value);
			};
			const auto background = color(row["background"].toString());
			painter.fillRect(QRect(12, y, 856, 92), background);
			painter.setPen(color(row["text"].toString()));
			painter.drawText(28, y + 36, row["name"].toString());
			painter.drawText(28, y + 62, background.name());
			auto palette = app.palette();
			palette.setColor(QPalette::Window, Qt::white);
			app.setPalette(palette);
			painter.drawPixmap(400, y + 32, DockIcons::icon(DockIcons::Logo).pixmap(28, 28));
			palette.setColor(QPalette::Window, background);
			app.setPalette(palette);
			if (background.lightness() < 128) {
				painter.setPen(Qt::NoPen);
				painter.setBrush(QColor("#e2e4e9"));
				painter.drawRoundedRect(QRectF(656, y + 28, 36, 36), 4, 4);
			}
			painter.drawPixmap(660, y + 32, DockIcons::icon(DockIcons::Logo).pixmap(28, 28));
			y += 100;
		}
		painter.end();
		QDir().mkpath(QString::fromLocal8Bit(argv[1]));
		return board.save(QDir(QString::fromLocal8Bit(argv[1])).filePath("obs-theme-logo-comparison.png")) ? 0
														   : 1;
	}

	app.setFont(QFont("Segoe UI", qEnvironmentVariableIntValue("RFD_CAPTURE_FONT_SIZE") > 0
					      ? qEnvironmentVariableIntValue("RFD_CAPTURE_FONT_SIZE")
					      : 10));
	QPalette palette;
	palette.setColor(QPalette::Window, QColor("#1d1f26"));
	palette.setColor(QPalette::WindowText, QColor("#e1e1e1"));
	palette.setColor(QPalette::Base, QColor("#272a33"));
	palette.setColor(QPalette::AlternateBase, QColor("#323540"));
	palette.setColor(QPalette::Text, QColor("#e1e1e1"));
	palette.setColor(QPalette::Button, QColor("#323540"));
	palette.setColor(QPalette::ButtonText, QColor("#e1e1e1"));
	palette.setColor(QPalette::Highlight, QColor("#284cb8"));
	palette.setColor(QPalette::HighlightedText, Qt::white);
	const bool light = qEnvironmentVariableIsSet("RFD_SCREENSHOT_LIGHT");
	if (light) {
		palette.setColor(QPalette::Window, QColor("#f5f5f5"));
		palette.setColor(QPalette::WindowText, QColor("#202124"));
		palette.setColor(QPalette::Base, Qt::white);
		palette.setColor(QPalette::Text, QColor("#202124"));
		palette.setColor(QPalette::Button, QColor("#e8e8e8"));
		palette.setColor(QPalette::ButtonText, QColor("#202124"));
	}
	app.setPalette(palette);
	QString style("QPushButton { padding: 7px 12px; border: 1px solid #464b59; border-radius: 4px; }"
		      "QPushButton:checked { background: #284cb8; border-color: #476bd7; color: white; }"
		      "QLineEdit { padding: 7px; border: 1px solid #464b59; border-radius: 4px; }"
		      "QMenu { padding: 6px; border: 1px solid #464b59; }"
		      "QMenu::item { padding: 8px 20px; }"
		      "QHeaderView::section { background: #323540; padding: 7px; border: 0; }"
		      "QTableWidget { gridline-color: #464b59; }");
	if (light)
		style.replace("#464b59", "#858585").replace("#323540", "#e8e8e8");
	app.setStyleSheet(style);
	QTemporaryDir temp;
	const QDir output(QString::fromLocal8Bit(argv[1]));
	if (!temp.isValid() || !QDir().mkpath(output.absolutePath()))
		return 1;
	if (config_open(&profile, temp.filePath("profile.ini").toUtf8().constData(), CONFIG_OPEN_ALWAYS) !=
	    CONFIG_SUCCESS)
		return 1;
	// Read/write state uses a temporary fixture; displayed sample paths are portable.
	const QString sampleRoot = "D:/Game Capture";
	const QString current = QDir(sampleRoot).filePath("Test 1");
	config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
	const QString settingsFile = temp.filePath("settings.ini");
	{
		QSettings settings(settingsFile, QSettings::IniFormat);
		settings.setValue("autoGame", true);
		settings.setValue("autoStop", false);
		settings.setValue("dockCompact", qEnvironmentVariableIsSet("RFD_CAPTURE_COMPACT"));
		settings.setValue("recentPaths", QStringList{current, QDir(sampleRoot).filePath("Test 2"),
							     QDir(sampleRoot).filePath("Highlights")});
		settings.beginWriteArray("presets", 3);
		const QStringList names{"Game capture", "Highlights", "Tutorials"};
		for (int i = 0; i < names.size(); ++i) {
			settings.setArrayIndex(i);
			settings.setValue("name", names[i]);
			if (i == 0)
				settings.setValue("game", "ExampleGame.exe");
			settings.setValue("filenameLabel", "Example Game");
			settings.setValue("path", i == 0 ? current : QDir(sampleRoot).filePath(names[i]));
		}
		settings.endArray();
		settings.sync();
	}
	bool ok = true;
	{
		FolderDock dock(nullptr, settingsFile, {}, true, [] {
			return GameSnapshot{{{"[System Process]", false},
					     {"svchost.exe", false},
					     {"ExampleGame.exe", false},
					     {"AnotherGame.exe", false}},
					    true};
		});
		// Sample presets must never trigger automatic folder changes on the host.
		dock.findChild<QTimer *>("gamePoll")->stop();
		dock.resize(360, 300);
		dock.show();
		QApplication::processEvents();
		dock.findChild<QLineEdit *>("recordingFolderPath")->setText(QDir::toNativeSeparators(current));
		dock.findChild<QPushButton *>("presets")->setText("Game capture");
		auto capture = [&output, &ok](QWidget *widget, const QString &name) {
			if (qobject_cast<QDialog *>(widget))
				widget->activateWindow();
			for (int pass = 0; pass < 8; ++pass)
				QApplication::processEvents();
			ok = widget->grab().save(output.filePath(name + ".png")) && ok;
		};
		dock.resize(dock.minimumWidth(), dock.minimumHeight());
		QApplication::processEvents();
		capture(&dock, "dock-overview");
		if (!dock.property("rfdCompactDock").toBool()) {
			dock.resize(400, dock.minimumHeight());
			QApplication::processEvents();
			dock.resize(400, dock.minimumHeight());
			capture(&dock, "dock-standard");
		}
		if (!dock.property("rfdCompactDock").toBool()) {
			dock.resize(900, dock.minimumHeight());
			capture(&dock, "dock-wide");
			dock.resize(dock.minimumWidth(), dock.minimumHeight());
			capture(&dock, "dock-narrow");
		}
		// Production controls, isolated synthetic pointer states; never click output actions.
		const int stateWidth = dock.width();
		QPixmap states(stateWidth * 3, 1000);
		states.fill(dock.palette().color(QPalette::Window));
		QPainter statePainter(&states);
		statePainter.setPen(dock.palette().color(QPalette::WindowText));
		for (int column = 0; column < 3; ++column)
			statePainter.drawText(QRect(column * stateWidth, 0, stateWidth - 10, 24), Qt::AlignCenter,
					      QStringList{"Normal", "Hover", "Pressed"}[column]);
		int stateY = 28;
		for (const auto &name : {"chooseFolder", "openFolder", "editPresets", "presets", "recents",
					 "autoGamePreset", "aboutUpdatesButton"}) {
			auto *control = dock.findChild<QPushButton *>(name);
			const bool enabled = control->isEnabled();
			control->setEnabled(true);
			control->clearFocus();
			for (int column = 0; column < 3; ++column) {
				control->setAttribute(Qt::WA_UnderMouse, column != 0);
				QEnterEvent enter(QPointF(5, 5), QPointF(5, 5),
						  QPointF(control->mapToGlobal(QPoint(5, 5))));
				QEvent leave(QEvent::Leave);
				QApplication::sendEvent(control, column ? static_cast<QEvent *>(&enter) : &leave);
				control->setDown(column == 2);
				statePainter.drawPixmap(column * stateWidth + 5, stateY, control->grab());
			}
			control->setDown(false);
			control->setAttribute(Qt::WA_UnderMouse, false);
			QEvent leave(QEvent::Leave);
			QApplication::sendEvent(control, &leave);
			control->setEnabled(enabled);
			stateY += control->height() + 12;
		}
		statePainter.end();
		ok = states.copy(0, 0, states.width(), qMin(states.height(), stateY))
			     .save(output.filePath("dock-interaction-states.png")) &&
		     ok;

		dock.findChild<QPushButton *>("aboutUpdatesButton")->click();
		auto *about = static_cast<AboutUpdates *>(dock.findChild<QDialog *>("aboutUpdates"));
		capture(about, "about");
		QJsonObject asset{
			{"name", "recording-folder-dock-9.0.0-windows-x64.zip"},
			{"browser_download_url",
			 "https://github.com/technicallyalex/recording-folder-dock/releases/download/v9.0.0/recording-folder-dock-9.0.0-windows-x64.zip"},
			{"digest", "sha256:" + QString(64, 'a')}};
		about->preview(
			{{"tag_name", "v9.0.0"},
			 {"assets", QJsonArray{asset}},
			 {"body",
			  "Design fixture: example update\n\n• Improved game detection\n• Preset editor fixes"}});
		capture(about, "update-available");
		about->preview(
			{{"tag_name", "v1.6.0"}, {"body", "Automatic game presets and a refined preset manager."}});
		about->hide();
		dock.findChild<QLineEdit *>("recordingFolderPath")->setText(QDir::toNativeSeparators(current));
		const int captureWidth = qEnvironmentVariableIntValue("RFD_CAPTURE_WIDTH");
		dock.resize(captureWidth > 0 ? captureWidth : 300, 420);
		capture(&dock, "dock-compact");
		dock.resize(240, 180);
		capture(&dock, "dock-short");
		auto *dockScroll = dock.findChild<QScrollArea *>("dockScrollArea");
		dockScroll->ensureWidgetVisible(dock.findChild<QPushButton *>("aboutUpdatesButton"));
		capture(&dock, "dock-short-footer");
		dock.resize(captureWidth > 0 ? captureWidth : 300, 420);
		dockScroll->verticalScrollBar()->setValue(0);
		for (const auto &name : {"autoGamePreset"}) {
			auto *button = dock.findChild<QPushButton *>(name);
			QToolTip::showText(button->mapToGlobal(QPoint(0, 0)), button->toolTip(), button);
			for (auto *window : QApplication::topLevelWidgets())
				if (window->windowType() == Qt::ToolTip)
					ok = window->grab().save(
						     output.filePath(QString::fromLatin1(name) + "-tooltip.png")) &&
					     ok;
		}
		QToolTip::hideText();
		std::printf("Compact dock actual width: %d; minimum hint: %d\n", dock.width(),
			    dock.minimumSizeHint().width());
		dock.resize(360, 620);
		auto *notice = dock.findChild<QWidget *>("dockNotice");
		dock.findChild<QLabel *>("dockNoticeText")
			->setText("Recording did not resume. Check the OBS output error and start recording manually.");
		notice->show();
		dock.resize(520, 650);
		capture(&dock, "dock-error");
		notice->hide();
		dock.resize(360, 620);
		auto *recent = dock.findChild<QPushButton *>("recents")->menu();
		QMetaObject::invokeMethod(recent, "aboutToShow");
		recent->ensurePolished();
		recent->resize(recent->sizeHint());
		capture(recent, "recents");
		auto *presets = dock.findChild<QPushButton *>("presets")->menu();
		QMetaObject::invokeMethod(presets, "aboutToShow");
		presets->ensurePolished();
		presets->resize(presets->sizeHint());
		capture(presets, "preset-menu");
		dock.findChild<QPushButton *>("editPresets")->click();
		auto *editor = dock.findChild<QDialog *>("presetEditor");
		if (!editor)
			return 1;
		editor->findChild<PresetInspector *>("presetInspector")->expandOptions();
		auto *fixture = editor->findChild<PresetInspector *>("presetInspector");
		fixture->setItem(0, 5, new QStandardItem("game"));
		fixture->setItem(0, 7, new QStandardItem("custom"));
		fixture->setItem(0, 8, new QStandardItem("{game} - Highlight - %CCYY-%MM-%DD %hh-%mm-%ss"));

		// Displayed paths are samples; drive the badge fixture without touching real folders.
		editor->findChild<QTimer *>("activePresetPoll")->stop();
		editor->findChild<PresetInspector *>("presetInspector")->setActiveFolder(current);
		editor->resize(1040, 660);
		capture(editor, "presets");
		auto *tabs = editor->findChild<QTabWidget *>("settingsTabs");
		tabs->setCurrentIndex(2);
		capture(editor, "general");
		editor->findChild<QPushButton *>("ignoredApplications")->click();
		auto *firstSelection = editor->findChild<QDialog *>("ignoredApplicationsSelection");
		capture(firstSelection, "ignored-first-open");
		auto *firstChoices = firstSelection->findChild<QListWidget *>("ignoredApplicationsChoices");
		if (qEnvironmentVariableIsSet("RFD_CAPTURE_EXCLUSIONS_AUDIT")) {
			firstSelection->reject();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			auto *fullPanel = editor->findChild<QDialog *>("ignoredApplicationsEditor");
			capture(fullPanel, "ignored-first-cancel-panel");
			fullPanel->reject();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			editor->findChild<QPushButton *>("ignoredApplications")->click();
			firstSelection = editor->findChild<QDialog *>("ignoredApplicationsSelection");
			firstChoices = firstSelection->findChild<QListWidget *>("ignoredApplicationsChoices");
		}
		if (firstChoices->count())
			firstChoices->item(0)->setCheckState(Qt::Checked);
		capture(firstSelection, "ignored-first-open-selected");
		if (qEnvironmentVariableIsSet("RFD_CAPTURE_EXCLUSIONS_AUDIT")) {
			const auto originalFont = firstSelection->font();
			firstSelection->setFont(QFont("Segoe UI", 15));
			for (auto *child : firstSelection->findChildren<QWidget *>())
				child->setFont(QFont("Segoe UI", 15));
			firstSelection->resize(360, 240);
			capture(firstSelection, "ignored-first-open-large-text");
			firstSelection->setFont(originalFont);
			for (auto *child : firstSelection->findChildren<QWidget *>())
				child->setFont(originalFont);
		}
		firstSelection->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		auto *ignored = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		capture(ignored, "ignored-applications");
		if (qEnvironmentVariableIsSet("RFD_CAPTURE_EXCLUSIONS_AUDIT")) {
			QJsonObject audit;
			auto *entries = ignored->findChild<QListWidget *>("ignoredApplicationsList");
			entries->setCurrentRow(0);
			entries->setFocus();
			capture(ignored, "ignored-selected");
			QJsonArray traversal;
			for (int step = 0; step < 7; ++step) {
				auto *focused = QApplication::focusWidget();
				if (!focused)
					break;
				const auto *button = qobject_cast<QPushButton *>(focused);
				traversal.append(button ? button->text() : focused->objectName());
				QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
				QApplication::sendEvent(focused, &tab);
			}
			audit.insert("tabOrder", traversal);
			audit.insert("textColor", ignored->palette().color(QPalette::WindowText).name());
			audit.insert("background", ignored->palette().color(QPalette::Window).name());
			audit.insert("selectionText", entries->palette().color(QPalette::HighlightedText).name());
			audit.insert("selectionBackground", entries->palette().color(QPalette::Highlight).name());
			const auto originalFont = ignored->font();
			ignored->setFont(QFont("Segoe UI", 15));
			for (auto *child : ignored->findChildren<QWidget *>())
				child->setFont(QFont("Segoe UI", 15));
			ignored->resize(360, 240);
			capture(ignored, "ignored-small-large-text");
			if (auto *help = ignored->findChild<QLabel *>(QString(), Qt::FindDirectChildrenOnly)) {
				audit.insert("largeTextHelpHeight", help->height());
				audit.insert("largeTextHelpRequiredHeight", help->heightForWidth(help->width()));
				audit.insert("largeTextPointSize", help->font().pointSize());
			}
			QFile evidence(output.filePath("ignored-design-metrics.json"));
			if (evidence.open(QIODevice::WriteOnly))
				evidence.write(QJsonDocument(audit).toJson());
			ignored->setFont(originalFont);
			for (auto *child : ignored->findChildren<QWidget *>())
				child->setFont(originalFont);
			ignored->resize(500, 380);
			entries->selectAll();
			ignored->findChild<QPushButton *>("removeIgnoredApplication")->click();
			capture(ignored, "ignored-empty");
			editor->findChild<FilenameWorkspace *>()->setIgnoredApplications({"AnotherGame.exe"});
			ignored->reject();
			QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			editor->findChild<QPushButton *>("ignoredApplications")->click();
			ignored = editor->findChild<QDialog *>("ignoredApplicationsEditor");
		}
		ignored->findChild<QPushButton *>("addIgnoredApplication")->click();
		auto *applicationPicker = ignored->findChild<QDialog *>("ignoredApplicationPicker");
		capture(applicationPicker, "ignore-application-picker");
		if (qEnvironmentVariableIsSet("RFD_CAPTURE_EXCLUSIONS_AUDIT")) {
			auto *choices = applicationPicker->findChild<QComboBox *>("runningGameList");
			choices->showPopup();
			if (auto *popup = QApplication::activePopupWidget())
				capture(popup, "ignore-running-choices");
			choices->hidePopup();
			choices->setEditText("C:/Applications/Browser.exe");
			capture(applicationPicker, "ignore-invalid-path");
			choices->setEditText("AnotherGame.exe");
			capture(applicationPicker, "ignore-duplicate-entry");
			applicationPicker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			capture(ignored, "ignored-after-duplicate");
			ignored->findChild<QPushButton *>("addIgnoredApplication")->click();
			applicationPicker = ignored->findChild<QDialog *>("ignoredApplicationPicker");
			// The accepted picker is deleted later; select the newly visible dialog.
			for (auto *candidate : ignored->findChildren<QDialog *>("ignoredApplicationPicker"))
				if (candidate->isVisible())
					applicationPicker = candidate;
			choices = applicationPicker->findChild<QComboBox *>("runningGameList");
			choices->setEditText("MyBackgroundApplication.exe");
			applicationPicker->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
			applicationPicker = nullptr;
			capture(ignored, "ignored-after-add");
		}
		if (applicationPicker)
			applicationPicker->reject();
		ignored->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		tabs->setCurrentIndex(0);
		editor->resize(editor->minimumSize());
		capture(editor, "presets-minimum");
		tabs->setCurrentIndex(1);
		capture(editor, "without-preset");

		auto *unmatchedRecording = editor->findChild<QComboBox *>("unmatchedRecordingRule");
		auto *unmatchedReplay = editor->findChild<QComboBox *>("unmatchedReplayRule");
		auto *unmatchedFolderSource = editor->findChild<QComboBox *>("unmatchedFolderSource");
		unmatchedFolderSource->setCurrentIndex(unmatchedFolderSource->findData("custom"));
		editor->findChild<QLineEdit *>("unmatchedFolderPath")->setText("D:/Game Capture/Other games");
		unmatchedRecording->setCurrentIndex(unmatchedRecording->findData("auto"));
		unmatchedReplay->setCurrentIndex(unmatchedReplay->findData("custom"));
		editor->findChild<QLineEdit *>("unmatchedReplayPattern")
			->setText("{game}_Highlights_%CCYY-%MM-%DD_{counter}");
		capture(editor, "without-preset-options");
		unmatchedFolderSource->setCurrentIndex(unmatchedFolderSource->findData("game"));
		editor->findChild<QLineEdit *>("unmatchedFolderPath")
			->setText(QDir::toNativeSeparators(
#ifdef Q_OS_WIN
				"D:/Recordings"
#else
				"/home/obsqa/Recordings"
#endif
				));
		capture(editor, "unmatched-game-folders");
		unmatchedFolderSource->setCurrentIndex(unmatchedFolderSource->findData("current"));
		unmatchedRecording->setCurrentIndex(unmatchedRecording->findData("obs"));
		unmatchedReplay->setCurrentIndex(unmatchedReplay->findData("obs"));
		tabs->setCurrentIndex(0);

		const auto savedLabel = fixture->item(0, 3)->text();
		const auto linkedGame = fixture->item(0, 2)->text();
		fixture->item(0, 2)->setText({});
		fixture->item(0, 3)->setText({});
		fixture->setItem(0, 5, new QStandardItem("auto"));
		fixture->setItem(0, 7, new QStandardItem("auto"));
		editor->findChild<FilenameWorkspace *>("filenameSettingsPanel")
			->setDetectedExecutable("DetectedGame.exe");
		capture(editor, "preset-auto-naming");
		fixture->item(0, 2)->setText(linkedGame);
		fixture->item(0, 3)->setText(savedLabel);
		fixture->setItem(0, 5, new QStandardItem("game"));
		fixture->setItem(0, 7, new QStandardItem("custom"));

		auto *longExample = editor->findChild<PresetInspector *>("presetInspector");
		const auto savedPath = longExample->item(0, 1)->text();
		const auto savedGame = longExample->item(0, 2)->text();
		longExample->fieldEditor(1)->setText("D:/Game Capture/ARC Raiders/Ranked sessions/Squad highlights");
		longExample->fieldEditor(2)->clear();
		capture(editor, "presets-long-path");
		longExample->item(0, 1)->setText(savedPath);
		longExample->item(0, 2)->setText(savedGame);

		editor->resize(1040, 850);
		capture(editor, "presets-tall");
		editor->resize(760, 620);
		capture(editor, "presets-narrow");
		auto *compactInspector = editor->findChild<PresetInspector *>("presetInspector");
		auto *splitter = compactInspector->findChild<QSplitter *>("presetSplitter");
		const auto oldSplitter = splitter->saveState();
		splitter->setSizes({310, 360});
		for (int pass = 0; pass < 3; ++pass)
			QApplication::processEvents();
		compactInspector->focusField(3);
		capture(editor, "presets-compact-filename-focus");
		splitter->restoreState(oldSplitter);

		editor->resize(1040, 660);

		auto *presetCells = editor->findChild<PresetInspector *>("presetInspector");
		presetCells->selectPreset(0, 3);
		presetCells->focusField(3);
		capture(editor, "preset-cell-focused");
		presetCells->fieldEditor(3)->selectAll();
		capture(editor, "preset-cell-editing");

		capture(editor, "recording-filenames");

		editor->findChild<QPushButton *>("linkRunningGame")->click();
		auto *gamePicker = editor->findChild<QDialog *>("runningGamePicker");
		if (!gamePicker)
			return 1;
		capture(gamePicker, "game-picker");
		auto *applicationList = gamePicker->findChild<QComboBox *>("runningGameList");
		applicationList->showPopup();
		capture(applicationList->view(), "game-applications");
		applicationList->hidePopup();
		gamePicker->reject();
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		auto *table = editor->findChild<PresetInspector *>("presetInspector");
		table->item(2, 1)->setText("Tutorials");
		editor->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
		capture(editor, "preset-validation");
		table->setRowCount(25);
		for (int row = 3; row < 25; ++row) {
			table->setItem(row, 0, new QStandardItem(QString("Game preset %1").arg(row + 1)));
			table->setItem(row, 1, new QStandardItem("D:/Game Capture/Example"));
		}
		table->selectPreset(2);
		capture(editor, "presets-scrolling");
		editor->done(QDialog::Rejected);
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		config_set_string(profile, "SimpleOutput", "FilePath", temp.filePath("offline").toUtf8().constData());
		dock.refresh();
		dock.findChild<QLineEdit *>("recordingFolderPath")
			->setText(QDir::toNativeSeparators("E:/Game Capture/Offline drive"));
		capture(&dock, "unavailable");
	}
	config_close(profile);
	return ok ? 0 : 1;
}

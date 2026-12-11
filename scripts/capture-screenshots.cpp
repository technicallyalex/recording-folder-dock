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
#include <QDir>
#include <QFont>
#include <QMenu>
#include <QLineEdit>
#include <QPalette>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QLabel>
#include "preset-inspector.hpp"
#include <QListView>
#include <QComboBox>
#include <QAbstractItemView>
#include <QTemporaryDir>
#include <QToolTip>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QSplitter>
#include <QScrollArea>
#include <QScrollBar>
#include <cstdio>

namespace {
config_t *profile = nullptr;
}

extern "C" {
config_t *obs_frontend_get_profile_config(void) { return profile; }
bool obs_frontend_streaming_active(void) { return false; }
bool obs_frontend_virtualcam_active(void) { return false; }
bool obs_frontend_recording_active(void) { return false; }
bool obs_frontend_replay_buffer_active(void) { return false; }
obs_output_t *obs_frontend_get_replay_buffer_output(void) { return nullptr; }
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
  if (argc != 2) {
    std::fprintf(stderr, "Usage: folder-dock-screenshots OUTPUT_DIRECTORY\n");
    return 1;
  }
  app.setStyle("Fusion");
  if (qEnvironmentVariableIsSet("RFD_THEME_LOGO_PALETTES")) {
    QFile input(qEnvironmentVariable("RFD_THEME_LOGO_PALETTES"));
    if (!input.open(QIODevice::ReadOnly)) return 1;
    const auto rows = QJsonDocument::fromJson(input.readAll()).array();
    QPixmap board(880, 120 + rows.size() * 100);
    board.fill(QColor("#f4f4f4"));
    QPainter painter(&board);
    painter.setFont(QFont("Segoe UI", 12));
    painter.setPen(QColor("#222222"));
    painter.drawText(24, 32, "OBS built-in theme palettes · original 28px logo · no outline");
    painter.setFont(QFont("Segoe UI", 10));
    painter.drawText(24, 58, "Colors from installed OBS 33 theme files. Palette comparison, not full OBS screenshots.");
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
    return board.save(QDir(QString::fromLocal8Bit(argv[1])).filePath("obs-theme-logo-comparison.png")) ? 0 : 1;
  }

  app.setFont(QFont("Segoe UI", qEnvironmentVariableIntValue("RFD_CAPTURE_FONT_SIZE") > 0 ? qEnvironmentVariableIntValue("RFD_CAPTURE_FONT_SIZE") : 10));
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
  if (!temp.isValid() || !QDir().mkpath(output.absolutePath())) return 1;
  if (config_open(&profile, temp.filePath("profile.ini").toUtf8().constData(), CONFIG_OPEN_ALWAYS) != CONFIG_SUCCESS)
    return 1;
  // Read/write state uses a temporary fixture; displayed sample paths are portable.
  const QString sampleRoot = "D:/Game Capture";
  const QString current = QDir(sampleRoot).filePath("Test 1");
  config_set_string(profile, "SimpleOutput", "FilePath", temp.path().toUtf8().constData());
  const QString settingsFile = temp.filePath("settings.ini");
  {
    QSettings settings(settingsFile, QSettings::IniFormat);
    settings.setValue("autoStop", true);
    settings.setValue("recentPaths", QStringList{current, QDir(sampleRoot).filePath("Test 2"), QDir(sampleRoot).filePath("Highlights")});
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
	  dock.resize(360, 620);
	  dock.show();
	  QApplication::processEvents();
	  dock.findChild<QLineEdit *>("recordingFolderPath")->setText(QDir::toNativeSeparators(current));
	  auto capture = [&output, &ok](QWidget *widget, const QString &name) {
		  if (qobject_cast<QDialog *>(widget)) widget->activateWindow();
		  for (int pass = 0; pass < 3; ++pass) QApplication::processEvents();
		  ok = widget->grab().save(output.filePath(name + ".png")) && ok;
	  };
	  capture(&dock, "dock");
	  dock.findChild<QPushButton *>("aboutUpdatesButton")->click();
	  auto *about = static_cast<AboutUpdates *>(dock.findChild<QDialog *>("aboutUpdates"));
	  capture(about, "about");
	  auto *appearanceChoice = about->findChild<QComboBox *>("appearanceChoice");
	  appearanceChoice->setCurrentIndex(2);
	  appearanceChoice->showPopup();
	  capture(appearanceChoice->view(), "appearance-light-options");
	  appearanceChoice->hidePopup();
	  capture(about, "about-light");
	  appearanceChoice->setCurrentIndex(1);
	  appearanceChoice->showPopup();
	  capture(appearanceChoice->view(), "appearance-dark-options");
	  appearanceChoice->hidePopup();
	  appearanceChoice->setCurrentIndex(0);
	  QJsonObject asset{{"name", "recording-folder-dock-9.0.0-windows-x64.zip"},
		{"browser_download_url", "https://github.com/technicallyalex/recording-folder-dock/releases/download/v9.0.0/recording-folder-dock-9.0.0-windows-x64.zip"},
		{"digest", "sha256:" + QString(64, 'a')}};
	  about->preview({{"tag_name", "v9.0.0"}, {"assets", QJsonArray{asset}},
		{"body", "Design fixture: example update\n\n• Improved game detection\n• Preset editor fixes"}});
	  capture(about, "update-available");
	  about->preview({{"tag_name", "v1.6.0"}, {"body", "Automatic game presets and a refined preset manager."}});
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
	  for (const auto &name : {"autoGamePreset", "automaticFolderChange"}) {
		  auto *button = dock.findChild<QPushButton *>(name);
		  QToolTip::showText(button->mapToGlobal(QPoint(0, 0)), button->toolTip(), button);
		  for (auto *window : QApplication::topLevelWidgets())
			  if (window->windowType() == Qt::ToolTip)
				  ok = window->grab().save(output.filePath(QString::fromLatin1(name) + "-tooltip.png")) && ok;
	  }
	  QToolTip::hideText();
	  std::printf("Compact dock actual width: %d; minimum hint: %d\n", dock.width(),
		      dock.minimumSizeHint().width());
	  dock.resize(360, 620);
	  auto *notice = dock.findChild<QWidget *>("dockNotice");
	  dock.findChild<QLabel *>("dockNoticeText")
		  ->setText("Replay did not restart. Check Replay Buffer in OBS Output Settings and any output error.");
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
	  editor->resize(960, 420);
	  capture(editor, "presets");
	  auto *longExample = editor->findChild<PresetInspector *>("presetInspector");
	  const auto savedPath = longExample->item(0, 1)->text();
	  const auto savedGame = longExample->item(0, 2)->text();
	  longExample->fieldEditor(1)->setText("D:/Game Capture/ARC Raiders/Ranked sessions/Squad highlights");
	  longExample->fieldEditor(2)->clear();
	  capture(editor, "presets-long-path");
	  longExample->item(0, 1)->setText(savedPath);
	  longExample->item(0, 2)->setText(savedGame);

	  editor->resize(960, 650);
	  capture(editor, "presets-tall");
	  editor->resize(720, 420);
	  capture(editor, "presets-narrow");
	  auto *compactInspector = editor->findChild<PresetInspector *>("presetInspector");
	  auto *splitter = compactInspector->findChild<QSplitter *>("presetSplitter");
	  const auto oldSplitter = splitter->saveState();
	  splitter->setSizes({310, 360});
	  for (int pass = 0; pass < 3; ++pass) QApplication::processEvents();
	  compactInspector->filenameButton()->setFocus();
	  QFocusEvent focusOptions(QEvent::FocusIn, Qt::TabFocusReason);
	  QApplication::sendEvent(compactInspector->filenameButton(), &focusOptions);
	  capture(editor, "presets-compact-filename-focus");
	  splitter->restoreState(oldSplitter);

	  editor->resize(960, 420);

	  auto *presetCells = editor->findChild<PresetInspector *>("presetInspector");
	  presetCells->selectPreset(0, 3);
	  presetCells->focusField(3);
	  capture(editor, "preset-cell-focused");
	  presetCells->fieldEditor(3)->selectAll();
	  capture(editor, "preset-cell-editing");

	  editor->findChild<QPushButton *>("filenameSettings")->click();
	  auto *filenameEditor = editor->findChild<QDialog *>("filenameEditor");
	  filenameEditor->findChild<QPushButton *>("filenamePresetToggle")->setChecked(true);
	  capture(filenameEditor, "recording-filenames");
	  filenameEditor->reject();
	  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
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
	  editor->findChild<QPushButton *>("usePreset")->click();
	  capture(editor, "preset-validation");
	  table->setRowCount(25);
	  for (int row = 3; row < 25; ++row) {
		  table->setItem(row, 0, new QStandardItem(QString("Game preset %1").arg(row + 1)));
		  table->setItem(row, 1, new QStandardItem("D:/Game Capture/Example"));
	  }
	  table->selectPreset(2);
	  capture(editor, "presets-scrolling");
	  editor->reject();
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

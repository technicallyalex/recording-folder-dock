// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs-module.h>
#include "folder-dock.hpp"
#include "localization.hpp"
#include "plugin-support.h"
#include <QCoreApplication>
#include <memory>
#include <QFileInfo>
#include <QDir>

OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("Recording Folder Dock contributors")
OBS_MODULE_USE_DEFAULT_LOCALE("recording-folder-dock", "en-US")

namespace {
constexpr const char *DockId = "recording-folder-dock";
QPointer<FolderDock> dock;
std::unique_ptr<Localization::ObsTranslator> translator;
} // namespace

MODULE_EXPORT const char *obs_module_name(void)
{
	return "Recording Folder Dock";
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Choose the recording destination from an OBS dock.";
}

bool obs_module_load(void)
{
	blog(LOG_INFO, "[recording-folder-dock] Version %s loaded", PLUGIN_VERSION);
	return true;
}

void obs_module_post_load(void)
{
	if (!obs_frontend_get_main_window())
		return;
	translator = std::make_unique<Localization::ObsTranslator>([](const QByteArray &key) {
		const char *value = nullptr;
		return obs_module_get_string(key.constData(), &value) && value ? QString::fromUtf8(value) : QString();
	});
	QCoreApplication::installTranslator(translator.get());
	char *configPath = obs_module_config_path("settings.ini");
	const QString settingsFile = QString::fromUtf8(configPath ? configPath : "");
	bfree(configPath);
	if (!settingsFile.isEmpty())
		QDir().mkpath(QFileInfo(settingsFile).absolutePath());
	const QString modulePath = QString::fromUtf8(obs_get_module_binary_path(obs_current_module()));
	QString helper = QFileInfo(modulePath).absoluteDir().filePath("rfd-filesystem-helper");
#ifdef Q_OS_WIN
	helper += ".exe";
#endif
	dock = new FolderDock(nullptr, settingsFile, {}, false, {}, helper);
	if (!obs_frontend_add_dock_by_id(
		    DockId, QCoreApplication::translate("FolderDock", "Recording Folder").toUtf8().constData(),
		    dock.data())) {
		delete dock.data();
		blog(LOG_WARNING, "[recording-folder-dock] Could not register dock");
	}
}

void obs_module_unload(void)
{
	if (dock) {
		obs_frontend_remove_dock(DockId);
		// remove_dock may defer deletion; destroy our widget while module code is loaded.
		delete dock.data();
	}
	if (translator) {
		QCoreApplication::removeTranslator(translator.get());
		translator.reset();
	}
}

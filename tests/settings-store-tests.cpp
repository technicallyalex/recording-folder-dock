// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings-store.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>

namespace {
void check(bool condition, const char *message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}

QByteArray contents(const QString &path)
{
	QFile file(path);
	check(file.open(QIODevice::ReadOnly), "read original settings");
	return file.readAll();
}
} // namespace

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir temporary;
	check(temporary.isValid(), "create isolated test directory");
	const QString path = temporary.filePath("settings.ini");
	{
		QSettings about(path, QSettings::IniFormat);
		about.setValue("appearance", "dark");
		about.setValue("checkUpdates", false);
		about.setValue("reopenAfterUpdate", true);
		about.setValue("lastUpdateCheck", "2026-12-11T12:34:56Z");
		about.setValue("future/opaque", QByteArray("future-value"));
		// Deliberately leave About's edits pending: the helper must sync before merging.
		check(saveSettingsAtomically(path, [](QSettings &settings) { settings.setValue("autoStop", true); }),
		      "save toggle");
		check(about.value("autoStop").toBool(), "live About settings see dock save");
		check(!about.value("checkUpdates").toBool(), "pending About choice survives toggle save");
		check(saveSettingsAtomically(path,
					     [](QSettings &settings) {
						     settings.beginWriteArray("presets", 2);
						     settings.setArrayIndex(0);
						     settings.setValue("name", "Old first");
						     settings.setArrayIndex(1);
						     settings.setValue("name", "Stale second");
						     settings.endArray();
					     },
					     {"presets"}),
		      "save presets");
		check(saveSettingsAtomically(path,
					     [](QSettings &settings) {
						     settings.beginWriteArray("presets", 1);
						     settings.setArrayIndex(0);
						     settings.setValue("name", "New first");
						     settings.setValue("path", "C:/Recordings");
						     settings.endArray();
					     },
					     {"presets"}),
		      "replace shorter preset array");
		about.sync();
		check(!about.contains("presets/2/name"), "live cache drops stale preset rows");
		check(about.value("presets/1/name").toString() == "New first", "live cache sees replaced preset");
		about.setValue("appearance", "light");
		check(saveSettingsAtomically(path,
					     [](QSettings &settings) {
						     settings.setValue("recentPaths",
								       QStringList{"C:/Recordings", "D:/Clips"});
					     }),
		      "save history after About edit");
		check(saveSettingsAtomically(path,
					     [](QSettings &settings) { settings.setValue("future/sameSize", "AA"); }),
		      "seed same-size setting");
		check(saveSettingsAtomically(path,
					     [](QSettings &settings) { settings.setValue("future/sameSize", "BB"); }),
		      "replace setting without changing file size");
		check(about.value("future/sameSize").toString() == "BB",
		      "live cache sees same-size atomic replacement");
	}
	{
		QSettings reloaded(path, QSettings::IniFormat);
		reloaded.sync();
		check(reloaded.value("appearance").toString() == "light", "appearance survives all saves and reload");
		check(reloaded.contains("checkUpdates") && !reloaded.value("checkUpdates").toBool(),
		      "update preference survives reload");
		check(reloaded.value("reopenAfterUpdate").toBool(), "reopen preference survives reload");
		check(reloaded.value("lastUpdateCheck").toString() == "2026-12-11T12:34:56Z",
		      "update timestamp survives reload");
		check(reloaded.value("future/opaque").toByteArray() == "future-value",
		      "unknown future key survives reload");
		check(reloaded.value("recentPaths").toStringList() == QStringList{"C:/Recordings", "D:/Clips"},
		      "history persists");
		check(reloaded.value("presets/size").toInt() == 1 && !reloaded.contains("presets/2/name"),
		      "shorter array persists without stale rows");
	}
	const QByteArray original = contents(path);
	QString error;
	{
		QSettings live(path, QSettings::IniFormat);
		check(!saveSettingsAtomically(
			      path,
			      [](QSettings &settings) {
				      settings.setValue("appearance", "must not escape staging");
				      check(QDir().mkpath(settings.fileName()), "block staging with a directory");
			      },
			      {}, &error),
		      "report failed staging");
		check(!error.isEmpty(), "staging failure explains error");
		check(live.value("appearance").toString() == "light", "failed save leaves live cache untouched");
		check(contents(path) == original, "failed staging leaves original file untouched");
	}
	// A file as parent is an OS-independent deterministic write failure.
	check(!saveSettingsAtomically(
		      path + "/blocked.ini", [](QSettings &settings) { settings.setValue("autoStop", false); }, {},
		      &error),
	      "report unwritable settings destination");
	check(!error.isEmpty(), "failed save explains error");
	check(contents(path) == original, "failed save leaves original file untouched");
	std::puts("Settings preservation tests passed.");
	return 0;
}

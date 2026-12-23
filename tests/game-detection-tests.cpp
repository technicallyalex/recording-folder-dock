// SPDX-License-Identifier: GPL-2.0-or-later
#include "game-detection.hpp"
#include "game-folders.hpp"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (app.arguments().contains("--scan")) {
		const auto snapshot = runningGames(true);
		QJsonArray names;
		for (const auto &process : snapshot.processes)
			names.append(process.executable);
		puts(QJsonDocument(QJsonObject{{"supported", snapshot.supported},
					       {"names", names},
					       {"detected", detectedGameExecutable(snapshot)}})
			     .toJson(QJsonDocument::Compact)
			     .constData());
		return snapshot.supported ? 0 : 2;
	}
	int failures = 0;
	const auto check = [&failures](bool value, const char *message) {
		if (!value) {
			fprintf(stderr, "FAIL: %s\n", message);
			++failures;
		}
	};
	QByteArray data("RFD1\n");
	data.append("/games/Native Game").append('\0').append('\0');
	data.append("/usr/bin/wine64").append('\0').append("Z:\\games\\Game.exe").append('\0');
	data.append("/usr/libexec/helper").append('\0').append('\0');
	data.append("/usr/bin/pipewire").append('\0').append('\0');
	data.append("\nEND\n");
	const auto all = hostGameSnapshot(data, false);
	check(all.supported && all.processes.size() == 4, "complete host response is parsed");
	check(all.processes.value(0).executable == "Native Game", "spaces remain intact");
	check(all.processes.value(1).executable == "Game.exe", "Wine command identifies the game");
	check(all.processes.value(1).imagePath.isEmpty(), "Wine host paths are not used as sandbox paths");
	const auto filtered = hostGameSnapshot(data, true);
	check(filtered.processes.size() == 2, "system helpers are filtered from the picker");
	check(!hostGameSnapshot(data.left(data.size() - 1), false).supported, "truncated output is rejected");
	check(!hostGameSnapshot("permission denied", false).supported, "errors cannot become game names");
	check(!hostGameSnapshot("RFD1\nbad\nEND\n", false).supported, "malformed fields are rejected");
	check(hostGameSnapshot("RFD1\n\nEND\n", false).supported, "empty host list is valid");
	const QList<QPair<QString, QString>> presets{{"Game", "/recordings"}};
	check(matchGamePreset(filtered, presets, {{"Game", "Game.exe"}}).preset == 0,
	      "host game snapshot activates its linked preset");
	check(detectedGameExecutable(filtered) == "Game.exe", "unique Wine game is detected without a preset");
	GameSnapshot candidates{{{"A", false, {}, true, true}, {"B", false, {}, true, true}}, true};
	check(detectedGameExecutable(candidates).isEmpty(), "multiple candidates never pick an arbitrary game");
	candidates.processes[1].foreground = true;
	check(detectedGameExecutable(candidates) == "B", "foreground game takes priority");
	const GameSnapshot browserAndGame{{{"Browser.exe", true, {}, true, true}, {"Game.exe", false, {}, true, true}},
					  true};
	const auto safe = filterGameApplications(browserAndGame, {"Browser.exe"});
	check(detectedGameExecutable(safe) == "Game.exe",
	      "ignored foreground application cannot hide a real game candidate");
	check(matchGamePreset(safe, presets, {{"Game", "Browser.exe"}}).preset < 0,
	      "ignored executables cannot activate linked presets automatically");
	check(detectedGameExecutable(filterGameApplications({{{"Browser.exe", true}}, true}, {"Browser.exe"})).isEmpty(),
	      "ignored applications cannot supply detected names");
	check(!filterGameApplications({{}, false}, {}).supported, "filter preserves unsupported detection state");
	check(validGameExecutable("Game Client.exe") && !validGameExecutable("C:/Apps/browser.exe") &&
		      !validGameExecutable("browser*.exe") && !validGameExecutable("bad\nname"),
	      "ignore entries accept executable basenames, not paths, globs, or control characters");
#ifdef Q_OS_WIN
	const auto windows = qEnvironmentVariable("SystemRoot");
	const GameSnapshot systemApps{{{"SeArChHoSt.EXE", true},
				       {"StartMenuExperienceHost.exe", true},
				       {"Widgets.exe", true},
				       {"Example.exe", true, windows + "/System32/Example.exe"},
				       {"Other.exe", true, windows.toLower() + "\\SystemApps\\Other.exe"}},
				      true};
	for (const auto &process : systemApps.processes)
		check(!selectableGameApplication(process), "system apps are excluded from the picker");
	check(detectedGameExecutable(systemApps).isEmpty() &&
		      filterGameApplications(systemApps, {}).processes.isEmpty(),
	      "system apps cannot supply recording or replay names");
	check(!matchGamePreset(systemApps, presets, {{"Game", "SearchHost.exe"}}).anyRunning,
	      "an old SearchHost link cannot activate a preset");
	check(selectableGameApplication({"Game.exe", true, windows + "Games/Game.exe"}) &&
		      selectableGameApplication({"Game.exe", true, "C:/Program Files/WindowsApps/Game/Game.exe"}),
	      "similar directory names and Microsoft Store games remain eligible");
	auto gameAndSearch = systemApps;
	gameAndSearch.processes.append({"Game.exe", false, "D:/Games/Game.exe"});
	check(matchGamePreset(gameAndSearch, presets, {{"Game", "Game.exe"}}).preset == 0,
	      "a background linked game remains eligible while Windows Search has focus");
	check(filterGameApplications(browserAndGame, {"BROWSER.EXE"}).processes.size() == 1,
	      "Windows exclusions match case insensitively");
#else
	check(filterGameApplications(browserAndGame, {"BROWSER.EXE"}).processes.size() == 2,
	      "Linux exclusions preserve executable case sensitivity");
#endif
	const auto parent = QDir(QDir::tempPath()).filePath("rfd-auto-folder");
	check(gameFolderPath(parent, "Game.exe") == QDir(parent).filePath("Game"),
	      "executable names create game subfolders");
	check(gameFolderPath(parent, "../escape.exe") == QDir(parent).filePath("escape"),
	      "names cannot traverse the parent");
	check(gameFolderPath(parent, "CON.exe") == QDir(parent).filePath("_CON"),
	      "Windows device names are safe across platforms");
	check(gameFolderPath(parent, "..exe").isEmpty(), "empty dot names create no folder");
	check(gameFolderPath("relative", "Game.exe").isEmpty(), "parent must be absolute");
	check(isGameFolderPath(parent, QDir(parent).filePath("Game")) &&
		      !isGameFolderPath(parent, parent + "-other/Game") &&
		      !isGameFolderPath(parent, QDir(parent).filePath("Game/nested")),
	      "only direct children are automatic game folders");
	return failures ? 1 : 0;
}

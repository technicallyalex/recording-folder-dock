// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QString>
#include <QHash>

struct RunningGame {
	QString executable;
	bool foreground = false;
	QString imagePath;
	bool userApplication = true;
};
struct GameSnapshot {
	QList<RunningGame> processes;
	bool supported = true;
};
struct GameMatch {
	int preset = -1;
	bool anyRunning = false;
};
QString gameExecutableKey(const QString &name);
GameSnapshot runningGames(bool applicationsOnly = false);
bool selectableGameApplication(const RunningGame &process);
GameMatch matchGamePreset(const GameSnapshot &snapshot, const QList<QPair<QString, QString>> &presets,
			  const QHash<QString, QString> &games);
bool gameDetectionSupported();

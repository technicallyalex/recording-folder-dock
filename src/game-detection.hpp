// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QString>
#include <QHash>

struct RunningGame {
	QString executable;
	bool foreground = false;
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
GameSnapshot runningGames();
GameMatch matchGamePreset(const GameSnapshot &snapshot, const QList<QPair<QString, QString>> &presets,
			  const QHash<QString, QString> &games);
bool gameDetectionSupported();

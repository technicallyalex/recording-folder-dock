// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QHash>
#include <QStringList>

struct RunningGame {
	QString executable;
	bool foreground = false;
	QString imagePath;
	bool userApplication = true;
	bool gameCandidate = false;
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
GameSnapshot runningGames(bool applicationsOnly = false, const QStringList *trackedBackground = nullptr);
bool selectableGameApplication(const RunningGame &process);
GameMatch matchGamePreset(const GameSnapshot &snapshot, const QList<QPair<QString, QString>> &presets,
			  const QHash<QString, QString> &games);
bool gameDetectionSupported();
GameSnapshot hostGameSnapshot(const QByteArray &data, bool applicationsOnly);
QString detectedGameExecutable(const GameSnapshot &snapshot);
bool validGameExecutable(const QString &name);
GameSnapshot filterGameApplications(const GameSnapshot &snapshot, const QStringList &ignored);

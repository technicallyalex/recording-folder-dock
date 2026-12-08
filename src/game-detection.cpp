// SPDX-License-Identifier: GPL-2.0-or-later
#include "game-detection.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#endif

QString gameExecutableKey(const QString &name)
{
	auto key = name.trimmed();
#ifdef Q_OS_WIN
	key = key.toCaseFolded();
#endif
	return key;
}

bool gameDetectionSupported()
{
#if defined(Q_OS_LINUX)
	// Do not escape the sandbox or ask for blanket host permissions.
	return !QFileInfo::exists("/.flatpak-info");
#elif defined(Q_OS_WIN)
	return true;
#else
	return false;
#endif
}

GameSnapshot runningGames()
{
	GameSnapshot result;
	result.supported = gameDetectionSupported();
	if (!result.supported)
		return result;
#ifdef Q_OS_WIN
	DWORD foregroundPid = 0;
	GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE) {
		result.supported = false;
		return result;
	}
	PROCESSENTRY32W entry{};
	entry.dwSize = sizeof(entry);
	if (Process32FirstW(snapshot, &entry)) {
		do {
			if (entry.th32ProcessID == GetCurrentProcessId())
				continue;
			const auto name = QString::fromWCharArray(entry.szExeFile);
			if (!name.isEmpty())
				result.processes.append({name, entry.th32ProcessID == foregroundPid});
		} while (Process32NextW(snapshot, &entry));
	} else {
		result.supported = false;
	}
	CloseHandle(snapshot);
#elif defined(Q_OS_LINUX)
	for (const auto &pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		bool numeric = false;
		pid.toULongLong(&numeric);
		if (!numeric)
			continue;
		auto executable = QFileInfo(QFileInfo("/proc/" + pid + "/exe").symLinkTarget()).fileName();
		// Proton/Wine shares a host loader; argv[0] identifies the actual Windows game.
		QFile command("/proc/" + pid + "/cmdline");
		if (executable.startsWith("wine", Qt::CaseInsensitive) && command.open(QIODevice::ReadOnly)) {
			const auto first =
				QString::fromLocal8Bit(command.read(4096).split('\0').value(0)).replace('\\', '/');
			if (first.endsWith(".exe", Qt::CaseInsensitive))
				executable = QFileInfo(first).fileName();
		}
		if (!executable.isEmpty())
			result.processes.append({executable, false});
	}
#endif
	return result;
}

GameMatch matchGamePreset(const GameSnapshot &snapshot, const QList<QPair<QString, QString>> &presets,
			  const QHash<QString, QString> &games)
{
	GameMatch result;
	if (!snapshot.supported)
		return result;
	QSet<int> running, foreground;
	for (int i = 0; i < presets.size(); ++i) {
		const auto key = gameExecutableKey(games.value(presets[i].first));
		if (key.isEmpty())
			continue;
		for (const auto &process : snapshot.processes) {
			if (gameExecutableKey(process.executable) != key)
				continue;
			running.insert(i);
			if (process.foreground)
				foreground.insert(i);
		}
	}
	result.anyRunning = !running.isEmpty();
	// Never pick an arbitrary preset if more than one linked game is running.
	if (foreground.size() == 1)
		result.preset = *foreground.begin();
	else if (running.size() == 1)
		result.preset = *running.begin();
	return result;
}

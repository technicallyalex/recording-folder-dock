// SPDX-License-Identifier: GPL-2.0-or-later
#include "game-detection.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#ifdef Q_OS_LINUX
#include <unistd.h>
#endif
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

bool selectableGameApplication(const RunningGame &process)
{
	const auto name = gameExecutableKey(process.executable);
	if (!process.userApplication || name.isEmpty() || name.startsWith('['))
		return false;
	static const QSet<QString> helpers{"system",
					   "idle",
					   "system idle process",
					   "registry",
					   "memory compression",
					   "svchost.exe",
					   "csrss.exe",
					   "lsass.exe",
					   "services.exe",
					   "smss.exe",
					   "wininit.exe",
					   "winlogon.exe",
					   "dwm.exe",
					   "conhost.exe",
					   "dllhost.exe",
					   "runtimebroker.exe",
					   "aggregatorhost.exe",
					   "fontdrvhost.exe",
					   "systemd",
					   "dbus-daemon",
					   "dbus-broker",
					   "pipewire",
					   "wireplumber",
					   "pulseaudio",
					   "ssh-agent",
					   "gpg-agent"};
	return !helpers.contains(name.toCaseFolded());
}

GameSnapshot runningGames(bool applicationsOnly)
{
	GameSnapshot result;
	result.supported = gameDetectionSupported();
	if (!result.supported)
		return result;
#ifdef Q_OS_WIN
	QSet<DWORD> applicationPids;
	if (applicationsOnly) {
		EnumWindows(
			[](HWND window, LPARAM data) -> BOOL {
				if (!IsWindowVisible(window) || GetWindowTextLengthW(window) == 0 ||
				    (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
					return TRUE;
				DWORD pid = 0;
				GetWindowThreadProcessId(window, &pid);
				reinterpret_cast<QSet<DWORD> *>(data)->insert(pid);
				return TRUE;
			},
			reinterpret_cast<LPARAM>(&applicationPids));
	}
	wchar_t windowsDirectory[MAX_PATH]{};
	GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
	const auto systemRoot = QDir::fromNativeSeparators(QString::fromWCharArray(windowsDirectory)) + '/';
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
			RunningGame process{name, entry.th32ProcessID == foregroundPid};
			if (applicationsOnly) {
				if (!applicationPids.contains(entry.th32ProcessID) ||
				    !selectableGameApplication(process))
					continue;
				HANDLE handle =
					OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
				if (!handle)
					continue;
				QString image(32768, Qt::Uninitialized);
				DWORD size = DWORD(image.size());
				const bool found = QueryFullProcessImageNameW(
					handle, 0, reinterpret_cast<wchar_t *>(image.data()), &size);
				CloseHandle(handle);
				if (!found)
					continue;
				image.resize(int(size));
				process.imagePath = QDir::fromNativeSeparators(image);
				if (process.imagePath.startsWith(systemRoot, Qt::CaseInsensitive))
					continue;
			}
			if (!name.isEmpty())
				result.processes.append(process);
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
		if (applicationsOnly && QFileInfo("/proc/" + pid).ownerId() != uint(geteuid()))
			continue;
		QString imagePath = QFileInfo("/proc/" + pid + "/exe").symLinkTarget();
		auto executable = QFileInfo(imagePath).fileName();
		// Proton/Wine shares a host loader; argv[0] identifies the actual Windows game.
		QFile command("/proc/" + pid + "/cmdline");
		if (executable.startsWith("wine", Qt::CaseInsensitive) && command.open(QIODevice::ReadOnly)) {
			const auto first =
				QString::fromLocal8Bit(command.read(4096).split('\0').value(0)).replace('\\', '/');
			if (first.endsWith(".exe", Qt::CaseInsensitive)) {
				executable = QFileInfo(first).fileName();
				imagePath = QFileInfo(first).isAbsolute() && QFileInfo(first).exists() ? first
												       : QString();
			}
		}
		RunningGame process{executable, false, imagePath};
		if (applicationsOnly && (!selectableGameApplication(process) || imagePath.startsWith("/usr/libexec/") ||
					 imagePath.startsWith("/usr/lib/systemd/")))
			continue;
		if (!executable.isEmpty())
			result.processes.append(process);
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

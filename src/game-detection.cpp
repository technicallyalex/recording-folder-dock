// SPDX-License-Identifier: GPL-2.0-or-later
#include "game-detection.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#ifdef Q_OS_LINUX
#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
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

bool validGameExecutable(const QString &name)
{
	if (name.trimmed().isEmpty() || name.size() > 260 || name == "." || name == "..")
		return false;
	for (const auto character : name)
		if (character.unicode() < 32 || QStringLiteral("/\\:*?\"<>|").contains(character))
			return false;
	return true;
}

GameSnapshot filterGameApplications(const GameSnapshot &snapshot, const QStringList &ignored)
{
	QSet<QString> keys;
	for (const auto &name : ignored)
		keys.insert(gameExecutableKey(name));
	GameSnapshot result;
	result.supported = snapshot.supported;
	for (const auto &process : snapshot.processes)
		if (selectableGameApplication(process) && !keys.contains(gameExecutableKey(process.executable)))
			result.processes.append(process);
	return result;
}

bool gameDetectionSupported()
{
#if defined(Q_OS_LINUX)
	// OBS already grants the Flatpak host-command interface. Never add overrides.
	return !QFileInfo::exists("/.flatpak-info") || !QStandardPaths::findExecutable("flatpak-spawn").isEmpty();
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
#ifdef Q_OS_WIN
	// Shell surfaces can receive focus just like a game. Some are packaged outside Windows.
	static const QSet<QString> shellProcesses{"searchhost.exe",
						  "searchapp.exe",
						  "searchui.exe",
						  "searchindexer.exe",
						  "searchfilterhost.exe",
						  "searchprotocolhost.exe",
						  "startmenuexperiencehost.exe",
						  "shellexperiencehost.exe",
						  "shellhost.exe",
						  "applicationframehost.exe",
						  "textinputhost.exe",
						  "systemsettings.exe",
						  "lockapp.exe",
						  "widgets.exe",
						  "widgetservice.exe",
						  "explorer.exe",
						  "gamebar.exe",
						  "gamebarftserver.exe",
						  "gamebarpresencewriter.exe",
						  "securityhealthsystray.exe"};
	if (shellProcesses.contains(name))
		return false;
	static const QString systemRoot = [] {
		wchar_t path[MAX_PATH]{};
		const auto size = GetWindowsDirectoryW(path, MAX_PATH);
		return size && size < MAX_PATH ? QDir::fromNativeSeparators(QString::fromWCharArray(path)) + '/'
					       : QString();
	}();
	if (!process.imagePath.isEmpty() &&
	    (systemRoot.isEmpty() ||
	     QDir::fromNativeSeparators(process.imagePath).startsWith(systemRoot, Qt::CaseInsensitive)))
		return false;
#endif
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

static bool linuxGameCandidate(const QString &executable, const QString &imagePath, bool wineGame)
{
	const auto name = executable.toCaseFolded();
	if (!selectableGameApplication({executable, false, {}, true, false}) ||
	    QStringList{"steam", "steam.exe", "steamwebhelper", "steamwebhelper.exe", "epicgameslauncher.exe",
			"epicwebhelper.exe", "explorer.exe", "services.exe", "winedevice.exe", "plugplay.exe",
			"rpcss.exe", "conhost.exe", "cmd.exe", "rundll32.exe", "start.exe"}
		    .contains(name) ||
	    name.contains("crash") || name.contains("reporter"))
		return false;
	return wineGame || imagePath.contains("/steamapps/common/", Qt::CaseInsensitive);
}

QString detectedGameExecutable(const GameSnapshot &snapshot)
{
	if (!snapshot.supported)
		return {};
	QHash<QString, QString> foreground, candidates;
	for (const auto &process : snapshot.processes) {
		if (!selectableGameApplication(process) ||
		    QStringList{"explorer.exe", "steam.exe", "epicgameslauncher.exe", "obs64.exe"}.contains(
			    process.executable.toCaseFolded()))
			continue;
		const auto key = gameExecutableKey(process.executable);
		if (process.foreground)
			foreground.insert(key, process.executable);
		if (process.gameCandidate)
			candidates.insert(key, process.executable);
	}
	if (foreground.size() == 1)
		return foreground.cbegin().value();
	return foreground.isEmpty() && candidates.size() == 1 ? candidates.cbegin().value() : QString();
}

GameSnapshot hostGameSnapshot(const QByteArray &data, bool applicationsOnly)
{
	GameSnapshot result;
	result.supported = false;
	if (!data.startsWith("RFD1\n") || !data.endsWith("\nEND\n"))
		return result;
	const auto fields = data.mid(5, data.size() - 10).split('\0');
	if (fields.isEmpty() || !fields.last().isEmpty() || fields.size() % 2 != 1)
		return result;
	for (int i = 0; i + 1 < fields.size(); i += 2) {
		auto path = QString::fromUtf8(fields[i]);
		auto executable = QFileInfo(path).fileName();
		const auto first = QString::fromUtf8(fields[i + 1]).replace('\\', '/');
		if (executable.startsWith("wine", Qt::CaseInsensitive) && first.endsWith(".exe", Qt::CaseInsensitive)) {
			executable = QFileInfo(first).fileName();
			path.clear(); // Wine paths are not necessarily accessible in the sandbox.
		}
		RunningGame process{executable, false, path};
		process.gameCandidate = linuxGameCandidate(
			executable, path, path.isEmpty() && executable.endsWith(".exe", Qt::CaseInsensitive));
		if (!executable.isEmpty() &&
		    (!applicationsOnly || (selectableGameApplication(process) && !path.startsWith("/usr/libexec/") &&
					   !path.startsWith("/usr/lib/systemd/"))))
			result.processes.append(process);
	}
	result.supported = true;
	return result;
}

#ifdef Q_OS_LINUX
static GameSnapshot flatpakRunningGames(bool applicationsOnly)
{
	// Fixed read-only script: no paths, preset text or executable names are interpolated.
	// Limit inspection to the host user's processes; command lines are read only for Wine.
	static const QString script = QString::fromLatin1(R"SH(
set -eu
PATH=/usr/bin:/bin
export PATH
printf 'RFD1\n'
pids=$(ps -u "$(id -u)" -o pid=)
for pid in $pids; do
    image=$(readlink "/proc/$pid/exe" 2>/dev/null) || continue
    first=''
    case "${image##*/}" in
        wine*|Wine*|WINE*) first=$(tr '\000' '\n' < "/proc/$pid/cmdline" 2>/dev/null | head -n 1) || continue ;;
    esac
    printf '%s\000%s\000' "$image" "$first"
done
printf '\nEND\n'
)SH");
	QProcess process;
	process.setProgram(QStandardPaths::findExecutable("flatpak-spawn"));
	process.setArguments({"--host", "--watch-bus", "--directory=/", "/bin/sh", "-c", script});
	process.setStandardErrorFile(QProcess::nullDevice());
	process.start();
	QElapsedTimer timer;
	timer.start();
	QByteArray data;
	bool finished = false;
	while (timer.elapsed() < 1500) {
		finished = process.waitForFinished(50);
		data += process.readAllStandardOutput();
		if (finished || data.size() > 1024 * 1024 || process.error() == QProcess::FailedToStart)
			break;
	}
	if (!finished || data.size() > 1024 * 1024 || process.exitStatus() != QProcess::NormalExit ||
	    process.exitCode() != 0) {
		process.kill();
		process.waitForFinished(100);
		return {{}, false};
	}
	return hostGameSnapshot(data, applicationsOnly);
}
#endif

GameSnapshot runningGames(bool applicationsOnly, [[maybe_unused]] const QStringList *trackedBackground)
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
	DWORD session = 0;
	if (!ProcessIdToSessionId(GetCurrentProcessId(), &session) || !session)
		return {{}, false};
	QSet<QString> tracked;
	if (trackedBackground)
		for (const auto &name : *trackedBackground)
			tracked.insert(gameExecutableKey(name));
	QString image(32768, Qt::Uninitialized);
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
			// Only open processes that can affect this poll. Keep background preset matching.
			if (applicationsOnly ? !applicationPids.contains(entry.th32ProcessID)
					     : trackedBackground && !process.foreground &&
						       !tracked.contains(gameExecutableKey(name)))
				continue;
			DWORD pidSession = 0;
			if (!ProcessIdToSessionId(entry.th32ProcessID, &pidSession) || pidSession != session)
				continue;
			HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
			if (!handle)
				continue;
			DWORD size = DWORD(image.size());
			const bool found =
				QueryFullProcessImageNameW(handle, 0, reinterpret_cast<wchar_t *>(image.data()), &size);
			CloseHandle(handle);
			if (!found || !size)
				continue;
			process.imagePath = QDir::fromNativeSeparators(image.left(int(size)));
			if (selectableGameApplication(process))
				result.processes.append(process);
		} while (Process32NextW(snapshot, &entry));
	} else {
		result.supported = false;
	}
	CloseHandle(snapshot);
#elif defined(Q_OS_LINUX)
	if (QFileInfo::exists("/.flatpak-info"))
		return flatpakRunningGames(applicationsOnly);
	for (const auto &pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		bool numeric = false;
		pid.toULongLong(&numeric);
		if (!numeric)
			continue;
		if (applicationsOnly && QFileInfo("/proc/" + pid).ownerId() != uint(geteuid()))
			continue;
		QString imagePath = QFileInfo("/proc/" + pid + "/exe").symLinkTarget();
		auto executable = QFileInfo(imagePath).fileName();
		bool wineGame = false;
		// Proton/Wine shares a host loader; argv[0] identifies the actual Windows game.
		QFile command("/proc/" + pid + "/cmdline");
		if (executable.startsWith("wine", Qt::CaseInsensitive) && command.open(QIODevice::ReadOnly)) {
			const auto first =
				QString::fromLocal8Bit(command.read(4096).split('\0').value(0)).replace('\\', '/');
			if (first.endsWith(".exe", Qt::CaseInsensitive)) {
				wineGame = true;
				executable = QFileInfo(first).fileName();
				imagePath = QFileInfo(first).isAbsolute() && QFileInfo(first).exists() ? first
												       : QString();
			}
		}
		RunningGame process{executable, false, imagePath};
		process.gameCandidate = QFileInfo("/proc/" + pid).ownerId() == uint(geteuid()) &&
					linuxGameCandidate(executable, imagePath, wineGame);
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
			if (gameExecutableKey(process.executable) != key || !selectableGameApplication(process))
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

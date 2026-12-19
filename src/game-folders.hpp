// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "filename-prefix.hpp"
#include <QDir>
#include <QFileInfo>
#include <QStringList>

inline QString gameFolderPath(const QString &parent, QString executable)
{
	if (parent.trimmed().isEmpty() || !QDir::isAbsolutePath(parent))
		return {};
	executable.replace('\\', '/');
	auto name = QFileInfo(executable).fileName();
	if (name.endsWith(".exe", Qt::CaseInsensitive))
		name.chop(4);
	name = filenameLabel(name);
	if (name.isEmpty() || name == "." || name == "..")
		return {};
	const auto base = name.section('.', 0, 0).toUpper();
	if (QStringList{"CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
			"COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"}
		    .contains(base))
		name.prepend('_');
	return QDir::cleanPath(QDir(parent).absoluteFilePath(name));
}

inline bool isGameFolderPath(const QString &parent, const QString &folder)
{
	if (!QDir::isAbsolutePath(parent) || !QDir::isAbsolutePath(folder))
		return false;
	const auto cleanParent = QDir::cleanPath(QDir::fromNativeSeparators(parent));
	const auto cleanFolder = QDir::cleanPath(QDir::fromNativeSeparators(folder));
#ifdef Q_OS_WIN
	return QString::compare(QFileInfo(cleanFolder).absolutePath(), cleanParent, Qt::CaseInsensitive) == 0;
#else
	return QFileInfo(cleanFolder).absolutePath() == cleanParent;
#endif
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

// Labels are literal filename components, never OBS formatting tokens or paths.
inline QString filenameLabel(QString label)
{
	label = label.trimmed().normalized(QString::NormalizationForm_C);
	for (auto &character : label)
		if (character.unicode() < 32 || QStringLiteral("<>:\"/\\|?*%").contains(character))
			character = QLatin1Char('_');
	while (label.endsWith('.') || label.endsWith(' '))
		label.chop(1);
	if (label.size() > 80) {
		label.truncate(80);
		if (label.back().isHighSurrogate())
			label.chop(1);
	}
	return label;
}

inline QString recordingFilenameFormat(const QString &original, const QString &label, QString executable,
				       bool presetEnabled, bool fallbackEnabled)
{
	QString prefix = presetEnabled ? filenameLabel(label) : QString();
	if (prefix.isEmpty() && fallbackEnabled) {
		if (executable.endsWith(".exe", Qt::CaseInsensitive))
			executable.chop(4);
		prefix = filenameLabel(executable);
	}
	if (prefix.isEmpty())
		return original;
	// OBS also permits subdirectories in its format. Prefix the basename only.
	const auto slash = qMax(original.lastIndexOf('/'), original.lastIndexOf('\\'));
	return original.left(slash + 1) + prefix + '_' + original.mid(slash + 1);
}

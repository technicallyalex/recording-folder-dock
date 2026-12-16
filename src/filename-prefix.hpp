// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

enum class FilenameNamingMode { Off = 0, Presets = 1, UnmatchedGame = 2 };

inline FilenameNamingMode filenameNamingModeFromValue(int value)
{
	return value == 1   ? FilenameNamingMode::Presets
	       : value == 2 ? FilenameNamingMode::UnmatchedGame
			    : FilenameNamingMode::Off;
}

inline FilenameNamingMode filenameNamingModeFromLegacy(bool preset, bool global)
{
	return global   ? FilenameNamingMode::UnmatchedGame
	       : preset ? FilenameNamingMode::Presets
			: FilenameNamingMode::Off;
}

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

inline QString presetRecordingLabel(const QString &name, const QString &customLabel)
{
	const auto custom = filenameLabel(customLabel);
	return custom.isEmpty() ? filenameLabel(name) : custom;
}

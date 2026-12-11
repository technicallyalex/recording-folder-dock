// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings-store.hpp"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>

bool saveSettingsAtomically(const QString &file, const std::function<void(QSettings &)> &write,
			    const QStringList &replaceGroups, QString *error)
{
	if (error)
		error->clear();
	const auto fail = [error](const QString &message) {
		if (error)
			*error = message;
		return false;
	};
	QSettings original(file, QSettings::IniFormat);
	original.sync();
	if (original.status() != QSettings::NoError)
		return fail(QStringLiteral("Could not read existing settings."));
	QTemporaryDir staging;
	if (!staging.isValid())
		return fail(QStringLiteral("Could not create settings staging directory."));
	const QString stagedFile = staging.filePath(QStringLiteral("settings.ini"));
	{
		QSettings merged(stagedFile, QSettings::IniFormat);
		for (const auto &key : original.allKeys())
			merged.setValue(key, original.value(key));
		for (const auto &group : replaceGroups)
			merged.remove(group);
		write(merged);
		merged.sync();
		if (merged.status() != QSettings::NoError)
			return fail(QStringLiteral("Could not stage merged settings."));
	}
	QFile input(stagedFile);
	if (!input.open(QIODevice::ReadOnly))
		return fail(input.errorString());
	QByteArray bytes = input.readAll();
	if (input.error() != QFile::NoError)
		return fail(input.errorString());
	// QSettings detects external replacements by size and millisecond timestamp.
	// A same-length value edit can finish within the same clock tick. One harmless
	// trailing newline guarantees a different fingerprint without extra writes or
	// artificial timestamps; staging canonicalizes it away on the next save.
	if (bytes.size() == QFileInfo(file).size())
		bytes.append('\n');
	QSaveFile output(file);
	// Keep atomic replacement mandatory, even on filesystems without rename support.
	output.setDirectWriteFallback(false);
	if (!output.open(QIODevice::WriteOnly))
		return fail(output.errorString());
	if (output.write(bytes) != bytes.size())
		return fail(output.errorString());
	if (!output.commit())
		return fail(output.errorString());
	// QSettings instances for this filename share a cache, including About and the
	// dock. Import the replacement before either instance next writes a preference.
	original.sync();
	return true;
}

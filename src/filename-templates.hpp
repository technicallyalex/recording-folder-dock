// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QHash>
#include <QMap>
#include <QStringList>
#include <QByteArray>

namespace Filenames {
struct Template {
	QString name;
	QString pattern;
};
struct Rule {
	QString source = "obs";
	QString pattern;
};
struct Preset {
	Rule recording;
	Rule replay;
};
struct Settings {
	QStringList ignoredApplications;
	bool ignoredApplicationsConfigured = false;
	QString globalPreset;
	Preset unmatched;
	QString unmatchedFolder;
	QString unmatchedGameParent;
	bool unmatchedGameFolders = false;
	bool unmatchedCustomFolder = false;
	bool unmatchedKeepCurrent = true;
	bool unmatchedConfigured = false;
	QHash<QString, QString> ids;
	QHash<QString, Preset> presets;
	QMap<QString, Template> templates;
	QByteArray encode() const;
	static Settings decode(const QByteArray &bytes);
};
struct Context {
	QString preset;
	QString label;
	QString executable;
};
struct Token {
	QString code;
	QString meaning;
	QString category;
};
QList<Token> tokens();
QString validatePattern(const QString &pattern);
QString validateUnmatched(const Settings &settings);
struct InvalidRule {
	QString presetId;
	bool replay = false;
};
QString validate(const Settings &settings, InvalidRule *invalid = nullptr);
QString patternFor(const Settings &settings, const QString &id, bool replay);
QString patternForRule(const Rule &rule, Context &context, const QString &detectedExecutable = {});
// Resolve opt-in naming sources with fresh detection; an empty result preserves OBS naming.
QString patternForContext(const Settings &settings, const QString &id, bool replay, Context &context,
			  const QString &detectedExecutable = {});
QString compile(const QString &pattern, const Context &context, const QString &original, quint64 counter);
QString preview(const QString &format);
QString newId();
// Flatten legacy shared/inherited rules into independent per-preset patterns.
Settings presetOnly(const Settings &settings);
} // namespace Filenames

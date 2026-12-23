// SPDX-License-Identifier: GPL-2.0-or-later
#include "filename-templates.hpp"
#include "filename-prefix.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUuid>
#include <obs.h>
#include <util/platform.h>
#include <util/bmem.h>

namespace Filenames {
namespace {
QString tr(const char *s)
{
	return QCoreApplication::translate("FolderDock", s);
}
QJsonObject ruleJson(const Rule &rule)
{
	return {{"source", rule.source}, {"pattern", rule.pattern}};
}
Rule readRule(const QJsonValue &value)
{
	const auto o = value.toObject();
	return {o.value("source").toString("obs"), o.value("pattern").toString()};
}
QString literal(const QString &value)
{
	return filenameLabel(value).replace('%', "%%");
}
} // namespace
QString newId()
{
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
QByteArray Settings::encode() const
{
	QJsonObject p, t, names;
	for (auto i = presets.cbegin(); i != presets.cend(); ++i)
		p.insert(i.key(), QJsonObject{{"recording", ruleJson(i->recording)}, {"replay", ruleJson(i->replay)}});
	for (auto i = templates.cbegin(); i != templates.cend(); ++i)
		t.insert(i.key(), QJsonObject{{"name", i->name}, {"pattern", i->pattern}});
	for (auto i = ids.cbegin(); i != ids.cend(); ++i)
		names.insert(i.key(), i.value());
	QJsonObject document{{"version", 2}, {"global", globalPreset}, {"ids", names}, {"presets", p}, {"templates", t}};
	document.insert("ignoredApplications", QJsonArray::fromStringList(ignoredApplications));
	document.insert("ignoredApplicationsConfigured",
			ignoredApplicationsConfigured || !ignoredApplications.isEmpty());
	if (unmatchedConfigured)
		document.insert("unmatched", QJsonObject{{"recording", ruleJson(unmatched.recording)},
							 {"replay", ruleJson(unmatched.replay)},
							 {"folder", unmatchedFolder},
							 {"gameParent", unmatchedGameParent},
							 {"folderModeVersion", 2},
							 {"folderSource", unmatchedGameFolders    ? "game"
									  : unmatchedCustomFolder ? "custom"
									  : unmatchedKeepCurrent  ? "current"
												  : "obs"}});
	return QJsonDocument(document).toJson(QJsonDocument::Compact);
}
Settings Settings::decode(const QByteArray &bytes)
{
	Settings result;
	const auto o = QJsonDocument::fromJson(bytes).object();
	if (o.value("version").toInt() != 1 && o.value("version").toInt() != 2)
		return result;
	if (o.value("ignoredApplications").isArray()) {
		// Existing saved lists, including intentionally empty lists, need no first-open setup.
		result.ignoredApplicationsConfigured = o.value("ignoredApplicationsConfigured").toBool(true);
		result.ignoredApplications.clear();
		for (const auto &name : o.value("ignoredApplications").toArray())
			if (name.isString() && !name.toString().trimmed().isEmpty())
				result.ignoredApplications.append(name.toString().trimmed());
		result.ignoredApplicationsConfigured |= !result.ignoredApplications.isEmpty();
	}
	result.globalPreset = o.value("global").toString();
	result.unmatchedConfigured = o.value("unmatched").isObject();
	if (result.unmatchedConfigured) {
		const auto unmatched = o.value("unmatched").toObject();
		result.unmatchedFolder = unmatched.value("folder").toString();
		result.unmatchedGameParent = unmatched.value("gameParent").toString();
		result.unmatchedGameFolders = unmatched.value("folderSource").toString() == "game";
		result.unmatchedCustomFolder = unmatched.value("folderSource").toString() == "custom";
		result.unmatchedKeepCurrent = !result.unmatchedCustomFolder && !result.unmatchedGameFolders &&
					      (unmatched.value("folderModeVersion").toInt() < 2 ||
					       unmatched.value("folderSource").toString("current") != "obs");
		result.unmatched = {readRule(unmatched.value("recording")), readRule(unmatched.value("replay"))};
	}
	const auto names = o.value("ids").toObject();
	for (auto i = names.begin(); i != names.end(); ++i)
		result.ids.insert(i.key(), i.value().toString());
	const auto p = o.value("presets").toObject();
	for (auto i = p.begin(); i != p.end(); ++i)
		result.presets.insert(i.key(), {readRule(i.value().toObject().value("recording")),
						readRule(i.value().toObject().value("replay"))});
	const auto t = o.value("templates").toObject();
	for (auto i = t.begin(); i != t.end(); ++i)
		result.templates.insert(i.key(), {i.value().toObject().value("name").toString(),
						  i.value().toObject().value("pattern").toString()});
	return result;
}
QList<Token> tokens()
{
	return {{"{game}", tr("Game name (label, preset name, then executable)"), tr("Game & preset")},
		{"{preset}", tr("Preset name"), tr("Game & preset")},
		{"{label}", tr("Filename label or preset name"), tr("Game & preset")},
		{"{exe}", tr("Executable name without .exe"), tr("Game & preset")},
		{"{counter}", tr("Persistent output counter"), tr("Special")},
		{"{obs_filename}", tr("Original OBS filename without extension"), tr("Special")},
		{"%CCYY", tr("Four-digit year"), tr("Date & time")},
		{"%YY", tr("Two-digit year"), tr("Date & time")},
		{"%MM", tr("Month"), tr("Date & time")},
		{"%DD", tr("Day"), tr("Date & time")},
		{"%hh", tr("Hour (24h)"), tr("Date & time")},
		{"%mm", tr("Minute"), tr("Date & time")},
		{"%ss", tr("Second"), tr("Date & time")},
		{"%a", tr("Abbreviated weekday"), tr("Date & time")},
		{"%A", tr("Weekday"), tr("Date & time")},
		{"%b", tr("Abbreviated month"), tr("Date & time")},
		{"%B", tr("Month name"), tr("Date & time")},
		{"%d", tr("Day (alias)"), tr("Date & time")},
		{"%H", tr("Hour (24h, alias)"), tr("Date & time")},
		{"%I", tr("Hour (12h)"), tr("Date & time")},
		{"%m", tr("Month (alias)"), tr("Date & time")},
		{"%M", tr("Minute (alias)"), tr("Date & time")},
		{"%p", tr("AM / PM"), tr("Date & time")},
		{"%S", tr("Second (alias)"), tr("Date & time")},
		{"%y", tr("Two-digit year (alias)"), tr("Date & time")},
		{"%Y", tr("Year (alias)"), tr("Date & time")},
		{"%z", tr("UTC offset"), tr("Date & time")},
		{"%Z", tr("Timezone"), tr("Date & time")},
		{"%s", tr("Unix timestamp"), tr("Date & time")},
		{"%FPS", tr("Frames per second"), tr("Video")},
		{"%CRES", tr("Canvas resolution"), tr("Video")},
		{"%ORES", tr("Output resolution"), tr("Video")},
		{"%VF", tr("Video pixel format"), tr("Video")},
		{"%%", tr("Literal percent sign"), tr("Special")},
		{"{{", tr("Literal opening brace"), tr("Special")},
		{"}}", tr("Literal closing brace"), tr("Special")}};
}
QString validatePattern(const QString &pattern)
{
	if (pattern.trimmed().isEmpty() || pattern.size() > 512)
		return tr("Use a filename pattern between 1 and 512 characters.");
	if (pattern.startsWith('/') || pattern.startsWith('\\'))
		return tr("Use a relative filename, not an absolute path.");
	for (const auto &part : pattern.split(QRegularExpression("[/\\\\]"))) {
		auto safePart = part;
		while (safePart.endsWith('.') || safePart.endsWith(' '))
			safePart.chop(1);
		if (safePart.isEmpty() || part.trimmed() == ".." || part.trimmed() == ".")
			return tr("Use named subfolders without empty, dot, or parent-path components.");
	}

	const auto catalog = tokens();
	for (int pos = 0; pos < pattern.size();) {
		const auto ch = pattern[pos];
		if (ch.unicode() < 32 || QStringLiteral("<>:\"|?*").contains(ch))
			return tr("Remove characters that cannot be used in filenames.");
		if (ch != '%' && ch != '{' && ch != '}') {
			++pos;
			continue;
		}
		int length = 0;
		for (const auto &token : catalog)
			if (pattern.mid(pos, token.code.size()) == token.code)
				length = qMax(length, int(token.code.size()));
		if (!length)
			return tr("Unknown filename token near: %1").arg(pattern.mid(pos, 18));
		pos += length;
	}
	return {};
}
QString patternFor(const Settings &settings, const QString &id, bool replay)
{
	if (!settings.presets.contains(id))
		return {};
	auto p = settings.presets.value(id);
	auto rule = replay ? p.replay : p.recording;
	if (rule.source == "global") {
		if (settings.globalPreset.isEmpty() || settings.globalPreset == id ||
		    !settings.presets.contains(settings.globalPreset))
			return {};
		p = settings.presets.value(settings.globalPreset);
		rule = replay ? p.replay : p.recording;
		if (rule.source == "global")
			return {};
	}
	if (rule.source == "custom")
		return rule.pattern;
	if (rule.source == "game" || rule.source == "auto")
		return "{game}_{obs_filename}";
	if (rule.source.startsWith("template:"))
		return settings.templates.value(rule.source.mid(9)).pattern;
	return {};
}
QString patternForRule(const Rule &rule, Context &context, const QString &detectedExecutable)
{
	if (rule.source == "auto") {
		if (context.executable.trimmed().isEmpty())
			context.executable = detectedExecutable;
		context.preset.clear();
		if (context.label.trimmed().isEmpty() && context.executable.trimmed().isEmpty())
			return {};
	} else if (rule.source == "game") {
		if (context.executable.trimmed().isEmpty())
			return {};
		if (context.label.trimmed().isEmpty())
			context.preset.clear();
	}
	if (rule.source == "auto" || rule.source == "game")
		return "{game}_{obs_filename}";
	return rule.source == "custom" ? rule.pattern : QString();
}
QString patternForContext(const Settings &settings, const QString &id, bool replay, Context &context,
			  const QString &detectedExecutable)
{
	const auto preset = settings.presets.value(id);
	const auto rule = replay ? preset.replay : preset.recording;
	if (rule.source == "auto" || rule.source == "game")
		return patternForRule(rule, context, detectedExecutable);
	return patternFor(settings, id, replay);
}
Settings presetOnly(const Settings &settings)
{
	auto result = settings;
	for (auto p = result.presets.begin(); p != result.presets.end(); ++p) {
		Rule *rules[]{&p->recording, &p->replay};
		for (int output = 0; output < 2; ++output) {
			auto &rule = *rules[output];
			if (rule.source == "global" || rule.source.startsWith("template:")) {
				const auto pattern = patternFor(settings, p.key(), output);
				rule = pattern.isEmpty() ? Rule{} : Rule{"custom", pattern};
			}
		}
	}
	result.globalPreset.clear();
	result.templates.clear();
	return result;
}
QString validateUnmatched(const Settings &settings)
{
	if (settings.unmatchedConfigured) {
		if (settings.unmatchedGameFolders && (settings.unmatchedGameParent.trimmed().isEmpty() ||
						      !QDir::isAbsolutePath(settings.unmatchedGameParent)))
			return tr("Choose a full parent folder path for game folders.");
		if (settings.unmatchedCustomFolder &&
		    (settings.unmatchedFolder.trimmed().isEmpty() || !QDir::isAbsolutePath(settings.unmatchedFolder)))
			return tr("Without a preset needs a full custom folder path.");
		for (bool replay : {false, true}) {
			const auto rule = replay ? settings.unmatched.replay : settings.unmatched.recording;
			const auto error = rule.source == "custom" ? validatePattern(rule.pattern)
					   : (rule.source == "obs" || rule.source == "auto")
						   ? QString()
						   : tr("Choose a valid filename rule.");
			if (!error.isEmpty())
				return tr("Without a preset — %1: %2")
					.arg(replay ? tr("Saved replays") : tr("Recordings"), error);
		}
	}
	return {};
}

QString validate(const Settings &settings, InvalidRule *invalid)
{
	if (invalid)
		*invalid = {};
	const auto error = validateUnmatched(settings);
	if (!error.isEmpty())
		return error;
	QStringList names;
	for (const auto &t : settings.templates) {
		if (t.name.trimmed().isEmpty() || t.name.size() > 80 ||
		    names.contains(t.name.trimmed(), Qt::CaseInsensitive))
			return tr("Give each filename template a unique name.");
		names.append(t.name.trimmed());
		const auto error = validatePattern(t.pattern);
		if (!error.isEmpty())
			return t.name + ": " + error;
	}
	if (!settings.globalPreset.isEmpty() && !settings.presets.contains(settings.globalPreset))
		return tr("Choose an existing global preset, or None.");
	for (auto i = settings.presets.begin(); i != settings.presets.end(); ++i) {
		const auto name = settings.ids.key(i.key(), tr("Unnamed preset"));
		const Rule rules[]{i->recording, i->replay};
		for (int output = 0; output < 2; ++output) {
			const auto &r = rules[output];
			QString error;
			if (r.source == "global" && i.key() == settings.globalPreset)
				error = tr(
					"The global preset cannot itself use Use Global Preset. Choose a concrete filename rule for it.");
			else if (r.source == "custom")
				error = validatePattern(r.pattern);
			else if (r.source.startsWith("template:")) {
				if (!settings.templates.contains(r.source.mid(9)))
					error = tr(
						"A filename template is still in use. Replace its assignments before deleting it.");
			} else if (r.source != "obs" && r.source != "global" && r.source != "game" &&
				   r.source != "auto")
				error = tr("Choose a valid filename rule.");
			if (!error.isEmpty()) {
				if (invalid)
					*invalid = {i.key(), output != 0};
				return tr("%1 — %2: %3")
					.arg(name, output ? tr("Saved replays") : tr("Recordings"), error);
			}
		}
	}
	return {};
}
QString compile(const QString &pattern, const Context &context, const QString &original, quint64 counter)
{
	QString exe = context.executable;
	if (exe.endsWith(".exe", Qt::CaseInsensitive))
		exe.chop(4);
	const auto label = presetRecordingLabel(context.preset, context.label);
	const auto game = !label.isEmpty() ? label : !exe.isEmpty() ? filenameLabel(exe) : QStringLiteral("Recording");
	const QHash<QString, QString> values{
		{"{game}", literal(game)}, {"{preset}", literal(context.preset)},   {"{label}", literal(label)},
		{"{exe}", literal(exe)},   {"{counter}", QString::number(counter)}, {"{obs_filename}", original}};
	QString result;
	for (int i = 0; i < pattern.size();) {
		if (pattern.mid(i, 2) == "{{") {
			result += '{';
			i += 2;
		} else if (pattern.mid(i, 2) == "}}") {
			result += '}';
			i += 2;
		} else if (pattern[i] == '{') {
			const auto end = pattern.indexOf('}', i);
			if (end < 0) {
				result += pattern.mid(i);
				break;
			}
			const auto token = pattern.mid(i, end - i + 1);
			result += values.value(token, token);
			i = end + 1;
		} else
			result += pattern[i++];
	}
	return result;
}
QString preview(const QString &format)
{
	// OBS owns native expansion; do not implement a divergent strftime subset.
	if (!obs_initialized()) {
		QString out = format;
		const QMap<QString, QString> example{{"%CCYY", "2026"},      {"%YY", "26"},   {"%MM", "12"},
						     {"%DD", "15"},          {"%hh", "21"},   {"%mm", "34"},
						     {"%ss", "08"},          {"%FPS", "60"},  {"%CRES", "1920x1080"},
						     {"%ORES", "1920x1080"}, {"%VF", "NV12"}, {"%%", "%"}};
		for (auto i = example.cbegin(); i != example.cend(); ++i)
			out.replace(i.key(), i.value());
		return out;
	}
	char *name = os_generate_formatted_filename(nullptr, true, format.toUtf8().constData());
	const auto result = QString::fromUtf8(name);
	bfree(name);
	return result;
}
} // namespace Filenames

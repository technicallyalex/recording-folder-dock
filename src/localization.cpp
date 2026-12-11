// SPDX-License-Identifier: GPL-2.0-or-later
#include "localization.hpp"
#include <QRegularExpression>
#include <QStringList>
#include <utility>

namespace Localization {
namespace {
QByteArray escape(const char *text)
{
	QByteArray result;
	for (const unsigned char c : QByteArray(text ? text : "")) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
		    c == '-') {
			result += char(c);
		} else {
			constexpr char hex[] = "0123456789ABCDEF";
			result += '%';
			result += hex[c >> 4];
			result += hex[c & 15];
		}
	}
	return result;
}
QStringList placeholders(const QString &text)
{
	static const QRegularExpression pattern(QStringLiteral("%L?(?:[1-9][0-9]?|n)"));
	QStringList tokens;
	auto matches = pattern.globalMatch(text);
	while (matches.hasNext())
		tokens.append(matches.next().captured());
	tokens.sort();
	return tokens;
}
} // namespace
QByteArray catalogKey(const char *context, const char *source, const char *comment)
{
	return "Qt." + escape(context) + '.' + escape(source) + '.' + escape(comment);
}
ObsTranslator::ObsTranslator(Lookup lookup, QObject *parent) : QTranslator(parent), lookup_(std::move(lookup)) {}
QString ObsTranslator::translate(const char *context, const char *source, const char *comment, int n) const
{
	// Never intercept OBS's own widgets, or other plugins. Numerus messages are
	// left to Qt's normal QM translators (with language-specific plural rules).
	if (!source || !context || n >= 0 || !lookup_ ||
	    (qstrcmp(context, "FolderDock") && qstrcmp(context, "AboutUpdates") &&
	     qstrcmp(context, "PresetInspector") && qstrcmp(context, "FolderHealth")))
		return {};
	const QString translated = lookup_(catalogKey(context, source, comment));
	if (translated.isEmpty() || placeholders(translated) != placeholders(QString::fromUtf8(source)))
		return {};
	return translated;
}
} // namespace Localization

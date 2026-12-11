// SPDX-License-Identifier: GPL-2.0-or-later
#include "localization.hpp"
#include <util/text-lookup.h>
#include <QCoreApplication>
#include <QHash>
#include <QTemporaryDir>
#include <QFile>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool condition, const char *message)
{
	if (!condition) {
		std::fprintf(stderr, "%s\n", message);
		std::exit(1);
	}
}
} // namespace
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	require(argc == 2, "Pass the source English catalog path to the test");
	lookup_t *english = text_lookup_create(argv[1]);
	require(english != nullptr, "English catalog must parse through libobs");
	const auto readEnglish = [english](const QByteArray &key) {
		const char *value = nullptr;
		return text_lookup_getstr(english, key.constData(), &value) && value ? QString::fromUtf8(value)
										     : QString();
	};
	QFile catalogFile(QString::fromLocal8Bit(argv[1]));
	require(catalogFile.open(QIODevice::ReadOnly), "English catalog must open");
	int entries = 0;
	while (!catalogFile.atEnd()) {
		const QByteArray line = catalogFile.readLine().trimmed();
		if (line.isEmpty() || line.startsWith('#'))
			continue;
		const QByteArray key = line.left(line.indexOf('='));
		const auto components = key.split('.');
		require(components.size() == 4 && components[0] == "Qt",
			"English catalog keys must preserve context and source");
		const QString source = QString::fromUtf8(QByteArray::fromPercentEncoding(components[2]));
		require(readEnglish(key) == source,
			"Every English entry must round-trip its complete source through libobs");
		++entries;
	}
	require(entries > 0, "English catalog must contain source strings");
	// Keep escaping coverage independent of UI strings which may change or disappear.
	QTemporaryDir fixtureDirectory;
	require(fixtureDirectory.isValid(), "Temporary catalog folder must be available");
	const char *multiline = "Preset '%1': %2\nCheck the path and permissions.";
	const QByteArray fixturePath = QFile::encodeName(fixtureDirectory.filePath("fixture.ini"));
	QFile fixture(QString::fromLocal8Bit(fixturePath));
	require(fixture.open(QIODevice::WriteOnly), "Temporary catalog must open");
	fixture.write(Localization::catalogKey("FolderDock", multiline) +
		      "=\"Preset '%1': %2\\nCheck the path and permissions.\"\n");
	fixture.close();
	lookup_t *parsedFixture = text_lookup_create(fixturePath.constData());
	require(parsedFixture != nullptr, "Temporary catalog must parse");
	const char *parsedValue = nullptr;
	require(text_lookup_getstr(parsedFixture, Localization::catalogKey("FolderDock", multiline).constData(),
				   &parsedValue) &&
			QString::fromUtf8(parsedValue) == QString::fromUtf8(multiline),
		"OBS must round-trip newlines, punctuation and placeholders");
	text_lookup_destroy(parsedFixture);
	require(readEnglish(Localization::catalogKey("AboutUpdates", "<b>Recording Folder Dock</b><br>Version %1")) ==
			QStringLiteral("<b>Recording Folder Dock</b><br>Version %1"),
		"Markup must be kept as one full string");

	QHash<QByteArray, QString> expanded;
	expanded.insert(Localization::catalogKey("FolderDock", "Open"),
			QString::fromUtf8("[ÖÖpen the recording directory — expanded fixture]"));
	expanded.insert(Localization::catalogKey("AboutUpdates", "Open"), QStringLiteral("[Open update details]"));
	expanded.insert(Localization::catalogKey("FolderDock", "Preset %1 needs a name."),
			QStringLiteral("[Expanded: preset number %1 requires a display name.]"));
	expanded.insert(Localization::catalogKey("FolderDock", "Meaning", "verb"), QStringLiteral("[Verb meaning]"));
	expanded.insert(Localization::catalogKey("FolderDock", "Bad %1"), QStringLiteral("[Lost argument]"));
	expanded.insert(Localization::catalogKey("FolderDock", "Empty"), QString());
	expanded.insert(Localization::catalogKey("OBSBasic", "Open"), QStringLiteral("[Must never leak]"));
	Localization::ObsTranslator translator([&](const QByteArray &key) { return expanded.value(key); });
	require(QCoreApplication::installTranslator(&translator), "Bridge must install even without a QM file");
	require(QCoreApplication::translate("FolderDock", "Open").contains(QStringLiteral("expanded fixture")),
		"Expanded Unicode translation must be used");
	require(QCoreApplication::translate("AboutUpdates", "Open") == QStringLiteral("[Open update details]"),
		"Contexts must remain distinct");
	require(QCoreApplication::translate("OBSBasic", "Open") == QStringLiteral("Open"),
		"Do not translate OBS or unrelated plugin contexts");
	require(QCoreApplication::translate("FolderDock", "Preset %1 needs a name.")
			.arg(12)
			.contains(QStringLiteral("12 requires")),
		"Arguments must survive full-string translation");
	require(QCoreApplication::translate("FolderDock", "Meaning", "verb") == QStringLiteral("[Verb meaning]"),
		"Disambiguation must be preserved");
	require(QCoreApplication::translate("FolderDock", "Meaning", "noun") == QStringLiteral("Meaning"),
		"Missing disambiguated messages must fall back");
	require(QCoreApplication::translate("FolderDock", "Bad %1") == QStringLiteral("Bad %1"),
		"Invalid placeholders must fall back");
	require(QCoreApplication::translate("FolderDock", "Empty") == QStringLiteral("Empty"),
		"Empty translations must fall back");
	require(QCoreApplication::translate("FolderDock", "Missing") == QStringLiteral("Missing"),
		"Missing catalog values must fall back");
	require(QCoreApplication::translate("FolderDock", "%n files", nullptr, 7) == QStringLiteral("7 files"),
		"Numerus fallback must retain Qt substitution");
	require(Localization::catalogKey("FolderDock", "A.B") != Localization::catalogKey("FolderDock.A", "B"),
		"Key encoding must be collision-free");
	QCoreApplication::removeTranslator(&translator);
	text_lookup_destroy(english);
	return 0;
}

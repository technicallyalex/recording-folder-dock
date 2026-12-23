// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QRegularExpression>
#include <QUrl>
#include <QVersionNumber>

struct UpdateRelease {
	QString version, notes, url, sha256;
	bool newer = false;
};

inline bool updateCheckDue(const QDateTime &last, const QDateTime &now)
{
	return !last.isValid() || last > now || last.secsTo(now) >= 86400;
}

inline UpdateRelease parseUpdateRelease(const QJsonObject &json, const QString &installed, const QString &suffix)
{
	UpdateRelease result;
	const auto tag = json.value("tag_name").toString();
	static const QRegularExpression versionPattern("^v?([0-9]+\\.[0-9]+\\.[0-9]+)$");
	const auto match = versionPattern.match(tag);
	if (!match.hasMatch() || json.value("draft").toBool() || json.value("prerelease").toBool())
		return result;
	result.version = match.captured(1);
	result.notes = json.value("body").toString().left(20000);
	result.newer = QVersionNumber::fromString(result.version) > QVersionNumber::fromString(installed) ||
		       installed.startsWith(result.version + "-rc.");
	const auto name = "recording-folder-dock-" + result.version + "-" + suffix;
	for (const auto &value : json.value("assets").toArray()) {
		const auto asset = value.toObject();
		if (asset.value("name").toString() != name)
			continue;
		const QUrl url(asset.value("browser_download_url").toString());
		const auto digest = asset.value("digest").toString();
		if (url.scheme() == "https" && url.host() == "github.com" &&
		    url.path() == "/technicallyalex/recording-folder-dock/releases/download/" + tag + "/" + name &&
		    QRegularExpression("^sha256:[0-9a-fA-F]{64}$").match(digest).hasMatch()) {
			result.url = url.toString();
			result.sha256 = digest.mid(7).toLower();
		}
	}
	return result;
}

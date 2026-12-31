// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <QSettings>
#include <QNetworkAccessManager>
#include <QPointer>
#include <functional>
#include "update-release.hpp"
class QLabel;
class QPushButton;
class QTextBrowser;
class QCheckBox;
class AboutUpdates final : public QWidget {
	Q_OBJECT
public:
	AboutUpdates(QWidget *parent, const QString &settingsFile, std::function<bool()> busy);
	void check(bool automatic = false);
	void preview(const QJsonObject &release);
	bool hasUpdate() const { return release_.newer; }
	bool preferencesChanged() const;
	void writePreferences(QSettings &target) const;
	void resetPreferences();
	std::function<bool()> hasPendingEdits;

signals:
	void updateAvailable(bool available);
	void preferencesEdited();

private:
	void render(const QJsonObject &release);
	void install();
	QNetworkAccessManager network_;
	QSettings settings_;
	std::function<bool()> busy_;
	UpdateRelease release_;
	QLabel *status_, *detail_;
	QPushButton *check_, *install_;
	QTextBrowser *notes_;
	QCheckBox *automatic_, *reopen_;
	bool pending_ = false;
};

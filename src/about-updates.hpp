// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QSettings>
#include <QNetworkAccessManager>
#include <QPointer>
#include <functional>
#include "update-release.hpp"
class QLabel;
class QPushButton;
class QTextBrowser;
class QCheckBox;
class AboutUpdates final : public QDialog {
	Q_OBJECT
public:
	AboutUpdates(QWidget *parent, const QString &settingsFile, std::function<bool()> busy);
	void check(bool automatic = false);
	void preview(const QJsonObject &release);
	std::function<void(bool)> updateAvailable;
	std::function<bool(bool)> dockDisplayChanged;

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

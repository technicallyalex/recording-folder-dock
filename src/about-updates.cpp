// SPDX-License-Identifier: GPL-2.0-or-later
#include "about-updates.hpp"
#include "dock-icons.hpp"
#include "plugin-ui.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QJsonDocument>
#include <QLabel>
#include <QNetworkReply>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTimer>
#include <QUuid>
#include <QDateTime>
#include <memory>
#include <QVBoxLayout>

namespace {
const QString repository = "https://github.com/technicallyalex/recording-folder-dock";
QString suffix()
{
#ifdef Q_OS_WIN
	return "windows-x64.zip";
#else
	return QFile::exists("/.flatpak-info") ? "flatpak-x86_64.flatpak" : "linux-x86_64.tar.gz";
#endif
}
QFrame *divider(QWidget *parent)
{
	auto *line = new QFrame(parent);
	line->setFrameShape(QFrame::HLine);
	line->setFrameShadow(QFrame::Sunken);
	return line;
}
} // namespace

AboutUpdates::AboutUpdates(QWidget *parent, const QString &settingsFile, std::function<bool()> busy)
	: QWidget(parent),
	  settings_(settingsFile, QSettings::IniFormat),
	  busy_(std::move(busy))
{
	setObjectName("aboutUpdates");
	const bool darkAppearance = palette().color(QPalette::Window).lightness() < 128;

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(16, 16, 16, 12);
	layout->setSpacing(10);
	auto *identity = new QHBoxLayout;
	auto *logo = new QLabel(this);
	logo->setObjectName("productLogo");
	logo->setPixmap(DockIcons::icon(DockIcons::LogoBadge, palette()).pixmap(QSize(48, 48), devicePixelRatioF()));
	logo->setFixedSize(48, 48);
	logo->setAlignment(Qt::AlignCenter);
	identity->setSpacing(18);
	identity->addWidget(logo);
	auto *name = new QLabel(tr("<b>Recording Folder Dock</b><br>Version %1").arg(RFD_VERSION), this);
	QFont identityFont = name->font();
	identityFont.setPointSizeF(qMax(10.0, identityFont.pointSizeF() * 1.45));
	name->setFont(identityFont);
	name->setObjectName("productName");
	name->setTextInteractionFlags(Qt::TextSelectableByMouse);
	identity->addWidget(name, 1);
	layout->addLayout(identity);
	layout->addWidget(divider(this));
	auto *updatesHeading = new QLabel(tr("Updates"), this);
	updatesHeading->setObjectName("sectionHeading");
	layout->addWidget(updatesHeading);
	status_ = new QLabel(tr("Updates not checked yet"), this);
	status_->setObjectName("updateStatus");
	status_->setWordWrap(true);
	status_->setTextFormat(Qt::PlainText);
	QFont bold = status_->font();
	bold.setBold(true);
	bold.setPointSizeF(qMax(10.0, bold.pointSizeF() + 1));
	status_->setFont(bold);
	layout->addWidget(status_);
	detail_ = new QLabel(tr("Installed: %1").arg(RFD_VERSION), this);
	detail_->setObjectName("updateDetail");
	detail_->setTextFormat(Qt::PlainText);
	detail_->setWordWrap(true);
	layout->addWidget(detail_);
	auto *actions = new QHBoxLayout;
	check_ = new PluginUi::StableButton(tr("Check for updates"), this);
	check_->setObjectName("checkUpdates");
	install_ = new PluginUi::StableButton(tr("Update and restart OBS"), this);
	install_->setObjectName("installUpdate");

	install_->hide();
	actions->addWidget(check_);
	actions->addWidget(install_);
	actions->addStretch();
	layout->addLayout(actions);
	automatic_ = new QCheckBox(tr("Check automatically"), this);
	automatic_->setObjectName("checkAutomatically");
	auto *preferences = new QHBoxLayout;
	preferences->addWidget(automatic_);
	reopen_ = new QCheckBox(tr("Reopen OBS after updating"), this);
	reopen_->setObjectName("reopenAfterUpdate");
	const auto updateCaption = [this](bool reopen) {
		install_->setText(QFile::exists("/.flatpak-info") ? tr("View update instructions")
				  : reopen                        ? tr("Update and restart OBS")
								  : tr("Close OBS and update"));
	};
	connect(reopen_, &QCheckBox::toggled, this, updateCaption);
	updateCaption(false);
	resetPreferences();
	reopen_->setVisible(!QFile::exists("/.flatpak-info"));
	preferences->addWidget(reopen_);
	preferences->addStretch();
	layout->addLayout(preferences);
	auto *heading = new QLabel(tr("What’s new"), this);
	heading->setObjectName("sectionHeading");
	heading->setFont(bold);
	layout->addWidget(heading);
	notes_ = new QTextBrowser(this);
	notes_->setObjectName("releaseNotes");
	notes_->setOpenLinks(false);
	notes_->setFrameShape(QFrame::NoFrame);
	notes_->setMinimumHeight(80);
	auto notesPalette = notes_->palette();
	notesPalette.setColor(QPalette::Base, darkAppearance ? QColor("#23242a") : palette().color(QPalette::Window));
	notes_->setPalette(notesPalette);
	notes_->setPlainText(tr("Check for updates to view release notes."));
	layout->addWidget(notes_, 1);
	layout->addWidget(divider(this));
	auto *links = new QLabel("<a href=\"" + repository + "\">" + tr("Repository") +
					 "</a> &nbsp; · &nbsp; <a href=\"" + repository + "/issues\">" +
					 tr("Report an issue") + "</a> &nbsp; · &nbsp; <a href=\"" + repository +
					 "/blob/main/LICENSE\">" + tr("License") + "</a>",
				 this);
	links->setOpenExternalLinks(true);
	links->setObjectName("aboutLinks");
	links->setAlignment(Qt::AlignCenter);

	layout->addWidget(links);
	connect(check_, &QPushButton::clicked, this, [this] { check(); });
	connect(install_, &QPushButton::clicked, this, &AboutUpdates::install);
	connect(automatic_, &QCheckBox::toggled, this, &AboutUpdates::preferencesEdited);
	connect(reopen_, &QCheckBox::toggled, this, &AboutUpdates::preferencesEdited);
	if (!settingsFile.isEmpty()) {
		auto *timer = new QTimer(this);
		timer->setInterval(24 * 60 * 60 * 1000);
		connect(timer, &QTimer::timeout, this, [this] {
			if (settings_.value("checkUpdates", true).toBool())
				check(true);
		});
		timer->start();
		QTimer::singleShot(15000, this, [this] {
			if (settings_.value("checkUpdates", true).toBool())
				check(true);
		});
	}
}

bool AboutUpdates::preferencesChanged() const
{
	return automatic_->isChecked() != settings_.value("checkUpdates", true).toBool() ||
	       reopen_->isChecked() != settings_.value("reopenAfterUpdate", true).toBool();
}

void AboutUpdates::writePreferences(QSettings &target) const
{
	target.setValue("checkUpdates", automatic_->isChecked());
	target.setValue("reopenAfterUpdate", reopen_->isChecked());
}

void AboutUpdates::resetPreferences()
{
	settings_.sync();
	automatic_->setChecked(settings_.value("checkUpdates", true).toBool());
	reopen_->setChecked(settings_.value("reopenAfterUpdate", true).toBool());
}

void AboutUpdates::check(bool automatic)
{
	if (pending_)
		return;
	const auto lastCheck = settings_.value("lastUpdateCheck").toDateTime();
	if (automatic && !updateCheckDue(lastCheck, QDateTime::currentDateTimeUtc()))
		return;
	pending_ = true;
	check_->setEnabled(false);
	install_->setEnabled(false);
	status_->setText(tr("Checking for updates…"));
	QNetworkRequest request(
		QUrl("https://api.github.com/repos/technicallyalex/recording-folder-dock/releases/latest"));
	request.setRawHeader("Accept", "application/vnd.github+json");
	request.setRawHeader("User-Agent", "RecordingFolderDock/" RFD_VERSION);
	request.setTransferTimeout(15000);
	auto *reply = network_.get(request);
	connect(reply, &QNetworkReply::readyRead, this, [reply] {
		if (reply->bytesAvailable() > 1024 * 1024)
			reply->abort();
	});
	connect(reply, &QNetworkReply::finished, this, [this, reply] {
		pending_ = false;
		check_->setEnabled(true);
		const auto data = reply->readAll();
		if (reply->error() != QNetworkReply::NoError || data.size() > 1024 * 1024) {
			status_->setText(tr("Could not check for updates"));
			detail_->setText(
				tr("Check your connection and try again. Your installed version is unchanged."));
		} else {
			const auto json = QJsonDocument::fromJson(data);
			if (!json.isObject() || json.object().value("tag_name").toString().isEmpty()) {
				status_->setText(tr("Release information could not be read"));
			} else {
				settings_.setValue("lastUpdateCheck", QDateTime::currentDateTimeUtc());
				render(json.object());
			}
		}
		reply->deleteLater();
	});
}

void AboutUpdates::preview(const QJsonObject &release)
{
	render(release);
}

void AboutUpdates::render(const QJsonObject &json)
{
	release_ = parseUpdateRelease(json, RFD_VERSION, suffix());
	emit updateAvailable(release_.newer);
	if (release_.version.isEmpty()) {
		status_->setText(tr("No compatible stable release found"));
		return;
	}
	notes_->setPlainText(release_.notes);
	install_->setVisible(release_.newer);
	check_->setVisible(!release_.newer);
	install_->setEnabled(release_.newer && !release_.url.isEmpty());
	if (release_.newer) {
		status_->setText(tr("Version %1 is available").arg(release_.version));
		detail_->setText(
			release_.url.isEmpty()
				? tr("No verified package is available for this installation. See the repository for installation options.")
				: tr("OBS closes after the download. Your settings are kept and the previous version is backed up."));
	} else {
		status_->setText(tr("You’re up to date"));
		detail_->setText(QVersionNumber::fromString(RFD_VERSION) > QVersionNumber::fromString(release_.version)
					 ? tr("This development build is newer than the latest published release (%1).")
						   .arg(release_.version)
					 : tr("Installed: %1").arg(RFD_VERSION));
	}
	if (QFile::exists("/.flatpak-info")) {
		install_->setEnabled(release_.newer);
		detail_->setText(tr(
			"Use your software manager or Flatpak to update this plugin. OBS must be restarted afterward."));
		reopen_->hide();
	}
}

void AboutUpdates::install()
{
	if (pending_ || !release_.newer)
		return;
	if (QFile::exists("/.flatpak-info")) {
		QDesktopServices::openUrl(QUrl(repository + "/blob/main/docs/INSTALLATION.md#obs-flatpak"));
		return;
	}
	if (release_.url.isEmpty())
		return;
	if (hasPendingEdits && hasPendingEdits()) {
		detail_->setText(tr("Save or discard your changes before updating."));
		return;
	}
	if (busy_()) {
		detail_->setText(tr(
			"Finish any recording or stream and stop the replay buffer and virtual camera before updating."));
		return;
	}
	pending_ = true;
	install_->setEnabled(false);
	check_->setEnabled(false);
	status_->setText(tr("Downloading update…"));
	const QString stage = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
			      "/recording-folder-dock-updates/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
	if (!QDir().mkpath(stage)) {
		pending_ = false;
		check_->setEnabled(true);
		install_->setEnabled(true);
		status_->setText(tr("Could not create the update folder."));
		return;
	}
	auto *file = new QSaveFile(stage + "/package", this);
	if (!file->open(QIODevice::WriteOnly)) {
		pending_ = false;
		check_->setEnabled(true);
		install_->setEnabled(true);
		status_->setText(tr("Could not save the update. Check folder permissions and free space."));
		file->deleteLater();
		return;
	}
	QNetworkRequest request(QUrl(release_.url));
	request.setTransferTimeout(30000);
	auto *reply = network_.get(request);
	auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
	auto bytes = std::make_shared<qint64>(0);
	connect(reply, &QNetworkReply::readyRead, this, [reply, file, hash, bytes] {
		const auto data = reply->readAll();
		*bytes += data.size();
		if (*bytes > 100 * 1024 * 1024 || file->write(data) != data.size()) {
			reply->abort();
			return;
		}
		hash->addData(data);
	});
	const auto digest = release_.sha256;
	connect(reply, &QNetworkReply::finished, this, [this, reply, file, hash, stage, digest] {
		pending_ = false;
		check_->setEnabled(true);
		install_->setEnabled(true);
		const bool verified = reply->error() == QNetworkReply::NoError &&
				      hash->result().toHex() == digest.toLatin1();
		reply->deleteLater();
		if (!verified || !file->commit()) {
			file->cancelWriting();
			status_->setText(tr("Update download could not be verified"));
			detail_->setText(tr("Nothing was installed. Check your connection and try again."));
			file->deleteLater();
			return;
		}
		file->deleteLater();
		if (hasPendingEdits && hasPendingEdits()) {
			status_->setText(tr("Version %1 is available").arg(release_.version));
			detail_->setText(tr("Save or discard your changes before updating."));
			return;
		}
		if (busy_()) {
			status_->setText(tr("OBS is busy; update postponed"));
			detail_->setText(tr(
				"Finish any recording or stream and stop the replay buffer and virtual camera before updating."));
			return;
		}
#ifdef Q_OS_WIN
		const QString helper = "update-windows.ps1";
		QString program =
			qEnvironmentVariable("SystemRoot") + "/System32/WindowsPowerShell/v1.0/powershell.exe";
		QStringList args{"-NoProfile", "-WindowStyle",      "Hidden", "-ExecutionPolicy", "Bypass",
				 "-File",      stage + "/" + helper};
#else
		const QString helper = "update-linux.py";
		QString program = QStandardPaths::findExecutable("python3");
		QStringList args{stage + "/" + helper};
#endif
		if (program.isEmpty() || !QFile::copy(":/updates/" + helper, stage + "/" + helper)) {
			status_->setText(tr("Could not prepare the update helper"));
			return;
		}
		args << QString::number(QCoreApplication::applicationPid()) << QCoreApplication::applicationFilePath()
		     << (reopen_->isChecked() ? "1" : "0") << digest
		     << (QCoreApplication::arguments().contains("--portable") ? "1" : "0");
		if (!QProcess::startDetached(program, args, stage)) {
			status_->setText(tr("Could not start the update helper"));
			return;
		}
		status_->setText(tr("Closing OBS to install the update…"));
		// Close the main window normally so OBS saves its state and may cancel shutdown.
		auto *main = parentWidget();
		while (main && main->parentWidget())
			main = main->parentWidget();
		if (main)
			main->close();
	});
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "filesystem-probe.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QProcessEnvironment>
#ifdef Q_OS_WIN
#include <QBuffer>
#include <QImage>
#include <qt_windows.h>
#include <shellapi.h>
#include <objbase.h>
#endif
namespace {
QJsonObject volumeJson(const FolderVolume &v)
{
	return {{"device", QString::fromLatin1(v.device.toBase64())}, {"root", v.root}};
}
FolderVolume volumeRead(const QJsonObject &v)
{
	return {QByteArray::fromBase64(v["device"].toString().toLatin1()), v["root"].toString()};
}
QString message(const char *s)
{
	return QCoreApplication::translate("FolderHealth", s);
}
} // namespace
FolderHealth prepareFolder(const FolderRequest &r)
{
	if (r.applicationIcon) {
		FolderHealth result;
		result.path = r.path;
#ifdef Q_OS_WIN
		if (!r.path.isEmpty() && QDir::isAbsolutePath(r.path)) {
			const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
			SHFILEINFOW info{};
			const auto nativePath = QDir::toNativeSeparators(r.path);
			if (SHGetFileInfoW(reinterpret_cast<LPCWSTR>(nativePath.utf16()), 0, &info, sizeof(info),
					   SHGFI_ICON | SHGFI_SMALLICON) &&
			    info.hIcon) {
				const auto image = QImage::fromHICON(info.hIcon);
				DestroyIcon(info.hIcon);
				QBuffer buffer(&result.iconPng);
				buffer.open(QIODevice::WriteOnly);
				result.accessible = image.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation)
							    .save(&buffer, "PNG");
			}
			if (SUCCEEDED(initialized))
				CoUninitialize();
		}
#endif
		return result;
	}
	if (r.recover)
		return checkFolder(r.path, true, r.expected);
	FolderHealth h;
	h.path = r.path;
	if (r.path.isEmpty() || !QDir::isAbsolutePath(r.path)) {
		h.error = message("Choose an existing folder using an absolute path.");
		return h;
	}
	const auto v = folderVolume(r.path);
	if (r.expected.known() && !(v == r.expected)) {
		h.error = message(
			"The preset's original drive is unavailable. Reconnect it before selecting this preset.");
		return h;
	}
	if (r.createMissing && !QFileInfo(r.path).isDir() && (!v.known() || !QDir().mkpath(r.path))) {
		h.error = message("Could not create folder. Check drive availability and permissions.");
		return h;
	}
	h = checkFolder(r.path, false, {});
	if (h.accessible && r.writeProbe) {
		QTemporaryFile probe(QDir(r.path).filePath(".obs-folder-write-test-XXXXXX"));
		if (!probe.open() || probe.write("obs", 3) != 3 || !probe.flush()) {
			h.accessible = false;
			h.error = message(
				"OBS cannot write to this folder. Choose another folder or check its permissions.");
		}
	}
	return h;
}
QByteArray folderRequestJson(const FolderRequest &r)
{
	return QJsonDocument(QJsonObject{{"id", 1},
					 {"mode", r.applicationIcon ? "icon" : (r.recover ? "health" : "prepare")},
					 {"path", r.path},
					 {"createMissing", r.createMissing},
					 {"recover", r.recover},
					 {"writeProbe", r.writeProbe},
					 {"applicationIcon", r.applicationIcon},
					 {"volume", volumeJson(r.expected)}})
		.toJson(QJsonDocument::Compact);
}
FolderRequest folderRequestFromJson(const QByteArray &b)
{
	const auto o = QJsonDocument::fromJson(b).object();
	return {o["path"].toString(),     o["createMissing"].toBool(),        o["recover"].toBool(),
		o["writeProbe"].toBool(), volumeRead(o["volume"].toObject()), o["applicationIcon"].toBool()};
}
QByteArray folderHealthJson(const FolderHealth &h)
{
	return QJsonDocument(QJsonObject{{"path", h.path},
					 {"accessible", h.accessible},
					 {"exists", h.exists},
					 {"recovered", h.recovered},
					 {"error", h.error},
					 {"iconPng", QString::fromLatin1(h.iconPng.toBase64())},
					 {"volume", volumeJson(h.volume)}})
		.toJson(QJsonDocument::Compact);
}
FolderHealth folderHealthFromJson(const QByteArray &b)
{
	const auto o = QJsonDocument::fromJson(b).object();
	FolderHealth h;
	h.path = o["path"].toString();
	h.accessible = o["accessible"].toBool();
	h.exists = o["exists"].toBool();
	h.recovered = o["recovered"].toBool();
	const auto error = o["error"].toString().toUtf8();
	h.error = error.isEmpty() ? QString() : QCoreApplication::translate("FolderHealth", error.constData());
	h.volume = volumeRead(o["volume"].toObject());
	h.iconPng = QByteArray::fromBase64(o["iconPng"].toString().toLatin1());
	return h;
}
FilesystemProbe::FilesystemProbe(QObject *parent, QString program) : QObject(parent), program_(program)
{
	if (program_.isEmpty())
		program_ = QCoreApplication::applicationDirPath() + "/rfd-filesystem-helper"
#ifdef Q_OS_WIN
								    ".exe"
#endif
			;
	timer_.setSingleShot(true);
	connect(&timer_, &QTimer::timeout, this, [this] {
		FolderHealth h;
		h.path = path_;
		h.error = message("Folder check timed out. Check drive availability and try again.");
		complete(h);
	});
}
FilesystemProbe::~FilesystemProbe()
{
	cancel();
}
void FilesystemProbe::cancel()
{
	timer_.stop();
	callback_ = {};
	output_.clear();
	if (!process_)
		return;
	auto *p = process_;
	process_ = nullptr;
	p->disconnect(this);
	p->setParent(nullptr);
	if (p->state() == QProcess::NotRunning)
		p->deleteLater();
	else {
		if (p->state() == QProcess::Starting)
			QObject::connect(p, SIGNAL(started()), p, SLOT(kill()));
		QObject::connect(p, SIGNAL(finished(int, QProcess::ExitStatus)), p, SLOT(deleteLater()));
		QObject::connect(p, SIGNAL(errorOccurred(QProcess::ProcessError)), p, SLOT(deleteLater()));
		p->kill();
	}
}
void FilesystemProbe::complete(FolderHealth h)
{
	auto cb = std::move(callback_);
	cancel();
	if (cb)
		cb(std::move(h));
}
void FilesystemProbe::request(const FolderRequest &r, std::function<void(FolderHealth)> cb, int timeoutMs)
{
	cancel();
	path_ = r.path;
	callback_ = std::move(cb);
	auto *p = new QProcess(this);
	process_ = p;
#ifdef Q_OS_WIN
	auto environment = QProcessEnvironment::systemEnvironment();
	environment.insert("PATH", QDir::toNativeSeparators(QCoreApplication::applicationDirPath()) + ";" +
					   environment.value("PATH"));
	p->setProcessEnvironment(environment);
#endif
	connect(p, &QProcess::started, this, [this, p, r] {
		p->write(folderRequestJson(r) + '\n');
		p->closeWriteChannel();
	});
	connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
		output_ += p->readAllStandardOutput();
		if (output_.size() > 65536) {
			FolderHealth h;
			h.path = path_;
			h.error = message("Invalid folder check response.");
			complete(h);
			return;
		}
		if (output_.contains('\n')) {
			auto h = folderHealthFromJson(output_.left(output_.indexOf('\n')));
			if (h.path != path_ || (!h.accessible && h.error.isEmpty())) {
				h.accessible = false;
				h.exists = false;
				h.recovered = false;
				h.volume = {};
				h.iconPng.clear();
				h.path = path_;
				h.error = message("Folder is unavailable or the folder check failed.");
			}
			complete(h);
		}
	});
	connect(p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
		if (e == QProcess::FailedToStart) {
			FolderHealth h;
			h.path = path_;
			h.error = message("Could not start folder check helper.");
			complete(h);
		}
	});
	connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int, QProcess::ExitStatus) {
		if (callback_) {
			FolderHealth h;
			h.path = path_;
			h.error = message("Folder check helper exited without a result.");
			complete(h);
		}
	});
	timer_.start(timeoutMs);
	p->start(program_, QStringList{});
}

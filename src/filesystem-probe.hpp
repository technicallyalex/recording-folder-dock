// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "folder-health.hpp"
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>
struct FolderRequest {
	QString path;
	bool createMissing = false;
	bool recover = false;
	bool writeProbe = false;
	FolderVolume expected;
	bool applicationIcon = false;
};
FolderHealth prepareFolder(const FolderRequest &request);
QByteArray folderRequestJson(const FolderRequest &request);
FolderRequest folderRequestFromJson(const QByteArray &bytes);
QByteArray folderHealthJson(const FolderHealth &health);
FolderHealth folderHealthFromJson(const QByteArray &bytes);
class FilesystemProbe final : public QObject {
public:
	explicit FilesystemProbe(QObject *parent = nullptr, QString program = {});
	~FilesystemProbe() override;
	void request(const FolderRequest &request, std::function<void(FolderHealth)> callback, int timeoutMs = 4000);
	void cancel();
	QString program() const { return program_; }

private:
	QString program_;
	QProcess *process_ = nullptr;
	QTimer timer_;
	QByteArray output_;
	std::function<void(FolderHealth)> callback_;
	QString path_;
	void complete(FolderHealth result);
};

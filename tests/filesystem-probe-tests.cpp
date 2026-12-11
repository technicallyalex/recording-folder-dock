// SPDX-License-Identifier: GPL-2.0-or-later
#include "filesystem-probe.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>
#include <QTimer>
#include <QFile>
#ifdef Q_OS_WIN
#include <QImage>
#endif
#include <iostream>
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (qEnvironmentVariableIsSet("RFD_TEST_WRONG_PATH")) {
		FolderHealth wrong;
		wrong.path = "wrong-path";
		wrong.accessible = true;
		std::cout << folderHealthJson(wrong).constData() << std::endl;
		return 0;
	}
	if (qEnvironmentVariableIsSet("RFD_TEST_DELAY")) {
		QThread::msleep(2000);
		QFile marker(qEnvironmentVariable("RFD_TEST_DELAY"));
		if (!marker.open(QIODevice::WriteOnly) || marker.write("survived") != 8)
			return 1;
		return 0;
	}
	int failures = 0;
	auto check = [&](bool ok, const char *name) {
		if (!ok) {
			std::cerr << name << std::endl;
			++failures;
		}
	};
	QTemporaryDir temp;
	FolderRequest request{temp.filePath("created"), true, false, true, {}};
	const auto prepared = prepareFolder(request);
	check(prepared.accessible, "local prepare");
	check(checkFolder(request.path, false, {}).accessible, "local health");
	FilesystemProbe real;
	QEventLoop loop;
	bool called = false;
	real.request(request, [&](FolderHealth h) {
		called = h.accessible;
		loop.quit();
	});
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	check(called, "actual helper roundtrip");
#ifdef Q_OS_WIN
	FolderRequest iconRequest{QCoreApplication::applicationFilePath(), false, false, false, {}, true};
	check(folderRequestFromJson(folderRequestJson(iconRequest)).applicationIcon,
	      "application icon mode survives protocol roundtrip");
	bool iconReady = false;
	real.request(iconRequest, [&](FolderHealth result) {
		const auto image = QImage::fromData(result.iconPng, "PNG");
		iconReady = result.accessible && !image.isNull() && image.width() <= 32 && image.height() <= 32 &&
			    result.iconPng.size() < 16384;
		loop.quit();
	});
	loop.exec();
	check(iconReady, "bounded helper returns a compact real Windows executable icon");
#endif
	qputenv("RFD_TEST_WRONG_PATH", "1");
	FilesystemProbe malformed(nullptr, QCoreApplication::applicationFilePath());
	bool rejected = false;
	malformed.request(request, [&](FolderHealth h) {
		rejected = !h.accessible && !h.error.isEmpty();
		loop.quit();
	});
	loop.exec();
	qunsetenv("RFD_TEST_WRONG_PATH");
	check(rejected, "wrong-path success response is rejected");
	const auto marker = temp.filePath("canceled-helper-survived");
	qputenv("RFD_TEST_DELAY", marker.toUtf8());
	FilesystemProbe slow(nullptr, QCoreApplication::applicationFilePath());
	int ticks = 0;
	QTimer timer;
	QObject::connect(&timer, &QTimer::timeout, [&] { ++ticks; });
	timer.start(10);
	bool timeout = false;
	slow.request(
		request,
		[&](FolderHealth h) {
			timeout = !h.error.isEmpty();
			loop.quit();
		},
		120);
	loop.exec();
	check(timeout && ticks >= 3, "responsive timeout");
	bool stale = false;
	slow.request(request, [&](FolderHealth) { stale = true; }, 50);
	slow.cancel();
	QTimer::singleShot(100, &loop, &QEventLoop::quit);
	loop.exec();
	check(!stale, "canceled callback discarded");
	QElapsedTimer elapsed;
	elapsed.start();
	{
		FilesystemProbe doomed(nullptr, QCoreApplication::applicationFilePath());
		doomed.request(request, [](FolderHealth) {}, 4000);
	}
	check(elapsed.elapsed() < 250, "nonblocking destruction");
	qunsetenv("RFD_TEST_DELAY");
	QTimer::singleShot(2300, &loop, &QEventLoop::quit);
	loop.exec();
	check(!QFile::exists(marker), "canceled starting and running children never reach delayed work");
	return failures ? 1 : 0;
}

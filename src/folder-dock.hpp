// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <obs-frontend-api.h>
#include <QPointer>
#include <QWidget>
#include <QStringList>
#include <QSettings>
#include <QElapsedTimer>
#include <memory>
#include <functional>
#include <QHash>
#include <QThreadPool>
#include "folder-health.hpp"
#include "filesystem-probe.hpp"
#include "game-detection.hpp"

class QMenu;
class QDialog;

class QFileDialog;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

class FolderDock final : public QWidget {
	Q_OBJECT
public:
	explicit FolderDock(QWidget *parent = nullptr, const QString &settingsFile = {},
			    std::function<qint64()> clock = {}, bool synchronousChecks = false,
			    std::function<GameSnapshot()> gameProbe = {}, const QString &probeProgram = {});
	~FolderDock() override;
	bool applyFolder(const QString &folder, QString &error);
	void refresh();

private:
	static void onEvent(obs_frontend_event event, void *data);
	void chooseFolder(const QString &folder = {}, bool createMissing = false, bool gameSelection = false);
	void selectDestination();
	void finishSelection(const QString &folder);
	void editPresets();
	void editFilenames();
	void prepareRecordingFilename();
	void restoreRecordingFilename();
	QString activeFilenameLabel() const;
	QHash<QString, QString> filenameLabels_;
	bool prefixPreset_ = false;
	bool prefixFallback_ = false;
	QString fallbackExecutable_;
	qint64 fallbackObservedAt_ = -10000;
	QString originalFilenameFormat_;
	QString suppliedFilenameFormat_;
	bool originalFilenameUser_ = false;
	bool filenameOverride_ = false;
	void loadLocations();
	bool saveLocations(const QList<QPair<QString, QString>> *candidate = nullptr,
			   const QHash<QString, FolderVolume> *bindings = nullptr,
			   const QHash<QString, QString> *games = nullptr,
			   const QHash<QString, QString> *labels = nullptr);
	void updateLocations();
	void updatePresetMenu();
	void scanGames();
	void applyGameSnapshot(const GameSnapshot &snapshot);
	QPushButton *gameAuto_;
	QTimer *gameTimer_;
	QThreadPool gamePool_;
	std::function<GameSnapshot()> gameProbe_;
	bool gameScanPending_ = false;
	unsigned long long gameScanGeneration_ = 0;
	bool gameChange_ = false;
	QHash<QString, QString> games_;
	QString gameCandidate_;
	QString gameApplied_;
	qint64 gameCandidateSince_ = 0;
	qint64 gameRetryAt_ = 0;
	void rememberFolder(const QString &folder);
	void maintainPresetFolder(const QString &folder);
	void invalidateFolderHealth();
	void acceptFolderHealth(const FolderHealth &health, unsigned long long revision);
	qint64 now() const;
	enum class Operation { Idle, Checking, Stopping, Choosing, Resuming };
	Operation operation_ = Operation::Idle;
	std::function<qint64()> clock_;
	QElapsedTimer lifetime_;
	bool synchronousChecks_;
	FilesystemProbe *healthProbe_;
	FilesystemProbe *selectionProbe_;
	FilesystemProbe *editorProbe_;
	FolderHealth validatedSelection_;
	unsigned long long selectionGeneration_ = 0;
	void preflight(const QString &folder, bool createMissing, std::function<void()> ready);
	bool healthPending_ = false;
	QString healthPath_;
	qint64 nextHealthCheck_ = 0;
	int healthFailures_ = 0;
	FolderHealth health_;
	QHash<QString, FolderVolume> volumes_;
	void openPicker();
	void continueFolderChange();
	void beginRecordingResume();
	void continueRecordingResume();
	void cancelRecordingHandoff();
	QString unavailableReason(bool ignoreOutputs = false) const;
	QString destinationIdentity() const;
	QLineEdit *path_;
	QString recoveryError_;
	QLabel *folderAccess_;
	QWidget *noticePanel_;
	QLabel *noticeLabel_;
	QLabel *gameSetup_;
	QString dismissedNotice_;
	QPushButton *choose_;
	QPushButton *open_;
	QPushButton *automatic_;
	QPushButton *resumeRecording_;
	QPushButton *editPresets_;
	QPushButton *presets_;
	QMenu *presetMenu_;
	QPushButton *recents_;
	QMenu *recentMenu_;
	QPointer<QDialog> editor_;
	QByteArray presetGeometry_;
	QByteArray presetSplitter_;
	std::unique_ptr<QSettings> settings_;
	QList<QPair<QString, QString>> locations_;
	QStringList recentPaths_;
	QString pendingFolder_;
	qint64 stopStartedAt_ = 0;
	bool resumeAfterSwitch_ = false;
	bool resumeRequested_ = false;
	qint64 resumeStartedAt_ = 0;
	unsigned long long handoffRevision_ = 0;
	QString handoffFolder_;
	QString handoffKey_;
	QTimer *changePoll_;
	bool recordingStopping_ = false;
	bool replayStarting_ = false;
	bool replayStopping_ = false;
	bool stopRecordingRequested_ = false;
	QString notice_;
	QPointer<QFileDialog> picker_;
	bool recordingBusy_ = false;
	bool replayBusy_ = false;
	bool profileChanging_ = false;
	bool shuttingDown_ = false;
	unsigned long long profileRevision_ = 0;
};

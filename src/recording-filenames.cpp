// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "filename-prefix.hpp"
#include "plugin-ui.hpp"
#include <util/config-file.h>
#include <QDialog>
#include <QComboBox>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include "preset-inspector.hpp"
#include <QVBoxLayout>
#include "settings-store.hpp"

QString FolderDock::activeFilenamePreset() const
{
	auto *config = obs_frontend_get_profile_config();
	if (!config)
		return {};
	const bool advanced = QString::fromUtf8(config_get_string(config, "Output", "Mode")) == "Advanced";
	const bool ffmpeg = advanced && QString::fromUtf8(config_get_string(config, "AdvOut", "RecType")) == "FFmpeg";
	const char *section = advanced ? "AdvOut" : "SimpleOutput";
	const char *key = ffmpeg ? "FFFilePath" : advanced ? "RecFilePath" : "FilePath";
	const auto path = normalizedFolder(QString::fromUtf8(config_get_string(config, section, key)));
	QString label;
	bool found = false;
	for (const auto &preset : locations_) {
		if (normalizedFolder(preset.second) != path)
			continue;
		// Multiple presets sharing a destination do not imply a unique filename label.
		if (found)
			return {};
		found = true;
		label = preset.first;
	}
	return label;
}

void FolderDock::prepareRecordingFilename()
{
	restoreRecordingFilename();
	if (shuttingDown_ || profileChanging_ || filenameMode_ == FilenameNamingMode::Off)
		return;
	auto *config = obs_frontend_get_profile_config();
	if (!config)
		return;
	if (QString::fromUtf8(config_get_string(config, "AdvOut", "RecType")) == "FFmpeg" &&
	    QString::fromUtf8(config_get_string(config, "Output", "Mode")) == "Advanced" &&
	    !config_get_bool(config, "AdvOut", "FFOutputToFile"))
		return;
	originalFilenameFormat_ = QString::fromUtf8(config_get_string(config, "Output", "FilenameFormatting"));
	originalFilenameUser_ = config_has_user_value(config, "Output", "FilenameFormatting");
	const auto executable = now() - fallbackObservedAt_ <= 6000 ? fallbackExecutable_ : QString();
	QString pattern;
	Filenames::Context context;
	const auto name = activeFilenamePreset();
	const auto id = filenameSettings_.ids.value(name);
	if (!id.isEmpty()) {
		context = {name, filenameLabels_.value(name), games_.value(name)};
		pattern = Filenames::patternForContext(filenameSettings_, id, false, context, executable);
	} else if (filenameSettings_.unmatchedConfigured || filenameMode_ == FilenameNamingMode::UnmatchedGame) {
		const bool advanced = QString::fromUtf8(config_get_string(config, "Output", "Mode")) == "Advanced";
		const bool ffmpeg = advanced &&
				    QString::fromUtf8(config_get_string(config, "AdvOut", "RecType")) == "FFmpeg";
		const auto folder = normalizedFolder(
			QString::fromUtf8(config_get_string(config, advanced ? "AdvOut" : "SimpleOutput",
							    ffmpeg     ? "FFFilePath"
							    : advanced ? "RecFilePath"
								       : "FilePath")));
		for (const auto &preset : locations_)
			if (normalizedFolder(preset.second) == folder)
				return;
		if (filenameSettings_.unmatchedConfigured) {
			context.executable = executable;
			pattern = Filenames::patternForRule(filenameSettings_.unmatched.recording, context, executable);
		} else if (!executable.isEmpty()) {
			bool linked = false;
			for (const auto &game : games_)
				if (!game.isEmpty() && gameExecutableKey(game) == gameExecutableKey(executable))
					linked = true;
			if (!linked) {
				context.executable = executable;
				pattern = "{game}_{obs_filename}";
			}
		}
	}
	suppliedFilenameFormat_ =
		pattern.isEmpty() || !Filenames::validatePattern(pattern).isEmpty()
			? originalFilenameFormat_
			: Filenames::compile(pattern, context, originalFilenameFormat_, filenameCounter_->fetch_add(1));
	if (suppliedFilenameFormat_.trimmed().isEmpty())
		suppliedFilenameFormat_ = originalFilenameFormat_;
	if (suppliedFilenameFormat_ == originalFilenameFormat_)
		return;
	filenameOverride_ = true;
	config_set_string(config, "Output", "FilenameFormatting", suppliedFilenameFormat_.toUtf8().constData());
	// OBS reads the format synchronously after RECORDING_STARTING. Restore before
	// returning to the event loop, including failed recording starts. Never save it.
	QTimer::singleShot(0, this, &FolderDock::restoreRecordingFilename);
}

void FolderDock::restoreRecordingFilename()
{
	if (!filenameOverride_)
		return;
	filenameOverride_ = false;
	auto *config = obs_frontend_get_profile_config();
	if (!config)
		return;
	// Do not overwrite a later change made by OBS or another plugin.
	if (QString::fromUtf8(config_get_string(config, "Output", "FilenameFormatting")) != suppliedFilenameFormat_)
		return;
	if (originalFilenameUser_)
		config_set_string(config, "Output", "FilenameFormatting", originalFilenameFormat_.toUtf8().constData());
	else
		config_remove_value(config, "Output", "FilenameFormatting");
}

void FolderDock::updateReplayFilename()
{
	if (filenameCounter_->load() != persistedFilenameCounter_ && settings_) {
		const auto next = filenameCounter_->load();
		if (saveSettingsAtomically(settings_->fileName(),
					   [next](QSettings &s) { s.setValue("filenameCounter", next); }))
			persistedFilenameCounter_ = next;
	}
	if (shuttingDown_ || profileChanging_ || !obs_frontend_replay_buffer_active()) {
		replayFilenames_.reset();
		return;
	}
	bool overrides = filenameMode_ != FilenameNamingMode::Off &&
			 (filenameSettings_.unmatchedConfigured ? filenameSettings_.unmatched.replay.source != "obs"
								: filenameMode_ == FilenameNamingMode::UnmatchedGame);
	if (filenameMode_ != FilenameNamingMode::Off)
		for (const auto &preset : filenameSettings_.presets)
			overrides = overrides || preset.replay.source != "obs";
	if (!overrides) {
		replayFilenames_.reset();
		return;
	}
	auto *output = obs_frontend_get_replay_buffer_output();
	if (!output) {
		replayFilenames_.reset();
		return;
	}
	if (replayFilenames_ && replayFilenames_->output() != output)
		replayFilenames_.reset();
	if (!replayFilenames_) {
		if (QString::fromUtf8(obs_output_get_id(output)) != "replay_buffer" || (obs_get_version() >> 24) < 33) {
			obs_output_release(output);
			return;
		}
		replayFilenames_ = std::make_unique<ReplayFilenames>(output);
	} else
		obs_output_release(output);
	QList<ReplayFilenamePreset> presets;
	for (const auto &entry : locations_)
		presets.append({filenameSettings_.ids.value(entry.first),
				entry.second,
				{entry.first, filenameLabels_.value(entry.first), games_.value(entry.first)}});
	replayFilenames_->update(static_cast<int>(filenameMode_), filenameSettings_, presets,
				 now() - fallbackObservedAt_ <= 6000 ? fallbackExecutable_ : QString(),
				 filenameCounter_);
}

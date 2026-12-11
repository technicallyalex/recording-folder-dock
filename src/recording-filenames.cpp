// SPDX-License-Identifier: GPL-2.0-or-later
#include "folder-dock.hpp"
#include "filename-prefix.hpp"
#include "plugin-ui.hpp"
#include <util/config-file.h>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include "preset-inspector.hpp"
#include <QVBoxLayout>

QString FolderDock::activeFilenameLabel() const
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
		label = filenameLabels_.value(preset.first);
	}
	return label;
}

void FolderDock::prepareRecordingFilename()
{
	restoreRecordingFilename();
	if (shuttingDown_ || profileChanging_ || (!prefixPreset_ && !prefixFallback_))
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
	suppliedFilenameFormat_ = recordingFilenameFormat(originalFilenameFormat_, activeFilenameLabel(), executable,
							  prefixPreset_, prefixFallback_);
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

void FolderDock::editFilenames()
{
	if (auto *existing = findChild<QDialog *>("filenameEditor")) {
		existing->raise();
		existing->activateWindow();
		return;
	}
	auto *dialog = new QDialog(editor_ ? static_cast<QWidget *>(editor_.data()) : this);
	dialog->setObjectName("filenameEditor");
	dialog->setWindowTitle(tr("Recording filenames"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	PluginUi::apply(dialog, PluginUi::appearance(this));
	dialog->resize(560, 440);
	dialog->setMinimumWidth(440);
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(10);
	new PluginUi::DockMinimum(dialog, dialog);
	auto *preset = new PluginUi::SwitchButton(tr("Add preset filename label"), dialog);
	preset->setObjectName("filenamePresetToggle");
	preset->setCheckable(true);
	preset->setChecked(prefixPreset_);
	layout->addWidget(preset);
	auto help = [dialog, layout](const QString &text) {
		auto *label = new QLabel(text, dialog);
		label->setTextFormat(Qt::PlainText);
		label->setWordWrap(true);
		layout->addWidget(label);
	};
	help(tr("Uses the active preset’s Filename label, followed by OBS’s original filename."));
	auto *fallback = new PluginUi::SwitchButton(tr("Use executable name as fallback"), dialog);
	fallback->setObjectName("filenameFallbackToggle");
	fallback->setCheckable(true);
	fallback->setChecked(prefixFallback_);
	fallback->setEnabled(gameDetectionSupported() || bool(gameProbe_));
	layout->addWidget(fallback);
#ifdef Q_OS_WIN
	help(tr("Without a preset label, uses the foreground application’s executable name without .exe. This does not identify games: bf6.exe becomes bf6. Start the game before recording."));
#else
	help(gameDetectionSupported()
		     ? tr("Without a preset label, uses an unambiguous linked game’s executable name. Unlinked game detection is unavailable on Linux.")
		     : tr("Executable detection is unavailable in Flatpak. Preset filename labels still work."));
#endif
	auto *previewTitle =
		new QLabel(editor_ ? tr("Preview — selected preset") : tr("Preview — current destination"), dialog);
	previewTitle->setObjectName("filenamePreviewScope");
	layout->addWidget(previewTitle);
	auto *preview = new QLineEdit(dialog);
	preview->setObjectName("filenamePreview");
	preview->setAccessibleName(tr("Example recording filename"));
	preview->setReadOnly(true);
	layout->addWidget(preview);
	auto updatePreview = [this, preset, fallback, preview, previewTitle] {
		QString label = activeFilenameLabel();
		previewTitle->setText(tr("Preview — current destination"));
		if (editor_) {
			auto *inspector = editor_->findChild<PresetInspector *>("presetInspector");
			label.clear();
			const bool selected = inspector && inspector->currentRow() >= 0;
			previewTitle->setText(selected ? tr("Preview — selected preset")
						       : tr("Preview — no preset selected"));
			if (selected && inspector->item(inspector->currentRow(), 3))
				label = inspector->item(inspector->currentRow(), 3)->text();
		}
		const auto executable = now() - fallbackObservedAt_ <= 6000 ? fallbackExecutable_ : QString();
		preview->setText(recordingFilenameFormat("2026-12-10 20-43-12.mkv", label, executable,
							 preset->isChecked(), fallback->isChecked()));
		preview->setCursorPosition(0);
	};
	connect(preset, &QPushButton::toggled, dialog, updatePreview);
	connect(fallback, &QPushButton::toggled, dialog, updatePreview);
	auto *previewTimer = new QTimer(dialog);
	previewTimer->setObjectName("filenamePreviewPoll");
	connect(previewTimer, &QTimer::timeout, dialog, updatePreview);
	previewTimer->start(2000);
	updatePreview();
	help(tr("Example timestamp and extension. OBS keeps its own format and container. No available label or executable: keep the original filename. Applies to the next recording; replay filenames are unchanged."));
	help(tr("Save preset edits in the preset manager to apply new filename labels."));
	auto *error = new QLabel(dialog);
	error->setWordWrap(true);
	layout->addWidget(error);
	auto *buttons = new QDialogButtonBox(dialog);
	auto *save = new PluginUi::StableButton(tr("Save"), dialog);
	save->setObjectName("filenameSave");
	buttons->addButton(save, QDialogButtonBox::AcceptRole);
	buttons->addButton(new PluginUi::StableButton(tr("Cancel"), dialog), QDialogButtonBox::RejectRole);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, preset, fallback, error] {
		const bool oldPreset = prefixPreset_, oldFallback = prefixFallback_;
		prefixPreset_ = preset->isChecked();
		prefixFallback_ = fallback->isChecked();
		if (!saveLocations()) {
			prefixPreset_ = oldPreset;
			prefixFallback_ = oldFallback;
			error->setText(tr("Could not save filename settings. Try again."));
			return;
		}
		if (prefixFallback_ || gameAuto_->isChecked()) {
			gameTimer_->start();
			scanGames();
		} else
			gameTimer_->stop();
		dialog->accept();
	});
	PluginUi::apply(dialog, PluginUi::appearance(this));
	dialog->open();
}

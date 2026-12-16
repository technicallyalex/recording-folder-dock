// SPDX-License-Identifier: GPL-2.0-or-later
#include "replay-filenames.hpp"
#include "filename-prefix.hpp"
#include "game-detection.hpp"
#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>
#include <util/platform.h>
#include <util/bmem.h>

namespace {
QString key(const QString &path)
{
	const auto result = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	return result.toCaseFolded();
#else
	return result;
#endif
}
} // namespace
ReplayFilenames::ReplayFilenames(obs_output_t *ownedOutput) : output_(ownedOutput)
{
	signal_handler_connect(obs_output_get_signal_handler(output_), "saving", saving, this);
}
ReplayFilenames::~ReplayFilenames()
{
	signal_handler_disconnect(obs_output_get_signal_handler(output_), "saving", saving, this);
	QMutexLocker lock(&mutex_);
	auto *s = obs_output_get_settings(output_);
	if (!supplied_.isEmpty() && QString::fromUtf8(obs_data_get_string(s, "format")) == supplied_)
		obs_data_set_string(s, "format", original_.toUtf8().constData());
	obs_data_release(s);
	obs_output_release(output_);
}
void ReplayFilenames::update(int mode, const Filenames::Settings &settings, const QList<ReplayFilenamePreset> &presets,
			     const QString &executable, std::shared_ptr<std::atomic<quint64>> counter)
{
	QMutexLocker lock(&mutex_);
	mode_ = mode;
	settings_ = settings;
	presets_ = presets;
	executable_ = executable;
	counter_ = std::move(counter);
}
void ReplayFilenames::saving(void *data, calldata_t *)
{
	auto *self = static_cast<ReplayFilenames *>(data);
	QMutexLocker lock(&self->mutex_);
	auto *s = obs_output_get_settings(self->output_);
	const auto current = QString::fromUtf8(obs_data_get_string(s, "format"));
	if (self->supplied_.isEmpty() || current != self->supplied_)
		self->original_ = current;
	QString pattern;
	Filenames::Context context;
	QString id;
	int matches = 0;
	const auto folder = key(QString::fromUtf8(obs_data_get_string(s, "directory")));
	for (const auto &preset : self->presets_)
		if (key(preset.folder) == folder) {
			id = preset.id;
			context = preset.context;
			++matches;
		}
	if (self->mode_ != 0 && matches == 1 && !id.isEmpty()) {
		pattern = Filenames::patternForContext(self->settings_, id, true, context, self->executable_);

	} else if (self->mode_ != 0 && matches == 0 && self->settings_.unmatchedConfigured) {
		context.executable = self->executable_;
		pattern = Filenames::patternForRule(self->settings_.unmatched.replay, context, self->executable_);
	} else if (self->mode_ == 2 && matches == 0 && !self->executable_.isEmpty()) {
		bool linked = false;
		for (const auto &preset : self->presets_)
			if (!preset.context.executable.isEmpty() &&
			    gameExecutableKey(preset.context.executable) == gameExecutableKey(self->executable_))
				linked = true;
		if (!linked) {
			context = {{}, {}, self->executable_};
			pattern = "{game}_{obs_filename}";
		}
	}
	QString result = self->original_;
	if (!pattern.isEmpty() && Filenames::validatePattern(pattern).isEmpty()) {
		const quint64 count = self->counter_ ? self->counter_->fetch_add(1) : 1;
		const auto compiled = Filenames::compile(pattern, context, self->original_, count);
		char *expanded = os_generate_formatted_filename(nullptr, obs_data_get_bool(s, "allow_spaces"),
								compiled.toUtf8().constData());
		result = QString::fromUtf8(expanded);
		bfree(expanded);
		// Standard OBS replay saves overwrite equal names. Preserve existing media instead.
		const auto directory = QString::fromUtf8(obs_data_get_string(s, "directory"));
		const auto extension = QString::fromUtf8(obs_data_get_string(s, "extension"));
		const auto base = result;
		int suffix = 2;
		while (QFileInfo::exists(QDir(directory).filePath(result + '.' + extension)) && suffix < 64)
			result = base + QStringLiteral(" (%1)").arg(suffix++);
		if (suffix >= 64)
			result = base + '_' + Filenames::newId();
		result.replace('%', "%%");
	}
	obs_data_set_string(s, "format", result.toUtf8().constData());
	self->supplied_ = result;
	obs_data_release(s);
}

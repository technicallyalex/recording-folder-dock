// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "filename-templates.hpp"
#include <obs.h>
#include <QMutex>
#include <atomic>
#include <memory>
struct ReplayFilenamePreset {
	QString id;
	QString folder;
	Filenames::Context context;
};
class ReplayFilenames final {
public:
	explicit ReplayFilenames(obs_output_t *ownedOutput);
	~ReplayFilenames();
	obs_output_t *output() const { return output_; }
	void update(int mode, const Filenames::Settings &settings, const QList<ReplayFilenamePreset> &presets,
		    const QString &executable, std::shared_ptr<std::atomic<quint64>> counter);

private:
	static void saving(void *data, calldata_t *call);
	obs_output_t *output_;
	QMutex mutex_;
	int mode_ = 0;
	Filenames::Settings settings_;
	QList<ReplayFilenamePreset> presets_;
	QString executable_, original_, supplied_;
	std::shared_ptr<std::atomic<quint64>> counter_;
};

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>
#include <QStringList>
#include <functional>

class QSettings;

// Merge owned settings into the existing INI. Only explicitly replaced groups
// are removed; unrelated keys are retained. The callback receives a staging file.
bool saveSettingsAtomically(const QString &file, const std::function<void(QSettings &)> &write,
			    const QStringList &replaceGroups = {}, QString *error = nullptr);

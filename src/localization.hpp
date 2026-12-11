// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QTranslator>
#include <QByteArray>
#include <functional>

namespace Localization {
// Keys preserve the complete UTF-8 source, context and optional disambiguation.
// Every byte except ASCII letters, digits, '_' and '-' is %HH escaped.
QByteArray catalogKey(const char *context, const char *source, const char *comment = nullptr);

class ObsTranslator final : public QTranslator {
public:
	using Lookup = std::function<QString(const QByteArray &)>;
	explicit ObsTranslator(Lookup lookup, QObject *parent = nullptr);
	bool isEmpty() const override { return false; }
	QString translate(const char *context, const char *source, const char *comment = nullptr,
			  int n = -1) const override;

private:
	Lookup lookup_;
};
} // namespace Localization

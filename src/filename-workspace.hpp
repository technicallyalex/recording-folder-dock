// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "filename-templates.hpp"
#include <QWidget>
#include <array>
class PresetInspector;
class QComboBox;
class QLineEdit;
class QLabel;
class QToolButton;
class FilenameWorkspace final : public QWidget {
	Q_OBJECT
public:
	FilenameWorkspace(PresetInspector *inspector, const Filenames::Settings &settings, int mode,
			  QWidget *parent = nullptr);
	Filenames::Settings snapshot() const;
	int mode() const;
	void refresh();
	void setDetectedExecutable(const QString &executable);
	void setFolderContext(const QString &current, const QString &obs);
	void setUnmatchedExpanded(bool expanded);
	bool unmatchedExpanded() const;
	QStringList ignoredApplications() const { return state_.ignoredApplications; }
	void setIgnoredApplications(const QStringList &names);
signals:
	void changed();
	void disclosureChanged(bool expanded);
	void ignoredApplicationsRequested();

private:
	PresetInspector *inspector_;
	QString detectedExecutable_;
	QString currentFolder_, obsFolder_;
	void refreshFolderPath();
	Filenames::Settings state_;
	QToolButton *unmatchedDisclosure_ = nullptr;
	QWidget *unmatchedBody_ = nullptr;
	QComboBox *unmatchedFolderSource_ = nullptr;
	QLineEdit *unmatchedFolder_ = nullptr;
	QWidget *unmatchedFolderRow_ = nullptr;
	std::array<QComboBox *, 2> unmatchedRules_{};
	std::array<QLineEdit *, 2> unmatchedPatterns_{};
	std::array<QWidget *, 2> unmatchedRows_{};
	std::array<QLabel *, 2> unmatchedPreviews_{};
	void refreshUnmatched();
	QWidget *local_;
	std::array<QComboBox *, 2> rules_{};
	std::array<QLabel *, 2> captions_{};
	std::array<QLineEdit *, 2> patterns_{};
	std::array<QLabel *, 2> previews_{};
	std::array<QLabel *, 2> summaries_{};
	std::array<QWidget *, 2> patternRows_{};
};

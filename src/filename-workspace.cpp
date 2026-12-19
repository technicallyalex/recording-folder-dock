// SPDX-License-Identifier: GPL-2.0-or-later
#include "filename-workspace.hpp"
#include "preset-inspector.hpp"
#include "preset-dialog.hpp"
#include "plugin-ui.hpp"
#include <QFrame>
#include <QToolButton>
#include <QGridLayout>
#include <QFileDialog>
#include <QDir>
#include "dock-icons.hpp"
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <QCoreApplication>
#include <memory>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QGraphicsOpacityEffect>
#include <QWidgetAction>
#include <QKeyEvent>
#include <functional>

namespace {
class FilenamePreview final : public QLabel {
public:
	using QLabel::QLabel;
	QSize sizeHint() const override { return QSize(0, fontMetrics().height()); }
	QSize minimumSizeHint() const override { return sizeHint(); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		style()->drawItemText(&painter, contentsRect(), alignment(), palette(), isEnabled(),
				      fontMetrics().elidedText(text(), Qt::ElideMiddle, contentsRect().width()),
				      QPalette::WindowText);
	}
};

void retainHiddenSpace(QWidget *widget)
{
	auto policy = widget->sizePolicy();
	policy.setRetainSizeWhenHidden(true);
	widget->setSizePolicy(policy);
}

QString uiText(const char *s)
{
	return QCoreApplication::translate("FolderDock", s);
}
QString originalFormat(bool replay)
{
	auto *config = obs_frontend_get_profile_config();
	QString format = config ? QString::fromUtf8(config_get_string(config, "Output", "FilenameFormatting"))
				: QString();
	if (format.isEmpty())
		format = "%CCYY-%MM-%DD %hh-%mm-%ss";
	if (replay && config) {
		auto prefix = QString::fromUtf8(config_get_string(config, "SimpleOutput", "RecRBPrefix"));
		auto suffix = QString::fromUtf8(config_get_string(config, "SimpleOutput", "RecRBSuffix"));
		const int slash = qMax(format.lastIndexOf('/'), format.lastIndexOf('\\'));
		if (!prefix.isEmpty())
			format.insert(slash + 1, prefix + (prefix.endsWith(' ') ? "" : " "));
		if (!suffix.isEmpty())
			format += (suffix.startsWith(' ') ? "" : " ") + suffix;
	}
	return format;
}
QString exampleExtension()
{
	auto *config = obs_frontend_get_profile_config();
	const auto section = config && QString::fromUtf8(config_get_string(config, "Output", "Mode")) == "Advanced"
				     ? "AdvOut"
				     : "SimpleOutput";
	const auto format = config ? QString::fromUtf8(config_get_string(config, section, "RecFormat2")) : QString();
	if (format.contains("mp4"))
		return ".mp4";
	if (format.contains("mov"))
		return ".mov";
	if (format == "mpegts")
		return ".ts";
	return format.isEmpty() ? ".mkv" : '.' + format;
}
void setText(QLineEdit *edit, const QString &text)
{
	if (edit->text() != text) {
		const QSignalBlocker blocker(edit);
		edit->setText(text);
		edit->setCursorPosition(0);
	}
}
class TokenSearch final : public QLineEdit {
public:
	using QLineEdit::QLineEdit;
	std::function<void()> choose;
	std::function<void()> navigate;

protected:
	void keyPressEvent(QKeyEvent *event) override
	{
		if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
			if (choose)
				choose();
			event->accept();
			return;
		}
		if (event->key() == Qt::Key_Down) {
			if (navigate)
				navigate();
			event->accept();
			return;
		}
		QLineEdit::keyPressEvent(event);
	}
};
QWidget *patternRow(QLineEdit *edit, QWidget *parent)
{
	auto *group = new QWidget(parent);
	auto *row = new QHBoxLayout(group);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(6);
	row->addWidget(edit, 1);
	auto *button = new PluginUi::StableButton(uiText("Insert token…"), group);
	row->addWidget(button);
	QObject::connect(button, &QPushButton::clicked, group, [button, edit] {
		auto *menu = new QMenu(button);
		menu->setAttribute(Qt::WA_DeleteOnClose);
		menu->setObjectName("filenameTokenMenu");
		auto *body = new QWidget(menu);
		auto *layout = new QVBoxLayout(body);
		auto *search = new TokenSearch(body);
		search->setObjectName("filenameTokenSearch");
		search->setPlaceholderText(uiText("Search tokens"));
		search->setAccessibleName(uiText("Search filename tokens"));
		auto *list = new QListWidget(body);
		list->setObjectName("filenameTokenList");
		list->setMinimumSize(380, 260);
		list->setAccessibleName(uiText("Filename tokens"));
		for (const auto &token : Filenames::tokens()) {
			auto *item = new QListWidgetItem(token.code + "  ·  " + token.meaning, list);
			item->setData(Qt::UserRole, token.code);
			item->setToolTip(token.category);
		}
		layout->addWidget(search);
		layout->addWidget(list);
		auto *action = new QWidgetAction(menu);
		action->setDefaultWidget(body);
		menu->addAction(action);
		auto *empty =
			new QLabel(uiText("No matching tokens. Try a name such as year or a token such as %Y."), body);
		empty->setObjectName("filenameTokenEmpty");
		empty->setWordWrap(true);
		empty->hide();
		layout->addWidget(empty);
		auto filter = [list, empty](const QString &text) {
			QListWidgetItem *first = nullptr;
			for (int i = 0; i < list->count(); ++i) {
				const bool match = list->item(i)->text().contains(text, Qt::CaseInsensitive);
				list->item(i)->setHidden(!match);
				if (match && !first)
					first = list->item(i);
			}
			list->setCurrentItem(first);
			empty->setVisible(!first);
		};
		QObject::connect(search, &QLineEdit::textChanged, list, filter);
		auto inserted = std::make_shared<bool>(false);
		auto insert = [edit, menu, inserted](QListWidgetItem *item) {
			if (!item || item->isHidden() || *inserted)
				return;
			*inserted = true;
			edit->insert(item->data(Qt::UserRole).toString());
			menu->close();
		};
		QObject::connect(list, &QListWidget::itemClicked, menu, insert);
		QObject::connect(list, &QListWidget::itemActivated, menu, insert);
		search->choose = [list, insert] {
			insert(list->currentItem());
		};
		search->navigate = [list] {
			if (list->currentItem())
				list->setFocus(Qt::OtherFocusReason);
		};
		QObject::connect(menu, &QMenu::aboutToHide, edit, [edit] { edit->setFocus(Qt::PopupFocusReason); });
		filter({});
		menu->popup(button->mapToGlobal(QPoint(0, button->height())));
		search->setFocus();
	});
	return group;
}
QString cell(PresetInspector *inspector, int row, int column)
{
	const auto *item = inspector->item(row, column);
	return item ? item->text() : QString();
}
void writeCell(PresetInspector *inspector, int row, int column, const QString &value)
{
	if (row < 0)
		return;
	if (!inspector->item(row, column))
		inspector->setItem(row, column, new QStandardItem(value));
	else if (inspector->item(row, column)->text() != value)
		inspector->item(row, column)->setText(value);
}
} // namespace
FilenameWorkspace::FilenameWorkspace(PresetInspector *inspector, const Filenames::Settings &settings, int mode,
				     QWidget *parent)
	: QWidget(parent),
	  inspector_(inspector),
	  state_(settings)
{
	setObjectName("filenameSettingsPanel");
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 10, 0, 0);
	layout->setSpacing(5);
	auto *section = new QFrame(this);
	section->setObjectName("unmatchedFilenameSection");
	auto *sectionLayout = new QVBoxLayout(section);
	sectionLayout->setContentsMargins(8, 6, 8, 8);
	sectionLayout->setSpacing(5);
	auto *header = new QHBoxLayout;
	unmatchedDisclosure_ = new QToolButton(section);
	unmatchedDisclosure_->setObjectName("unmatchedDisclosure");
	unmatchedDisclosure_->setText(uiText("Without a preset"));
	unmatchedDisclosure_->setCheckable(true);
	unmatchedDisclosure_->setChecked(true);
	unmatchedDisclosure_->setProperty("rfdIcon", int(DockIcons::ChevronDown));
	unmatchedDisclosure_->setIcon(DockIcons::icon(DockIcons::ChevronDown, unmatchedDisclosure_->palette()));
	unmatchedDisclosure_->setIconSize(QSize(14, 14));
	unmatchedDisclosure_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	unmatchedDisclosure_->setToolTip(uiText(
		"Show or hide settings for folders without a preset. These settings keep applying when collapsed."));
	header->addWidget(unmatchedDisclosure_);
	header->addStretch();
	sectionLayout->addLayout(header);
	auto *unmatched = new QWidget(section);
	unmatched->setObjectName("unmatchedSectionBody");
	unmatchedBody_ = unmatched;
	unmatched->setToolTip(
		uiText("Applies only when the output folder has no preset. Preset filename rules take priority."));
	sectionLayout->addWidget(unmatched);
	auto *unmatchedLayout = new QGridLayout(unmatched);
	unmatchedLayout->setContentsMargins(0, 0, 0, 0);
	connect(unmatchedDisclosure_, &QToolButton::toggled, this, [this](bool expanded) {
		unmatchedBody_->setVisible(expanded);
		const auto icon = expanded ? DockIcons::ChevronDown : DockIcons::ChevronRight;
		unmatchedDisclosure_->setProperty("rfdIcon", int(icon));
		unmatchedDisclosure_->setIcon(DockIcons::icon(icon, unmatchedDisclosure_->palette()));
		emit disclosureChanged(expanded);
	});
	unmatchedLayout->setColumnStretch(2, 1);
	unmatchedLayout->setSpacing(5);
	if (!state_.unmatchedConfigured) {
		state_.unmatchedConfigured = true;
		if (mode == 2)
			state_.unmatched = {{"auto", {}}, {"auto", {}}};
	}
	auto *folderLabel = new QLabel(uiText("Folder"), unmatched);
	unmatchedFolderSource_ = new QComboBox(unmatched);
	unmatchedFolderSource_->setObjectName("unmatchedFolderSource");
	unmatchedFolderSource_->addItem(uiText("Keep current folder"), "current");
	unmatchedFolderSource_->addItem(uiText("Use OBS recording folder"), "obs");
	unmatchedFolderSource_->addItem(uiText("Custom path"), "custom");
	unmatchedFolderSource_->addItem(uiText("Create a folder per game"), "game");
	unmatchedFolderSource_->setCurrentIndex(
		unmatchedFolderSource_->findData(state_.unmatchedGameFolders    ? "game"
						 : state_.unmatchedCustomFolder ? "custom"
						 : state_.unmatchedKeepCurrent  ? "current"
										: "obs"));
	unmatchedFolderSource_->setToolTip(
		QStringLiteral("<qt>%1</qt>")
			.arg(uiText("Auto routes games without a linked preset here. Create a folder per game uses a subfolder of the parent path, named after the detected executable. Choosing a folder manually in the dock overrides Auto until the game changes or Auto is toggled.")
				     .toHtmlEscaped()));
	folderLabel->setBuddy(unmatchedFolderSource_);
	unmatchedLayout->addWidget(folderLabel, 0, 0);
	unmatchedLayout->addWidget(unmatchedFolderSource_, 0, 1);
	unmatchedFolderRow_ = new QWidget(unmatched);
	auto *pathRow = new QHBoxLayout(unmatchedFolderRow_);
	pathRow->setContentsMargins(0, 0, 0, 0);
	auto *pathLabels = new QStackedWidget(unmatchedFolderRow_);
	auto *pathLabel = new QLabel(uiText("Folder path"), pathLabels);
	auto *parentLabel = new QLabel(uiText("Parent folder"), pathLabels);
	pathLabels->addWidget(pathLabel);
	pathLabels->addWidget(parentLabel);
	pathLabels->setCurrentIndex(state_.unmatchedGameFolders ? 1 : 0);
	pathRow->addWidget(pathLabels);
	unmatchedFolder_ = new QLineEdit(
		state_.unmatchedGameFolders ? state_.unmatchedGameParent : state_.unmatchedFolder, unmatchedFolderRow_);
	unmatchedFolder_->setObjectName("unmatchedFolderPath");
	unmatchedFolder_->setAccessibleName(state_.unmatchedGameFolders ? uiText("Parent folder for game folders")
									: uiText("Folder for games without a preset"));
	parentLabel->setBuddy(unmatchedFolder_);
	pathLabel->setBuddy(unmatchedFolder_);
	unmatchedFolder_->setPlaceholderText(uiText("Full folder path"));
	auto *browseFolder = new PluginUi::StableButton(uiText("Choose…"), unmatchedFolderRow_);
	browseFolder->setObjectName("chooseUnmatchedFolder");
	DockIcons::set(browseFolder, DockIcons::Choose);
	pathRow->addWidget(unmatchedFolder_, 1);
	pathRow->addWidget(browseFolder);
	retainHiddenSpace(unmatchedFolderRow_);
	unmatchedLayout->addWidget(unmatchedFolderRow_, 0, 2);
	unmatchedFolderRow_->setEnabled(state_.unmatchedCustomFolder || state_.unmatchedGameFolders);
	auto *pathOpacity = new QGraphicsOpacityEffect(unmatchedFolderRow_);
	pathOpacity->setOpacity(unmatchedFolderRow_->isEnabled() ? 1.0 : 0.55);
	unmatchedFolderRow_->setGraphicsEffect(pathOpacity);
	unmatchedFolder_->setPlaceholderText(state_.unmatchedGameFolders ? uiText("Parent folder path")
									 : uiText("Full folder path"));
	connect(unmatchedFolderSource_, &QComboBox::currentIndexChanged, this, [this, pathLabels, pathOpacity] {
		const bool game = unmatchedFolderSource_->currentData() == "game";
		pathLabels->setCurrentIndex(game ? 1 : 0);
		unmatchedFolderRow_->setEnabled(game || unmatchedFolderSource_->currentData() == "custom");
		pathOpacity->setOpacity(unmatchedFolderRow_->isEnabled() ? 1.0 : 0.55);
		refreshFolderPath();
		unmatchedFolder_->setPlaceholderText(game ? uiText("Parent folder path") : uiText("Full folder path"));
		unmatchedFolder_->setAccessibleName(game ? uiText("Parent folder for game folders")
							 : uiText("Folder for games without a preset"));
		emit changed();
	});
	connect(unmatchedFolder_, &QLineEdit::textChanged, this, [this] {
		if (unmatchedFolderSource_->currentData() == "game")
			state_.unmatchedGameParent = unmatchedFolder_->text().trimmed();
		else if (unmatchedFolderSource_->currentData() == "custom")
			state_.unmatchedFolder = unmatchedFolder_->text().trimmed();
		emit changed();
	});
	connect(browseFolder, &QPushButton::clicked, this, [this] {
		auto *picker = new QFileDialog(window(), uiText("Choose folder for games without a preset"),
					       unmatchedFolder_->text());
		picker->setObjectName("unmatchedFolderPicker");
		picker->setAttribute(Qt::WA_DeleteOnClose);
		picker->setFileMode(QFileDialog::Directory);
		picker->setOption(QFileDialog::ShowDirsOnly);
		connect(picker, &QFileDialog::fileSelected, this,
			[this](const QString &folder) { unmatchedFolder_->setText(QDir::toNativeSeparators(folder)); });
		picker->open();
	});
	for (int output = 0; output < 2; ++output) {
		auto *caption =
			new QLabel(output ? uiText("Replay filename") : uiText("Recording filename"), unmatched);
		auto *choice = new QComboBox(unmatched);
		unmatchedRules_[output] = choice;
		choice->setObjectName(output ? "unmatchedReplayRule" : "unmatchedRecordingRule");
		choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		choice->setMinimumContentsLength(16);
		choice->addItem(uiText("Use OBS filename"), "obs");
		choice->addItem(uiText("Auto — add detected game name"), "auto");
		choice->addItem(uiText("Custom filename"), "custom");
		choice->setSizeAdjustPolicy(QComboBox::AdjustToContents);
		choice->setMinimumWidth(choice->sizeHint().width());
		caption->setBuddy(choice);
		const int row = 1 + output * 2;
		unmatchedLayout->addWidget(caption, row, 0);
		unmatchedLayout->addWidget(choice, row, 1);
		const auto rule = output ? state_.unmatched.replay : state_.unmatched.recording;
		choice->setCurrentIndex(qMax(0, choice->findData(rule.source)));
		auto *pattern = new QLineEdit(rule.pattern, unmatched);
		unmatchedPatterns_[output] = pattern;
		pattern->setObjectName(output ? "unmatchedReplayPattern" : "unmatchedRecordingPattern");
		pattern->setAccessibleName(output ? uiText("Replay filename pattern without a preset")
						  : uiText("Recording filename pattern without a preset"));
		unmatchedRows_[output] = patternRow(pattern, unmatched);
		retainHiddenSpace(unmatchedRows_[output]);
		unmatchedLayout->addWidget(unmatchedRows_[output], row, 2);
		auto *preview = new FilenamePreview(unmatched);
		unmatchedPreviews_[output] = preview;
		preview->setObjectName(output ? "unmatchedReplayPreview" : "unmatchedRecordingPreview");
		preview->setTextFormat(Qt::PlainText);
		preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		preview->setProperty("secondaryText", true);
		unmatchedLayout->addWidget(preview, row + 1, 1, 1, 2);
		connect(choice, &QComboBox::currentIndexChanged, this, [this, output] {
			if (unmatchedRules_[output]->currentData() == "custom" &&
			    unmatchedPatterns_[output]->text().isEmpty())
				unmatchedPatterns_[output]->setText("{obs_filename}");
			refreshUnmatched();
			emit changed();
		});
		connect(pattern, &QLineEdit::textChanged, this, [this] {
			refreshUnmatched();
			emit changed();
		});
	}
	layout->addWidget(section);
	auto *autoRow = new QHBoxLayout;
	autoRow->addWidget(new QLabel(uiText("Auto detection"), this));
	auto *ignored = new PluginUi::StableButton(uiText("Ignored applications…"), this);
	ignored->setObjectName("ignoredApplications");
	ignored->setToolTip(
		uiText("Choose applications that Auto must not use for folder switching or detected game names."));
	connect(ignored, &QPushButton::clicked, this, &FilenameWorkspace::ignoredApplicationsRequested);
	autoRow->addWidget(ignored);
	autoRow->addStretch();
	layout->addLayout(autoRow);
	local_ = new QWidget(inspector);
	local_->setObjectName("presetFilenameRules");
	auto *localLayout = new QVBoxLayout(local_);
	localLayout->setContentsMargins(0, 6, 0, 0);
	localLayout->setSpacing(5);
	for (int output = 0; output < 2; ++output) {
		auto *caption = new QLabel(output ? uiText("Replay filename") : uiText("Recording filename"), local_);
		rules_[output] = new QComboBox(local_);
		rules_[output]->setObjectName(output ? "presetReplayRule" : "presetRecordingRule");
		caption->setBuddy(rules_[output]);
		rules_[output]->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		rules_[output]->setMinimumContentsLength(16);
		rules_[output]->addItem(uiText("Use OBS filename"), "obs");
		rules_[output]->addItem(uiText("Add linked game name"), "game");
		rules_[output]->addItem(uiText("Auto — add detected game name"), "auto");
		rules_[output]->addItem(uiText("Custom filename"), "custom");
		auto *ruleRow = new QHBoxLayout;
		caption->setMinimumWidth(inspector_->fieldLabelWidth());
		captions_[output] = caption;
		ruleRow->addWidget(caption);
		ruleRow->addWidget(rules_[output], 1);
		localLayout->addLayout(ruleRow);
		patterns_[output] = new QLineEdit(local_);
		patterns_[output]->setObjectName(output ? "presetReplayPattern" : "presetRecordingPattern");
		patterns_[output]->setAccessibleName(output ? uiText("Replay filename pattern")
							    : uiText("Recording filename pattern"));
		patternRows_[output] = patternRow(patterns_[output], local_);
		localLayout->addWidget(patternRows_[output]);
		summaries_[output] = new QLabel(local_);
		summaries_[output]->setObjectName(output ? "replayPatternSource" : "recordingPatternSource");
		summaries_[output]->setTextFormat(Qt::PlainText);
		summaries_[output]->setWordWrap(true);
		summaries_[output]->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
		summaries_[output]->setProperty("secondaryText", true);
		localLayout->addWidget(summaries_[output]);
		previews_[output] = new QLabel(local_);
		previews_[output]->setObjectName(output ? "replayFilenamePreview" : "filenamePreview");
		previews_[output]->setTextFormat(Qt::PlainText);
		previews_[output]->setWordWrap(true);
		previews_[output]->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
		previews_[output]->setProperty("secondaryText", true);
		localLayout->addWidget(previews_[output]);
		connect(rules_[output], &QComboBox::currentIndexChanged, this, [this, output] {
			const auto row = inspector_->currentRow();
			const auto source = rules_[output]->currentData().toString();
			if (row >= 0 && source == "custom" && cell(inspector_, row, output ? 8 : 6).isEmpty()) {
				const auto inherited =
					Filenames::patternFor(snapshot(), cell(inspector_, row, 4), output);
				writeCell(inspector_, row, output ? 8 : 6,
					  inherited.isEmpty() ? "{obs_filename}" : inherited);
			}
			writeCell(inspector_, row, output ? 7 : 5, source);
		});
		connect(patterns_[output], &QLineEdit::textChanged, this, [this, output](const QString &text) {
			writeCell(inspector_, inspector_->currentRow(), output ? 8 : 6, text);
		});
	}
	inspector->appendEditorWidget(local_);
	connect(inspector, &PresetInspector::selectionChanged, this, &FilenameWorkspace::refresh);
	connect(inspector->model(), &QStandardItemModel::itemChanged, this, [this] {
		refresh();
		emit changed();
	});
	refresh();
}
void FilenameWorkspace::setUnmatchedExpanded(bool expanded)
{
	unmatchedDisclosure_->setChecked(expanded);
}
bool FilenameWorkspace::unmatchedExpanded() const
{
	return unmatchedDisclosure_->isChecked();
}
int FilenameWorkspace::mode() const
{
	return unmatchedRules_[0]->currentData() != "obs" || unmatchedRules_[1]->currentData() != "obs" ? 2 : 1;
}
Filenames::Settings FilenameWorkspace::snapshot() const
{
	auto result = state_;
	result.unmatchedConfigured = true;
	result.unmatchedGameFolders = unmatchedFolderSource_->currentData() == "game";
	result.unmatchedCustomFolder = unmatchedFolderSource_->currentData() == "custom";
	result.unmatchedKeepCurrent = unmatchedFolderSource_->currentData() == "current";
	result.unmatchedFolder = state_.unmatchedFolder;
	result.unmatchedGameParent = state_.unmatchedGameParent;
	result.unmatched = {{unmatchedRules_[0]->currentData().toString(), unmatchedPatterns_[0]->text()},
			    {unmatchedRules_[1]->currentData().toString(), unmatchedPatterns_[1]->text()}};
	result.ids.clear();
	result.presets.clear();
	for (int row = 0; row < inspector_->rowCount(); ++row) {
		const auto id = cell(inspector_, row, 4);
		result.ids.insert(cell(inspector_, row, 0).trimmed(), id);
		result.presets.insert(id, {{cell(inspector_, row, 5).isEmpty() ? "obs" : cell(inspector_, row, 5),
					    cell(inspector_, row, 6)},
					   {cell(inspector_, row, 7).isEmpty() ? "obs" : cell(inspector_, row, 7),
					    cell(inspector_, row, 8)}});
	}
	return result;
}
void FilenameWorkspace::setDetectedExecutable(const QString &executable)
{
	if (detectedExecutable_ == executable)
		return;
	detectedExecutable_ = executable;
	refresh();
}
void FilenameWorkspace::setIgnoredApplications(const QStringList &names)
{
	if (state_.ignoredApplications == names && state_.ignoredApplicationsConfigured)
		return;
	state_.ignoredApplications = names;
	state_.ignoredApplicationsConfigured = true;
	emit changed();
}

void FilenameWorkspace::setFolderContext(const QString &current, const QString &obs)
{
	if (currentFolder_ == current && obsFolder_ == obs)
		return;
	currentFolder_ = current;
	obsFolder_ = obs;
	if (unmatchedFolderSource_->currentData() == "current" || unmatchedFolderSource_->currentData() == "obs")
		refreshFolderPath();
}

void FilenameWorkspace::refreshFolderPath()
{
	const auto source = unmatchedFolderSource_->currentData().toString();
	const QString path = source == "game"     ? state_.unmatchedGameParent
			     : source == "custom" ? state_.unmatchedFolder
			     : source == "obs"    ? obsFolder_
						  : currentFolder_;
	const QSignalBlocker blocker(unmatchedFolder_);
	unmatchedFolder_->setText(QDir::toNativeSeparators(path));
	unmatchedFolder_->setToolTip(QDir::toNativeSeparators(path));
	unmatchedFolder_->setCursorPosition(0);
}

void FilenameWorkspace::refreshUnmatched()
{
	for (int output = 0; output < 2; ++output) {
		if (!unmatchedRules_[output] || !unmatchedPreviews_[output])
			continue;
		const auto source = unmatchedRules_[output]->currentData().toString();
		unmatchedRows_[output]->setVisible(source == "custom");
		const Filenames::Rule rule{source, unmatchedPatterns_[output]->text()};
		Filenames::Context context;
		const auto pattern = Filenames::patternForRule(rule, context, detectedExecutable_);
		const auto error = source == "custom" ? Filenames::validatePattern(rule.pattern) : QString();
		const auto original = originalFormat(output);
		const auto value = Filenames::preview(
			pattern.isEmpty() ? original : Filenames::compile(pattern, context, original, 1));
		unmatchedPreviews_[output]->setText(
			error.isEmpty() ? uiText("Preview: %1").arg(value + exampleExtension()) : error);
		unmatchedPreviews_[output]->setToolTip(unmatchedPreviews_[output]->text());
	}
}
void FilenameWorkspace::refresh()
{
	refreshUnmatched();
	const auto settings = snapshot();
	const int row = inspector_->currentRow();
	local_->setEnabled(row >= 0);
	Filenames::Context context{row >= 0 ? cell(inspector_, row, 0) : QString(),
				   row >= 0 ? cell(inspector_, row, 3) : QString(),
				   row >= 0 ? cell(inspector_, row, 2) : QString()};
	for (int output = 0; output < 2; ++output) {
		const auto source = row >= 0 ? cell(inspector_, row, output ? 7 : 5) : QString();
		captions_[output]->setMinimumWidth(inspector_->fieldLabelWidth());
		const QSignalBlocker blocker(rules_[output]);
		rules_[output]->setCurrentIndex(qMax(0, rules_[output]->findData(source)));

		auto outputContext = context;
		const auto pattern = row >= 0 ? Filenames::patternForContext(settings, cell(inspector_, row, 4), output,
									     outputContext, detectedExecutable_)
					      : QString();
		setText(patterns_[output],
			source == "custom" && row >= 0 ? cell(inspector_, row, output ? 8 : 6) : QString());
		patterns_[output]->setReadOnly(false);
		patternRows_[output]->setVisible(source == "custom");
		QString summary;
		if (source == "game")
			summary =
				context.executable.trimmed().isEmpty()
					? uiText("Link a game executable above to add its name. Until then, OBS naming is used.")
					: uiText("Adds the filename label, or linked executable name, before the OBS filename.");
		if (source == "auto")
			summary = uiText(
				"Adds the filename label, linked executable, or detected game executable before the OBS filename. If none is available, keeps the OBS filename.");
		summaries_[output]->setText(summary);
		summaries_[output]->setVisible(!summary.isEmpty());
		const auto error = source == "custom" || !pattern.isEmpty() ? Filenames::validatePattern(pattern)
									    : QString();
		const auto obs = originalFormat(output);
		const auto value = Filenames::preview(
			pattern.isEmpty() ? obs : Filenames::compile(pattern, outputContext, obs, 1));
		previews_[output]->setText(error.isEmpty() ? uiText("Preview: %1").arg(value + exampleExtension())
							   : error);
		previews_[output]->setToolTip(pattern);
	}
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "preset-inspector.hpp"
#include <QCoreApplication>
#include "plugin-ui.hpp"
#include <QAbstractItemView>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace {
class PresetNameDelegate final : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;
	void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
	{
		QStyledItemDelegate::initStyleOption(option, index);
		if (option->text.trimmed().isEmpty())
			option->text = QCoreApplication::translate("PresetInspector", "New preset");
	}
};
class FilenameOptionsButton final : public PluginUi::StableButton {
public:
	using PluginUi::StableButton::StableButton;
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override
	{
		return qMax(PluginUi::StableButton::sizeHint().height(),
			    fontMetrics().boundingRect(QRect(0, 0, qMax(40, width - 16), 1000),
						       Qt::TextWordWrap | Qt::TextShowMnemonic, text())
					    .height() +
				    8);
	}

protected:
	void resizeEvent(QResizeEvent *event) override
	{
		PluginUi::StableButton::resizeEvent(event);
		const int needed = heightForWidth(width());
		if (minimumHeight() != needed)
			setMinimumHeight(needed);
	}
	void paintEvent(QPaintEvent *) override
	{
		QStyleOptionButton option;
		initStyleOption(&option);
		option.text.clear();
		QStylePainter painter(this);
		painter.drawControl(QStyle::CE_PushButton, option);
		painter.setPen(
			palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
		painter.drawText(rect().adjusted(8, 4, -8, -4),
				 Qt::AlignCenter | Qt::TextWordWrap | Qt::TextShowMnemonic, text());
	}
};
} // namespace

PresetInspector::PresetInspector(int rows, QWidget *parent) : QWidget(parent)
{
	setObjectName("presetInspector");
	outer_ = new QVBoxLayout(this);
	outer_->setContentsMargins(0, 0, 0, 0);
	outer_->setSpacing(6);
	splitter_ = new QSplitter(Qt::Horizontal, this);
	splitter_->setObjectName("presetSplitter");
	splitter_->setChildrenCollapsible(false);
	outer_->addWidget(splitter_, 1);
	model_ = new QStandardItemModel(rows, 4, this);
	model_->setHorizontalHeaderLabels(
		{tr("Preset name"), tr("Recording folder"), tr("Linked game"), tr("Filename label")});
	listStack_ = new QStackedWidget(splitter_);
	listStack_->setMinimumWidth(150);
	list_ = new QListView(listStack_);
	list_->setObjectName("presetList");
	list_->setAccessibleName(tr("Recording folder presets"));
	list_->setModel(model_);
	list_->setModelColumn(0);
	list_->setItemDelegate(new PresetNameDelegate(list_));
	list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
	list_->setSelectionMode(QAbstractItemView::SingleSelection);
	list_->setSelectionBehavior(QAbstractItemView::SelectRows);
	list_->setTextElideMode(Qt::ElideRight);
	list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	list_->verticalScrollBar()->setObjectName("presetScrollBar");
	list_->horizontalScrollBar()->setObjectName("presetScrollBar");
	listStack_->addWidget(list_);
	auto *emptyList = new QLabel(tr("No presets yet"), listStack_);
	emptyList->setAlignment(Qt::AlignCenter);
	emptyList->setWordWrap(true);
	listStack_->addWidget(emptyList);
	details_ = new QStackedWidget(splitter_);
	details_->setMinimumWidth(360);
	scroll_ = new QScrollArea(details_);
	scroll_->setObjectName("presetDetailsScroll");
	scroll_->setFrameShape(QFrame::NoFrame);
	scroll_->setWidgetResizable(true);
	scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll_->verticalScrollBar()->setObjectName("presetScrollBar");
	scroll_->horizontalScrollBar()->setObjectName("presetScrollBar");
	auto *content = new PluginUi::ScrollContent;
	content->setObjectName("presetDetails");
	auto *form = new QVBoxLayout(content);
	form->setContentsMargins(14, 0, 0, 0);
	form->setSpacing(7);
	heading_ = new QLabel(content);
	heading_->setObjectName("presetSelectionHeading");
	heading_->setTextFormat(Qt::PlainText);
	heading_->setWordWrap(true);
	form->addWidget(heading_);
	const QStringList captions{tr("Preset &name"), tr("Recording &folder"), tr("Linked &game (optional)"),
				   tr("Filename &label (optional)")};
	const QStringList objects{"presetName", "presetFolder", "presetGame", "presetFilenameLabel"};
	for (int column = 0; column < 4; ++column) {
		auto *section = new QVBoxLayout;
		section->setSpacing(3);
		sections_[column] = section;
		auto *label = new QLabel(captions[column], content);
		auto *edit = new QLineEdit(content);
		fields_[column] = edit;
		edit->setObjectName(objects[column]);
		edit->setAccessibleName(QString(captions[column]).remove('&'));
		edit->setMinimumWidth(40);
		edit->installEventFilter(this);
		label->setBuddy(edit);
		section->addWidget(label);
		if (column == 1) {
			auto *row = new QHBoxLayout;
			row->setSpacing(6);
			row->addWidget(edit, 1);
			browse_ = new PluginUi::StableButton(tr("Choose…"), content);
			browse_->setObjectName("browsePreset");
			browse_->setAccessibleName(tr("Choose folder for selected preset"));
			DockIcons::set(browse_, DockIcons::Folder);
			row->addWidget(browse_);
			section->addLayout(row);
		} else if (column == 2) {
			auto *group = new PluginUi::ScrollContent;
			auto *row = new QHBoxLayout(group);
			row->setContentsMargins(0, 0, 0, 0);
			row->setSpacing(6);
			row->addWidget(edit, 1);
			auto *actions = new QWidget(group);
			auto *tools = new QHBoxLayout(actions);
			tools->setContentsMargins(0, 0, 0, 0);
			tools->setSpacing(4);
			link_ = new PluginUi::StableButton(tr("Link game…"), actions);
			link_->setObjectName("linkRunningGame");
			link_->setAccessibleName(tr("Link running game to selected preset"));
			DockIcons::set(link_, DockIcons::Gamepad);
			clear_ = new PluginUi::StableButton(tr("Clear"), actions);
			clear_->setObjectName("clearPresetGame");
			clear_->setAccessibleName(tr("Clear selected preset’s game link"));
			tools->addWidget(link_);
			tools->addWidget(clear_);
			row->addWidget(actions);
			new PluginUi::ResponsiveActions(group, row, edit, actions);
			section->addWidget(group);
			auto *hint = new QLabel(tr("Use the game executable, not its launcher."), content);
			hint->setWordWrap(true);
			section->addWidget(hint);
		} else
			section->addWidget(edit);
		form->addLayout(section);
		connect(edit, &QLineEdit::textChanged, this, [this, column](const QString &text) {
			const int row = currentRow();
			if (row < 0)
				return;
			if (!item(row, column))
				model_->setItem(row, column, new QStandardItem(text));
			else if (item(row, column)->text() != text)
				item(row, column)->setText(text);
		});
	}
	fields_[1]->setPlaceholderText(tr("Full recording folder path"));
	fields_[2]->setPlaceholderText(tr("No game linked"));
	fields_[3]->setPlaceholderText(tr("No filename label"));
	fields_[3]->setToolTip(
		tr("Optional name added before OBS’s filename when enabled in Recording filename options."));
	filenameOptions_ = new PluginUi::ScrollContent;
	auto *filenameRow = new QHBoxLayout(filenameOptions_);
	filenameRow->setContentsMargins(0, 0, 0, 0);
	filenameRow->setSpacing(6);
	sections_[3]->removeWidget(fields_[3]);
	filenameRow->addWidget(fields_[3], 1);
	filenames_ = new FilenameOptionsButton(tr("Recording filename options…"), filenameOptions_);
	filenames_->setObjectName("filenameSettings");
	filenames_->setToolTip(tr(
		"Choose whether to add preset labels or executable names before OBS’s filename. These options apply to all recordings; filename labels are specific to each preset."));
	filenames_->setAccessibleDescription(filenames_->toolTip());
	filenames_->installEventFilter(this);
	filenameRow->addWidget(filenames_);
	new PluginUi::ResponsiveActions(filenameOptions_, filenameRow, fields_[3], filenames_);
	sections_[3]->addWidget(filenameOptions_);
	form->addStretch();
	scroll_->setWidget(content);
	details_->addWidget(scroll_);
	auto *emptyDetails = new QWidget(details_);
	emptyLayout_ = new QVBoxLayout(emptyDetails);
	emptyLayout_->addStretch();
	emptyHint_ = new QLabel(tr("Add a preset to configure its recording folder."), emptyDetails);
	emptyHint_->setObjectName("presetEmptyState");
	emptyHint_->setAlignment(Qt::AlignCenter);
	emptyHint_->setWordWrap(true);
	emptyLayout_->addWidget(emptyHint_);
	emptyLayout_->addStretch();
	details_->addWidget(emptyDetails);
	error_ = new QLabel(this);
	error_->setObjectName("presetError");
	error_->setWordWrap(true);
	error_->setTextFormat(Qt::PlainText);
	error_->hide();
	outer_->addWidget(error_);
	splitter_->setSizes({200, 650});
	splitter_->setStretchFactor(0, 0);
	splitter_->setStretchFactor(1, 1);
	connect(list_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
		refreshFields();
		emit selectionChanged();
	});
	connect(model_, &QStandardItemModel::itemChanged, this, [this](QStandardItem *changed) {
		if (validationTarget_.isValid() && validationTarget_ == changed->index()) {
			validationMessage_.clear();
			error_->clear();
			error_->setAccessibleName({});
			error_->hide();
		}
		{
			const QSignalBlocker block(model_);
			if (changed->column() == 0) {
				changed->setToolTip(changed->text());
				changed->setData(changed->text().isEmpty() ? tr("New preset") : changed->text(),
						 Qt::AccessibleTextRole);
			}
		}
		refreshFields();
	});
	connect(model_, &QAbstractItemModel::rowsInserted, this, [this] {
		refreshFields();
		emit selectionChanged();
	});
	connect(model_, &QAbstractItemModel::rowsRemoved, this, [this] {
		refreshFields();
		emit selectionChanged();
	});
	connect(clear_, &QPushButton::clicked, fields_[2], &QLineEdit::clear);
	updateTabOrder();
	refreshFields();
}
void PresetInspector::updateTabOrder()
{
	QWidget::setTabOrder(list_, fields_[0]);
	QWidget::setTabOrder(fields_[0], fields_[1]);
	QWidget::setTabOrder(fields_[1], browse_);
	QWidget::setTabOrder(browse_, fields_[2]);
	QWidget::setTabOrder(fields_[2], link_);
	QWidget::setTabOrder(link_, clear_);
	QWidget::setTabOrder(clear_, fields_[3]);
	QWidget::setTabOrder(fields_[3], filenames_);
}

int PresetInspector::currentRow() const
{
	const auto current = list_->currentIndex();
	return current.isValid() && list_->selectionModel()->isSelected(current) ? current.row() : -1;
}
void PresetInspector::selectPreset(int row, int field)
{
	if (row < 0 || row >= rowCount()) {
		list_->clearSelection();
		return;
	}
	list_->selectionModel()->setCurrentIndex(model_->index(row, 0),
						 QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	list_->scrollTo(model_->index(row, 0));
	currentField_ = qBound(0, field, 3);
	refreshFields();
	setFocusProxy(fields_[currentField_]);
}
void PresetInspector::focusField(int field)
{
	currentField_ = qBound(0, field, 3);
	if (currentRow() >= 0) {
		fields_[currentField_]->setFocus(Qt::OtherFocusReason);
		scroll_->ensureWidgetVisible(fields_[currentField_]);
	}
}
void PresetInspector::removeRow(int row)
{
	model_->removeRow(row);
	if (rowCount())
		selectPreset(qMin(row, rowCount() - 1));
	else {
		list_->clearSelection();
		refreshFields();
		emit selectionChanged();
	}
}
void PresetInspector::refreshFields()
{
	const int row = currentRow();
	const bool selected = row >= 0;
	const auto selectedIndex = selected ? model_->index(row, 0) : QModelIndex();
	const bool changedPreset = displayedPreset_ != selectedIndex;
	displayedPreset_ = selectedIndex;
	listStack_->setCurrentIndex(rowCount() ? 0 : 1);
	details_->setCurrentIndex(selected ? 0 : 1);
	emptyHint_->setText(rowCount() ? tr("Select a preset to edit its settings.")
				       : tr("Add a preset to configure its recording folder."));
	auto *destination = selected ? sections_[3] : emptyLayout_;
	if (destination->indexOf(filenameOptions_) < 0) {
		destination->addWidget(filenameOptions_);
		filenameOptions_->show();
		updateTabOrder();
	}
	for (int column = 0; column < 4; ++column) {
		const QSignalBlocker block(fields_[column]);
		const auto text = selected && item(row, column) ? item(row, column)->text() : QString();
		if (changedPreset || fields_[column]->text() != text) {
			fields_[column]->setText(text);
			fields_[column]->setCursorPosition(0);
		}
		fields_[column]->setEnabled(selected);
		if (column == 3)
			fields_[column]->setVisible(selected);
		if (column != 3)
			fields_[column]->setToolTip(text);
	}
	heading_->setText(
		selected ? tr("Editing: %1").arg(fields_[0]->text().isEmpty() ? tr("New preset") : fields_[0]->text())
			 : QString());
	clear_->setEnabled(selected && !fields_[2]->text().isEmpty());
	browse_->setEnabled(selected);
	// The host owns Link availability because platform/sandbox capabilities differ.
	if (!selected)
		link_->setEnabled(false);
	refreshValidation();
}
void PresetInspector::showValidation(int field, const QString &message)
{
	globalError_ = currentRow() < 0 || field < 0 || field >= 4;
	validationTarget_ = globalError_ ? QModelIndex() : model_->index(currentRow(), field);
	validationMessage_ = message;
	refreshValidation();
	if (!globalError_) {
		focusField(field);
		scroll_->ensureWidgetVisible(error_);
	}
}
void PresetInspector::refreshValidation()
{
	if (!globalError_ && !validationTarget_.isValid())
		validationMessage_.clear();
	if (validationMessage_.isEmpty()) {
		error_->clear();
		error_->setAccessibleName({});
		error_->hide();
		return;
	}
	if (!globalError_ && currentRow() != validationTarget_.row()) {
		error_->hide();
		return;
	}
	if (globalError_)
		outer_->addWidget(error_);
	else
		sections_[validationTarget_.column()]->addWidget(error_);
	error_->setText(validationMessage_);
	error_->setAccessibleName(validationMessage_);
	error_->show();
}
bool PresetInspector::eventFilter(QObject *object, QEvent *event)
{
	if (event->type() == QEvent::FocusIn && object == filenames_ && scroll_->widget()->isAncestorOf(filenames_))
		scroll_->ensureWidgetVisible(filenames_, 0, 12);
	if (event->type() == QEvent::FocusIn)
		for (int column = 0; column < 4; ++column)
			if (object == fields_[column]) {
				currentField_ = column;
				scroll_->ensureWidgetVisible(fields_[column], 0, 12);
			}
	if (event->type() == QEvent::KeyPress) {
		auto *key = static_cast<QKeyEvent *>(event);
		if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
			key->accept();
			return true;
		}
	}
	return QWidget::eventFilter(object, event);
}
QByteArray PresetInspector::splitterState() const
{
	return splitter_->saveState();
}
void PresetInspector::restoreSplitter(const QByteArray &state)
{
	if (!state.isEmpty())
		splitter_->restoreState(state);
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "preset-inspector.hpp"
#include <QCoreApplication>
#include "plugin-ui.hpp"
#include <QAbstractItemView>
#include <QLabel>
#include <QFrame>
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
#include <QToolButton>
#include <QDir>
#include <QPainter>
#include <QRadioButton>

namespace {
constexpr int ActiveRole = Qt::UserRole + 1;
class PresetMenuButton final : public QToolButton {
public:
	using QToolButton::QToolButton;

protected:
	void paintEvent(QPaintEvent *event) override
	{
		QToolButton::paintEvent(event);
		QPainter painter(this);
		painter.setPen(Qt::NoPen);
		painter.setBrush(palette().color(underMouse() ? QPalette::ButtonText : QPalette::HighlightedText));
		for (int dx : {-5, 0, 5})
			painter.drawEllipse(QPointF(width() / 2.0 + dx, height() / 2.0), 1.3, 1.3);
	}
};
class PresetNameDelegate final : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;
	void paint(QPainter *painter, const QStyleOptionViewItem &source, const QModelIndex &index) const override
	{
		QStyleOptionViewItem option(source);
		initStyleOption(&option, index);
		const auto text = option.text.trimmed().isEmpty()
					  ? QCoreApplication::translate("PresetInspector", "New preset")
					  : option.text;
		const bool selected = option.state & QStyle::State_Selected;
		option.text.clear();
		option.widget->style()->drawControl(QStyle::CE_ItemViewItem, &option, painter, option.widget);
		painter->save();
		painter->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
		const bool active = index.data(ActiveRole).toBool();
		const auto badge = QCoreApplication::translate("PresetInspector", "In use");
		const int badgeWidth = active ? option.fontMetrics.horizontalAdvance(badge) + 16 : 0;
		auto textRect = option.rect.adjusted(8, 0, (selected ? -29 : -7) - badgeWidth, 0);
		painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
				  option.fontMetrics.elidedText(text, Qt::ElideRight, textRect.width()));
		if (active) {
			QRect badgeRect(option.rect.right() - badgeWidth - (selected ? 29 : 7), option.rect.top(),
					badgeWidth, option.rect.height());
			painter->setPen(Qt::NoPen);
			painter->setBrush(QColor("#276b37"));
			painter->drawRoundedRect(badgeRect.adjusted(0, 5, 0, -5), 3, 3);
			painter->setPen(Qt::white);
			painter->drawText(badgeRect, Qt::AlignCenter, badge);
		}
		painter->restore();
	}
};
QString folderKey(const QString &path)
{
	if (path.isEmpty())
		return {};
	auto key = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	key = key.toCaseFolded();
#endif
	return key;
}
} // namespace

PresetInspector::PresetInspector(int rows, QWidget *parent) : QWidget(parent)
{
	setObjectName("presetInspector");
	outer_ = new QVBoxLayout(this);
	outer_->setContentsMargins(0, 0, 0, 0);
	outer_->setSpacing(6);
	auto *presetGroup = new QFrame(this);
	presetGroup->setObjectName("presetWorkspacePanel");
	auto *groupLayout = new QVBoxLayout(presetGroup);
	groupLayout->setContentsMargins(8, 8, 8, 8);
	splitter_ = new QSplitter(Qt::Horizontal, presetGroup);
	splitter_->setObjectName("presetSplitter");
	splitter_->setChildrenCollapsible(false);
	groupLayout->addWidget(splitter_);
	outer_->addWidget(presetGroup, 1);
	model_ = new QStandardItemModel(rows, 9, this);
	model_->setHorizontalHeaderLabels(
		{tr("Preset name"), tr("Recording folder"), tr("Linked game"), tr("Filename label")});
	auto *sidebar = new QWidget(splitter_);
	sidebar_ = new QVBoxLayout(sidebar);
	sidebar_->setContentsMargins(0, 0, 0, 0);
	sidebar_->setSpacing(8);
	listStack_ = new QStackedWidget(sidebar);
	sidebar_->addWidget(listStack_, 1);
	sidebar->setMinimumWidth(210);
	list_ = new QListView(listStack_);
	list_->setObjectName("presetList");
	list_->setAccessibleName(tr("Recording folder presets"));
	list_->setModel(model_);
	list_->setModelColumn(0);
	connect(list_, &QListView::doubleClicked, this, [this](const QModelIndex &index) {
		if (!index.isValid())
			return;
		selectPreset(index.row());
		if (use_->isEnabled())
			emit activationRequested(index.row());
	});
	list_->setItemDelegate(new PresetNameDelegate(list_));
	list_->viewport()->installEventFilter(this);
	list_->setContextMenuPolicy(Qt::CustomContextMenu);
	menuButton_ = new PresetMenuButton(list_->viewport());
	menuButton_->setObjectName("presetMenuButton");
	menuButton_->setFixedSize(24, 24);
	menuButton_->setAutoRaise(true);
	menuButton_->setAccessibleName(tr("Preset actions"));
	menuButton_->setToolTip(tr("Preset actions"));
	menuButton_->hide();
	connect(menuButton_, &QToolButton::clicked, this,
		[this] { emit presetMenuRequested(menuButton_->mapToGlobal(QPoint(0, menuButton_->height()))); });
	connect(list_, &QListView::customContextMenuRequested, this, [this](const QPoint &point) {
		const auto index = list_->indexAt(point);
		if (!index.isValid())
			return;
		selectPreset(index.row());
		emit presetMenuRequested(list_->viewport()->mapToGlobal(point));
	});
	connect(list_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { updateMenuButton(); });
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
	auto *right = new QWidget(splitter_);
	right_ = new QVBoxLayout(right);
	right_->setContentsMargins(14, 0, 0, 0);
	details_ = new QStackedWidget(right);
	details_->setObjectName("presetDetailsPanel");
	right_->addWidget(details_, 1);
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
	form_ = form;
	form->setContentsMargins(0, 0, 0, 0);
	form->setSpacing(7);
	heading_ = new QLabel(content);
	heading_->setObjectName("presetSelectionHeading");
	heading_->setTextFormat(Qt::PlainText);
	heading_->setWordWrap(true);
	auto *header = new QHBoxLayout;
	header->addWidget(heading_, 1);
	use_ = new PluginUi::StableButton(tr("Use preset"), content);
	use_->setObjectName("saveUsePreset");

	form->addLayout(header);
	auto *optionsHeading = new QLabel(tr("Game & filename"), content);
	optionsHeading->setObjectName("presetOptionsHeading");
	options_ = new QWidget(content);
	auto *optionalLayout = new QVBoxLayout(options_);
	optionalLayout->setContentsMargins(0, 0, 0, 0);
	optionalLayout->setSpacing(7);
	const QStringList captions{tr("Preset &name"), tr("Recording &folder"), tr("Linked &game (optional)"),
				   tr("Filename &label (optional)")};
	const QStringList objects{"presetName", "presetFolder", "presetGame", "presetFilenameLabel"};
	for (int column = 0; column < 4; ++column) {
		auto *section = new QVBoxLayout;
		section->setSpacing(3);
		sections_[column] = section;
		auto *label = new QLabel(captions[column], content);
		labels_[column] = label;
		label->setObjectName(objects[column] + "Label");
		auto *edit = new QLineEdit(content);
		fields_[column] = edit;
		edit->setObjectName(objects[column]);
		edit->setAccessibleName(QString(captions[column]).remove('&'));
		edit->setMinimumWidth(40);
		edit->installEventFilter(this);
		label->setBuddy(edit);
		auto *fieldRow = new QHBoxLayout;

		fieldRow->addWidget(label);
		section->addLayout(fieldRow);
		if (column == 1) {
			auto *group = new PluginUi::ScrollContent;
			auto *row = new QHBoxLayout(group);
			row->setContentsMargins(0, 0, 0, 0);
			row->setSpacing(6);
			row->addWidget(edit, 1);
			browse_ = new PluginUi::StableButton(tr("Choose…"), content);
			browse_->setObjectName("browsePreset");
			browse_->setAccessibleName(tr("Choose folder for selected preset"));
			DockIcons::set(browse_, DockIcons::Folder);
			row->addWidget(browse_);
			new PluginUi::ResponsiveActions(group, row, edit, browse_);
			fieldRow->addWidget(group, 1);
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
			link_ = new PluginUi::StableButton(tr("Link running game…"), actions);
			link_->setObjectName("linkRunningGame");
			link_->setAccessibleName(tr("Link running game to selected preset"));
			DockIcons::set(link_, DockIcons::Gamepad);
			tools->addWidget(link_);
			row->addWidget(actions);
			new PluginUi::ResponsiveActions(group, row, edit, actions);
			fieldRow->addWidget(group, 1);
			auto *hint = new QLabel(tr("Use the game executable, not its launcher."), content);
			hint->setWordWrap(true);
			section->addWidget(hint);
		} else
			fieldRow->addWidget(edit, 1);
		if (column == 2) {
			optionsHeading->hide();
			form->addWidget(options_);
		}
		if (column >= 2)
			optionalLayout->addLayout(section);
		else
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
	fields_[3]->setPlaceholderText(tr("Optional game name"));
	fields_[3]->setToolTip(tr("Optional name for game-based filenames and the {game} or {label} tokens."));
	auto *filenameHint = new QLabel(tr("Use this name in place of the game’s executable name."), content);
	filenameHint->setObjectName("secondaryText");
	filenameHint->setWordWrap(true);
	sections_[3]->addWidget(filenameHint);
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
	updateLabelWidths();
	updateTabOrder();
	refreshFields();
}
void PresetInspector::updateTabOrder()
{
	QWidget::setTabOrder(list_, menuButton_);
	QWidget::setTabOrder(menuButton_, fields_[0]);
	QWidget::setTabOrder(fields_[0], fields_[1]);
	QWidget::setTabOrder(fields_[1], browse_);
	QWidget::setTabOrder(browse_, fields_[2]);
	QWidget::setTabOrder(fields_[2], link_);
	QWidget::setTabOrder(link_, fields_[3]);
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
	if (field >= 2)
		expandOptions();
	refreshFields();
	setFocusProxy(fields_[currentField_]);
}
void PresetInspector::focusField(int field)
{
	currentField_ = qBound(0, field, 3);
	if (currentRow() >= 0) {
		if (currentField_ >= 2)
			expandOptions();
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
	heading_->setText(selected ? (fields_[0]->text().isEmpty() ? tr("New preset") : fields_[0]->text())
				   : QString());
	updateMenuButton();
	if (activeById_)
		setActivePresetId(activeId_);
	else
		setActiveFolder(activeFolder_);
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
	if (object == list_->viewport() && event->type() == QEvent::Resize)
		updateMenuButton();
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

void PresetInspector::expandOptions()
{
	options_->show();
}
void PresetInspector::updateMenuButton()
{
	const auto rect = list_->visualRect(list_->currentIndex());
	menuButton_->setVisible(currentRow() >= 0 && rect.intersects(list_->viewport()->rect()));
	menuButton_->move(rect.right() - 27, rect.center().y() - 12);
}
void PresetInspector::setActiveFolder(const QString &folder)
{
	activeById_ = false;
	activeFolder_ = folder;
	const auto key = folderKey(folder);
	int matches = 0;
	for (int row = 0; row < rowCount(); ++row)
		if (!key.isEmpty() && item(row, 1) && folderKey(item(row, 1)->text()) == key)
			++matches;
	{
		const QSignalBlocker blocker(model_);
		for (int row = 0; row < rowCount(); ++row)
			if (auto *name = item(row, 0)) {
				const bool active = matches == 1 && item(row, 1) &&
						    folderKey(item(row, 1)->text()) == key;
				name->setData(active, ActiveRole);
				name->setData(name->text() + (active ? tr(", Active") : QString()),
					      Qt::AccessibleTextRole);
			}
	}
	list_->viewport()->update();
}

void PresetInspector::appendEditorWidget(QWidget *widget)
{
	form_->insertWidget(form_->count() - 1, widget);
}
int PresetInspector::contentMinimumWidth() const
{
	auto *group = findChild<QFrame *>("presetWorkspacePanel");
	const auto frameMargins = group->contentsMargins();
	const auto groupMargins = group->layout()->contentsMargins();
	const auto rightMargins = right_->contentsMargins();
	const int sidebarWidth = qMax(sidebar_->parentWidget()->minimumWidth(), splitter_->sizes().value(0));
	int width = qMax(details_->minimumWidth(),
			 details_->currentWidget() == scroll_ ? form_->minimumSize().width() : 0) +
		    sidebarWidth + splitter_->handleWidth() + frameMargins.left() + frameMargins.right() +
		    groupMargins.left() + groupMargins.right() + rightMargins.left() + rightMargins.right();
	for (int i = 0; i < outer_->count(); ++i) {
		auto *item = outer_->itemAt(i);
		if (!item->isEmpty() && item->widget() != group)
			width = qMax(width, item->minimumSize().width());
	}
	return width + outer_->contentsMargins().left() + outer_->contentsMargins().right();
}
int PresetInspector::contentMinimumHeight(int width) const
{
	auto *group = findChild<QFrame *>("presetWorkspacePanel");
	const auto frameMargins = group->contentsMargins();
	const auto groupMargins = group->layout()->contentsMargins();
	const auto rightMargins = right_->contentsMargins();
	const int sidebarWidth = qMax(sidebar_->parentWidget()->minimumWidth(), splitter_->sizes().value(0));
	const int editorWidth = qMax(1, width - frameMargins.left() - frameMargins.right() - groupMargins.left() -
						groupMargins.right() - sidebarWidth - splitter_->handleWidth() -
						rightMargins.left() - rightMargins.right());
	int editorHeight = details_->currentWidget() == scroll_
				   ? qMax(form_->minimumSize().height(), form_->totalHeightForWidth(editorWidth)) + 4
				   : details_->currentWidget()->minimumSizeHint().height();
	editorHeight += rightMargins.top() + rightMargins.bottom();
	const int groupHeight = qMax(editorHeight, sidebar_->minimumSize().height()) + frameMargins.top() +
				frameMargins.bottom() + groupMargins.top() + groupMargins.bottom();
	int height = outer_->contentsMargins().top() + outer_->contentsMargins().bottom();
	int visible = 0;
	for (int i = 0; i < outer_->count(); ++i) {
		auto *item = outer_->itemAt(i);
		if (item->isEmpty())
			continue;
		if (visible++)
			height += outer_->spacing();
		height += item->widget() == group ? groupHeight
						  : qMax(item->minimumSize().height(),
							 item->hasHeightForWidth() ? item->heightForWidth(width) : 0);
	}
	return height;
}
void PresetInspector::setHeaderWidget(QWidget *widget)
{
	outer_->insertWidget(0, widget);
}

void PresetInspector::setActivePresetId(const QString &id)
{
	activeById_ = true;
	activeId_ = id;
	bool changed = false;
	{
		const QSignalBlocker blocker(model_);
		for (int row = 0; row < rowCount(); ++row) {
			auto *name = item(row, 0);
			if (!name)
				continue;
			const bool inUse = !id.isEmpty() && item(row, 4) && item(row, 4)->text() == id;
			const auto accessible = name->text() + (inUse ? tr(", Active") : QString());
			if (name->data(ActiveRole).toBool() != inUse) {
				name->setData(inUse, ActiveRole);
				changed = true;
			}
			if (name->data(Qt::AccessibleTextRole).toString() != accessible) {
				name->setData(accessible, Qt::AccessibleTextRole);
				changed = true;
			}
		}
	}
	if (changed)
		list_->viewport()->update();
}

void PresetInspector::updateLabelWidths()
{
	int width = 0;
	for (auto *label : labels_)
		if (label)
			width = qMax(width, fontMetrics().horizontalAdvance(QString(label->text()).remove('&')));
	labelWidth_ = width + 16;
	for (auto *label : labels_)
		if (label)
			label->setMinimumWidth(labelWidth_);
}
void PresetInspector::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange)
		updateLabelWidths();
}

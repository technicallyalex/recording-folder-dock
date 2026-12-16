// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <QStandardItemModel>
#include <QPersistentModelIndex>
#include <array>

class QLabel;
class QToolButton;
class QRadioButton;
class QLineEdit;
class QListView;
class QPushButton;
class QScrollArea;
class QSplitter;
class QStackedWidget;
class QVBoxLayout;

class PresetInspector final : public QWidget {
	Q_OBJECT
public:
	explicit PresetInspector(int rows, QWidget *parent = nullptr);
	QStandardItemModel *model() const { return model_; }
	int rowCount() const { return model_->rowCount(); }
	int columnCount() const { return model_->columnCount(); }
	QStandardItem *item(int row, int column) const { return model_->item(row, column); }
	void setItem(int row, int column, QStandardItem *item) { model_->setItem(row, column, item); }
	void insertRow(int row) { model_->insertRow(row); }
	void setRowCount(int count) { model_->setRowCount(count); }
	void removeRow(int row);
	int currentRow() const;
	int currentField() const { return currentField_; }
	void selectPreset(int row, int field = 0);
	void focusField(int field);
	QLineEdit *fieldEditor(int field) const { return fields_.at(field); }
	QListView *listView() const { return list_; }
	QPushButton *browseButton() const { return browse_; }
	QPushButton *linkButton() const { return link_; }
	QVBoxLayout *sidebarLayout() const { return sidebar_; }
	void setActiveFolder(const QString &folder);
	void setActivePresetId(const QString &id);
	void expandOptions();
	QPushButton *useButton() const { return use_; }
	int fieldLabelWidth() const { return labelWidth_; }
	void appendEditorWidget(QWidget *widget);
	void setGlobalWidget(QWidget *widget);
	int contentMinimumHeight(int width) const;
	int contentMinimumWidth() const;
	QLabel *errorLabel() const { return error_; }
	void showValidation(int field, const QString &message);
	QByteArray splitterState() const;
	void restoreSplitter(const QByteArray &state);
signals:
	void selectionChanged();
	void activationRequested(int row);
	void presetMenuRequested(const QPoint &globalPosition);

protected:
	bool eventFilter(QObject *object, QEvent *event) override;
	void changeEvent(QEvent *event) override;

private:
	void refreshFields();
	void refreshValidation();
	void updateTabOrder();
	QStandardItemModel *model_;
	QListView *list_;
	QSplitter *splitter_;
	QStackedWidget *details_;
	QStackedWidget *listStack_;
	QScrollArea *scroll_;
	QLabel *heading_;
	QLabel *emptyHint_;
	QLabel *error_;
	QPushButton *browse_;
	QPushButton *link_;
	QPushButton *use_;
	QVBoxLayout *form_;
	QVBoxLayout *right_;
	QToolButton *menuButton_;
	QWidget *options_;
	QVBoxLayout *sidebar_;
	QString activeFolder_;
	QString activeId_;
	bool activeById_ = false;
	void updateMenuButton();
	QVBoxLayout *emptyLayout_;
	QVBoxLayout *outer_;
	std::array<QLineEdit *, 4> fields_{};
	std::array<QLabel *, 4> labels_{};
	int labelWidth_ = 0;
	void updateLabelWidths();
	std::array<QVBoxLayout *, 4> sections_{};
	int currentField_ = 0;
	QPersistentModelIndex displayedPreset_;
	QPersistentModelIndex validationTarget_;
	QString validationMessage_;
	bool globalError_ = false;
};

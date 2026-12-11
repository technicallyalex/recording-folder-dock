// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <QStandardItemModel>
#include <QPersistentModelIndex>
#include <array>

class QLabel;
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
	QPushButton *filenameButton() const { return filenames_; }
	QLabel *errorLabel() const { return error_; }
	void showValidation(int field, const QString &message);
	QByteArray splitterState() const;
	void restoreSplitter(const QByteArray &state);
signals:
	void selectionChanged();

protected:
	bool eventFilter(QObject *object, QEvent *event) override;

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
	QPushButton *clear_;
	QPushButton *filenames_;
	QWidget *filenameOptions_;
	QVBoxLayout *emptyLayout_;
	QVBoxLayout *outer_;
	std::array<QLineEdit *, 4> fields_{};
	std::array<QVBoxLayout *, 4> sections_{};
	int currentField_ = 0;
	QPersistentModelIndex displayedPreset_;
	QPersistentModelIndex validationTarget_;
	QString validationMessage_;
	bool globalError_ = false;
};

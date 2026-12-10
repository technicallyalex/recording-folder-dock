// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QLineEdit>
#include <QPainter>
#include <QStyledItemDelegate>

class PresetCellDelegate final : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;
	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		QStyledItemDelegate::paint(painter, option, index);
		const bool focused = option.state.testFlag(QStyle::State_HasFocus);
		const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
		if (!focused && !hovered) return;
		const bool selected = option.state.testFlag(QStyle::State_Selected);
		const auto color = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Highlight);
		painter->save();
		painter->setPen(QPen(color, focused ? 2 : 1));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(option.rect.adjusted(1, 1, -2, -2));
		painter->restore();
	}
	QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		auto *editor = QStyledItemDelegate::createEditor(parent, option, index);
		if (auto *line = qobject_cast<QLineEdit *>(editor)) {
			line->setObjectName("presetCellEditor");
			line->setAccessibleName(index.model()->headerData(index.column(), Qt::Horizontal).toString());
			line->setFrame(true);
		}
		return editor;
	}
	void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
	{
		editor->setGeometry(option.rect.adjusted(1, 1, -1, -1));
	}
};

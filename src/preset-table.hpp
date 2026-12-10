// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QHeaderView>
#include <QScrollBar>
#include <QTableWidget>
#include <QTimer>

// Occupy only populated rows; the surrounding dialog owns unused space.
class PresetTable final : public QTableWidget {
public:
	PresetTable(int rows, int columns, QWidget *parent) : QTableWidget(rows, columns, parent)
	{
		setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
		setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
		auto update = [this] { scheduleHeight(); };
		connect(model(), &QAbstractItemModel::rowsInserted, this, update);
		connect(model(), &QAbstractItemModel::rowsRemoved, this, update);
		connect(verticalHeader(), &QHeaderView::sectionResized, this, update);
		connect(horizontalHeader(), &QHeaderView::geometriesChanged, this, update);
		connect(horizontalScrollBar(), &QScrollBar::rangeChanged, this, update);
		scheduleHeight();
	}
protected:
	void changeEvent(QEvent *event) override
	{
		QTableWidget::changeEvent(event);
		if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
			scheduleHeight();
	}
private:
	bool queued_ = false;
	void scheduleHeight()
	{
		if (queued_) return;
		queued_ = true;
		QTimer::singleShot(0, this, [this] {
			queued_ = false;
			const int scrollbar = horizontalScrollBar()->maximum() > 0
				? horizontalScrollBar()->sizeHint().height() : 0;
			const int needed = frameWidth() * 2 + horizontalHeader()->height() + verticalHeader()->length() + scrollbar;
			if (maximumHeight() != needed) setMaximumHeight(needed);
		});
	}
};

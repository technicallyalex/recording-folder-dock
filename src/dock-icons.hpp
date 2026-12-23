// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPalette>
#include <QAbstractButton>

namespace DockIcons {
enum Kind {
	Choose,
	Open,
	Bookmark,
	History,
	Folder,
	Plus,
	Trash,
	Check,
	Cross,
	Pending,
	Gamepad,
	Logo,
	Confirmed,
	LogoBadge,
	StopRecording,
	ResumeRecording,
	MechanicalSwitch,
	Manage,
	WaitRecording,
	ChevronDown,
	ChevronRight
};
class Engine final : public QIconEngine {
public:
	explicit Engine(Kind kind) : kind_(kind) {}
	Engine(Kind kind, const QPalette &palette) : kind_(kind), palette_(palette), customPalette_(true) {}
	QIconEngine *clone() const override { return customPalette_ ? new Engine(kind_, palette_) : new Engine(kind_); }
	void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
	{
		p->save();
		const qreal side = qMin(rect.width(), rect.height());
		p->translate(rect.x() + (rect.width() - side) / 2, rect.y() + (rect.height() - side) / 2);
		p->scale(side / 24, side / 24);
		p->setRenderHint(QPainter::Antialiasing);
		const auto palette = customPalette_ ? palette_ : QApplication::palette();
		QColor color = palette.color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active,
					     QPalette::ButtonText);
		if (kind_ == Check || kind_ == Confirmed || kind_ == Cross) {
			const bool dark = palette.color(QPalette::Window).lightness() < 128;
			color = (kind_ == Check || kind_ == Confirmed) ? QColor(dark ? "#4ed17c" : "#16733a")
								       : QColor(dark ? "#ff8e8e" : "#a01924");
		}
		p->setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p->setBrush(Qt::NoBrush);
		auto path = [p](std::initializer_list<QPointF> points) {
			QPainterPath shape;
			bool first = true;
			for (const auto &point : points) {
				if (first) {
					shape.moveTo(point);
					first = false;
				} else
					shape.lineTo(point);
			}
			p->drawPath(shape);
		};
		switch (kind_) {
		case Manage:
			p->drawEllipse(QPointF(12, 12), 7.5, 7.5);
			p->drawEllipse(QPointF(12, 12), 3, 3);
			p->translate(12, 12);
			for (int i = 0; i < 8; ++i) {
				p->drawLine(QPointF(0, -7.5), QPointF(0, -10));
				p->rotate(45);
			}
			break;
		case ChevronDown:
			path({{6, 9}, {12, 15}, {18, 9}});
			break;
		case ChevronRight:
			path({{9, 6}, {15, 12}, {9, 18}});
			break;
		case MechanicalSwitch:
			p->drawRoundedRect(QRectF(2, 6, 20, 12), 6, 6);
			p->setBrush(color);
			p->drawEllipse(QPointF(state == QIcon::On ? 15.5 : 8.5, 12), 2.5, 2.5);
			break;
		case WaitRecording:
			p->drawLine(QPointF(5, 3), QPointF(19, 3));
			p->drawLine(QPointF(5, 21), QPointF(19, 21));
			path({{7, 4}, {7, 7}, {17, 17}, {17, 20}});
			path({{17, 4}, {17, 7}, {7, 17}, {7, 20}});
			break;
		case ResumeRecording:
			p->drawLine(QPointF(6, 4), QPointF(6, 20));
			path({{10, 5}, {20, 12}, {10, 19}, {10, 5}});
			break;
		case StopRecording:
			p->drawRoundedRect(QRectF(5, 5, 14, 14), 2, 2);
			break;
		case LogoBadge:
			p->setPen(Qt::NoPen);
			p->setBrush(QColor("#e2e4e9"));
			p->drawRoundedRect(QRectF(1, 1, 22, 22), 3, 3);
			p->translate(3, 3);
			p->scale(.75, .75);
			[[fallthrough]];
		case Logo: {
			p->setPen(Qt::NoPen);
			p->setBrush(QColor("#343434"));
			QPainterPath folder;
			folder.moveTo(4, 4);
			folder.lineTo(9, 4);
			folder.lineTo(12, 7);
			folder.lineTo(20, 7);
			folder.quadTo(22, 7, 22, 9);
			folder.lineTo(22, 20);
			folder.quadTo(22, 22, 20, 22);
			folder.lineTo(4, 22);
			folder.quadTo(2, 22, 2, 20);
			folder.lineTo(2, 6);
			folder.quadTo(2, 4, 4, 4);
			p->drawPath(folder);
			p->setPen(Qt::NoPen);
			p->setBrush(Qt::white);
			p->drawEllipse(QPointF(12, 14), 5, 5);
			p->setBrush(QColor("#ff1834"));
			p->drawEllipse(QPointF(12, 14), 3, 3);
			break;
		}
		case Choose:
		case Open:
			path({{3, 7}, {3, 5}, {9, 5}, {11, 8}, {20, 8}, {20, 11}});
			path({{3, 7}, {3, 19}, {11, 19}});
			if (kind_ == Choose) {
				p->drawEllipse(QPointF(16, 16), 4, 4);
				path({{19, 19}, {22, 22}});
			} else {
				path({{14, 15}, {21, 15}});
				path({{18, 12}, {21, 15}, {18, 18}});
			}
			break;
		case Folder:
			path({{3, 7}, {3, 5}, {9, 5}, {11, 8}, {21, 8}, {21, 20}, {3, 20}, {3, 7}});
			break;
		case Bookmark:
			path({{6, 3}, {18, 3}, {18, 21}, {12, 17}, {6, 21}, {6, 3}});
			break;
		case History:
			p->drawArc(QRectF(3, 3, 18, 18), 140 * 16, -295 * 16);
			path({{3, 4}, {3, 11}, {10, 11}});
			path({{12, 7}, {12, 13}, {16, 15}});
			break;
		case Plus:
			path({{12, 5}, {12, 19}});
			path({{5, 12}, {19, 12}});
			break;
		case Trash:
			path({{4, 6}, {20, 6}});
			path({{9, 6}, {9, 3}, {15, 3}, {15, 6}});
			path({{6, 6}, {7, 21}, {17, 21}, {18, 6}});
			path({{10, 10}, {10, 17}});
			path({{14, 10}, {14, 17}});
			break;
		case Gamepad:
			p->drawRoundedRect(QRectF(2, 6, 20, 12), 4, 4);
			path({{6, 12}, {12, 12}});
			path({{9, 9}, {9, 15}});
			p->drawEllipse(QPointF(16, 10), .7, .7);
			p->drawEllipse(QPointF(19, 13), .7, .7);
			break;
		case Confirmed: {
			QPainterPath disk, tick;
			disk.addEllipse(QPointF(12, 12), 10, 10);
			tick.moveTo(7, 12);
			tick.lineTo(11, 16);
			tick.lineTo(17, 8);
			QPainterPathStroker cutout;
			cutout.setWidth(2.5);
			cutout.setCapStyle(Qt::RoundCap);
			cutout.setJoinStyle(Qt::RoundJoin);
			p->setPen(Qt::NoPen);
			p->setBrush(color);
			p->drawPath(disk.subtracted(cutout.createStroke(tick)));
			break;
		}
		case Check:
			path({{4, 13}, {10, 19}, {21, 5}});
			break;
		case Cross:
			path({{6, 6}, {18, 18}});
			path({{18, 6}, {6, 18}});
			break;
		case Pending:
			p->drawArc(QRectF(4, 4, 16, 16), 20 * 16, 260 * 16);
			break;
		}
		p->restore();
	}
	QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
	{
		QPixmap result(size);
		result.fill(Qt::transparent);
		QPainter painter(&result);
		paint(&painter, QRect(QPoint(), size), mode, state);
		return result;
	}

private:
	Kind kind_;
	QPalette palette_;
	bool customPalette_ = false;
};
inline QIcon icon(Kind kind)
{
	return QIcon(new Engine(kind));
}
inline QIcon icon(Kind kind, const QPalette &palette)
{
	return QIcon(new Engine(kind, palette));
}
inline void set(QAbstractButton *button, Kind kind)
{
	button->setProperty("rfdIcon", int(kind));
	button->setIcon(icon(kind, button->palette()));
}
} // namespace DockIcons

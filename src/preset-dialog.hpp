// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "dock-icons.hpp"
#include <QAbstractButton>
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QWindow>

class PresetCaptionButton final : public QAbstractButton {
public:
	PresetCaptionButton(bool close, QWidget *parent) : QAbstractButton(parent), close_(close)
	{
		setFixedSize(34, 30);
		setFocusPolicy(Qt::StrongFocus);
		setMouseTracking(true);
	}
protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		const auto foreground = close_ && underMouse() ? QColor(Qt::white) : palette().color(QPalette::WindowText);
		if (underMouse() || isDown()) {
			painter.setPen(Qt::NoPen);
			painter.setBrush(close_ ? QColor("#b32635") : palette().color(QPalette::Button));
			painter.drawRoundedRect(rect().adjusted(1, 2, -1, -2), 3, 3);
		}
		painter.setPen(QPen(foreground, 1.5));
		const auto center = rect().center();
		if (close_) {
			painter.drawLine(center + QPoint(-5, -5), center + QPoint(5, 5));
			painter.drawLine(center + QPoint(5, -5), center + QPoint(-5, 5));
		} else if (window()->isMaximized()) {
			painter.drawLine(center + QPoint(-3, -5), center + QPoint(5, -5));
			painter.drawLine(center + QPoint(5, -5), center + QPoint(5, 3));
			painter.drawLine(center + QPoint(3, 3), center + QPoint(5, 3));
			painter.drawRect(QRect(center + QPoint(-5, -3), QSize(8, 8)));
		} else {
			painter.drawRect(QRect(center + QPoint(-5, -5), QSize(10, 10)));
		}
		if (hasFocus()) {
			painter.setPen(QPen(palette().color(QPalette::Highlight), 2));
			painter.setBrush(Qt::NoBrush);
			painter.drawRoundedRect(rect().adjusted(2, 2, -3, -3), 3, 3);
		}
	}
	void enterEvent(QEnterEvent *event) override { QAbstractButton::enterEvent(event); update(); }
	void leaveEvent(QEvent *event) override { QAbstractButton::leaveEvent(event); update(); }
private:
	bool close_;
};

class PresetTitleBar final : public QFrame {
public:
	explicit PresetTitleBar(QDialog *dialog) : QFrame(dialog), dialog_(dialog)
	{
		setObjectName("presetTitleBar");
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		setMinimumHeight(38);
		auto *layout = new QHBoxLayout(this);
		layout->setContentsMargins(10, 4, 4, 4);
		layout->setSpacing(8);
		auto *logo = new QLabel(this);
		logo->setPixmap(DockIcons::icon(DockIcons::LogoBadge).pixmap(20, 20));
		logo->setFixedSize(20, 20);
		logo->setAttribute(Qt::WA_TransparentForMouseEvents);
		layout->addWidget(logo);
		auto *title = new QLabel(dialog->windowTitle(), this);
		title->setObjectName("presetWindowTitle");
		title->setTextFormat(Qt::PlainText);
		title->setAttribute(Qt::WA_TransparentForMouseEvents);
		layout->addWidget(title, 1);
		connect(dialog, &QWidget::windowTitleChanged, title, &QLabel::setText);
		auto *maximize = new PresetCaptionButton(false, this);
		maximize->setObjectName("presetMaximize");
		maximize->setAccessibleName(tr("Maximize window"));
		maximize->setToolTip(tr("Maximize window"));
		layout->addWidget(maximize);
		connect(maximize, &QAbstractButton::clicked, dialog, [dialog] {
			if (dialog->isMaximized()) dialog->showNormal(); else dialog->showMaximized();
		});
		auto *close = new PresetCaptionButton(true, this);
		close->setObjectName("presetWindowClose");
		close->setAccessibleName(tr("Close preset manager without saving"));
		close->setToolTip(tr("Close without saving"));
		layout->addWidget(close);
		connect(close, &QAbstractButton::clicked, dialog, &QDialog::reject);
		dialog->installEventFilter(this);
	}
protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		if (event->type() == QEvent::WindowStateChange) {
			auto *button = findChild<QAbstractButton *>("presetMaximize");
			const auto text = dialog_->isMaximized() ? tr("Restore window") : tr("Maximize window");
			button->setAccessibleName(text);
			button->setToolTip(text);
			button->update();
		}
		return false;
	}
	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton) {
			const bool nativeMove = dialog_->windowHandle()->startSystemMove();
			moving_ = !nativeMove && !dialog_->isMaximized();
			dragOffset_ = event->globalPosition().toPoint() - dialog_->frameGeometry().topLeft();
			event->accept();
		} else QFrame::mousePressEvent(event);
	}
	void mouseMoveEvent(QMouseEvent *event) override
	{
		if (moving_ && event->buttons().testFlag(Qt::LeftButton))
			dialog_->move(event->globalPosition().toPoint() - dragOffset_);
	}
	void mouseReleaseEvent(QMouseEvent *event) override { moving_ = false; QFrame::mouseReleaseEvent(event); }
	void mouseDoubleClickEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton) {
			moving_ = false;
			if (dialog_->isMaximized()) dialog_->showNormal(); else dialog_->showMaximized();
			event->accept();
		}
	}
private:
	QDialog *dialog_;
	bool moving_ = false;
	QPoint dragOffset_;
};

class PresetDialog final : public QDialog {
public:
	explicit PresetDialog(QWidget *parent) : QDialog(parent)
	{
		setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint |
			       Qt::WindowMaximizeButtonHint | Qt::WindowCloseButtonHint);
		setMouseTracking(true);
		setWindowTitle(tr("Recording folder presets"));
		setWindowIcon(DockIcons::icon(DockIcons::LogoBadge));
		auto *shell = new QVBoxLayout(this);
		shell->setContentsMargins(5, 5, 5, 5);
		shell->setSpacing(0);
		shell->addWidget(new PresetTitleBar(this));
		body_ = new QWidget(this);
		body_->setObjectName("presetWindowBody");
		shell->addWidget(body_, 1);
	}
	QWidget *body() const { return body_; }
protected:
	void paintEvent(QPaintEvent *event) override
	{
		QDialog::paintEvent(event);
		QPainter painter(this);
		painter.setPen(palette().color(QPalette::Mid));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(rect().adjusted(0, 0, -1, -1));
	}
	void mouseMoveEvent(QMouseEvent *event) override
	{
		const auto edges = resizeEdges(event->position().toPoint());
		if (edges.testFlag(Qt::LeftEdge) || edges.testFlag(Qt::RightEdge)) {
			if (edges.testFlag(Qt::TopEdge) || edges.testFlag(Qt::BottomEdge))
				setCursor((edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge))
					? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
			else setCursor(Qt::SizeHorCursor);
		} else if (edges) setCursor(Qt::SizeVerCursor);
		else unsetCursor();
		QDialog::mouseMoveEvent(event);
	}
	void mousePressEvent(QMouseEvent *event) override
	{
		const auto edges = resizeEdges(event->position().toPoint());
		if (event->button() == Qt::LeftButton && edges && windowHandle()->startSystemResize(edges)) {
			event->accept(); return;
		}
		QDialog::mousePressEvent(event);
	}
private:
	QWidget *body_;
	Qt::Edges resizeEdges(const QPoint &point) const
	{
		Qt::Edges edges;
		if (isMaximized()) return edges;
		if (point.x() < 5) edges |= Qt::LeftEdge;
		if (point.x() >= width() - 5) edges |= Qt::RightEdge;
		if (point.y() < 5) edges |= Qt::TopEdge;
		if (point.y() >= height() - 5) edges |= Qt::BottomEdge;
		return edges;
	}
};

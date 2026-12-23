// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QRegularExpression>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStyleOptionFocusRect>
#include <QTimer>
#include <QStylePainter>
#include <QStyleOptionButton>
#include <QBoxLayout>
#include <QResizeEvent>
#include <QAbstractItemView>
#include "dock-icons.hpp"
#include <cmath>

namespace PluginUi {
inline double contrastRatio(const QColor &a, const QColor &b)
{
	auto luminance = [](const QColor &color) {
		auto linear = [](double v) {
			return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
		};
		return .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
	};
	const double x = luminance(a), y = luminance(b);
	return (qMax(x, y) + .05) / (qMin(x, y) + .05);
}
inline QColor readableLink(const QColor &background, const QColor &accent, const QColor &foreground)
{
	for (int step = 0; step <= 10; ++step) {
		const double t = step / 10.;
		QColor candidate = QColor::fromRgbF(accent.redF() * (1 - t) + foreground.redF() * t,
						    accent.greenF() * (1 - t) + foreground.greenF() * t,
						    accent.blueF() * (1 - t) + foreground.blueF() * t);
		if (contrastRatio(background, candidate) >= 4.5)
			return candidate;
	}
	return contrastRatio(background, Qt::white) > contrastRatio(background, Qt::black) ? QColor(Qt::white)
											   : QColor(Qt::black);
}
// Use the same palette-derived feedback for styled actions and custom switches.
inline QColor interactionFill(const QPalette &palette, bool pressed = false)
{
	const auto base = palette.color(QPalette::Button);
	const auto ink = palette.color(QPalette::ButtonText);
	const qreal amount = pressed ? .22 : .12;
	return QColor::fromRgbF(base.redF() * (1 - amount) + ink.redF() * amount,
				base.greenF() * (1 - amount) + ink.greenF() * amount,
				base.blueF() * (1 - amount) + ink.blueF() * amount);
}
inline QColor interactionFill(const QWidget *widget, bool pressed = false)
{
	for (auto *parent = widget; parent; parent = parent->parentWidget()) {
		const auto value = parent->property(pressed ? "rfdPressedFill" : "rfdHoverFill");
		if (value.isValid())
			return QColor(value.toString());
	}
	return interactionFill(widget->palette(), pressed);
}
class DockMinimum final : public QObject {
public:
	DockMinimum(QWidget *dock, QWidget *content) : QObject(content), dock_(dock), content_(content)
	{
		content->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override
	{
		if ((event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize ||
		     event->type() == QEvent::FontChange) &&
		    !queued_) {
			queued_ = true;
			QTimer::singleShot(0, this, [this] {
				queued_ = false;
				auto *layout = content_->layout();
				const int needed = qMax(layout->minimumSize().height(),
							layout->totalHeightForWidth(dock_->width()));
				const int minimum = qMax(180, needed);
				if (dock_->minimumHeight() != minimum)
					dock_->setMinimumHeight(minimum);
			});
		}
		return false;
	}

private:
	QWidget *dock_, *content_;
	bool queued_ = false;
};
class ScrollContent final : public QWidget {
public:
	QSize minimumSizeHint() const override { return QSize(0, QWidget::minimumSizeHint().height()); }
};

class ResponsiveActions final : public QObject {
public:
	ResponsiveActions(QWidget *content, QBoxLayout *layout, QWidget *first, QWidget *second,
			  int preferredCharacters = 0)
		: QObject(content),
		  layout_(layout),
		  first_(first),
		  second_(second),
		  preferredCharacters_(preferredCharacters)
	{
		content->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest) {
			auto *content = static_cast<QWidget *>(object);
			const auto margins = content->layout()->contentsMargins();
			const int available = content->width() - margins.left() - margins.right();
			const int preferred = preferredCharacters_ * first_->fontMetrics().averageCharWidth();
			const int required =
				qMax(preferred, qMax(first_->minimumSizeHint().width(), first_->sizeHint().width())) +
				second_->minimumSizeHint().width() + layout_->spacing();
			const auto direction = available < required ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
			if (layout_->direction() != direction)
				layout_->setDirection(direction);
		}
		return false;
	}

private:
	QBoxLayout *layout_;
	QWidget *first_, *second_;
	int preferredCharacters_;
};
class StableButton : public QPushButton {
public:
	StableButton(const QString &text = {}, QWidget *parent = nullptr, Qt::TextElideMode mode = Qt::ElideRight)
		: QPushButton(text, parent),
		  mode_(mode)
	{
	}
	QSize sizeHint() const override
	{
		if (property("rfdCompact").toBool())
			return QSize(menu() ? 48 : 30, qMax(30, fontMetrics().height() + 10));
		auto result = QPushButton::sizeHint();
		const int iconWidth = icon().isNull() ? 0 : iconSize().width() + (text().isEmpty() ? 0 : 6);
		result.setWidth(qMax(result.width(), fontMetrics().size(Qt::TextShowMnemonic, text()).width() +
							     iconWidth + (menu() ? 52 : 16)));
		return result;
	}
	QSize minimumSizeHint() const override { return sizeHint(); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QStyleOptionButton option;
		initStyleOption(&option);
		// Explicitly retain pointer state across style/active-window differences.
		option.state.setFlag(QStyle::State_MouseOver, underMouse() && isEnabled());
		option.text.clear();
		option.icon = QIcon();
		QStylePainter painter(this);
		painter.drawControl(QStyle::CE_PushButton, option);
		// Paint content in a fixed rectangle: native hover/pressed metrics cannot indent it.
		const int inset = menu() ? 26 : 8;
		const int iconWidth = icon().isNull() ? 0 : iconSize().width() + (text().isEmpty() ? 0 : 6);
		const auto label = fontMetrics().elidedText(property("rfdCompact").toBool() ? QString() : text(), mode_,
							    qMax(0, width() - inset * 2 - iconWidth),
							    Qt::TextShowMnemonic);
		const int labelWidth = fontMetrics().size(Qt::TextShowMnemonic, label).width();
		const bool compact = property("rfdCompact").toBool();
		const int start = compact ? (width() - (menu() ? 20 : 0) - iconSize().width()) / 2
					  : (width() - labelWidth - iconWidth) / 2;
		auto glyph = icon();
		if (isChecked() && isEnabled() && property("rfdIcon").isValid()) {
			auto colors = palette();
			colors.setColor(QPalette::ButtonText, colors.color(QPalette::HighlightedText));
			glyph = DockIcons::icon(DockIcons::Kind(property("rfdIcon").toInt()), colors);
		}
		if (!glyph.isNull())
			glyph.paint(&painter,
				    QRect(start, (height() - iconSize().height()) / 2, iconSize().width(),
					  iconSize().height()),
				    Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled,
				    isChecked() ? QIcon::On : QIcon::Off);
		painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
					       isChecked() ? QPalette::HighlightedText : QPalette::ButtonText));
		painter.drawText(QRect(start + iconWidth, 0, labelWidth, height()),
				 Qt::AlignCenter | Qt::TextShowMnemonic, label);
	}

private:
	Qt::TextElideMode mode_;
};
using MenuField = StableButton;
inline void apply(QWidget *root, int mode)
{
	const auto host = QApplication::palette();
	const bool follow = mode == 0;
	const bool light = mode == 2 ||
			   (mode == 0 && QApplication::palette().color(QPalette::Window).lightness() >= 128);
	root->setProperty("rfdAppearance", mode);
	root->setProperty("rfdLight", light);
	const QString bg = follow ? host.color(QPalette::Window).name() : light ? "#f4f5f7" : "#202124";
	const QString surface = follow ? host.color(QPalette::Base).name() : light ? "#ffffff" : "#303236";
	const QString raised = follow ? host.color(QPalette::Button).name() : light ? "#e7e9ed" : "#3a3d42";
	const QString text = follow ? host.color(QPalette::WindowText).name() : light ? "#20232a" : "#f1f2f5";
	const QString muted = follow  ? host.color(QPalette::Disabled, QPalette::Text).name()
			      : light ? "#555d6c"
				      : "#bdc1cb";
	const QColor windowColor(bg), foregroundColor(text);
	const QColor subtleBorder = QColor::fromRgbF(windowColor.redF() * .76 + foregroundColor.redF() * .24,
						     windowColor.greenF() * .76 + foregroundColor.greenF() * .24,
						     windowColor.blueF() * .76 + foregroundColor.blueF() * .24);
	const QString border = follow ? subtleBorder.name() : light ? "#a6acb7" : "#565a60";
	QPalette palette = follow ? host : root->palette();
	palette.setColor(QPalette::Window, QColor(bg));
	palette.setColor(QPalette::WindowText, QColor(text));
	palette.setColor(QPalette::Base, QColor(surface));
	palette.setColor(QPalette::AlternateBase, QColor(raised));
	palette.setColor(QPalette::Text, QColor(text));
	palette.setColor(QPalette::Button, QColor(raised));
	palette.setColor(QPalette::ButtonText, QColor(text));
	palette.setColor(QPalette::Highlight, follow ? host.color(QPalette::Highlight) : QColor("#2856cf"));
	palette.setColor(QPalette::HighlightedText, follow ? host.color(QPalette::HighlightedText) : QColor(Qt::white));
	palette.setColor(QPalette::Mid, QColor(border));
	palette.setColor(QPalette::Light, QColor(border));
	palette.setColor(QPalette::Link, follow ? host.color(QPalette::Link) : QColor(light ? "#1459a8" : "#78b7ff"));
	palette.setColor(QPalette::LinkVisited,
			 follow ? host.color(QPalette::LinkVisited) : QColor(light ? "#1459a8" : "#78b7ff"));
	palette.setColor(QPalette::Disabled, QPalette::Text, QColor(muted));
	palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(muted));
	root->setPalette(palette);
	root->setAutoFillBackground(true);
	QString sheet = QString(R"(
QWidget { background-color: %2; color: %1;  }
QDialog { background: %2; }
QLabel { background: transparent; border: none; padding: 0; }
QLabel#productName { font-size: 17pt; }

QLabel#sectionHeading { font-size: 15pt; font-weight: 600; }
QLabel#updateStatus { font-size: 12pt; font-weight: 600; }
QLabel#productLogo { background: transparent; }
QLabel#presetOptionsHeading { font-weight: 600; margin-top: 8px; }
QToolButton#presetOptionsToggle { color: %1; background: transparent; border: none; padding: 5px 0; font-weight: 600; }
QToolButton#presetOptionsToggle:hover { background: %3; }
QToolButton#presetMenuButton { background: transparent; border: none; padding: 0; }
QToolButton#presetMenuButton:hover { background: %5; }
QTabWidget#settingsTabs::pane { border: 1px solid %4; border-radius: 4px; background: %2; }
QTabBar::tab { color: %1; background: %2; border: 1px solid %4; padding: 7px 14px; margin-right: 3px; }
QTabBar::tab:selected { background: %3; border-bottom: 2px solid #548bff; }
QTabBar::tab:focus { border-color: #7fa7ff; }
QFrame#presetWorkspacePanel { border: 1px solid %4; }
QGroupBox#presetsPanel, QGroupBox#globalFilenamePanel { background: %2; color: %1; border: 1px solid %4; border-radius: 6px; margin-top: 9px; font-weight: 600; }
QGroupBox#presetsPanel::title, QGroupBox#globalFilenamePanel::title { subcontrol-origin: margin; left: 12px; padding: 0 5px; }
QGroupBox QLabel, QGroupBox QLineEdit, QGroupBox QComboBox { font-weight: normal; }
QLabel#secondaryText, QLabel[secondaryText="true"] { color: RFD_SECONDARY; }
QPushButton { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 RFD_BUTTON_TOP,stop:1 RFD_BUTTON_BASE); color: %1; border: 1px solid %4; border-radius: 4px; padding: 3px 7px; }
QPushButton:hover:enabled { background: RFD_INTERACTION_HOVER; border-color: %6; }
QPushButton:pressed:enabled { background: RFD_INTERACTION_PRESS; }
QPushButton:focus { border: 1px solid #7fa7ff; }
QPushButton[presetQuietAction="true"] { background: transparent; border: 1px solid transparent; }
QPushButton[presetQuietAction="true"]:hover:enabled { background: RFD_INTERACTION_HOVER; }
QPushButton[presetQuietAction="true"]:focus { border: 1px solid #7fa7ff; }
QPushButton:disabled { color: %6; background: %2; }
QPushButton#openFolder:disabled, QPushButton#chooseFolder:disabled, QPushButton#editPresets:disabled, QPushButton#presets:disabled, QPushButton#recents:disabled { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 RFD_BUTTON_TOP,stop:1 RFD_BUTTON_BASE); }
QPushButton:checked:hover:enabled { background: RFD_CHECKED_HOVER; }
QPushButton:checked:pressed:enabled { background: RFD_CHECKED_PRESS; }
QPushButton:checked, QPushButton#installUpdate, QPushButton#filenameSave, QPushButton#saveUsePreset { background: #2856cf; color: white; border-color: #6687e1; }

QPushButton#aboutUpdatesButton { background: transparent; border: none; padding: 4px; }
QPushButton#aboutUpdatesButton:hover:enabled { background: RFD_INTERACTION_HOVER; }
QPushButton#aboutUpdatesButton:pressed:enabled { background: RFD_INTERACTION_PRESS; }
QPushButton#presets, QPushButton#recents { text-align: center; padding-left: 26px; padding-right: 26px; }
QPushButton::menu-indicator { image: url(:/updates/chevron.svg); width: 12px; height: 12px; subcontrol-position: center right; subcontrol-origin: padding; right: 8px; }
QLineEdit, QComboBox, QTextBrowser { background: %3; color: %1; border: 1px solid %4; border-radius: 4px; padding: 3px 5px; selection-background-color: #2856cf; selection-color: white; }
QLineEdit#unmatchedFolderPath:disabled { color: %6; background: %2; }
QLineEdit:focus, QComboBox:focus { border-color: #7fa7ff; }
QLineEdit#presetCellEditor { background: %3; color: %1; border: 2px solid #7fa7ff; border-radius: 2px; padding: 2px 4px; selection-background-color: #2856cf; selection-color: white; }
QRadioButton[switchOption="true"] { color: %1; spacing: 8px; padding: 2px 0; font-weight: 600; }
QRadioButton::indicator { width: 12px; height: 12px; border: 1px solid %6; border-radius: 7px; background: %2; }
QRadioButton::indicator:checked { border-color: #6687e1; background: qradialgradient(cx:0.5,cy:0.5,radius:0.5,fx:0.5,fy:0.5,stop:0 white,stop:0.35 white,stop:0.4 #2856cf,stop:1 #2856cf); }
QRadioButton::indicator:disabled { border-color: %4; }
QComboBox::drop-down { border: none; width: 24px; }
QMenu, QComboBox QAbstractItemView { background: %3; color: %1; border: 1px solid %4; padding: 4px; selection-background-color: #2856cf; selection-color: white; }
QMenu::item { padding: 7px 16px; border-radius: 3px; }
QMenu::item:selected { background: #2856cf; color: white; }
QListView#presetList { background: %3; color: %1; border: 1px solid %4; border-radius: 3px; selection-background-color: #2856cf; selection-color: white; }
QListView#presetList::item { padding: 8px 7px; }
QListView#presetList:focus { outline: none; border-color: #7fa7ff; }
QListView#presetList::item:selected { background: #2856cf; color: white; }
QListView#presetList::item:focus { border: 1px solid #7fa7ff; }
QWidget#filenameSettingsPanel { border-top: 1px solid %4; background: %3; }
QLabel#presetSelectionHeading { font-weight: 600; }
QLabel#unmatchedError, QLabel#presetError, QLabel#templateError { color: RFD_ERROR; }
QListView#presetList::item:selected:focus { border: 1px solid RFD_SELECTED_FOCUS; }
QScrollArea#presetManagerScroll, QScrollArea#presetDetailsScroll { border: none; background: %2; }
QSplitter#presetSplitter::handle { background: transparent; width: 6px; }
QSplitter#presetSplitter::handle:hover { background: %4; }
QScrollBar#presetScrollBar:vertical { background: %2; width: 10px; margin: 0; }
QScrollBar#presetScrollBar:horizontal { background: %2; height: 10px; margin: 0; }
QScrollBar#presetScrollBar::handle { background: RFD_SCROLL_THUMB; border-radius: 4px; }
QScrollBar#presetScrollBar::handle:vertical { min-height: 24px; }
QScrollBar#presetScrollBar::handle:horizontal { min-width: 24px; }
QScrollBar#presetScrollBar::handle:hover { background: #2856cf; }
QScrollBar#presetScrollBar::add-line, QScrollBar#presetScrollBar::sub-line { width: 0; height: 0; border: none; background: transparent; }
QScrollBar#presetScrollBar::add-page, QScrollBar#presetScrollBar::sub-page { background: transparent; }
QHeaderView::section { background: %5; color: %1; padding: 9px 7px; border: none; border-right: 1px solid %4; border-bottom: 1px solid %4; font-weight: 600; }
QTextBrowser#releaseNotes { background: %2; border: none; padding: 0; }
QFrame[frameShape="4"], QFrame[frameShape="5"] { color: %4; background: %4; max-height: 1px; border: none; }
QCheckBox { background: transparent; spacing: 7px; }
QCheckBox::indicator { width: 15px; height: 15px; border: 1px solid %4; border-radius: 3px; background: %3; }
QCheckBox::indicator:checked { background: #2856cf; image: url(:/updates/check.svg); }
QListWidget#ignoredApplicationsChoices::item { padding: 4px 2px; }
QListWidget#ignoredApplicationsChoices::indicator { width: 15px; height: 15px; border: 1px solid %6; border-radius: 3px; background: %3; }
QListWidget#ignoredApplicationsChoices::indicator:checked { background: #2856cf; image: url(:/updates/check.svg); }
QComboBox::down-arrow { image: url(:/updates/chevron.svg); width: 12px; height: 12px; }
QToolTip { color: %1; background: %3; border: 1px solid %4; padding: 6px; }
 )")
				.arg(text, bg, surface, border, raised, muted);
	sheet.replace("#7fa7ff",
		      readableLink(QColor(surface), palette.color(QPalette::Highlight), QColor(text)).name());
	sheet.replace("RFD_SCROLL_THUMB", subtleBorder.lighter(light ? 85 : 125).name());
	sheet.replace("RFD_SECONDARY", readableLink(QColor(bg), QColor(muted), QColor(text)).name());
	sheet.replace("RFD_ERROR", light ? "#a01924" : "#ffb2b7");
	sheet.replace("RFD_SELECTED_FOCUS", readableLink(palette.color(QPalette::Highlight),
							 palette.color(QPalette::HighlightedText), QColor(text))
						    .name());
	auto selectedPalette = palette;
	selectedPalette.setColor(QPalette::Button, palette.color(QPalette::Highlight));
	selectedPalette.setColor(QPalette::ButtonText, palette.color(QPalette::HighlightedText));
	sheet.replace("RFD_CHECKED_HOVER", interactionFill(selectedPalette).name());
	sheet.replace("RFD_CHECKED_PRESS", palette.color(QPalette::Highlight).darker(115).name());
	root->setProperty("rfdHoverFill", interactionFill(palette).name());
	root->setProperty("rfdPressedFill", interactionFill(palette, true).name());
	sheet.replace("RFD_INTERACTION_HOVER", root->property("rfdHoverFill").toString());
	sheet.replace("RFD_INTERACTION_PRESS", root->property("rfdPressedFill").toString());
	sheet.replace("RFD_BUTTON_TOP", raised);
	sheet.replace("RFD_BUTTON_BASE", follow ? raised : surface);
	if (follow)
		sheet.replace("#2856cf", host.color(QPalette::Highlight).name())
			.replace("#6687e1", host.color(QPalette::Highlight).lighter(130).name())
			.replace("#7fa7ff", host.color(QPalette::Highlight).lighter(130).name())
			.replace("color: white", "color: " + host.color(QPalette::HighlightedText).name());
	root->setStyleSheet(sheet);
	// Reapply after repolishing: Qt may restore the previous stylesheet's saved palette.
	root->setPalette(palette);
	// Combo popups have their own native window and can retain the previous theme's palette.
	for (auto *combo : root->findChildren<QComboBox *>()) {
		combo->setPalette(palette);
		auto *view = combo->view();
		auto popupPalette = palette;
		const auto selection = palette.color(QPalette::Highlight);
		if (contrastRatio(selection, palette.color(QPalette::HighlightedText)) < 4.5)
			popupPalette.setColor(QPalette::HighlightedText,
					      contrastRatio(selection, Qt::white) > contrastRatio(selection, Qt::black)
						      ? QColor(Qt::white)
						      : QColor(Qt::black));
		view->setStyleSheet(
			QString("QAbstractItemView { background: %1; color: %2; border: 1px solid %3; selection-background-color: %4; selection-color: %5; } QAbstractItemView::item { background: %1; color: %2; padding: 4px 7px; } QAbstractItemView::item:selected { background: %4; color: %5; }")
				.arg(surface, text, border, selection.name(),
				     popupPalette.color(QPalette::HighlightedText).name()));
		view->setPalette(popupPalette);
		view->viewport()->setPalette(popupPalette);
	}
	for (auto *button : root->findChildren<QAbstractButton *>())
		if (button->property("rfdIcon").isValid())
			button->setIcon(DockIcons::icon(DockIcons::Kind(button->property("rfdIcon").toInt()), palette));
	for (auto *label : root->findChildren<QLabel *>("aboutLinks")) {
		auto html = label->text();
		html.replace(
			QRegularExpression("<a(?: style=\"[^\"]*\")?"),
			QString("<a style=\"color:%1;text-decoration:none\"")
				.arg(readableLink(QColor(bg), palette.color(QPalette::Link), QColor(text)).name()));
		label->setText(html);
	}
	for (auto *widget : root->findChildren<QWidget *>())
		widget->update();
	root->update();
}

inline int appearance(QWidget *widget)
{
	for (auto *parent = widget; parent; parent = parent->parentWidget())
		if (parent->property("rfdAppearance").isValid())
			return parent->property("rfdAppearance").toInt();
	return 0;
}

class ThemeWatcher final : public QObject {
public:
	explicit ThemeWatcher(QWidget *root) : QObject(root), root_(root) { qApp->installEventFilter(this); }

protected:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		if (object == qApp && event->type() == QEvent::ApplicationPaletteChange && appearance(root_) == 0)
			QTimer::singleShot(0, root_, [this] {
				apply(root_, 0);
				for (auto *dialog : root_->findChildren<QDialog *>())
					apply(dialog, 0);
			});
		return false;
	}

private:
	QWidget *root_;
};

class SwitchButton final : public QPushButton {
public:
	SwitchButton(const QString &label, QWidget *parent) : QPushButton(label, parent)
	{
		setCheckable(true);
		setAttribute(Qt::WA_Hover);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		auto policy = sizePolicy();
		policy.setHeightForWidth(true);
		setSizePolicy(policy);
		setCursor(Qt::PointingHandCursor);
		setMinimumHeight(32);
	}
	QSize sizeHint() const override { return QSize(280, qMax(32, fontMetrics().height() * 2 + 6)); }
	QSize minimumSizeHint() const override { return QSize(180, 32); }
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override
	{
		return qMax(32, fontMetrics().boundingRect(QRect(0, 0, qMax(70, width - 66), 1000), Qt::TextWordWrap,
							   text())
						.height() +
					8);
	}

protected:
	bool event(QEvent *event) override
	{
		const bool result = QPushButton::event(event);
		if (event->type() == QEvent::Enter || event->type() == QEvent::Leave ||
		    event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
			update();
		return result;
	}
	void resizeEvent(QResizeEvent *event) override
	{
		QPushButton::resizeEvent(event);
		const int needed = heightForWidth(width());
		if (minimumHeight() != needed)
			setMinimumHeight(needed);
	}
	void changeEvent(QEvent *event) override
	{
		QPushButton::changeEvent(event);
		if (event->type() == QEvent::FontChange)
			QTimer::singleShot(0, this, [this] {
				const int needed = heightForWidth(width());
				if (minimumHeight() != needed)
					setMinimumHeight(needed);
			});
	}
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		QStyleOptionButton option;
		initStyleOption(&option);
		// Explicitly retain pointer state across style/active-window differences.
		option.state.setFlag(QStyle::State_MouseOver, underMouse() && isEnabled());
		if (isEnabled() && (option.state & (QStyle::State_MouseOver | QStyle::State_Sunken))) {
			p.setPen(Qt::NoPen);
			p.setBrush(interactionFill(this, option.state & QStyle::State_Sunken));
			p.drawRoundedRect(rect().adjusted(0, 1, -1, -1), 4, 4);
		}
		const int cy = height() / 2;
		p.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
		p.drawText(QRect(58, 4, width() - 66, height() - 8), Qt::AlignVCenter | Qt::TextWordWrap, text());
		const QRectF track(8, cy - 10, 40, 20);
		p.setPen(Qt::NoPen);
		const auto offTrack = palette().color(QPalette::Window).lightness() < 128 ? QColor("#656870")
											  : QColor("#757880");
		p.setBrush(isChecked() ? palette().color(QPalette::Highlight) : offTrack);
		if (!isEnabled())
			p.setOpacity(0.5);
		p.drawRoundedRect(track, 10, 10);
		p.setBrush(isChecked() ? palette().color(QPalette::HighlightedText) : QColor(Qt::white));
		p.drawEllipse(QPointF(track.left() + (isChecked() ? 30 : 10), cy), 8, 8);
		p.setOpacity(1);
		if (hasFocus()) {
			p.setPen(QPen(palette().color(QPalette::Highlight).lighter(130), 1));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(rect().adjusted(1, 1, -2, -2), 4, 4);
		}
	}
};
} // namespace PluginUi

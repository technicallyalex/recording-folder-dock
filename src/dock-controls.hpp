// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "plugin-ui.hpp"
#include <QFontMetrics>

namespace PluginUi {
class RecordingChoice final : public QPushButton {
public:
	RecordingChoice(const QString &title, const QString &description, QWidget *parent)
		: QPushButton(title, parent),
		  description_(description)
	{
		setCheckable(true);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		setAccessibleName(title);
		setAccessibleDescription(description);
	}
	QFont descriptionFont() const
	{
		auto result = font();
		if (result.pointSizeF() > 0)
			result.setPointSizeF(qMax(8., result.pointSizeF() - 1));
		return result;
	}
	QSize sizeHint() const override
	{
		if (property("rfdCompact").toBool())
			return QSize(30, qMax(30, fontMetrics().height() + 10));
		auto bold = font();
		bold.setWeight(QFont::DemiBold);
		return QSize(qMax(QFontMetrics(bold).horizontalAdvance(text()) + 24,
				  QFontMetrics(descriptionFont()).horizontalAdvance(description_)) +
				     20,
			     QFontMetrics(bold).height() + QFontMetrics(descriptionFont()).height() + 12);
	}
	QSize minimumSizeHint() const override { return sizeHint(); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		QStyleOptionButton option;
		initStyleOption(&option);
		option.state.setFlag(QStyle::State_MouseOver, underMouse() && isEnabled());
		option.text.clear();
		option.icon = QIcon();
		QStylePainter painter(this);
		painter.drawControl(QStyle::CE_PushButton, option);
		auto colors = palette();
		const auto ink = colors.color(!isEnabled() ? QPalette::Disabled : QPalette::Active,
					      isChecked() ? QPalette::HighlightedText : QPalette::ButtonText);
		colors.setColor(QPalette::ButtonText, ink);
		auto glyph = property("rfdIcon").isValid()
				     ? DockIcons::icon(DockIcons::Kind(property("rfdIcon").toInt()), colors)
				     : icon();
		if (property("rfdCompact").toBool()) {
			glyph.paint(&painter, QRect((width() - 18) / 2, (height() - 18) / 2, 18, 18));
			return;
		}
		auto bold = font();
		bold.setWeight(QFont::DemiBold);
		const int labelWidth = QFontMetrics(bold).horizontalAdvance(text());
		const int top = qMax(4, (height() - sizeHint().height()) / 2 + 5);
		const int start = (width() - labelWidth - 24) / 2;
		glyph.paint(&painter, QRect(start, top, 18, 18));
		painter.setPen(ink);
		painter.setFont(bold);
		painter.drawText(QRect(start + 24, top, labelWidth, QFontMetrics(bold).height()), Qt::AlignCenter,
				 text());
		painter.setFont(descriptionFont());
		painter.drawText(QRect(4, top + QFontMetrics(bold).height() + 2, width() - 8,
				       QFontMetrics(descriptionFont()).height()),
				 Qt::AlignCenter, description_);
	}

private:
	QString description_;
};
} // namespace PluginUi

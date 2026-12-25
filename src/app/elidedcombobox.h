// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QComboBox>
#include <QHelpEvent>
#include <QImage>
#include <QPainter>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QToolTip>

// How many pixels of its text a drop-down really shows: the style draws an
// underlined text far too long, and the line that arrives is measured. Styles
// can draw in less room than the field they report (Windows 11: 8 pixels less,
// 2026-12-24).
inline int comboTextRoom(const QComboBox *combo, QStyleOptionComboBox option)
{
    if (option.rect.isEmpty())
        return 0;
    QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    option.rect.moveTo(0, 0);
    option.currentText = QString(option.rect.width() / 2 + 1, QLatin1Char('M'));
    option.currentIcon = QIcon();
    option.state |= QStyle::State_Enabled;
    QFont font = combo->font();
    font.setUnderline(true);
    {
        QPainter painter(&image);
        painter.setFont(font);
        painter.setPen(option.palette.color(QPalette::ButtonText));
        combo->style()->drawControl(QStyle::CE_ComboBoxLabel, &option, &painter, combo);
    }
    int first = image.width(), last = -1;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(line[x]) > 60) {
                first = qMin(first, x);
                last = qMax(last, x);
            }
    }
    return qMax(0, last - first + 1);
}

// A drop-down for names of any length (sessions): one that does not fit ends
// in "…" instead of being cut, and is shown whole on hover.
class ElidedComboBox final : public QComboBox
{
public:
    using QComboBox::QComboBox;

    // The text as shown: whole, or ending in "…".
    QString shownText() const
    {
        QStyleOptionComboBox option;
        initStyleOption(&option);
        return shown(option);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        option.currentText = shown(option);
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        painter.drawControl(QStyle::CE_ComboBoxLabel, option);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip && toolTip().isEmpty()) {
            QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(),
                               shownText() == currentText() ? QString() : currentText(), this);
            return true;
        }
        return QComboBox::event(event);
    }

private:
    QString shown(const QStyleOptionComboBox &option) const
    {
        const int icon = option.currentIcon.isNull() ? 0 : option.iconSize.width() + 4;
        // One pixel to spare: letters are not whole pixels wide.
        return fontMetrics().elidedText(option.currentText, Qt::ElideRight,
                                        qMax(0, comboTextRoom(this, option) - icon - 1));
    }
};

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "infoicon.h"

#include "picturecolours.h"
#include "plaintexts.h"
#include "readable.h"
#include "tabactivity.h"

#include <QApplication>
#include <QEnterEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocumentFragment>

namespace {

void paintWarning(QPainter &painter, const QRectF &area, bool lit)
{
    const QColor warning = Readable::warning();
    const qreal size = qMin(area.width(), area.height()) - 3;
    const QPointF top(area.left() + area.width() / 2, area.top() + (area.height() - size * 0.9) / 2);
    QPainterPath triangle(top);
    triangle.lineTo(top + QPointF(size / 2, size * 0.9));
    triangle.lineTo(top + QPointF(-size / 2, size * 0.9));
    triangle.closeSubpath();
    painter.setPen(QPen(warning, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(lit ? QBrush(warning) : QBrush(Qt::NoBrush));
    painter.drawPath(triangle);
    painter.setPen(Qt::NoPen);
    painter.setBrush(lit ? Readable::on(warning) : warning);
    painter.drawRoundedRect(QRectF(top.x() - 0.8, top.y() + size * 0.32, 1.6, size * 0.28), 0.6, 0.6);
    painter.drawEllipse(QPointF(top.x(), top.y() + size * 0.74), 1.0, 1.0);
}

// Drawn here, in the look's colours: no theme needs to have it.
void paintOtherSystem(QPainter &painter, const QRectF &square, const QColor &grey, const QColor &red, bool filled)
{
    painter.save();
    painter.translate(square.topLeft());
    painter.scale(square.width() / 20, square.height() / 20);
    const QPointF middle(14.6, 14.2);
    constexpr qreal Radius = 4.3;
    // The sign stands free of the screen.
    QPainterPath all, gap;
    all.addRect(-2, -2, 24, 24);
    gap.addEllipse(middle, Radius + 1.8, Radius + 1.8);
    painter.save();
    painter.setClipPath(all.subtracted(gap));
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(grey, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawRoundedRect(QRectF(1.7, 2.7, 16.6, 11), 1.6, 1.6);
    painter.drawLine(QPointF(10, 13.7), QPointF(10, 16.7));
    painter.drawLine(QPointF(6.3, 17), QPointF(13.7, 17));
    painter.restore();
    painter.setPen(QPen(red, 1.7, Qt::SolidLine, Qt::FlatCap));
    painter.setBrush(filled ? QBrush(red) : QBrush(Qt::NoBrush));
    painter.drawEllipse(middle, Radius, Radius);
    if (filled)
        painter.setPen(QPen(Readable::on(red), 1.7, Qt::SolidLine, Qt::FlatCap));
    const QPointF slash(Radius * 0.7, Radius * 0.7);
    painter.drawLine(middle - slash, middle + slash);
    painter.restore();
}

}

QIcon InfoIcon::sign(Kind kind)
{
    const QColor grey = QApplication::palette().color(QPalette::PlaceholderText);
    QIcon icon;
    for (const int side : {16, 24, 32, 48}) {
        QPixmap pixmap(side, side);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        if (kind == Kind::Warning) {
            painter.scale(side / 18.0, side / 18.0);
            paintWarning(painter, QRectF(0, 0, 18, 18), false);
        } else {
            paintOtherSystem(painter, QRectF(0, 0, side, side), grey, Readable::notAvailable(), false);
        }
        painter.end();
        // The entry is greyed out: its sign is not.
        for (const auto mode : {QIcon::Normal, QIcon::Disabled})
            icon.addPixmap(pixmap, mode);
    }
    return icon;
}

InfoIcon::InfoIcon(QWidget *parent, Kind kind) : QAbstractButton(parent), m_kind(kind)
{
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::WhatsThisCursor);
    setAccessibleName(kind == Kind::Info ? QStringLiteral("Information") : QStringLiteral("Not available"));
    PlainTexts::allowFormattedTips(this); // setInfo()
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    // For touch screens and the keyboard, where nothing hovers.
    if (kind != Kind::Warning)
        connect(this, &QAbstractButton::clicked, this, &InfoIcon::showInfo);
}

void InfoIcon::showInfo()
{
    PlainTexts::showFormattedTip(mapToGlobal(QPoint(width() / 2, height())), toolTip(), this, 20000);
}

void InfoIcon::setInfo(const QString &html)
{
    // Rich text wraps by itself, at a width that reads well.
    setToolTip(QStringLiteral("<div style='white-space: normal; width: 300px'>%1</div>").arg(html));
    setAccessibleDescription(QTextDocumentFragment::fromHtml(html).toPlainText());
}

QSize InfoIcon::sizeHint() const
{
    const int side = fontMetrics().height() + 2;
    return {side, side};
}

void InfoIcon::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    update();
}

void InfoIcon::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    update();
}

void InfoIcon::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool lit = underMouse() || hasFocus();
    if (m_kind == Kind::Warning) {
        paintWarning(painter, rect(), lit);
        return;
    }
    if (m_kind == Kind::OtherSystem) {
        const qreal size = qMin(width(), height()) - 0.5;
        paintOtherSystem(painter, QRectF((width() - size) / 2, (height() - size) / 2, size, size),
                         palette().color(QPalette::PlaceholderText), Readable::notAvailable(), lit);
        return;
    }
    const QColor color = lit ? markColour(palette(), palette().color(QPalette::Window)) : palette().color(QPalette::PlaceholderText);
    const qreal side = qMin(width(), height()) - 2.5;
    const QRectF circle((width() - side) / 2, (height() - side) / 2, side, side);
    painter.setPen(QPen(color, 1.3));
    painter.setBrush(lit ? QBrush(color) : QBrush(Qt::NoBrush));
    painter.drawEllipse(circle);
    // The letter as shapes: sharp and centred with every font.
    const QColor letter = lit ? Readable::onAccent(frontColour(palette(), QPalette::HighlightedText), color) : color;
    const QPointF centre = circle.center();
    painter.setPen(Qt::NoPen);
    painter.setBrush(letter);
    painter.drawEllipse(centre - QPointF(0, side * 0.23), side * 0.075, side * 0.075);
    painter.drawRoundedRect(QRectF(centre.x() - side * 0.06, centre.y() - side * 0.08, side * 0.12, side * 0.36), 0.6, 0.6);
}

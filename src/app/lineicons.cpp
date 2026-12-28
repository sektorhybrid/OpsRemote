// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "lineicons.h"

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionButton>

namespace {

// On a field of 16 by 16.
QPainterPath drawing(LineIcon icon)
{
    QPainterPath path;
    const auto line = [&path](std::initializer_list<QPointF> points) {
        path.moveTo(*points.begin());
        for (auto point = points.begin() + 1; point != points.end(); ++point)
            path.lineTo(*point);
    };
    switch (icon) {
    case LineIcon::Copy:
        path.addRoundedRect(QRectF(5.5, 5.5, 8, 9), 1.5, 1.5);
        path.moveTo(3.5, 10.5);
        path.arcTo(QRectF(2.5, 8.5, 2, 2), 270, -90);
        path.lineTo(2.5, 3);
        path.arcTo(QRectF(2.5, 1.5, 3, 3), 180, -90);
        path.lineTo(9, 1.5);
        path.arcTo(QRectF(8.5, 1.5, 2, 2), 90, -90);
        break;
    case LineIcon::SaveAs:
        line({{12.5, 10}, {12.5, 15}});
        line({{10, 12.5}, {15, 12.5}});
        line({{8.5, 13.5}, {2.5, 13.5}, {2.5, 2.5}, {11, 2.5}, {13.5, 5}, {13.5, 8.5}});
        line({{5, 2.5}, {5, 6}, {10.5, 6}, {10.5, 2.5}});
        line({{5, 13.5}, {5, 9.5}, {9, 9.5}});
        break;
    case LineIcon::Save:
        line({{2.5, 2.5}, {11, 2.5}, {13.5, 5}, {13.5, 13.5}, {2.5, 13.5}, {2.5, 2.5}});
        line({{5, 2.5}, {5, 6}, {10.5, 6}, {10.5, 2.5}});
        line({{5, 13.5}, {5, 9.5}, {11, 9.5}, {11, 13.5}});
        break;
    case LineIcon::Delete:
        line({{2, 4}, {14, 4}});
        line({{6, 4}, {6, 2}, {10, 2}, {10, 4}});
        line({{3.5, 4}, {4.2, 14}, {11.8, 14}, {12.5, 4}});
        line({{6.5, 6.5}, {6.5, 11.5}});
        line({{9.5, 6.5}, {9.5, 11.5}});
        break;
    case LineIcon::Add:
        line({{8, 3}, {8, 13}});
        [[fallthrough]];
    case LineIcon::Remove:
        line({{3, 8}, {13, 8}});
        break;
    }
    return path;
}

// Drawn when it is shown, so it follows a change of look and any resolution.
class Engine final : public QIconEngine
{
public:
    explicit Engine(LineIcon icon) : m_icon(icon) {}
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        paintLineIcon(painter, rect, m_icon, QApplication::palette("QPushButton").color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active, QPalette::ButtonText));
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pixmap(size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return pixmap;
    }
    QIconEngine *clone() const override { return new Engine(m_icon); }

private:
    LineIcon m_icon;
};

}

void paintLineIcon(QPainter *painter, const QRectF &place, LineIcon icon, const QColor &colour)
{
    const double size = qMin(place.width(), place.height());
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(place.x() + (place.width() - size) / 2, place.y() + (place.height() - size) / 2);
    painter->scale(size / 16, size / 16);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(colour, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->drawPath(drawing(icon));
    painter->restore();
}

QIcon lineIcon(LineIcon icon)
{
    return QIcon(new Engine(icon));
}

IconButton::IconButton(LineIcon icon, const QString &name, QWidget *parent) : QPushButton(parent)
{
    setIcon(lineIcon(icon));
    setIconSize({16, 16});
    setToolTip(name);
    setAccessibleName(name);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

// As high as a button with text beside it, and about as wide.
QSize IconButton::sizeHint() const
{
    QStyleOptionButton option;
    initStyleOption(&option);
    option.icon = {};
    option.text = QStringLiteral("X");
    const int height = style()->sizeFromContents(QStyle::CT_PushButton, &option, fontMetrics().size(Qt::TextShowMnemonic, option.text), this).height();
    return {height + 6, height};
}

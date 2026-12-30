// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "listarrow.h"

#include <QImage>
#include <QPainter>
#include <QPolygonF>

namespace {
ListArrow::Kind choice = ListArrow::Kind::AsTheme;
constexpr struct { ListArrow::Kind kind; const char *key; } keys[] = {
    {ListArrow::Kind::AsTheme, "theme"}, {ListArrow::Kind::Triangle, "triangle"}, {ListArrow::Kind::Pointed, "pointed"}, {ListArrow::Kind::Thin, "thin"}};
}

QString ListArrow::key(Kind kind)
{
    for (const auto &each : keys)
        if (each.kind == kind)
            return QLatin1String(each.key);
    return {};
}

ListArrow::Kind ListArrow::fromKey(const QString &key)
{
    for (const auto &each : keys)
        if (key == QLatin1String(each.key))
            return each.kind;
    return Kind::AsTheme;
}

ListArrow::Kind ListArrow::chosen()
{
    return choice;
}

void ListArrow::setChosen(Kind kind)
{
    choice = kind;
}

void ListArrow::paint(QPainter *painter, const QRectF &place, Kind kind, bool open, bool rightToLeft, const QColor &colour)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(place.center());
    if (open)
        painter->rotate(90);
    else if (rightToLeft)
        painter->rotate(180);
    if (kind == Kind::Thin) {
        painter->setPen(QPen(colour, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawPolyline(QPolygonF({{-1.9, -3.9}, {2, 0}, {-1.9, 3.9}}));
    } else {
        painter->setPen(Qt::NoPen);
        painter->setBrush(colour);
        painter->drawPolygon(kind == Kind::Pointed ? QPolygonF({{-3, -4.4}, {3.4, 0}, {-3, 4.4}, {-1.3, 0}}) : QPolygonF({{-2.3, -4.2}, {3, 0}, {-2.3, 4.2}}));
    }
    painter->restore();
}

ListArrow::Kind ListArrow::recognised(const QImage &arrow)
{
    const auto ink = [&arrow](int x, int y) { return qAlpha(arrow.pixel(x, y)) > 100; };
    QRect all;
    for (int y = 0; y < arrow.height(); ++y)
        for (int x = 0; x < arrow.width(); ++x)
            if (ink(x, y))
                all |= QRect(x, y, 1, 1);
    if (all.width() < 6 || all.height() < 6)
        return Kind::Triangle;
    // How much of a row or a column has ink.
    const auto inRow = [&](int y) {
        int count = 0;
        for (int x = all.left(); x <= all.right(); ++x)
            count += ink(x, y) ? 1 : 0;
        return double(count) / all.width();
    };
    const auto inColumn = [&](int x) {
        int count = 0;
        for (int y = all.top(); y <= all.bottom(); ++y)
            count += ink(x, y) ? 1 : 0;
        return double(count) / all.height();
    };
    // An arrow ends in a point at the right, in the middle, and begins at the
    // left with its corners, above and below.
    const int tip = all.right() - all.width() / 12, middle = all.center().y();
    const int corner = all.height() / 8;
    bool above = false, below = false;
    for (int x = all.left(); x < all.left() + all.width() * 0.45; ++x) {
        above = above || ink(x, all.top() + corner);
        below = below || ink(x, all.bottom() - corner);
    }
    if (inColumn(tip) > 0.45 || !ink(tip, middle) || !above || !below || inRow(all.top() + corner) > 0.6)
        return Kind::Triangle;
    const double thickness = inRow(middle);
    return thickness > 0.92 ? Kind::Triangle : thickness > 0.55 ? Kind::Pointed : Kind::Thin;
}

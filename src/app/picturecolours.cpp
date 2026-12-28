// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "picturecolours.h"

#include <QHash>
#include <QImage>

#include <cmath>

double lightOf(const QColor &colour)
{
    const auto part = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * part(colour.redF()) + 0.7152 * part(colour.greenF()) + 0.0722 * part(colour.blueF());
}

double contrastOf(const QColor &a, const QColor &b)
{
    const double one = lightOf(a), other = lightOf(b);
    return (qMax(one, other) + 0.05) / (qMin(one, other) + 0.05);
}

QColor mainColour(const QImage &image)
{
    QHash<QRgb, int> found;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            ++found[image.pixel(x, y)];
    QRgb most = 0;
    for (auto it = found.cbegin(); it != found.cend(); ++it)
        if (it.value() > found.value(most))
            most = it.key();
    return QColor::fromRgb(most);
}

QColor clearestColour(const QImage &image, const QColor &behind)
{
    QColor clearest = behind;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (const QColor here = image.pixelColor(x, y); contrastOf(here, behind) > contrastOf(clearest, behind))
                clearest = here;
    return clearest;
}

QColor mixed(const QColor &back, const QColor &front, double part)
{
    const auto one = [part](int a, int b) { return qRound(a * (1 - part) + b * part); };
    return QColor(one(back.red(), front.red()), one(back.green(), front.green()), one(back.blue(), front.blue()));
}

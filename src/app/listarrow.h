// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
#include <QRectF>
#include <QString>

class QImage;
class QPainter;

// The arrows that open and close the lines of a list: OpsRemote's own in every
// theme, of the kind the theme has (themes/*.yaml), or of the one chosen in
// Preferences → Appearance → Looks → List arrows (no. 186).
namespace ListArrow {

enum class Kind {
    AsTheme, // in a theme's values: not known, its own arrow is looked at
    Triangle,
    Pointed, // a triangle with a notch at its back
    Thin,
};

// "theme", "triangle", "pointed", "thin": in settings.yaml and themes/*.yaml.
QString key(Kind kind);
Kind fromKey(const QString &key);

// The user's choice, for every theme.
Kind chosen();
void setChosen(Kind kind);

// Free around the middle of the arrow, for the lines of a tree.
inline constexpr double Room = 6.5;
void paint(QPainter *painter, const QRectF &place, Kind kind, bool open, bool rightToLeft, const QColor &colour);

// The kind of a closed arrow pictured on nothing; Triangle for what is no
// arrow (a plus sign, a box).
Kind recognised(const QImage &arrow);

}

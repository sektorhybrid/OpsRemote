// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QRect>
#include <QString>

class QWidget;

// For tests: what a widget writes when it paints itself, whoever does the
// painting (a kind of its own, a list's delegate, the style). Asking a widget
// for its text() misses those (no. 170).
struct PaintedText
{
    QString text;
    QRect where; // in the widget
    QColor colour; // see-through as it is written
};

// Of this widget only, not of those inside it. shapes: where it draws
// everything else (pictures, lines), each piece by itself.
// behind: what lies behind the widget, as large as it, for a look that asks what
// is painted there before it chooses a text's colour.
QList<PaintedText> paintedTexts(QWidget *widget, const QImage &behind, QList<QRect> *shapes = nullptr);

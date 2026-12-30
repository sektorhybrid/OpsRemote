// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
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

// Of this widget only, not of those inside it.
QList<PaintedText> paintedTexts(QWidget *widget);

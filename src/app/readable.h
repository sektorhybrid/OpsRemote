// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
#include <QIcon>

class QLabel;
class QPalette;

// Texts that can be read in every look (user, 2026-12-28): a look's own
// colour, made lighter or darker only where it is too close to its ground.
namespace Readable {

// The least contrast of texts, of the hints of empty fields (lower, so that
// they do not look typed), and of texts on the accent colour, which are the
// look's design.
constexpr double Texts = 4.5, Hints = 3, OnAccent = 3;

// The application's palette, with its grey texts readable.
void apply(QPalette palette);

// text on a coloured ground: as it is, or else white, or else black.
QColor onAccent(const QColor &text, const QColor &ground);

// White or black, whichever is read better on it.
QColor on(const QColor &ground);

// A dark icon on a dark ground, its greys turned light. One with light parts of
// its own (a terminal, a screen) stays as it is.
QIcon icon(const QIcon &icon, const QSize &size, double scale, const QColor &ground);

// A label that warns, in orange, or an ordinary one again.
void setWarning(QLabel *label, bool warning);

}

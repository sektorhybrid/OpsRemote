// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
#include <QIcon>
#include <QList>

class QComboBox;
class QLabel;
class QPainter;
class QPalette;
class QPixmap;

// Texts that can be read in every look (user, 2026-12-28): a look's own
// colour, made lighter or darker only where it is too close to its ground.
namespace Readable {

// The least contrast of texts, of the hints of empty fields (lower, so that
// they do not look typed), and of texts on the accent colour, which are the
// look's design.
constexpr double Texts = 4.5, Hints = 3, OnAccent = 3;
// Of what is not available: faint, but never lost (user, 2026-12-31).
constexpr double Faint = 2;
// And of icons; a little more than what the visual stage asks (2).
constexpr double Icons = 2.3;

// The application's palette, with its grey texts readable.
void apply(QPalette palette);

// What texts and marks may stand on in this look, as it is drawn.
QList<QColor> grounds();

// text on a coloured ground: as it is, or else white, or else black.
QColor onAccent(const QColor &text, const QColor &ground);

// Quieter text: only part (0 to 1) of its colour, but as readable as asked. All
// of it where the text itself is only just readable.
QColor quieter(const QColor &text, const QColor &ground, double part, double least);

// What is painted already where a text comes, in the middle of its line; see-
// through parts as they look over the window's colour. None where that cannot be
// told (not a picture in memory).
QColor groundUnder(const QPainter *painter, const QRect &where);
// Of a ground shaded from top to bottom, where this text is read worst.
QColor hardestUnder(const QPainter *painter, const QRect &where, const QColor &text);

// text as readable as asked on this ground, unchanged where it is.
QColor onGround(const QColor &text, const QColor &ground, double least);

// White or black, whichever is read better on it.
QColor on(const QColor &ground);

// A dark icon on a dark ground, its greys turned light. One with light parts of
// its own (a terminal, a screen) stays as it is.
QIcon icon(const QIcon &icon, const QSize &size, double scale, const QColor &ground);

// An icon in a menu, or in a chosen row, that would be lost on its ground: in
// the colour of the text beside it. mode: the one it is drawn in there. One
// that can be seen stays as it is.
QIcon iconOnRow(const QIcon &icon, const QSize &size, double scale, const QColor &ground, const QColor &text, QIcon::Mode mode);

// The same for a drawn one: as it is, or in this colour.
QPixmap iconOn(const QPixmap &icon, const QColor &ground, const QColor &colour);

// A white sheet on a white list (no. 259): with a thin edge along its outline;
// one that can be seen stays as it is.
QPixmap iconWithEdge(const QPixmap &icon, const QColor &ground);

// Whether anything solid is drawn: Qt cannot draw every SVG file and leaves
// some empty, or only their shadow (elementary's XML files, no. 259).
bool hasShape(const QPixmap &icon);

// The icon of something inactive: grey and faint, but never so faint that it
// cannot be seen.
QPixmap quietIcon(const QIcon &icon, const QSize &size, double scale, const QColor &ground);

// The hint of an editable drop-down on a tool bar, which some looks draw like
// a button and not like a field.
void keepHint(QComboBox *box);

// A label that warns, in orange, or an ordinary one again.
void setWarning(QLabel *label, bool warning);
QColor warning();
// A label that tells of an error, in red, or an ordinary one again.
void setError(QLabel *label, bool error);
// The red of errors and of the "not available" sign.
QColor notAvailable();

}

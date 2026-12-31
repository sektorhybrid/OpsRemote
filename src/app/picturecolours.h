// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QColor>
#include <QList>
#include <QPalette>

class QImage;

// Colours as the eye tells them apart, and those found in a picture.

// How bright a colour looks, 0 to 1 (WCAG's luminance).
double lightOf(const QColor &colour);

// From 1 (the same) to 21; text is easy to read from 4.5 on.
double contrastOf(const QColor &a, const QColor &b);

// The colour most of this part of a picture has.
// text: the colour of the text in it, not taken for the ground (bold text on a
// shaded button is the most frequent single colour there, no. 199). Where it
// covers half and more, it is the ground: a text that cannot be seen.
QColor mainColour(const QImage &image, const QColor &text = {});

// The colour in this part of a picture that differs most from what is behind.
QColor clearestColour(const QImage &image, const QColor &behind);

// The same shade, lighter or darker only as far as it needs to be read on
// every one of the grounds (contrast of at least least). One that is
// see-through is taken as it looks on the first ground.
QColor readableShade(const QColor &colour, const QList<QColor> &grounds, double least);

// Whether it is seen as a colour, not as a grey or nearly black.
bool isColoured(const QColor &colour);

// front laid over back, part of it (0 to 1) covering.
QColor mixed(const QColor &back, const QColor &front, double part);

// The look's colour for this role as in the window in front, also while the
// window is behind another one: macOS makes its selection grey there, and what
// is chosen from it would change its colour with it (no. 251). A part that
// cannot be used keeps the colours of its own state.
QColor frontColour(const QPalette &palette, QPalette::ColorRole role);

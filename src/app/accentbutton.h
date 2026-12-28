// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QPushButton>

// The look's accent colour. Some dark themes select in grey; their links have
// the accent.
QColor accentColour(const QPalette &palette);
// Behind a small icon under the mouse: quiet, so that the accent colour stays
// for what is selected and for the button that starts.
QColor rolloverColour(const QPalette &palette);
// White or black, whichever is read better on it.
QColor readableOn(const QColor &fill);

// The one button of a window that does its work: filled with the accent
// colour, in the shape of the look's other buttons. Greyed, it is as any other.
class AccentButton final : public QPushButton
{
public:
    explicit AccentButton(QWidget *parent);

protected:
    void paintEvent(QPaintEvent *event) override;
};

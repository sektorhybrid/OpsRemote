// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QPushButton>

class QDialog;

// The look's accent colour. Some dark themes select in grey; their links have
// the accent.
QColor accentColour(const QPalette &palette);
// Behind a small icon under the mouse: quiet, so that the accent colour stays
// for what is selected and for the button that starts.
QColor rolloverColour(const QPalette &palette);

// Enter in a field or list of this window presses no button. Qt would take the
// first one, and a port typed in Local Servers started a server (no. 200).
// Call it when all buttons are there; private/4-test/visual.md, ENTER.
void noButtonOnEnter(QDialog *window);

// The one button of a window that does its work: filled with the accent
// colour, in the shape of the look's other buttons. Greyed, it is as any other.
class AccentButton final : public QPushButton
{
public:
    explicit AccentButton(QWidget *parent);

    // Of the look in use, where its accent is too light for the white letters
    // it should have (orange Mojave); invalid: the accent.
    static void setFill(const QColor &colour);
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// A button with an icon and a text in every look, in the colour of its text.
// Too narrow for both it shows the icon; its tooltip says the rest.
class PictureButton final : public QPushButton
{
public:
    using QPushButton::QPushButton;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

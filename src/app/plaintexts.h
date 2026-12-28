// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QString>

class QPoint;
class QWidget;

// Texts are shown as they are. Qt guesses whether the text of a label, a
// message box or a tooltip is formatted (HTML), and a formatted text can open
// files: a file on a server called "<img src=...>" would have this computer
// read that path as soon as its name is shown. So nothing is guessed here:
// every label, also those of message and input boxes, and every tooltip is
// plain text, unless the code says that it wrote the formatting itself:
//   label->setTextFormat(Qt::RichText)     for a label or a message box
//   PlainTexts::allowFormattedTips(widget) for a widget's own tooltips
// Whatever such a text takes from elsewhere goes through toHtmlEscaped().
namespace PlainTexts {

// Watches the whole application; call once, after QApplication exists.
// OPSREMOTE_TEST_PLAIN_TEXTS=1 logs every text with formatting in it that is
// shown as it is, to find one of our own that did not say so.
void install();

// Tooltips in the colours of the look; after each change of it (before a
// tooltip shows it is made sure again).
void colourTips();

// widget's tooltips are formatted texts of our own.
void allowFormattedTips(QWidget *widget);

// Shows such a tooltip at once (a click instead of hovering).
void showFormattedTip(const QPoint &globalPosition, const QString &html, QWidget *widget, int milliseconds);

}

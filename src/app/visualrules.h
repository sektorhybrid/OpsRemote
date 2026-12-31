// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <functional>

class QImage;
class QString;
class QWidget;

// OPSREMOTE_TEST_VISUAL=1, with OPSREMOTE_TEST_LAYOUT_CHECK: every picture of
// that check is also held against the design's guidelines. Prints
// one line per fault, fields parted by tabs:
//   visual RULE WINDOW KIND TEXT DETAIL X Y WIDTH HEIGHT PICTURE
// The guidelines and what each RULE means: private/4-test/visual.md.
namespace VisualRules {

bool wanted();
// In front as Qt sees it, whatever the system does with it: in a round with
// several programs at once Windows and macOS keep some behind, and looks draw
// those paler (no. 197, 199). False: not within 2 s.
bool bringToFront(QWidget *window);
// The colours of the look itself; once.
void inspectLook();
// window as it is in picture, saved as file.
void inspect(QWidget *window, const QString &name, const QImage &picture, const QString &file);
// The same window in every other state its parts can be in: under the pointer,
// pressed, with the keyboard, not available, behind another window (nos. 249,
// 251, 252). save: keeps a picture in which something was found.
void inspectStates(QWidget *window, const QString &name, const std::function<void(const QImage &, const QString &)> &save);

}

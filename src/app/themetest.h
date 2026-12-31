// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QString>

class MainWindow;

// Every style and Kvantum theme of OpsRemote, one after the other
// (OPSREMOTE_TEST_THEMES=folder for the pictures): windows in one colour, and
// rows of lists that can be read. Ends the program.
namespace ThemeTest {
void run(const QString &folder);
// OPSREMOTE_TEST_LOOK_MENU=1: each entry of View → Look, whether it can be
// chosen, and its hint; then the messages. Ends the program.
void listLooks(MainWindow *window);
// OPSREMOTE_TEST_USE_LOOKS=folder: Preferences → Appearance used like a person
// does: a flavor clicked, the next with the keyboard, saved as a theme of the
// user's own with two variants, renamed, deleted. Prints what is there after
// each step; pictures go to the folder. Ends the program.
void useLooks(MainWindow *window, const QString &folder);
// OPSREMOTE_TEST_CHANGE_LOOKS=folder: Preferences → Looks open and scrolled
// while every look is chosen, light and dark in turn: the page is never drawn
// squeezed on the way (no. 224), stays where it was with its list ready for the
// keyboard, and the icons at the left can be seen (no. 223). Ends the program.
void changeLooks(MainWindow *window, const QString &folder);
}

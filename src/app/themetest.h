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
}

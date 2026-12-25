// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QStringList>

#include <cstring>

// The program's arguments around QApplication, which takes its own options
// out of argc and argv.

// Before QApplication: renames --session to -s, which means the same to
// OpsRemote; Qt would take "--session NAME" as its own option (the session
// manager's id) and remove it with the name. On Windows argv is replaced by
// the Unicode command line in UTF-8: the one main() gets has "?" for
// characters outside the system's code page.
void prepareCommandLine(int &argc, char **&argv);
// After it: the arguments left, without the program's name.
QStringList commandLineArguments(int argc, char **argv);

// Shared by the per-system prepareCommandLine().
inline void renameSessionOption(int argc, char **argv)
{
    static char shortName[] = "-s";
    for (int index = 1; index < argc; ++index)
        if (std::strcmp(argv[index], "--session") == 0)
            argv[index] = shortName;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "commandline.h"

#include <windows.h>

#include <shellapi.h>

#include <vector>

namespace {
bool inUtf8 = false; // argv is ours, below
}

void prepareCommandLine(int &argc, char **&argv)
{
    int count = 0;
    if (LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        // Qt keeps argv until the program ends.
        static std::vector<QByteArray> texts;
        static std::vector<char *> pointers;
        for (int index = 0; index < count; ++index)
            texts.push_back(QString::fromWCharArray(wide[index]).toUtf8());
        LocalFree(wide);
        for (auto &text : texts)
            pointers.push_back(text.data());
        pointers.push_back(nullptr);
        argc = count;
        argv = pointers.data();
        inUtf8 = true;
    }
    renameSessionOption(argc, argv);
}

QStringList commandLineArguments(int argc, char **argv)
{
    QStringList arguments;
    for (int index = 1; index < argc; ++index)
        arguments.append(inUtf8 ? QString::fromUtf8(argv[index]) : QString::fromLocal8Bit(argv[index]));
    return arguments;
}

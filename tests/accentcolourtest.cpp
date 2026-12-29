// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The colour of the main button in every kind of look: until 2026-12-28 it was
// Qt's pure blue in macOS's own style, and a first correction made it blue in
// the orange looks.

#include "accentbutton.h"
#include "picturecolours.h"

#include <QGuiApplication>
#include <QPalette>

#include <cstdio>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    const QColor grey(70, 70, 72), orange(213, 142, 93), blue(0, 122, 255), pure(Qt::blue);
    const struct { const char *look; QColor selected, link, accent, expected; } looks[] = {
        {"selects in its accent", orange, pure, blue, orange},
        {"selects in grey, orange links", grey, orange, blue, orange},
        {"macOS: selects in grey, links never chosen", grey, pure, blue, blue},
        {"nothing else to go by", grey, pure, grey, pure},
    };
    int failures = 0;
    for (const auto &look : looks) {
        QPalette palette;
        palette.setColor(QPalette::Highlight, look.selected);
        palette.setColor(QPalette::Link, look.link);
        palette.setColor(QPalette::Accent, look.accent);
        const QColor got = accentColour(palette);
        const bool good = got == look.expected;
        failures += !good;
        std::printf("%s %s: %s\n", good ? "ok  " : "FAIL", look.look, qPrintable(got.name()));
    }
    // Grey texts, made readable in their own shade (2026-12-28).
    const struct { const char *what; QColor grey; QList<QColor> grounds; double least; bool kept; } shades[] = {
        {"readable already: left as it is", QColor(150, 150, 150), {QColor(30, 30, 30)}, 4.5, true},
        {"macOS, dark: a description", QColor(101, 101, 101), {QColor(50, 50, 50), QColor(23, 23, 23)}, 4.5, false},
        {"macOS, dark: a hint", QColor(89, 89, 89), {QColor(35, 35, 35)}, 3, false},
        {"see-through grey on white", QColor(0, 0, 0, 60), {QColor(255, 255, 255)}, 4.5, false},
        {"a coloured grey stays blue", QColor(76, 86, 106), {QColor(46, 52, 64)}, 4.5, false},
    };
    for (const auto &shade : shades) {
        const QColor got = readableShade(shade.grey, shade.grounds, shade.least);
        bool good = shade.kept == (got == shade.grey);
        for (const auto &ground : shade.grounds)
            good = good && contrastOf(got, ground) >= shade.least;
        if (shade.grey.hslSaturation() > 20)
            good = good && qAbs(got.hslHue() - shade.grey.hslHue()) <= 6;
        failures += !good;
        std::printf("%s %s: %s\n", good ? "ok  " : "FAIL", shade.what, qPrintable(got.name()));
    }
    return failures != 0;
}

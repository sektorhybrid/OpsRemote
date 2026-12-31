// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The colour of the main button in every kind of look: until 2026-12-28 it was
// Qt's pure blue in macOS's own style, and a first correction made it blue in
// the orange looks.

#include "accentbutton.h"
#include "picturecolours.h"
#include "readable.h"
#include "tabactivity.h"

#include <QDirIterator>
#include <QGuiApplication>
#include <QIcon>
#include <QPainter>
#include <QPalette>
#include <QPixmap>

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
    // Behind another window macOS makes the selection grey: indicators turned
    // from blue to orange, as a warning would (no. 251).
    {
        const QColor ground(50, 50, 50);
        QPalette palette;
        palette.setColor(QPalette::Active, QPalette::Highlight, blue);
        palette.setColor(QPalette::Inactive, QPalette::Highlight, grey);
        palette.setColor(QPalette::Link, pure);
        palette.setColor(QPalette::Accent, grey);
        const struct { const char *what; QColor (*colour)(const QPalette &, const QColor &); } parts[] = {
            {"indicator", [](const QPalette &colours, const QColor &behind) { return markColour(colours, behind); }},
            {"main button", [](const QPalette &colours, const QColor &) { return accentColour(colours); }},
        };
        for (const auto &part : parts) {
            palette.setCurrentColorGroup(QPalette::Active);
            const QColor front = part.colour(palette, ground);
            palette.setCurrentColorGroup(QPalette::Inactive);
            const QColor back = part.colour(palette, ground);
            const bool good = front == blue && back == front;
            failures += !good;
            std::printf("%s %s, window in front %s, behind another one %s\n", good ? "ok  " : "FAIL", part.what,
                        qPrintable(front.name()), qPrintable(back.name()));
        }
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
    // Every file icon of every set we bring, on the lists of our looks: seen as
    // it is, or by its edge (no. 259). FOLDER: third_party/icon-themes.
    if (argc > 1) {
        int icons = 0, edged = 0, empty = 0, lost = 0;
        for (QDirIterator files(QString::fromLocal8Bit(argv[1]), {QStringLiteral("*.svg")}, QDir::Files, QDirIterator::Subdirectories); files.hasNext();) {
            const QString file = files.next();
            if (!file.contains(QStringLiteral("/mimetypes/")))
                continue;
            for (const int size : {16, 32}) {
                const QPixmap own = QIcon(file).pixmap(QSize(size, size), 1.0);
                ++icons;
                if (own.isNull()) {
                    ++lost;
                    std::printf("FAIL not drawn: %s\n", qPrintable(file));
                    continue;
                }
                // The program takes the set's plain document instead.
                if (!Readable::hasShape(own)) {
                    ++empty;
                    lost += file.endsWith(QStringLiteral("/text-x-generic.svg"));
                    continue;
                }
                for (const QColor ground : {QColor(255, 255, 255), QColor(250, 250, 250), QColor(245, 245, 245), QColor(35, 38, 41), QColor(46, 52, 64), QColor(20, 20, 20)}) {
                    const QPixmap shown = Readable::iconWithEdge(own, ground);
                    edged += shown.cacheKey() != own.cacheKey();
                    QImage list(shown.size(), QImage::Format_RGB32);
                    list.fill(ground);
                    QPainter(&list).drawPixmap(0, 0, shown);
                    if (const double seen = contrastOf(clearestColour(list, ground), ground); seen < 2) {
                        ++lost;
                        std::printf("FAIL %s on %s: contrast %.1f\n", qPrintable(file), qPrintable(ground.name()), seen);
                    }
                }
            }
        }
        failures += lost > 0 || icons < 1000;
        std::printf("%s file icons: %d drawn, %d times with an edge, %d empty ones not used, %d cannot be seen\n", lost || icons < 1000 ? "FAIL" : "ok  ", icons, edged, empty, lost);
    }
    return failures != 0;
}

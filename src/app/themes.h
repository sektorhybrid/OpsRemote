// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "listarrow.h"
#include "looks.h"

// The themes OpsRemote offers (themes/*.yaml, inside the program): each with
// its own flavors, and the sizes all have in common (themes/baseline.yaml)
// with the few exceptions a theme needs. The themes' own files are never
// changed for this (third_party/kvantum/vendor).
struct ThemeValues
{
    int gap = -1; // between parts side by side; -1: as the style has it
    int rows = -1; // between rows, one below the other
    int edge = -1; // around windows and groups
    int control = 0; // height of buttons and fields; 0: as the theme draws them
    int pageRow = 26; // a line of the list at the left of Preferences
    int controlRoom = 0; // above and below a larger text
    int listRoom = 0; // above and below the text of a line in a list or table
    ListArrow::Kind listArrow = ListArrow::Kind::AsTheme;
    QColor mainButton; // where white cannot be read on the look's own accent
};

struct Theme
{
    struct Flavor
    {
        QString name;
        Look look;
        QColor accent; // for its preview, where its selection colour is not it
        QColor iconColor; // of its icons, where they make the difference
    };
    QString id, name;
    QString icon; // a sign of its own, drawn for OpsRemote (themes/icons)
    QList<Flavor> flavors; // the first is the default
};

// everySystem: also those of another operating system (for tests).
QList<Theme> themes(bool everySystem = false);
// For a style's key ("opsremote", "kvantum:KvArc", …), known or not.
ThemeValues themeValues(const QString &styleKey);

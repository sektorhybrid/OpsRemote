// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "looks.h"

class QWidget;

// Asks for the names of a look of the user's: its theme (one of theirs, or a
// new name) and its variant. own: the looks they have. Starts with the names in
// look, says at once what cannot be, and puts the answer there.
struct LookNameQuestion
{
    QString title;
    QString from; // "Starts from:"; empty: no such line
    QString button;
    bool rename = false; // the theme's name changes for all its variants
};
bool askLookName(QWidget *parent, const LookNameQuestion &question, const QList<Look> &own, Look *look);

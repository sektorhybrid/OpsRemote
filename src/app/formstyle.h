// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

class QStyle;

// OpsRemote's windows are laid out one way on every system. The macOS style
// has two rules of its own that broke them: form fields keep the width they
// suggest (the terminal preview suggests none and vanished, text fields were
// too narrow for their hints), and controls reach a few pixels beyond their
// place in a layout (cut off by a tight row around them: a checkbox lost its
// last letter). Returns style with those two rules as everywhere else and the
// see-through layer (seethroughstyle.h), or
// style itself when it has all of it already.
QStyle *withCommonFormRules(QStyle *style);

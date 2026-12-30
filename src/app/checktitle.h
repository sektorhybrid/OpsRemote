// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

class QTreeWidget;

// A tick box in the first column's title for all of the list's (whose first
// column has one in each line): ticked when all are, a line when some are. A
// click ticks all, or none when all were. Call it once the titles are set.
void addCheckTitle(QTreeWidget *list);

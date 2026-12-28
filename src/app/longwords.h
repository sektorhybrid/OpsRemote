// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

class QObject;

// Text without a space or line break (Base64, hexadecimal, a server's answer)
// in a text box. Qt looks for a place to break such a word through all of it,
// again for every line: 1 MB held up the window for 32 s (2026-12-27). A box
// that holds a word of more than 4,096 letters breaks lines anywhere instead:
// about 0.5 s for each MB, and the text itself stays as it is.
// An empty box does so too, ready for whatever comes (longwords.cpp says why).
namespace LongWords {

// If object is a text box: watches it from now on. For every one of them, from
// the application's event filter (plaintexts.cpp), before it is first shown.
void watch(QObject *object);

}

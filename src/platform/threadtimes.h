// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QtGlobal>

// CPU time used so far, in milliseconds: over a GUI stall it tells a busy
// thread (its time grows as fast as the clock) from one that waits. 0 when
// the system does not say.
namespace ThreadTimes {

// `thread` is the system's own handle, as a number: a HANDLE on Windows
// (with THREAD_QUERY_INFORMATION), a pthread_t elsewhere.
qint64 threadMilliseconds(quintptr thread);

qint64 processMilliseconds();

}

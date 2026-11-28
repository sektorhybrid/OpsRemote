// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "threadtimes.h"

#include <windows.h>

namespace ThreadTimes {

namespace {

qint64 milliseconds(const FILETIME &kernel, const FILETIME &user)
{
    const auto value = [](const FILETIME &time) {
        return (qint64(time.dwHighDateTime) << 32 | time.dwLowDateTime) / 10000;
    };
    return value(kernel) + value(user);
}

}

qint64 threadMilliseconds(quintptr thread)
{
    FILETIME creation, exit, kernel, user;
    return GetThreadTimes(reinterpret_cast<HANDLE>(thread), &creation, &exit, &kernel, &user)
               ? milliseconds(kernel, user)
               : 0;
}

qint64 processMilliseconds()
{
    FILETIME creation, exit, kernel, user;
    return GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)
               ? milliseconds(kernel, user)
               : 0;
}

}

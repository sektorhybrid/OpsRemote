// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "threadtimes.h"

#include <pthread.h>
#include <time.h>

namespace ThreadTimes {

namespace {

qint64 milliseconds(clockid_t clock)
{
    timespec time{};
    return clock_gettime(clock, &time) == 0 ? qint64(time.tv_sec) * 1000 + time.tv_nsec / 1000000 : 0;
}

}

qint64 threadMilliseconds(quintptr thread)
{
    clockid_t clock;
    return pthread_getcpuclockid(pthread_t(thread), &clock) == 0 ? milliseconds(clock) : 0;
}

qint64 processMilliseconds()
{
    return milliseconds(CLOCK_PROCESS_CPUTIME_ID);
}

}

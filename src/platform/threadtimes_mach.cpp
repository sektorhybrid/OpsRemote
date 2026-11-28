// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// macOS has no per-thread CPU clocks (pthread_getcpuclockid); Mach's thread
// information has the times.

#include "threadtimes.h"

#include <mach/mach.h>
#include <pthread.h>
#include <time.h>

namespace ThreadTimes {

qint64 threadMilliseconds(quintptr thread)
{
    thread_basic_info_data_t info;
    mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
    if (thread_info(pthread_mach_thread_np(reinterpret_cast<pthread_t>(thread)), THREAD_BASIC_INFO,
                    reinterpret_cast<thread_info_t>(&info), &count) != KERN_SUCCESS)
        return 0;
    const auto value = [](const time_value_t &time) {
        return qint64(time.seconds) * 1000 + time.microseconds / 1000;
    };
    return value(info.user_time) + value(info.system_time);
}

qint64 processMilliseconds()
{
    timespec time{};
    return clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &time) == 0
               ? qint64(time.tv_sec) * 1000 + time.tv_nsec / 1000000
               : 0;
}

}

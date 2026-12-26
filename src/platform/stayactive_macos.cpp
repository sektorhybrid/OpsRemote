// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "stayactive.h"

#include <objc/message.h>
#include <objc/runtime.h>

#include <cstdint>

// NSProcessInfo's activities, through the Objective-C runtime (no .mm file).
namespace {

int holders = 0; // GUI thread only
id activity = nil;

template<typename Result, typename... Arguments>
Result send(id object, const char *selector, Arguments... arguments)
{
    return reinterpret_cast<Result (*)(id, SEL, Arguments...)>(objc_msgSend)(
        object, sel_registerName(selector), arguments...);
}

id processInfo()
{
    return send<id>(reinterpret_cast<id>(objc_getClass("NSProcessInfo")), "processInfo");
}

}

StayActive::StayActive()
{
    if (holders++ > 0)
        return;
    // NSActivityUserInitiatedAllowingIdleSystemSleep
    constexpr std::uint64_t options = 0x00FFFFFFULL & ~(1ULL << 20);
    const id reason = send<id>(reinterpret_cast<id>(objc_getClass("NSString")), "stringWithUTF8String:",
                               "Sessions or tunnels are open");
    activity = send<id>(send<id>(processInfo(), "beginActivityWithOptions:reason:", options, reason), "retain");
}

StayActive::~StayActive()
{
    if (--holders > 0)
        return;
    send<void>(processInfo(), "endActivity:", activity);
    send<void>(activity, "release");
    activity = nil;
}

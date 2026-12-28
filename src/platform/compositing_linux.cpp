// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "compositing.h"

#include <QGuiApplication>
#include <QLibrary>

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Compositing {

namespace {

// From xcb/xproto.h. libxcb is there wherever Qt shows windows on X11; it is
// asked for by name, so that nothing new is needed to build or to start.
struct Cookie
{
    unsigned int sequence;
};
struct AtomReply
{
    uint8_t type, pad;
    uint16_t sequence;
    uint32_t length, atom;
};
struct OwnerReply
{
    uint8_t type, pad;
    uint16_t sequence;
    uint32_t length, owner;
};

}

bool available()
{
    if (QGuiApplication::platformName() != QLatin1String("xcb"))
        return true;
    const auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11 || !x11->connection())
        return false;
    QLibrary xcb(QStringLiteral("xcb"), 1);
    const auto intern = reinterpret_cast<Cookie (*)(xcb_connection_t *, uint8_t, uint16_t, const char *)>(xcb.resolve("xcb_intern_atom"));
    const auto interned = reinterpret_cast<AtomReply *(*)(xcb_connection_t *, Cookie, void **)>(xcb.resolve("xcb_intern_atom_reply"));
    const auto ask = reinterpret_cast<Cookie (*)(xcb_connection_t *, uint32_t)>(xcb.resolve("xcb_get_selection_owner"));
    const auto asked = reinterpret_cast<OwnerReply *(*)(xcb_connection_t *, Cookie, void **)>(xcb.resolve("xcb_get_selection_owner_reply"));
    if (!intern || !interned || !ask || !asked)
        return false;
    // A compositor owns this selection (EWMH); the first screen, as desktops
    // have one.
    constexpr char name[] = "_NET_WM_CM_S0";
    auto *atom = interned(x11->connection(), intern(x11->connection(), 0, uint16_t(std::strlen(name)), name), nullptr);
    if (!atom)
        return false;
    auto *owner = asked(x11->connection(), ask(x11->connection(), atom->atom), nullptr);
    const bool runs = owner && owner->owner != 0;
    std::free(atom);
    std::free(owner);
    return runs;
}

}

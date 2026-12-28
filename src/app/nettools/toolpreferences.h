// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QPair>
#include <QString>

// Preferences → Tools → Network Tools (settings.yaml, network_tools).
struct ToolPreferences
{
    int clipboardSeconds = 30; // a copied password leaves the clipboard; 0: stays
    // Who is asked for the public address: a service's name, "name@server",
    // or empty: nobody.
    QString publicAddress;

    bool operator==(const ToolPreferences &) const = default;

    static ToolPreferences load();
    static void save(const ToolPreferences &preferences);
    static QList<QPair<QString, QString>> publicAddressServices();
};

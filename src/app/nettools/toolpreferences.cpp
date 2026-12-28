// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "toolpreferences.h"

#include "preferences.h"

#include <yaml-cpp/yaml.h>

ToolPreferences ToolPreferences::load()
{
    ToolPreferences preferences;
    const auto node = loadPreferencesSection("network_tools");
    try {
        if (node["clipboard_seconds"])
            preferences.clipboardSeconds = qBound(0, node["clipboard_seconds"].as<int>(), 3600);
        if (node["public_address"])
            preferences.publicAddress = QString::fromStdString(node["public_address"].as<std::string>());
    } catch (const YAML::Exception &) {
        // What is not understood takes its default.
    }
    return preferences;
}

void ToolPreferences::save(const ToolPreferences &preferences)
{
    auto node = loadPreferencesSection("network_tools");
    node["clipboard_seconds"] = preferences.clipboardSeconds;
    node["public_address"] = preferences.publicAddress.toStdString();
    savePreferencesSection("network_tools", node);
}

QList<QPair<QString, QString>> ToolPreferences::publicAddressServices()
{
    return {{QStringLiteral("Do not ask"), QString()}, {QStringLiteral("Ask Cloudflare"), QStringLiteral("cloudflare")},
            {QStringLiteral("Ask Google"), QStringLiteral("google")}, {QStringLiteral("Ask OpenDNS (Cisco)"), QStringLiteral("opendns")}};
}

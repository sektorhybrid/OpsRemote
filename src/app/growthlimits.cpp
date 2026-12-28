// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "growthlimits.h"

#include "preferences.h"

#include <yaml-cpp/yaml.h>

Limits Limits::load()
{
    Limits limits;
    const auto node = loadPreferencesSection("limits");
    const auto read = [&node](const char *key, int *value) {
        try {
            // Below 100 a table or a log would say nothing.
            if (node[key])
                if (const int set = node[key].as<int>(); set >= 0)
                    *value = set == 0 ? 0 : qMax(100, set);
        } catch (const YAML::Exception &) {
            // What is not understood takes its default.
        }
    };
    read("table_rows", &limits.tableRows);
    read("text_lines", &limits.textLines);
    return limits;
}

void Limits::save(const Limits &limits)
{
    auto node = loadPreferencesSection("limits");
    node["table_rows"] = limits.tableRows;
    node["text_lines"] = limits.textLines;
    savePreferencesSection("limits", node);
}

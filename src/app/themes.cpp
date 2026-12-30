// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "themes.h"

#include <QFile>

#include <yaml-cpp/yaml.h>

namespace {

QString text(const YAML::Node &node, const char *key)
{
    return QString::fromStdString(node[key].as<std::string>(""));
}

YAML::Node read(const QString &name)
{
    QFile file(QStringLiteral(":/themes/%1.yaml").arg(name));
    // Part of the program: tests/themestest.cpp reads every one of them.
    return file.open(QIODevice::ReadOnly) ? YAML::Load(file.readAll().toStdString()) : YAML::Node();
}

void take(ThemeValues &values, const YAML::Node &from)
{
    const auto number = [](const YAML::Node &section, const char *key, int &value) {
        if (section && section[key])
            value = section[key].as<int>(0); // "theme": 0, as the theme has it
    };
    number(from["gaps"], "side_by_side", values.gap);
    number(from["gaps"], "rows", values.rows);
    number(from["gaps"], "edge", values.edge);
    number(from["control"], "height", values.control);
    number(from["control"], "room", values.controlRoom);
    number(from["page_list"], "row", values.pageRow);
    number(from["list"], "room", values.listRoom);
    if (const auto list = from["list"]; list && list["arrow"])
        values.listArrow = ListArrow::fromKey(text(list, "arrow"));
}

struct Files
{
    QList<Theme> here, all;
    QHash<QString, ThemeValues> values;
    ThemeValues unknown;

    Files()
    {
        const auto baseline = read(QStringLiteral("baseline"));
        ThemeValues common;
        take(common, baseline);
        unknown = common;
        take(unknown, baseline["unknown"]);
        for (const auto &entry : baseline["themes"]) {
            Theme theme;
            theme.id = QString::fromStdString(entry.as<std::string>());
            const auto file = read(theme.id);
            theme.name = text(file, "name");
            theme.icon = QStringLiteral(":/themes/icons/%1.%2").arg(theme.id, theme.id == QStringLiteral("opsremote") ? QStringLiteral("png") : QStringLiteral("svg"));
            ThemeValues own = common;
            if (file["overrides"])
                take(own, file["overrides"]);
            for (const auto &flavor : file["flavors"]) {
                Look look;
                look.id = QStringLiteral("builtin:") + text(flavor, "id");
                look.name = text(flavor, "title");
                look.colorTheme = text(flavor, "colors");
                look.style = text(flavor, "style");
                look.iconTheme = text(flavor, "icons");
                look.terminalScheme = text(flavor, "terminal");
                look.darkTerminalScheme = text(flavor, "dark_terminal");
                look.windowBorder = file["window_border"].as<bool>(true);
                look.cornerRadius = validCornerRadius(file["corner_radius"].as<int>(look.cornerRadius));
                ThemeValues flavored = own;
                flavored.mainButton = QColor(text(flavor, "main_button"));
                values.insert(look.style.toLower(), flavored);
                theme.flavors.append({text(flavor, "name"), look, QColor(text(flavor, "accent")), QColor(text(flavor, "icon_color"))});
            }
            all.append(theme);
#ifdef Q_OS_WIN
            const bool ours = true;
#else
            const bool ours = text(file, "system") != QStringLiteral("windows");
#endif
            if (ours)
                here.append(theme);
        }
    }
};

const Files &files()
{
    static const Files read;
    return read;
}

}

QList<Theme> themes(bool everySystem)
{
    return everySystem ? files().all : files().here;
}

ThemeValues themeValues(const QString &styleKey)
{
    return files().values.value(styleKey.toLower(), files().unknown);
}

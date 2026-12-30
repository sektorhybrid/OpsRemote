// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "looks.h"
#include "appdirs.h"
#include "settingsmigrations.h"
#include "themes.h"
#include "yamlfile.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

#include <yaml-cpp/yaml.h>

namespace {

QString looksFilePath()
{
    return QDir(portableFilePath(QStringLiteral("settings"))).filePath(QStringLiteral("looks.yaml"));
}

QString text(const YAML::Node &node, const char *key)
{
    return QString::fromStdString(node[key].as<std::string>(""));
}

}

bool Look::sameAppearance(const Look &other) const
{
    // Custom colours only matter for the custom colour mode.
    return colorTheme == other.colorTheme
           && (colorTheme != QStringLiteral("custom") || customColors == other.customColors)
           && style.compare(other.style, Qt::CaseInsensitive) == 0 && iconTheme == other.iconTheme
           && terminalScheme == other.terminalScheme
           && darkTerminalScheme == other.darkTerminalScheme
           && terminalFontFamily == other.terminalFontFamily
           && terminalFontSize == other.terminalFontSize
           && interfaceFontFamily == other.interfaceFontFamily
           && interfaceFontSize == other.interfaceFontSize && windowBorder == other.windowBorder
           && cornerRadius == other.cornerRadius && transparency.looksLike(other.transparency);
}

QList<Look> builtInLooks(bool everySystem)
{
    QList<Look> looks;
    for (const auto &theme : themes(everySystem))
        for (const auto &flavor : theme.flavors)
            looks.append(flavor.look);
    return looks;
}

namespace {

Look lookFromNode(const YAML::Node &node)
{
    Look look;
    look.id = text(node, "id");
    look.name = text(node, "name");
    look.variant = text(node, "variant");
    look.colorTheme = text(node, "color_theme");
    for (const auto &color : node["custom_colors"])
        look.customColors.insert(QString::fromStdString(color.first.as<std::string>()),
                                 QColor(QString::fromStdString(color.second.as<std::string>())));
    look.style = text(node, "style");
    look.iconTheme = text(node, "icon_theme");
    look.terminalScheme = text(node, "terminal_scheme");
    look.darkTerminalScheme = text(node, "dark_terminal_scheme");
    look.terminalFontFamily = text(node, "terminal_font_family");
    look.terminalFontSize = qBound(0, node["terminal_font_size"].as<int>(0), 72);
    look.interfaceFontFamily = text(node, "interface_font_family");
    look.interfaceFontSize = qBound(0, node["interface_font_size"].as<int>(0), 48);
    look.windowBorder = node["window_border"].as<bool>(true);
    look.cornerRadius = validCornerRadius(node["corner_radius"].as<int>(6));
    look.transparency = SeeThrough::fromYaml(node["transparency"]);
    return look;
}

YAML::Node lookToNode(const Look &look)
{
    YAML::Node node;
    node["id"] = look.id.toStdString();
    node["name"] = look.name.toStdString();
    if (!look.variant.isEmpty())
        node["variant"] = look.variant.toStdString();
    node["color_theme"] = look.colorTheme.toStdString();
    if (look.colorTheme == QStringLiteral("custom")) {
        for (auto it = look.customColors.cbegin(); it != look.customColors.cend(); ++it)
            node["custom_colors"][it.key().toStdString()] = it.value().name().toStdString();
    }
    node["style"] = look.style.toStdString();
    node["icon_theme"] = look.iconTheme.toStdString();
    node["terminal_scheme"] = look.terminalScheme.toStdString();
    node["dark_terminal_scheme"] = look.darkTerminalScheme.toStdString();
    node["terminal_font_family"] = look.terminalFontFamily.toStdString();
    node["terminal_font_size"] = look.terminalFontSize;
    node["interface_font_family"] = look.interfaceFontFamily.toStdString();
    node["interface_font_size"] = look.interfaceFontSize;
    node["window_border"] = look.windowBorder;
    node["corner_radius"] = look.cornerRadius;
    node["transparency"] = SeeThrough::toYaml(look.transparency);
    return node;
}

bool writeYaml(const QString &path, const YAML::Node &document)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    YAML::Emitter emitter;
    emitter << document;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QByteArray contents(emitter.c_str());
    contents.append('\n');
    if (file.write(contents) != contents.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

}

QList<Look> loadUserLooks()
{
    QList<Look> looks;
    try {
        auto document = loadYamlFile(looksFilePath());
        migrateLooksDocument(document);
        for (const auto &node : document["looks"]) {
            const Look look = lookFromNode(node);
            if (!look.id.startsWith(QStringLiteral("user:")) || look.name.isEmpty())
                continue;
            looks.append(look);
            if (looks.size() == MaximumUserLooks)
                break;
        }
    } catch (const YAML::Exception &) {
        // No saved looks yet, or an unreadable file.
    }
    return looks;
}

void saveUserLooks(const QList<Look> &looks)
{
    YAML::Node list(YAML::NodeType::Sequence);
    for (const auto &look : looks)
        list.push_back(lookToNode(look));
    YAML::Node document;
    document["version"] = CurrentLooksVersion;
    document["looks"] = list;
    if (mayReplaceYaml(looksFilePath()))
        writeYaml(looksFilePath(), document);
}

bool exportLook(const Look &look, const QString &path)
{
    YAML::Node document;
    document["version"] = CurrentLooksVersion;
    document["opsremote_look"] = lookToNode(look);
    return writeYaml(path, document);
}

std::optional<Look> importLook(const QString &path, QString *error)
{
    try {
        auto document = loadYamlFile(path);
        migrateLooksDocument(document);
        const auto node = document["opsremote_look"];
        if (!node || !node.IsMap()) {
            if (error)
                *error = QStringLiteral("This file holds no OpsRemote look.");
            return std::nullopt;
        }
        Look look = lookFromNode(node);
        if (look.name.isEmpty())
            look.name = QFileInfo(path).completeBaseName();
        return look;
    } catch (const YAML::Exception &exception) {
        if (error)
            *error = QString::fromStdString(exception.what());
        return std::nullopt;
    }
}

QStringList lookDifferences(const Look &from, const Look &to)
{
    QStringList parts;
    if (from.colorTheme != to.colorTheme
        || (to.colorTheme == QStringLiteral("custom") && from.customColors != to.customColors))
        parts << QStringLiteral("colours");
    if (from.style != to.style)
        parts << QStringLiteral("style");
    if (from.iconTheme != to.iconTheme)
        parts << QStringLiteral("icon theme");
    if (from.interfaceFontFamily != to.interfaceFontFamily || from.interfaceFontSize != to.interfaceFontSize)
        parts << QStringLiteral("interface font");
    if (from.windowBorder != to.windowBorder)
        parts << QStringLiteral("window border");
    if (from.cornerRadius != to.cornerRadius)
        parts << QStringLiteral("corners");
    if (!from.transparency.looksLike(to.transparency))
        parts << QStringLiteral("transparency");
    if (from.terminalScheme != to.terminalScheme || from.darkTerminalScheme != to.darkTerminalScheme)
        parts << QStringLiteral("terminal colours");
    if (from.terminalFontFamily != to.terminalFontFamily || from.terminalFontSize != to.terminalFontSize)
        parts << QStringLiteral("terminal font");
    return parts;
}

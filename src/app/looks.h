// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "seethrough.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// A look: the appearance settings that belong together, applied in one go
// from Preferences → Appearance → Looks or View → Look. Built-in looks come
// with OpsRemote; the user can save up to MaximumUserLooks of their own
// (settings/looks.yaml). When the current settings match no look, the
// appearance is "Custom".
struct Look
{
    QString id; // "builtin:<name>" or "user:<uuid>"
    QString name; // of a look of the user's: its theme, shared by its variants
    QString variant; // of a look of the user's: "Night"
    // Colour mode as in Preferences: "auto" (follows the OS), "light",
    // "dark", a preset such as "nord", "system", or "custom" with colors.
    QString colorTheme;
    QHash<QString, QColor> customColors;
    QString style; // "opsremote", "fusion", "windowsvista", "windows11", …
    QString iconTheme; // empty: built-in icons
    // The terminal colour scheme, and the one while the interface is dark
    // (empty: the same); with "auto" these are the light and dark variants.
    QString terminalScheme;
    QString darkTerminalScheme;
    QString terminalFontFamily;
    int terminalFontSize = 0;
    QString interfaceFontFamily; // empty: the system's
    int interfaceFontSize = 0;
    bool windowBorder = true;
    int cornerRadius = 6; // 0 (square), 2, 4, 6, 8 or 10 px; see RoundedCorners
    SeeThrough::Transparency transparency;

    QString fullName() const { return variant.isEmpty() ? name : name + QStringLiteral(", ") + variant; }
    bool isBuiltIn() const { return id.startsWith(QStringLiteral("builtin:")); }
    // Same appearance (name and id are not compared).
    bool sameAppearance(const Look &other) const;
};

constexpr int MaximumUserLooks = 20;
constexpr int MaximumVariants = 6; // of one theme: they stand beside its name

// One of 0, 2, 4, 6, 8, 10: the nearest even value within them.
inline int validCornerRadius(int radius)
{
    return qBound(0, radius, 10) & ~1;
}

// The looks that come with OpsRemote, for this platform.
// everySystem: also those of another one, which cannot be applied here.
QList<Look> builtInLooks(bool everySystem = false);
QList<Look> loadUserLooks();
// Looks of versions before 0.8.0 have no variant: each is a theme of its own,
// whose only variant has the name kind gives ("Light", "Dark", "Auto").
void nameOldLooks(QList<Look> &looks, const std::function<QString(const Look &)> &kind);
// Why a look of the user's cannot have these names, or an empty string. except:
// the id of the look being renamed.
QString lookNameProblem(const QList<Look> &own, const QString &theme, const QString &variant, const QString &except = QString());
// Names for a new look that fit beside the others, as near as possible to its own.
void fitLookName(const QList<Look> &own, Look &look);
void saveUserLooks(const QList<Look> &looks);
// One look in a file of its own, to share it ("opsremote_look:" in YAML).
bool exportLook(const Look &look, const QString &path);
std::optional<Look> importLook(const QString &path, QString *error = nullptr);
// What differs from one look to another ("style", "terminal font", …).
QStringList lookDifferences(const Look &from, const Look &to);

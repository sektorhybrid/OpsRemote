// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The names of the user's looks: a theme and one of its variants.

#include "looks.h"
#include "themes.h"

namespace {

bool same(const QString &one, const QString &other)
{
    return one.compare(other, Qt::CaseInsensitive) == 0;
}

}

QString lookNameProblem(const QList<Look> &own, const QString &theme, const QString &variant, const QString &except)
{
    for (const auto &each : themes(true))
        if (same(each.name, theme))
            return QStringLiteral("%1 is a theme of OpsRemote: choose another name.").arg(each.name);
    QString renamed; // the theme whose name changes
    for (const auto &look : own)
        if (look.id == except)
            renamed = look.name;
    int variants = 0;
    for (const auto &look : own) {
        if (look.id == except)
            continue;
        // Renamed: its other variants go along; another theme's name is taken.
        const bool along = !except.isEmpty() && same(look.name, renamed);
        if (!except.isEmpty() && !along && same(look.name, theme))
            return QStringLiteral("You have another theme %1.").arg(look.name);
        if (!along && !same(look.name, theme))
            continue;
        ++variants;
        if (same(look.variant, variant))
            return QStringLiteral("%1 has a variant %2 already.").arg(look.name, look.variant);
    }
    if (except.isEmpty() && variants >= MaximumVariants)
        return QStringLiteral("%1 has %2 variants, the most a theme can have.").arg(theme).arg(MaximumVariants);
    return {};
}

void fitLookName(const QList<Look> &own, Look &look)
{
    const QString theme = look.name, variant = look.variant;
    // Its own names, else another variant of the theme, else another theme.
    for (int number = 1; number <= MaximumVariants + 1; ++number) {
        look.variant = number == 1 ? variant : QStringLiteral("%1 %2").arg(variant).arg(number);
        if (lookNameProblem(own, look.name, look.variant).isEmpty())
            return;
    }
    look.variant = variant;
    for (int number = 1; number <= MaximumUserLooks + 1; ++number) {
        look.name = number == 1 ? QStringLiteral("My %1").arg(theme) : QStringLiteral("My %1 %2").arg(theme).arg(number);
        if (lookNameProblem(own, look.name, look.variant).isEmpty())
            return;
    }
}

void nameOldLooks(QList<Look> &looks, const std::function<QString(const Look &)> &kind)
{
    for (qsizetype at = 0; at < looks.size(); ++at) {
        auto &look = looks[at];
        if (!look.variant.isEmpty())
            continue;
        look.variant = kind(look);
        // Two of one name were two looks: they stay two themes.
        const QString name = look.name;
        const auto taken = [&] {
            for (qsizetype other = 0; other < looks.size(); ++other)
                if (other != at && (other < at || !looks[other].variant.isEmpty()) && same(looks[other].name, look.name))
                    return true;
            return false;
        };
        for (int number = 2; taken(); ++number)
            look.name = QStringLiteral("%1 %2").arg(name).arg(number);
    }
}

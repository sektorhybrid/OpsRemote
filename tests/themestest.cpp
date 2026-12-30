// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The themes' files (themes/*.yaml): every look of 0.7.1 is still there under
// the same id with the same parts, so that what users have saved keeps working
// (user, 2026-12-29), and the sizes are laid over the right themes.

#include "themes.h"

#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSet>

#include <cstdio>

static int failures = 0;

static void check(bool right, const QString &what)
{
    if (!right) {
        std::printf("FAIL %s\n", qPrintable(what));
        ++failures;
    }
}

int main(int argc, char *argv[])
{
    QHash<QString, Look> looks;
    QSet<QString> named;
    for (const auto &theme : themes(true)) {
        check(!theme.name.isEmpty() && !theme.flavors.isEmpty(), QStringLiteral("%1: no name or no flavor").arg(theme.id));
        check(QFile::exists(theme.icon), theme.id + QStringLiteral(": no icon"));
        QSet<QString> flavors;
        for (const auto &flavor : theme.flavors) {
            const auto id = flavor.look.id.section(QLatin1Char(':'), 1);
            check(!looks.contains(id), id + QStringLiteral(": twice"));
            check(!flavor.name.isEmpty() && !flavors.contains(flavor.name), id + QStringLiteral(": flavor without a name of its own"));
            check(!flavor.look.name.isEmpty() && !named.contains(flavor.look.name), id + QStringLiteral(": title missing or twice"));
            flavors.insert(flavor.name);
            named.insert(flavor.look.name);
            looks.insert(id, flavor.look);
        }
    }
    QFile old(QString::fromLocal8Bit(argc > 1 ? argv[1] : ""));
    check(old.open(QIODevice::ReadOnly), QStringLiteral("the list of 0.7.1 cannot be read"));
    int known = 0;
    for (const auto &line : QString::fromUtf8(old.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (line.startsWith(QLatin1Char('#')))
            continue;
        ++known;
        const auto part = line.split(QLatin1Char('\t'));
        const Look look = looks.value(part.at(0));
        const QStringList now{part.at(0), look.name, look.colorTheme, look.style, look.iconTheme, look.terminalScheme, look.darkTerminalScheme};
        check(now == part, part.at(0) + QStringLiteral(": was %1, is %2").arg(part.join(QStringLiteral(" | ")), now.join(QStringLiteral(" | "))));
        const bool classic = part.at(0) == QStringLiteral("classic"), windows = part.at(0) == QStringLiteral("windows11");
        check(look.windowBorder == !(classic || windows) && look.cornerRadius == (classic ? 0 : 6), part.at(0) + QStringLiteral(": window border or corners"));
    }
    check(known == 21, QStringLiteral("%1 of 21 old looks read").arg(known));

    const struct { const char *style; int gap, rows, edge, control; } sizes[] = {
        {"opsremote", 8, 4, 8, 24}, {"OpsRemote", 8, 4, 8, 24}, {"fusion", 8, 4, 8, 24}, {"Fusion", 8, 4, 8, 24},
        {"kvantum:WhiteSur-opaque", 8, 4, 8, 0}, {"kvantum:KvArcDark", 8, 4, 8, 0}, {"windows11", 8, 4, 8, 0},
        {"kvantum:SomebodysOwn", 8, 4, 8, 0}, {"macintosh", 8, 4, 8, 0}};
    for (const auto &size : sizes) {
        const auto values = themeValues(QLatin1String(size.style));
        check(values.gap == size.gap && values.rows == size.rows && values.edge == size.edge && values.control == size.control && values.pageRow == 26,
              QStringLiteral("%1: gap %2, rows %3, edge %4, control %5").arg(QLatin1String(size.style)).arg(values.gap).arg(values.rows).arg(values.edge).arg(values.control));
    }
    // The arrows of lists (no. 186): known for our themes, recognised for others.
    using ListArrow::Kind;
    for (const auto &theme : themes(true))
        for (const auto &flavor : theme.flavors) {
            const auto wanted = theme.id == QStringLiteral("mojave") || theme.id == QStringLiteral("arc") ? Kind::Pointed : theme.id == QStringLiteral("windows-11") ? Kind::Thin : Kind::Triangle;
            check(themeValues(flavor.look.style).listArrow == wanted, flavor.look.id + QStringLiteral(": another arrow"));
        }
    check(themeValues(QStringLiteral("kvantum:SomebodysOwn")).listArrow == Kind::AsTheme, QStringLiteral("an unknown theme's arrow is not looked at"));
    for (const auto kind : {Kind::Triangle, Kind::Pointed, Kind::Thin}) {
        check(ListArrow::fromKey(ListArrow::key(kind)) == kind, QStringLiteral("arrow key"));
        QImage image(96, 96, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(4);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        ListArrow::paint(&painter, QRectF(0, 0, 24, 24), kind, false, false, Qt::black);
        painter.end();
        check(ListArrow::recognised(image) == kind, QStringLiteral("the %1 arrow is not recognised").arg(ListArrow::key(kind)));
    }
    // Looks saved before variants: nothing is lost, nothing is merged.
    const auto own = [](const char *id, const char *name, const char *variant) {
        Look look;
        look.id = QStringLiteral("user:") + QLatin1String(id);
        look.name = QLatin1String(name);
        look.variant = QLatin1String(variant);
        return look;
    };
    QList<Look> mine{own("1", "Office", ""), own("2", "office", ""), own("3", "Work", "Day"), own("4", "Work", "")};
    nameOldLooks(mine, [](const Look &) { return QStringLiteral("Dark"); });
    QStringList names;
    for (const auto &look : mine)
        names << look.fullName();
    check(names == QStringList{QStringLiteral("Office, Dark"), QStringLiteral("office 2, Dark"), QStringLiteral("Work, Day"), QStringLiteral("Work 2, Dark")},
          QStringLiteral("old looks became ") + names.join(QStringLiteral(" | ")));
    const auto problem = [&](const char *theme, const char *variant, const char *except = "") {
        return !lookNameProblem(mine, QLatin1String(theme), QLatin1String(variant), QLatin1String(except)).isEmpty();
    };
    check(problem("nord", "Mine"), QStringLiteral("a name of OpsRemote's themes was taken"));
    check(problem("Work", "day") && !problem("Work", "Night") && !problem("New", "Day"), QStringLiteral("new names"));
    check(!problem("Work", "Day", "user:3") && !problem("Job", "Day", "user:3") && problem("Office", "Day", "user:3"), QStringLiteral("renaming"));
    for (const char *variant : {"2", "3", "4", "5", "6"})
        mine << own(variant, "Work", variant);
    check(problem("Work", "Seventh"), QStringLiteral("a seventh variant"));
    Look more = own("9", "Work", "Day"), copy = own("10", "Nord", "Dark"), second = own("11", "Office", "Dark");
    fitLookName(mine, more);
    fitLookName(mine, copy);
    fitLookName(mine, second);
    check(more.fullName() == QStringLiteral("My Work, Day") && copy.fullName() == QStringLiteral("My Nord, Dark") && second.fullName() == QStringLiteral("Office, Dark 2"),
          QStringLiteral("names that fit: %1 | %2 | %3").arg(more.fullName(), copy.fullName(), second.fullName()));
    std::printf("%s\n", failures ? "failed" : "themes: all 21 looks of 0.7.1 are there, sizes as agreed");
    return failures != 0;
}

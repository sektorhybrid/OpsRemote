// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QIcon>
#include <QList>
#include <QPair>
#include <QString>
#include <QStyle>

#include <functional>

// Icon themes bundled in data/icons (subsets of freedesktop icon themes, see
// third_party/icon-themes). An empty theme name selects Qt's built-in icons.
void initializeIconThemes();
// (folder name, display name) of each bundled theme, sorted by display name.
QList<QPair<QString, QString>> availableIconThemes();
void setIconTheme(const QString &themeName);
// For an icon that is kept somewhere (a label, a button): set now, and again
// whenever the look brings other icons (no. 238), as long as part exists.
void followIcons(QObject *part, const std::function<void()> &set);
// The style changed: the built-in icons come from it.
void renewIcons();

// OpsRemote's own icon.
QIcon programIcon();
// The current theme's icon, or the built-in fallback if the theme has none.
QIcon themedIcon(const QString &name, QStyle::StandardPixmap fallback);
// A shield, for what runs as administrator: the system's where it has one
// (Windows), otherwise ours.
QIcon administratorIcon();
// The icon at size, its drawing moved up or down to the middle: themes leave
// different space above a folder and above a computer, which makes rows of a
// list look uneven.
QPixmap centredPixmap(const QIcon &icon, const QSize &size, qreal ratio);
// The icon centred on a transparent tile of exactly this size, so lists show
// their text in one column even when themes draw some icons smaller.
QIcon fixedSizeIcon(const QIcon &icon, const QSize &size);
// Icon for a remote file based on its name (via the MIME database).
QIcon fileTypeIcon(const QString &fileName, bool isDirectory, bool isSymlink);

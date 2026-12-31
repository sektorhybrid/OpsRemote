// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "appdirs.h"
#include "icons.h"
#include "readable.h"

#include <QIconEngine>
#include <QPainter>
#include <QPointer>
#include <QPixmap>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QMimeDatabase>
#include <QSettings>
#include <QSvgRenderer>

#include <algorithm>

namespace {
QString iconThemeDirectory()
{
    return portableFilePath(QStringLiteral("data/icons"));
}

// The bundled theme in use; empty means Qt's built-in icons. Tracked here
// because QIcon::setThemeName("") falls back to the desktop's default theme
// name (for example "Adwaita" on GNOME), which may match a bundled theme.
QString currentTheme;

QIcon styleIcon(QStyle::StandardPixmap pixmap)
{
    return QApplication::style()->standardIcon(pixmap);
}

// A theme's icon whose greyed-out form is the same drawing, faint. Qt computes
// that form from the window's colour instead: a middle grey became lighter than
// the active icon on dark windows, and a dark one hardly changed on light ones.
class ThemeIconEngine final : public QIconEngine
{
public:
    explicit ThemeIconEngine(const QIcon &icon) : m_icon(icon) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        if (mode != QIcon::Disabled) {
            m_icon.paint(painter, rect, Qt::AlignCenter, mode, state);
            return;
        }
        painter->save();
        painter->setOpacity(painter->opacity() * 0.4);
        m_icon.paint(painter, rect, Qt::AlignCenter, QIcon::Normal, state);
        painter->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return drawn(size, 1, mode, state);
    }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
        return drawn((QSizeF(size) / scale).toSize(), scale, mode, state); // it came in device pixels
#else
        return drawn(size, scale, mode, state);
#endif
    }
    QSize actualSize(const QSize &size, QIcon::Mode, QIcon::State state) override
    {
        return m_icon.actualSize(size, QIcon::Normal, state);
    }
    QList<QSize> availableSizes(QIcon::Mode, QIcon::State state) override
    {
        return m_icon.availableSizes(QIcon::Normal, state);
    }
    QString iconName() override { return m_icon.name(); }
    bool isNull() override { return m_icon.isNull(); }
    QString key() const override { return QStringLiteral("OpsRemoteThemeIcon"); }
    QIconEngine *clone() const override { return new ThemeIconEngine(m_icon); }

private:
    QPixmap drawn(const QSize &size, qreal scale, QIcon::Mode mode, QIcon::State state) const
    {
        const QPixmap normal = m_icon.pixmap(size, scale, mode == QIcon::Disabled ? QIcon::Normal : mode, state);
        if (mode != QIcon::Disabled || normal.isNull())
            return normal;
        QPixmap faint(normal.size());
        faint.setDevicePixelRatio(normal.devicePixelRatio());
        faint.fill(Qt::transparent);
        QPainter painter(&faint);
        painter.setOpacity(0.4);
        painter.drawPixmap(QPointF(0, 0), normal);
        return faint;
    }

    QIcon m_icon;
};

QIcon fromTheme(const QString &name)
{
    return QIcon(new ThemeIconEngine(QIcon::fromTheme(name)));
}
}

void initializeIconThemes()
{
    // Only the bundled themes: a portable build must not depend on, or mix
    // in, whatever icon themes the host happens to have installed.
    QIcon::setThemeSearchPaths({iconThemeDirectory()});
    QIcon::setFallbackSearchPaths({});
    setIconTheme(QString());
}

QList<QPair<QString, QString>> availableIconThemes()
{
    QList<QPair<QString, QString>> themes;
    const auto folders = QDir(iconThemeDirectory()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const auto &folder : folders) {
        const auto index = QDir(iconThemeDirectory()).filePath(folder + QStringLiteral("/index.theme"));
        if (!QFile::exists(index))
            continue;
        QSettings theme(index, QSettings::IniFormat);
        themes.append({folder, theme.value(QStringLiteral("Icon Theme/Name"), folder).toString()});
    }
    std::sort(themes.begin(), themes.end(), [](const auto &left, const auto &right) {
        return left.second.compare(right.second, Qt::CaseInsensitive) < 0;
    });
    return themes;
}

void setIconTheme(const QString &themeName)
{
    currentTheme = themeName;
    // A name that matches no folder keeps Qt from picking a theme by itself.
    QIcon::setThemeName(themeName.isEmpty() ? QStringLiteral("opsremote-built-in")
                                            : themeName);
    renewIcons();
}

namespace {
QList<QPair<QPointer<QObject>, std::function<void()>>> iconFollowers;
}

void followIcons(QObject *part, const std::function<void()> &set)
{
    iconFollowers.removeIf([](const auto &follower) { return !follower.first; });
    iconFollowers.append({part, set});
    set();
}

void renewIcons()
{
    const auto followers = iconFollowers; // one may begin to follow meanwhile
    for (const auto &[part, set] : followers)
        if (part)
            set();
}

QIcon themedIcon(const QString &name, QStyle::StandardPixmap fallback)
{
    if (!currentTheme.isEmpty() && QIcon::hasThemeIcon(name))
        return fromTheme(name);
    return styleIcon(fallback);
}

QIcon administratorIcon()
{
    if (const QIcon shield = styleIcon(QStyle::SP_VistaShield); !shield.isNull())
        return shield;
    // The one of Preferences → Security, in the middle grey of the "Readable"
    // icon themes, which shows on light and dark windows.
    QFile file(QStringLiteral(":/icons/settings/security.svg"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray drawing = file.readAll().replace("currentColor", "#7f7f7f");
    QIcon icon;
    for (const int side : {16, 22, 24, 32, 48, 64}) {
        QPixmap drawn(side, side);
        drawn.fill(Qt::transparent);
        QPainter painter(&drawn);
        QSvgRenderer(drawing).render(&painter);
        painter.end();
        icon.addPixmap(drawn);
    }
    return QIcon(new ThemeIconEngine(icon));
}

QPixmap centredPixmap(const QIcon &icon, const QSize &size, qreal ratio)
{
    const auto canvas = [&] {
        QImage image(size * ratio, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        image.fill(Qt::transparent);
        return image;
    };
    QImage drawn = canvas();
    {
        QPainter painter(&drawn);
        icon.paint(&painter, QRect(QPoint(0, 0), size));
    }
    const auto hasInk = [&](int y) {
        const auto *line = reinterpret_cast<const QRgb *>(drawn.constScanLine(y));
        // Faint pixels are shadows and smoothing, not the drawing.
        return std::any_of(line, line + drawn.width(), [](QRgb pixel) { return qAlpha(pixel) > 90; });
    };
    int top = 0;
    int bottom = drawn.height() - 1;
    while (top < bottom && !hasInk(top))
        ++top;
    while (bottom > top && !hasInk(bottom))
        --bottom;
    const int below = drawn.height() - 1 - bottom;
    // Whole device pixels, so the drawing stays sharp.
    const int shift = (below - top) / 2;
    if (shift == 0 || top >= bottom)
        return QPixmap::fromImage(drawn);
    QImage moved = canvas();
    QPainter painter(&moved);
    painter.drawImage(QPointF(0, shift / ratio), drawn);
    painter.end();
    return QPixmap::fromImage(moved);
}

QIcon fileTypeIcon(const QString &fileName, bool isDirectory, bool isSymlink)
{
    if (isDirectory)
        return themedIcon(QStringLiteral("folder"),
                          isSymlink ? QStyle::SP_DirLinkIcon : QStyle::SP_DirIcon);
    const auto fallback = isSymlink ? QStyle::SP_FileLinkIcon : QStyle::SP_FileIcon;
    if (currentTheme.isEmpty())
        return styleIcon(fallback);

    // Most specific first: the type's own icon (text-x-python), its generic
    // icon (text-x-script), then a plain document.
    static const QMimeDatabase database;
    const auto type = database.mimeTypeForFile(fileName, QMimeDatabase::MatchExtension);
    for (const auto &name : {type.iconName(), type.genericIconName(),
                             QStringLiteral("text-x-generic"), QStringLiteral("unknown")}) {
        if (name.isEmpty() || !QIcon::hasThemeIcon(name))
            continue;
        const QIcon icon = fromTheme(name);
        // Asked once for each icon of a set.
        static QHash<QString, bool> drawn;
        const QString key = currentTheme + QLatin1Char('/') + name;
        if (!drawn.contains(key))
            drawn.insert(key, Readable::hasShape(icon.pixmap(QSize(16, 16), 1.0)));
        if (drawn.value(key))
            return icon;
    }
    return styleIcon(fallback);
}

QIcon fixedSizeIcon(const QIcon &icon, const QSize &size)
{
    QIcon fixed;
    for (const qreal scale : {1.0, 2.0}) {
        QPixmap tile(size * scale);
        tile.setDevicePixelRatio(scale);
        tile.fill(Qt::transparent);
        // Never scaled up (that blurs): a smaller icon sits in the middle.
        const QPixmap pixmap = icon.pixmap(size, scale);
        const QSizeF drawn = QSizeF(pixmap.size()) / pixmap.devicePixelRatio();
        QPainter painter(&tile);
        painter.drawPixmap(QPointF((size.width() - drawn.width()) / 2,
                                   (size.height() - drawn.height()) / 2),
                           pixmap);
        painter.end();
        fixed.addPixmap(tile);
    }
    return fixed;
}

QIcon programIcon()
{
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addFile(QStringLiteral(":/icons/opsremote-%1.png").arg(size), QSize(size, size));
    return icon;
}

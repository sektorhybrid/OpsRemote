// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "kvantumthemes.h"
#include "appdirs.h"
#include "picturecolours.h"
#include "readable.h"
#include "seethroughstyle.h"

#include <Kvantum.h>

#include <QDir>
#include <QApplication>
#include <QPainter>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QStyleOption>
#include <QTabWidget>

#include <algorithm>
#include <optional>
#include <QSaveFile>
#include <QSettings>

// Where the Kvantum sources look (see third_party/kvantum/opsremote-paths.h):
// <config home>/Kvantum/kvantum.kvconfig and user themes, <data>/Kvantum/.
QString opsremoteKvantumConfigHome()
{
    return portableFilePath(QStringLiteral("settings"));
}

// Of the theme being made: OpsRemote's own ones are inside the program and go
// before one of the same name in data, which is its maker's.
static bool ownTheme = false;

static QString makersFolder()
{
    return portableFilePath(QStringLiteral("data"));
}

static QString ownFolder()
{
    return QStringLiteral(":/own");
}

QString opsremoteKvantumDataDir()
{
    return ownTheme ? ownFolder() : makersFolder();
}

// Kvantum's fallback theme (:/Kvantum/default.*) is in a static library, so
// its resources must be registered by hand, from the global namespace.
static void initKvantumResources()
{
    Q_INIT_RESOURCE(defaulttheme);
}

namespace {

QStringList themesIn(const QString &folder)
{
    QStringList themes;
    const QDir dir(QDir(folder).filePath(QStringLiteral("Kvantum")));
    for (const auto &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (QFile::exists(dir.filePath(QStringLiteral("%1/%1.kvconfig").arg(name))))
            themes.append(name);
    }
    return themes;
}

// Some themes have slim scroll bars, which Kvantum lays over the content: over
// the ends of lines and the edges of what is selected (2026-12-27). Here they
// get a place of their own, inside the frame, as all other bars. For every
// window and theme at once, without a change in Kvantum itself.
class ThemeStyle : public Kvantum::Style
{
public:
    ThemeStyle() : Kvantum::Style(false) {}

    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        return metric == PM_ScrollView_ScrollBarSpacing ? 0 : Kvantum::Style::pixelMetric(metric, option, widget);
    }
    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const override
    {
        if (hint == SH_ScrollView_FrameOnlyAroundContents && Kvantum::Style::styleHint(SH_ScrollBar_Transient, option, widget, nullptr))
            return 0;
        return Kvantum::Style::styleHint(hint, option, widget, data);
    }

    // Texts that can be read (readable.h), in every theme at once.
    QPalette standardPalette() const override
    {
        QPalette palette = Kvantum::Style::standardPalette();
        const QColor base = palette.color(QPalette::Active, QPalette::Base);
        // In a window behind another one some themes write paler (Gnome).
        const QColor second = palette.color(QPalette::Inactive, QPalette::AlternateBase);
        const QList<QColor> behind{palette.color(QPalette::Inactive, QPalette::Window), palette.color(QPalette::Inactive, QPalette::Base), mixed(base, second, second.alphaF())};
        for (const auto role : {QPalette::WindowText, QPalette::Text}) {
            const QColor own = palette.color(QPalette::Inactive, role);
            if (std::any_of(behind.cbegin(), behind.cend(), [&](const QColor &ground) { return contrastOf(mixed(ground, own, own.alphaF()), ground) < Readable::Texts; }))
                palette.setColor(QPalette::Inactive, role, readableShade(own, behind, Readable::Texts * 1.02));
        }
        for (const auto group : {QPalette::Active, QPalette::Inactive}) {
            // See-through where it can be read: it fits fields of every colour.
            const QColor hint = palette.color(group, QPalette::PlaceholderText);
            const QColor chosen = palette.color(group, QPalette::Highlight);
            palette.setColor(group, QPalette::HighlightedText, Readable::onAccent(palette.color(group, QPalette::HighlightedText), mixed(base, chosen, chosen.alphaF())));
            // Here and not only in Readable::apply(): Kvantum puts this palette in
            // the place of one given to a kind of widget (its polish()).
            const QColor paler = palette.color(QPalette::Inactive, QPalette::Base);
            if (contrastOf(mixed(paler, hint, hint.alphaF()), paler) < Readable::Hints || contrastOf(mixed(base, hint, hint.alphaF()), base) < Readable::Hints)
                palette.setColor(group, QPalette::PlaceholderText, readableShade(hint, {base, paler}, Readable::Hints * 1.05));
        }
        return palette;
    }
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        Kvantum::Style::drawControl(element, option, painter, widget);
        // The arrows at the end of tabs that do not fit: WhiteSur leaves them out.
        if (const auto *arrow = element == CE_ToolButtonLabel && widget && qobject_cast<const QTabBar *>(widget->parentWidget()) ? qstyleoption_cast<const QStyleOptionToolButton *>(option) : nullptr;
            arrow && (arrow->arrowType == Qt::LeftArrow || arrow->arrowType == Qt::RightArrow) && !drawsTabArrows(*arrow, widget))
            Kvantum::Style::drawPrimitive(arrow->arrowType == Qt::LeftArrow ? PE_IndicatorArrowLeft : PE_IndicatorArrowRight, option, painter, nullptr);
    }

    // Labels and menu bars write through this.
    void drawItemText(QPainter *painter, const QRect &rect, int flags, const QPalette &pal, bool enabled, const QString &text, QPalette::ColorRole role) const override
    {
        if (role == QPalette::NoRole || text.isEmpty())
            return Kvantum::Style::drawItemText(painter, rect, flags, pal, enabled, text, role);
        QPalette readable(pal);
        const auto group = enabled ? pal.currentColorGroup() : QPalette::Disabled;
        const QColor own = pal.color(group, role);
        if (const QColor ground = Readable::groundUnder(painter, painter->boundingRect(rect, flags, text) & rect); ground.isValid())
            readable.setColor(group, role, Readable::onGround(own, ground, enabled ? leastOn(ground) : Readable::Faint));
        Kvantum::Style::drawItemText(painter, rect, flags, readable, enabled, text, role);
    }

protected:
    // Every other text, in every state (under the mouse, pressed, not available,
    // in a window behind another one): readable on what is painted behind it at
    // that moment, so no state or part can be forgotten (nos. 249, 252).
    QColor labelColour(QPainter *painter, const QRect &rect, const QColor &colour, int state) const override
    {
        constexpr int Greyed = 0, Pointer = 2, Pressed = 3, Chosen = 4;
        QColor ground = colour.isValid() ? Readable::groundUnder(painter, rect) : QColor();
        if (!ground.isValid())
            return colour;
        // On a shaded part: a menu's shortcut, paler than its line, a greyed button
        // switched on, a tab under the pointer.
        if ((colour.alpha() < 255 && isColoured(ground)) || state == Pointer || state == Pressed)
            ground = Readable::hardestUnder(painter, rect, colour);
        return Readable::onGround(colour, ground, state == Greyed ? Readable::Faint : state == Chosen ? Readable::OnAccent : leastOn(ground));
    }
    QPixmap labelIcon(QPainter *painter, const QRect &rect, const QPixmap &icon) const override
    {
        const QColor ground = Readable::groundUnder(painter, rect);
        return ground.isValid() ? Readable::iconOn(icon, ground, Readable::on(ground)) : icon;
    }
    // A chosen line of a list writes by the palette, not as the labels above.
    void labelSpecRead(const QString &name, Kvantum::label_spec &spec) const override
    {
        if (m_measuring || !qApp || name != QStringLiteral("ItemView"))
            return;
        if (!m_chosenLine)
            m_chosenLine = chosenLine(spec);
        // In a window in the background too, where the theme says nothing else.
        const auto take = [](QString &active, QString &inactive, const QString &readable) {
            if (inactive == active)
                inactive = readable;
            active = readable;
        };
        take(spec.pressColor, spec.pressInactiveColor, m_chosenLine->press);
        take(spec.toggleColor, spec.toggleInactiveColor, m_chosenLine->toggle);
    }

private:
    bool drawsTabArrows(const QStyleOptionToolButton &arrow, const QWidget *button) const
    {
        if (!m_drawsTabArrows) {
            QImage image(arrow.rect.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QImage empty = image;
            QPainter painter(&image);
            painter.translate(-arrow.rect.topLeft());
            Kvantum::Style::drawControl(CE_ToolButtonLabel, &arrow, &painter, button);
            painter.end();
            m_drawsTabArrows = image != empty;
        }
        return *m_drawsTabArrows;
    }

    static double leastOn(const QColor &ground) { return isColoured(ground) ? Readable::OnAccent : Readable::Texts; }

    struct Colours { QString press, toggle; };

    Colours chosenLine(const Kvantum::label_spec &spec) const
    {
        const QScopedValueRollback measuring(m_measuring, true);
        const QPalette palette = Kvantum::Style::standardPalette();
        QImage image(120, 32, QImage::Format_RGB32);
        image.fill(palette.color(QPalette::Active, QPalette::Base));
        QStyleOptionViewItem item;
        item.viewItemPosition = QStyleOptionViewItem::OnlyOne;
        item.palette = palette;
        item.rect = image.rect();
        item.state = QStyle::State_Enabled | QStyle::State_Active | QStyle::State_Selected;
        QPainter painter(&image);
        Kvantum::Style::drawPrimitive(PE_PanelItemViewItem, &item, &painter, nullptr);
        painter.end();
        const QColor ground = image.pixelColor(image.rect().center());
        const auto readable = [&](const QString &colour) {
            const QColor own = themeColour(colour), shown = own.isValid() ? Readable::onAccent(own, ground) : own;
            return shown == own ? colour : shown.name(); // with the alpha the theme gave it
        };
        return {readable(spec.pressColor), readable(spec.toggleColor)};
    }

    mutable std::optional<Colours> m_chosenLine;
    mutable std::optional<bool> m_drawsTabArrows;
    mutable bool m_measuring = false;
};

// The theme as OpsRemote uses it. At the end of a change of look, what began to
// fade on the way is seen in its last state at once (no. 240).
class LayeredThemeStyle final : public SeeThroughStyle<ThemeStyle>
{
public:
    void forget() const override
    {
        SeeThroughStyle::forget();
        endFades();
    }
};

}

QStringList KvantumThemes::available()
{
    QStringList themes = themesIn(ownFolder()) + themesIn(makersFolder()) + themesIn(opsremoteKvantumConfigHome());
    themes.removeDuplicates();
    themes.sort(Qt::CaseInsensitive);
    return themes;
}

QList<QColor> KvantumThemes::colours(const QString &styleKey)
{
    const QString theme = styleKey.mid(Prefix.size());
    // The user's copy first, as Kvantum itself prefers it.
    for (const auto &folder : {opsremoteKvantumConfigHome(), ownFolder(), makersFolder()}) {
        const QString file = QDir(folder).filePath(QStringLiteral("Kvantum/%1/%1.kvconfig").arg(theme));
        if (!QFile::exists(file))
            continue;
        QSettings config(file, QSettings::IniFormat);
        QList<QColor> result;
        for (const char *key : {"window.color", "base.color", "text.color", "highlight.color"}) {
            QString value = config.value(QStringLiteral("GeneralColors/") + QLatin1String(key)).toString().trimmed();
            // Kvantum writes #rrggbbaa; the preview shows the colour without its alpha.
            if (value.startsWith(QLatin1Char('#')) && value.size() == 9)
                value.chop(2);
            const QColor colour(value);
            if (!colour.isValid())
                return {};
            result.append(colour);
        }
        return result;
    }
    return {};
}

bool KvantumThemes::isKvantumKey(const QString &styleKey)
{
    return styleKey.startsWith(Prefix, Qt::CaseInsensitive);
}

QStyle *KvantumThemes::create(const QString &styleKey)
{
    const QString theme = styleKey.mid(Prefix.size());
    if (!available().contains(theme))
        return nullptr;
    initKvantumResources();
    ownTheme = themesIn(ownFolder()).contains(theme);
    // Kvantum reads its theme from kvantum.kvconfig when the style is made.
    const QString folder = QDir(opsremoteKvantumConfigHome()).filePath(QStringLiteral("Kvantum"));
    QDir().mkpath(folder);
    QSaveFile file(QDir(folder).filePath(QStringLiteral("kvantum.kvconfig")));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QStringLiteral("[General]\ntheme=%1\n").arg(theme).toUtf8());
        file.commit();
    }
    return new LayeredThemeStyle;
}

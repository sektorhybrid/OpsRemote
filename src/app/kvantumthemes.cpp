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
        for (const auto group : {QPalette::Active, QPalette::Inactive}) {
            // See-through where it can be read: it fits fields of every colour.
            const QColor hint = palette.color(group, QPalette::PlaceholderText);
            const QColor chosen = palette.color(group, QPalette::Highlight);
            palette.setColor(group, QPalette::HighlightedText, Readable::onAccent(palette.color(group, QPalette::HighlightedText), mixed(base, chosen, chosen.alphaF())));
            if (contrastOf(mixed(base, hint, hint.alphaF()), base) < Readable::Hints)
                palette.setColor(group, QPalette::PlaceholderText, readableShade(hint, {base}, Readable::Hints));
        }
        return palette;
    }
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        const auto *button = element == CE_PushButtonLabel ? qstyleoption_cast<const QStyleOptionButton *>(option) : nullptr;
        const auto *push = button && button->state.testFlag(State_Enabled) ? qobject_cast<const QPushButton *>(widget) : nullptr;
        const QScopedValueRollback defaultButton(m_defaultButton, push && push->isDefault() ? push : nullptr);
        // Tabs over pages are drawn in another way than tabs alone.
        const auto *pages = element == CE_TabBarTabLabel && widget ? qobject_cast<const QTabWidget *>(widget->parentWidget()) : nullptr;
        const QScopedValueRollback tabBar(m_tabBar, pages && !pages->documentMode() ? widget : nullptr);
        Kvantum::Style::drawControl(element, option, painter, widget);
        // The arrows at the end of tabs that do not fit: WhiteSur leaves them out.
        if (const auto *arrow = element == CE_ToolButtonLabel && widget && qobject_cast<const QTabBar *>(widget->parentWidget()) ? qstyleoption_cast<const QStyleOptionToolButton *>(option) : nullptr;
            arrow && (arrow->arrowType == Qt::LeftArrow || arrow->arrowType == Qt::RightArrow) && !drawsTabArrows(*arrow, widget))
            Kvantum::Style::drawPrimitive(arrow->arrowType == Qt::LeftArrow ? PE_IndicatorArrowLeft : PE_IndicatorArrowRight, option, painter, nullptr);
    }

protected:
    void labelSpecRead(const QString &name, Kvantum::label_spec &spec) const override
    {
        if (m_measuring || !qApp)
            return;
        const QString key = name + (m_defaultButton ? QStringLiteral("/default") : m_tabBar ? QStringLiteral("/pages") : QString());
        auto known = m_colours.constFind(key);
        if (known == m_colours.cend())
            known = m_colours.insert(key, readableColours(name, spec));
        // In a window in the background too, where the theme says nothing else.
        const auto take = [](QString &active, QString &inactive, const QString &readable) {
            if (inactive == active)
                inactive = readable;
            active = readable;
        };
        take(spec.normalColor, spec.normalInactiveColor, known->normal);
        take(spec.focusColor, spec.focusInactiveColor, known->focus);
        take(spec.pressColor, spec.pressInactiveColor, known->press);
        take(spec.toggleColor, spec.toggleInactiveColor, known->toggle);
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

    struct Colours { QString normal, focus, press, toggle; };

    // What the theme draws behind a text, in the middle of it.
    template<typename Option>
    QColor ground(Option option, QStyle::State state, bool primitive, int element, const QWidget *widget = nullptr, const QColor &under = {}) const
    {
        const QScopedValueRollback measuring(m_measuring, true);
        const QPalette palette = Kvantum::Style::standardPalette();
        QImage image(120, 32, QImage::Format_RGB32);
        image.fill(under.isValid() ? under : palette.color(QPalette::Active, primitive && element == PE_PanelItemViewItem ? QPalette::Base : QPalette::Window));
        option.palette = palette;
        option.rect = image.rect();
        option.state = QStyle::State_Enabled | QStyle::State_Active | state;
        QPainter painter(&image);
        if constexpr (std::is_same_v<Option, QStyleOptionTab>) {
            // Some themes lay one bar under all the tabs.
            QStyleOptionTabBarBase bar;
            bar.shape = option.shape;
            bar.rect = bar.tabBarRect = bar.selectedTabRect = option.rect;
            bar.state = QStyle::State_Enabled | QStyle::State_Active;
            Kvantum::Style::drawPrimitive(PE_FrameTabBarBase, &bar, &painter, widget);
        }
        if (primitive)
            Kvantum::Style::drawPrimitive(PrimitiveElement(element), &option, &painter, nullptr);
        else
            Kvantum::Style::drawControl(ControlElement(element), &option, &painter, widget);
        painter.end();
        return image.pixelColor(image.rect().center());
    }

    QString readableText(const QString &colour, const QList<QColor> &grounds, bool accent) const
    {
        const QColor own = themeColour(colour);
        if (!own.isValid())
            return colour;
        // Unchanged where it can be read, with the alpha the theme gave it.
        const double least = accent ? Readable::OnAccent : Readable::Texts;
        if (std::all_of(grounds.cbegin(), grounds.cend(), [&](const QColor &ground) { return contrastOf(mixed(ground, own, own.alphaF()), ground) >= least; }))
            return colour;
        return (accent ? Readable::onAccent(own, grounds.first()) : readableShade(own, grounds, least)).name();
    }

    Colours readableColours(const QString &name, const Kvantum::label_spec &spec) const
    {
        Colours colours{spec.normalColor, spec.focusColor, spec.pressColor, spec.toggleColor};
        if (name == QStringLiteral("Tab")) {
            QStyleOptionTab tab;
            tab.shape = QTabBar::RoundedNorth;
            tab.position = QStyleOptionTab::Middle;
            // On a window, in a group and on a panel in the second colour.
            const QPalette palette = Kvantum::Style::standardPalette();
            QList<QColor> grounds;
            for (const QColor &under : {palette.color(QPalette::Window), palette.color(QPalette::AlternateBase), ground(QStyleOptionFrame(), State_None, true, PE_FrameGroupBox)})
                grounds.append(ground(tab, State_None, false, CE_TabBarTabShape, m_tabBar, under));
            colours.normal = readableText(colours.normal, grounds, false);
            colours.toggle = readableText(colours.toggle, {ground(tab, State_Selected, false, CE_TabBarTabShape, m_tabBar)}, true);
        } else if (name == QStringLiteral("ItemView")) {
            QStyleOptionViewItem item;
            item.viewItemPosition = QStyleOptionViewItem::OnlyOne;
            const QColor selected = ground(item, State_Selected, true, PE_PanelItemViewItem);
            colours.press = readableText(colours.press, {selected}, true);
            colours.toggle = readableText(colours.toggle, {selected}, true);
        } else if (name == QStringLiteral("HeaderSection")) {
            QStyleOptionHeader header;
            header.position = QStyleOptionHeader::Middle;
            colours.normal = readableText(colours.normal, {ground(header, State_None, false, CE_HeaderSection)}, false);
        } else if (name == QStringLiteral("PanelButtonCommand")) {
            QStyleOptionButton button;
            colours.toggle = readableText(colours.toggle, {ground(button, State_On, false, CE_PushButtonBevel)}, true);
            if (m_defaultButton) {
                button.features = QStyleOptionButton::DefaultButton;
                const QColor behind = ground(button, State_None, false, CE_PushButtonBevel, m_defaultButton);
                colours.normal = readableText(colours.normal, {behind}, true);
                colours.focus = readableText(colours.focus, {behind}, true);
            }
        }
        return colours;
    }

    mutable QHash<QString, Colours> m_colours;
    mutable std::optional<bool> m_drawsTabArrows;
    mutable const QPushButton *m_defaultButton = nullptr;
    mutable const QWidget *m_tabBar = nullptr;
    mutable bool m_measuring = false;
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
    return new SeeThroughStyle<ThemeStyle>;
}

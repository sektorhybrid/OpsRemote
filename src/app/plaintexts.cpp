// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "plaintexts.h"
#include "longwords.h"
#include "picturecolours.h"

#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QPalette>
#include <QTextDocument>
#include <QToolTip>

namespace PlainTexts {

namespace {

constexpr char FormattedTipsProperty[] = "opsremoteFormattedTips";
// The tooltip about to be shown is one of our own formatted ones.
bool formattedTip = false;

// Qt's window for tooltips: a label, private to Qt, kept while one is shown.
bool isTip(const QObject *object)
{
    return object->inherits("QTipLabel");
}

void tellTip(QLabel *tip)
{
    tip->setTextFormat(formattedTip ? Qt::RichText : Qt::PlainText);
}

void expectTip(bool formatted)
{
    PlainTexts::colourTips();
    formattedTip = formatted;
    // One still on screen takes the next text as it is; a new one is told
    // when it is made (Polish, below: before it has its text).
    const auto windows = QApplication::topLevelWidgets();
    for (auto *window : windows) {
        if (isTip(window))
            tellTip(static_cast<QLabel *>(window));
    }
}

class Watcher final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip && object->isWidgetType()) {
            expectTip(object->property(FormattedTipsProperty).toBool());
        } else if (event->type() == QEvent::Polish) {
            LongWords::watch(object);
            // Before a label is measured or drawn for the first time, which is
            // when a formatted text opens its files.
            auto *label = qobject_cast<QLabel *>(object);
            if (!label)
                return false;
            if (isTip(label)) {
                tellTip(label);
            } else if (label->textFormat() == Qt::AutoText) {
                if (Qt::mightBeRichText(label->text()) && qEnvironmentVariableIntValue("OPSREMOTE_TEST_PLAIN_TEXTS") > 0)
                    qInfo("Plain texts: shown as it is: %s", qUtf8Printable(label->text()));
                label->setTextFormat(Qt::PlainText);
            }
        }
        return false;
    }
};

} // namespace

void install()
{
    static auto *watcher = new Watcher(qApp);
    qApp->installEventFilter(watcher);
}

// Some desktops (GNOME) give tooltips colours of their own, also again when
// they turn light or dark: black text on the dark background of a look
// (2026-12-27).
void colourTips()
{
    const QPalette look = QApplication::palette();
    QPalette tips = QToolTip::palette();
    // Black on dark grey in macOS's own dark style (no. 148): then those of a
    // text field, which can be read in every look.
    // Its ground is see-through, white by name and grey on the screen.
    const QColor ground = look.color(QPalette::Inactive, QPalette::ToolTipBase);
    const bool readable = ground.alpha() == 255 && contrastOf(ground, look.color(QPalette::Inactive, QPalette::ToolTipText)) >= 4.5;
    bool same = true;
    for (const auto &[role, field] : {std::pair{QPalette::ToolTipBase, QPalette::Base}, {QPalette::ToolTipText, QPalette::Text}}) {
        QColor colour = look.color(QPalette::Inactive, readable ? role : field);
        colour.setAlpha(255);
        same = same && tips.isBrushSet(QPalette::Inactive, role) && tips.color(QPalette::Inactive, role) == colour;
        // Set one by one: a tooltip takes only what was set for it.
        tips.setColor(role, colour);
    }
    if (!same)
        QToolTip::setPalette(tips);
}

void allowFormattedTips(QWidget *widget)
{
    widget->setProperty(FormattedTipsProperty, true);
}

void showFormattedTip(const QPoint &globalPosition, const QString &html, QWidget *widget, int milliseconds)
{
    expectTip(true);
    QToolTip::showText(globalPosition, html, widget, {}, milliseconds);
}

}

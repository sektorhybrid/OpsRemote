// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// An option that cannot be used here: disabled, with a warning icon beside it
// that says why, and nothing below it moves (user, 2026-12-29).

#include "availabilitynote.h"
#include "infoicon.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>

#include <cstdio>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    int failures = 0;
    const auto check = [&](bool right, const char *what) {
        if (!right) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    QWidget window;
    auto *form = new QFormLayout(&window);
    auto *option = new QCheckBox(QStringLiteral("Log on with Kerberos (GSSAPI)"));
    auto *next = new QCheckBox(QStringLiteral("Next"));
    form->addRow(QString(), option);
    form->addRow(QString(), next);
    bool missing = true;
    auto *note = AvailabilityNote::beside(option, [&] { return missing ? QStringLiteral("No <b>library</b> here.") : QString(); },
                                          [&](bool available) { option->setEnabled(available); });
    window.resize(400, 100);
    window.show();
    app.processEvents();
    auto *icon = window.findChild<InfoIcon *>();
    if (!icon) {
        std::printf("FAIL no icon\n");
        return 1;
    }
    const int below = next->y();
    check(icon->isVisible() && !option->isEnabled(), "icon shown, option disabled");
    check(icon->x() >= option->x() + option->sizeHint().width(), "after the option's text");
    check(qAbs(icon->geometry().center().y() - option->geometry().center().y()) <= 1, "on the option's line");
    check(icon->isEnabled() && icon->focusPolicy() == Qt::TabFocus, "reached by mouse and keyboard");
    check(icon->toolTip().contains(QStringLiteral("&lt;b&gt;library")) && icon->accessibleDescription().contains(QStringLiteral("library")), "the reason, as plain text");
    missing = false;
    icon->click();
    app.processEvents();
    check(!icon->isVisible() && option->isEnabled(), "a click checks again: usable, no icon");
    check(next->y() == below, "nothing below moved when it went");
    missing = true;
    note->check();
    app.processEvents();
    check(icon->isVisible() && !option->isEnabled() && next->y() == below, "and nothing moved when it came back");
    // A field with a label: the icon at the label's end, the field stays.
    auto *field = new QComboBox;
    field->addItems({QStringLiteral("One"), QStringLiteral("Two")});
    form->addRow(QStringLiteral("Program:"), field);
    bool fieldMissing = false;
    auto *fieldNote = AvailabilityNote::beside(field, [&] { return fieldMissing ? QStringLiteral("Missing.") : QString(); }, {});
    app.processEvents();
    const QRect before = field->geometry();
    fieldMissing = true;
    fieldNote->check();
    app.processEvents();
    InfoIcon *beside = nullptr;
    for (auto *each : window.findChildren<InfoIcon *>())
        if (each != icon && each->isVisible())
            beside = each;
    auto *label = form->labelForField(field);
    check(beside && label && beside->geometry().right() <= label->geometry().right() && beside->x() >= label->x() + label->fontMetrics().horizontalAdvance(QStringLiteral("Program:")),
          "between the label's text and the field");
    check(field->geometry() == before, "the field did not move");
#ifndef Q_OS_WIN
    // For another system: greyed out, its value kept, nothing to check again.
    auto *elsewhere = new QComboBox;
    elsewhere->addItems({QStringLiteral("SSH"), QStringLiteral("WSL")});
    elsewhere->setCurrentIndex(1);
    form->addRow(QStringLiteral("Type:"), elsewhere);
    markOtherSystem(elsewhere, 1, Platform::Feature::WslSessions);
    AvailabilityNote::otherSystem(elsewhere, Platform::Feature::WslSessions);
    app.processEvents();
    check(!elsewhere->isEnabled() && elsewhere->currentText() == QStringLiteral("WSL"), "disabled with its value");
    check(!(elsewhere->model()->flags(elsewhere->model()->index(1, 0)) & Qt::ItemIsEnabled), "its entry cannot be chosen");
    bool said = false;
    for (auto *each : window.findChildren<InfoIcon *>())
        said = said || (each->isVisible() && each->toolTip().contains(QStringLiteral("Only on Windows.")) && !each->toolTip().contains(QStringLiteral("check again")));
    check(said, "says which system has it");
#endif
    option->hide();
    app.processEvents();
    check(!icon->isVisible(), "hidden with its option");
    std::printf("%s\n", failures ? "failed" : "availability: an icon beside the option, nothing moves");
    return failures;
}

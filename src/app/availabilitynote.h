// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "capabilities.h"

#include <QObject>

#include <functional>

class InfoIcon;
class QComboBox;
class QWidget;

// For an option that needs something outside OpsRemote (a service, a program,
// a library): while that is missing, a warning icon beside the option, with the
// reason when hovered or focused; a click checks again. Nothing below it moves
// (user, 2026-12-29). apply(available) enables or disables the option itself.
class AvailabilityNote final : public QObject
{
    Q_OBJECT

public:
    // Where problem runs. Background: on a worker thread, so a slow check
    // (a connection attempt, a long PATH) never holds up the window; the
    // option keeps its state until the answer comes, and problem must not
    // touch widgets. Here: at once, on the window's thread (a check that
    // reads fields of the window).
    enum class Run { Background, Here };

    static AvailabilityNote *beside(QWidget *option, std::function<QString()> problem,
                                    std::function<void(bool)> apply, Run run = Run::Here);

    // For an option of another operating system: disabled, its value kept as it
    // is, with the sign for that and no check to repeat. Nothing where the
    // feature exists.
    static void otherSystem(QWidget *option, Platform::Feature feature);

    // Runs the check again (in the background: the answer comes later).
    void check();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    AvailabilityNote(QWidget *option, std::function<QString()> problem, std::function<void(bool)> apply, Run run, bool repeatable);
    void placeIcon();
    // The label of the form row the option is in, and the row's left edge.
    QWidget *formLabel(QRect *field) const;
    void reserve(QWidget *label) const;
    void show(const QString &reason);

    std::function<QString()> m_problem;
    std::function<void(bool)> m_apply;
    Run m_run;
    int m_generation = 0; // a later check's answer replaces an earlier one's
    QWidget *m_option = nullptr;
    InfoIcon *m_icon = nullptr;
    bool m_repeatable = true; // missing here and now, not on this system
    bool m_asked = false; // by a click: say what came out
};

// The same for one entry of a drop-down: greyed out, with the sign and the
// reason as its hint. Nothing where the feature exists.
void markOtherSystem(QComboBox *box, int entry, Platform::Feature feature);

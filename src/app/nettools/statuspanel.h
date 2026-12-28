// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "toolpage.h"

#include <QFrame>

class QLabel;
class QPushButton;

// The bottom of a tool's page: what OpsRemote itself says and asks about it.
// A plain status bar on the theme's own grey, with the system's sign for a
// warning, a problem or a question, and up to two buttons. Always the same
// height: one line, or two in the same room; longer texts are in the tooltip.
class StatusPanel final : public QFrame
{
    Q_OBJECT

public:
    explicit StatusPanel(QWidget *parent);

    // command: shown after the detail.
    void show(ToolPage::Mood mood, const QString &headline, const QString &detail, const QString &command, const QList<ToolPage::Action> &actions);
    // Headline, detail and buttons as shown, for tests.
    QString text() const;

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void arrange();
    void fit();

    ToolPage::Mood m_mood = ToolPage::Mood::Ready;
    QString m_headline, m_detail;
    QLabel *m_sign, *m_text;
    QList<QPushButton *> m_buttons;
    QList<ToolPage::Action> m_actions;
};

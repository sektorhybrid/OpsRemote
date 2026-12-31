// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "statuspanel.h"
#include "../seethrough.h"
#include "lookchange.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>

using Mood = ToolPage::Mood;

StatusPanel::StatusPanel(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("statusPanel"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 4, 6, 4);
    m_sign = new QLabel(this);
    m_sign->hide();
    layout->addWidget(m_sign);
    m_text = new QLabel(this);
    m_text->setObjectName(QStringLiteral("statusText"));
    m_text->setTextFormat(Qt::PlainText);
    m_text->setWordWrap(true);
    m_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(m_text, 1);
    for (int i = 0; i < 2; ++i) {
        auto *button = new QPushButton(this);
        button->setObjectName(QStringLiteral("statusAction%1").arg(i + 1));
        button->hide();
        layout->addWidget(button);
        m_buttons << button;
        connect(button, &QPushButton::clicked, this, [this, i] {
            // A copy: what it does may change the buttons.
            if (const auto action = m_actions.value(i); action.run)
                action.run();
        });
    }
    // The grey area of the SSH Tunnels window. After the labels: it is a style change.
    SeeThrough::card(this, {.ground = QPalette::AlternateBase});
    arrange();
}

void StatusPanel::show(Mood mood, const QString &headline, const QString &detail, const QString &command, const QList<ToolPage::Action> &actions)
{
    m_headline = headline.endsWith(QLatin1Char('.')) ? headline.chopped(1) : headline;
    m_detail = command.isEmpty() ? detail : detail + QLatin1Char(' ') + command;
    m_text->setToolTip((m_detail.isEmpty() ? m_headline : m_headline + QLatin1Char('\n') + m_detail)
                           .toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    m_actions = actions;
    for (int i = 0; i < m_buttons.size(); ++i) {
        m_buttons[i]->setVisible(i < actions.size());
        m_buttons[i]->setText(actions.value(i).text);
    }
    m_mood = mood;
    arrange();
}

QString StatusPanel::text() const
{
    QStringList buttons;
    for (const auto &action : m_actions)
        buttons << QStringLiteral("[%1]").arg(action.text);
    return QStringList{m_headline, m_detail, buttons.join(QLatin1Char(' '))}.join(QStringLiteral(" | "));
}

// The sign and the height, for the present style and font. size: followed.
void StatusPanel::arrange()
{
    const bool sign = m_mood == Mood::Doubtful || m_mood == Mood::Question || m_mood == Mood::Bad;
    if (sign) {
        const auto which = m_mood == Mood::Bad ? QStyle::SP_MessageBoxCritical
            : m_mood == Mood::Question ? QStyle::SP_MessageBoxQuestion : QStyle::SP_MessageBoxWarning;
        const int size = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
        m_sign->setPixmap(style()->standardIcon(which, nullptr, this).pixmap(QSize(size, size), devicePixelRatioF()));
    }
    m_sign->setVisible(sign);
    setFixedHeight(qMax(m_buttons.first()->sizeHint().height(), fontMetrics().lineSpacing() * 2 + 4) + 8);
    layout()->activate();
    fit();
}

// As much as two lines hold.
void StatusPanel::fit()
{
    const QString all = m_detail.isEmpty() ? m_headline : m_headline + QStringLiteral(". ") + m_detail;
    const auto metrics = m_text->fontMetrics();
    const auto fits = [&](const QString &text) {
        // Under three lines: a style's rounding may add a pixel to two.
        return metrics.boundingRect(QRect(0, 0, m_text->width(), 10000), Qt::TextWordWrap, text).height() < metrics.lineSpacing() * 5 / 2;
    };
    if (fits(all)) {
        m_text->setText(all);
        return;
    }
    qsizetype low = 0, high = all.size();
    while (low + 1 < high) {
        const auto middle = (low + high) / 2;
        (fits(all.left(middle) + QChar(0x2026)) ? low : high) = middle;
    }
    m_text->setText(all.left(low).trimmed() + QChar(0x2026));
}

void StatusPanel::changeEvent(QEvent *event)
{
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange)
        // Once its buttons have the new style too (no. 230).
        LookChange::whenSettled(this, this, [this] { arrange(); });
}

void StatusPanel::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    fit();
}

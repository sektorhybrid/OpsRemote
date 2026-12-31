// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "statusline.h"

#include "lookchange.h"

#include "readable.h"

StatusLine::StatusLine(QWidget *parent) : QLabel(parent)
{
    LookChange::follow(this, "height", [this] { setFixedHeight(fontMetrics().height() + 2); });
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    setTextInteractionFlags(Qt::TextSelectableByMouse);
}

void StatusLine::setStatus(const QString &text, bool problem)
{
    m_full = text.simplified();
    // The same warning colour as AvailabilityNote.
    Readable::setWarning(this, problem);
    setForegroundRole(problem ? QPalette::WindowText : QPalette::PlaceholderText);
    setToolTip(m_full.size() > 0 ? text : QString());
    elide();
}

void StatusLine::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    elide();
}

void StatusLine::elide()
{
    setText(fontMetrics().elidedText(m_full, Qt::ElideRight, qMax(0, width() - 2)));
}

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>

// What a command wrote, up to a limit: of more than that the start and the
// end, half each, so that the last line shown is the last one (no. 188).
class KeptOutput
{
public:
    explicit KeptOutput(qsizetype limit = 0) : m_half(limit / 2) {}
    void append(const char *data, qsizetype size);
    // Nothing more comes: what is left out begins and ends with a line.
    void finish();

    bool isWhole() const { return m_bytesLeftOut == 0; }
    qint64 linesLeftOut() const { return m_linesLeftOut; }
    // Up to where something was left out.
    QByteArray start() const { return isWhole() ? m_start + m_end : m_start; }
    // All that is kept, with a line that says what was left out.
    QByteArray text() const;

private:
    void leaveOut(const QByteArray &part);

    qsizetype m_half;
    QByteArray m_start, m_end;
    qint64 m_bytesLeftOut = 0, m_linesLeftOut = 0;
};
Q_DECLARE_METATYPE(KeptOutput)

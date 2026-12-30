// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "keptoutput.h"

#include <QLocale>

void KeptOutput::append(const char *data, qsizetype size)
{
    const qsizetype first = qMin(size, m_half - m_start.size());
    m_start.append(data, first);
    m_end.append(data + first, size - first);
    // Not at every piece: each time all of the end is moved.
    if (m_end.size() > 2 * m_half) {
        const qsizetype more = m_end.size() - m_half;
        leaveOut(m_end.first(more));
        m_end.remove(0, more);
    }
}

void KeptOutput::finish()
{
    if (const qsizetype more = m_end.size() - m_half; more > 0) {
        leaveOut(m_end.first(more));
        m_end.remove(0, more);
    }
    if (isWhole())
        return;
    if (const qsizetype line = m_start.lastIndexOf('\n') + 1; line > 0) {
        leaveOut(m_start.sliced(line));
        m_start.truncate(line);
    }
    if (const qsizetype line = m_end.indexOf('\n') + 1; line > 0 && line < m_end.size()) {
        leaveOut(m_end.first(line));
        m_end.remove(0, line);
    }
    // One endless line: no letter is cut in two.
    const auto middle = [](char byte) { return (uchar(byte) & 0xc0) == 0x80; };
    while (!m_end.isEmpty() && middle(m_end.front()))
        m_end.remove(0, 1);
    if (!m_start.isEmpty() && uchar(m_start.back()) >= 0x80) {
        qsizetype letter = m_start.size() - 1;
        while (letter > 0 && middle(m_start.at(letter)))
            --letter;
        const uchar lead = uchar(m_start.at(letter));
        const int wanted = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
        if (m_start.size() - letter < wanted)
            m_start.truncate(letter);
    }
}

void KeptOutput::leaveOut(const QByteArray &part)
{
    m_bytesLeftOut += part.size();
    m_linesLeftOut += part.count('\n');
}

QByteArray KeptOutput::text() const
{
    if (isWhole())
        return m_start + m_end;
    const QLocale locale(QLocale::English);
    const QString size = locale.formattedDataSize(m_bytesLeftOut, 1, QLocale::DataSizeTraditionalFormat);
    const QString what = m_linesLeftOut > 1 ? QStringLiteral("%1 lines (%2)").arg(locale.toString(m_linesLeftOut), size) : size;
    QByteArray text = m_start;
    if (!text.isEmpty() && !text.endsWith('\n'))
        text += '\n';
    return text + QStringLiteral("[%1 left out here: see Preferences → Run on Hosts.]\n").arg(what).toUtf8() + m_end;
}

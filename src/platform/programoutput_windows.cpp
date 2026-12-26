// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "programoutput.h"

#include <windows.h>

QString programOutput(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.isValidUtf8())
        return QString::fromUtf8(bytes);
    UINT page = CP_OEMCP;
    // CP_OEMCP follows the program's own code page, UTF-8 here: ask for the system's.
    wchar_t number[8] = {};
    if (GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTCODEPAGE, number, 8) > 0 && _wtoi(number) > 0)
        page = UINT(_wtoi(number));
    const int needed = MultiByteToWideChar(page, 0, bytes.constData(), int(bytes.size()), nullptr, 0);
    if (needed <= 0)
        return QString::fromLatin1(bytes);
    QString text(needed, Qt::Uninitialized);
    MultiByteToWideChar(page, 0, bytes.constData(), int(bytes.size()), reinterpret_cast<wchar_t *>(text.data()), needed);
    return text;
}

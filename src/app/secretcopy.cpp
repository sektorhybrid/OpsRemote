// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "secretcopy.h"

#include "nettools/toolpreferences.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QTimer>

QString SecretCopy::copy(const QString &text)
{
    auto *data = new QMimeData;
    data->setText(text);
    data->setData(QStringLiteral("x-kde-passwordManagerHint"), "secret");
#ifdef Q_OS_WIN
    data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\""), QByteArray(4, '\0'));
#elif defined(Q_OS_MACOS)
    data->setData(QStringLiteral("application/x-nspasteboard-concealed-type"), QByteArray());
#endif
    auto *clipboard = QGuiApplication::clipboard();
    clipboard->setMimeData(data);
    static QTimer *timer = nullptr;
    static QString last;
    last = text;
    if (!timer) {
        timer = new QTimer(qApp);
        timer->setSingleShot(true);
        const auto clear = [clipboard] {
            // Not what another program or a later copy put there.
            if (!last.isEmpty() && clipboard->text() == last)
                clipboard->clear();
            last.fill(QChar(0));
            last.clear();
        };
        QObject::connect(timer, &QTimer::timeout, timer, clear);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, timer, clear);
    }
    const int seconds = ToolPreferences::load().clipboardSeconds;
    timer->stop();
    if (seconds > 0)
        timer->start(seconds * 1000);
    else
        last.clear();
    return seconds > 0 ? QStringLiteral("Copied. It leaves the clipboard in %1 s.").arg(seconds) : QStringLiteral("Copied.");
}

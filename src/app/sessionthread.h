// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

// The sessions waiting below for their thread (GUI thread only).
struct RetiredSession
{
    QPointer<QObject> session;
    std::thread *thread;
    const std::atomic<bool> *finished;
};

inline QList<RetiredSession> &retiredSessions()
{
    static QList<RetiredSession> sessions;
    return sessions;
}

// For a session whose library runs on a thread of its own (FreeRDP,
// libvncclient), told to stop: nobody listens to it any more, and it
// deletes itself once that thread has returned (a library may take a moment
// to come back from a connection attempt) instead of making the GUI wait.
inline void deleteWhenThreadEnds(QObject *session, std::thread &thread, const std::atomic<bool> &finished)
{
    QObject::disconnect(session, nullptr, nullptr, nullptr);
    session->setParent(nullptr);
    retiredSessions().removeIf([](const RetiredSession &one) { return !one.session; });
    retiredSessions().append({session, &thread, &finished});
    auto *poll = new QTimer(session);
    QObject::connect(poll, &QTimer::timeout, session, [session, &thread, &finished] {
        if (!finished)
            return;
        if (thread.joinable())
            thread.join();
        session->deleteLater();
    });
    poll->start(100);
}

// When the program ends, after its event loop (nothing polls any more):
// waits at most this long for those sessions and deletes them; false if a
// thread has still not returned.
inline bool endRetiredSessions(int timeoutMs)
{
    const QDeadlineTimer deadline(timeoutMs);
    bool allEnded = true;
    for (const auto &one : std::as_const(retiredSessions())) {
        while (one.session && !*one.finished && !deadline.hasExpired()) {
            // The thread may be waiting for an answer from the GUI thread.
            QCoreApplication::sendPostedEvents(one.session);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!one.session)
            continue;
        if (!*one.finished) {
            allEnded = false;
            continue;
        }
        if (one.thread->joinable())
            one.thread->join();
        delete one.session;
    }
    return allEnded;
}

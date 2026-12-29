// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QPair>
#include <QSslCertificate>
#include <QString>
#include <QStringList>

struct HttpResponse
{
    QString error; // empty when a response came
    QString url; // the one that answered (after redirects)
    QStringList redirects; // the URLs that sent us on, in order
    QString httpVersion;
    int status = 0;
    QString reason;
    QList<QPair<QByteArray, QByteArray>> headers;
    QByteArray body; // decoded (chunked, gzip, deflate)
    qint64 bodyBytesOnWire = 0;
    bool bodyTruncated = false;
    QString contentEncoding;
    QByteArray requestHead; // what was sent, without the body
    QByteArray responseHead;
    // Milliseconds; -1 when not part of this request.
    qint64 dnsMs = -1;
    qint64 connectMs = -1;
    qint64 tlsMs = -1;
    qint64 firstByteMs = -1;
    qint64 totalMs = -1;
    QHostAddress address;
    QString through; // the server that made the connection, if not this computer
    quint16 port = 0;
    // TLS
    bool tls = false;
    QString sniSent;
    QString tlsProtocol;
    QString cipher;
    QList<QSslCertificate> certificates;
    QStringList certificateProblems; // empty: verified
    QByteArray header(const QByteArray &name) const;
};

// Reads one answer as it comes, whatever its pieces, into response (which must
// outlive it). Apart from the connection, so made-up answers can be tried on it
// (tests/messagestest.cpp, the fuzzer).
class HttpReader
{
public:
    HttpReader() = default;
    // method: a HEAD has no body. Of the body at most maximumBody is kept.
    HttpReader(HttpResponse *response, const QString &method, qint64 maximumBody)
        : m_response(response), m_method(method), m_maximumBody(maximumBody) {}

    // The next bytes. True when the answer is over: whole, or no answer (error()).
    bool take(const QByteArray &bytes);
    // The connection ended: the answer is over either way.
    void close();
    const QString &error() const { return m_error; }
    // As it came, not unpacked.
    const QByteArray &body() const { return m_body; }

    // A gzip or deflate body decoded (zlib); ok false when it is not one.
    static QByteArray decompress(const QByteArray &data, const QByteArray &encoding, bool *ok);

private:
    bool over(const QString &error);
    bool readHead();
    bool readBody(bool closed);

    HttpResponse *m_response = nullptr;
    QString m_method;
    qint64 m_maximumBody = 0;
    QString m_error;
    bool m_over = false;
    QByteArray m_buffer;
    bool m_headDone = false;
    bool m_chunked = false;
    qint64 m_contentLength = -1;
    qint64 m_chunkLeft = -1; // bytes left of the current chunk; -1: a size line is next
    QByteArray m_body;
};

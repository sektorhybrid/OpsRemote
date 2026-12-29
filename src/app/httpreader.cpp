// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "httpreader.h"

#include <zlib.h>

namespace {

// What a server may send before it is too much.
constexpr qsizetype MaximumHead = 256 * 1024;
constexpr qsizetype MaximumChunkLine = 8192;
constexpr qsizetype MaximumUnpacked = 512LL * 1024 * 1024; // of a compressed body

}

QByteArray HttpResponse::header(const QByteArray &name) const
{
    for (const auto &[key, value] : headers) {
        if (key.compare(name, Qt::CaseInsensitive) == 0)
            return value;
    }
    return {};
}

bool HttpReader::over(const QString &error)
{
    m_over = true;
    m_error = error;
    return true;
}

bool HttpReader::take(const QByteArray &bytes)
{
    if (m_over)
        return true;
    m_buffer += bytes;
    if (m_headDone || readHead())
        readBody(false);
    return m_over;
}

void HttpReader::close()
{
    if (m_over)
        return;
    if (!m_headDone)
        over(m_buffer.isEmpty() ? QStringLiteral("The server closed the connection without answering.")
                                : QStringLiteral("The server's answer is not HTTP."));
    else if (!readBody(true))
        over(QStringLiteral("The connection ended before the whole body came."));
}

bool HttpReader::readHead()
{
    for (;;) {
        const qsizetype end = m_buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            if (m_buffer.size() > MaximumHead)
                over(QStringLiteral("The answer's headers are too long."));
            return false;
        }
        const QByteArray head = m_buffer.left(end);
        m_buffer.remove(0, end + 4);
        const QList<QByteArray> lines = head.split('\n');
        const QByteArray statusLine = lines.value(0).trimmed();
        if (!statusLine.startsWith("HTTP/")) {
            over(QStringLiteral("The server's answer is not HTTP: %1").arg(QString::fromLatin1(statusLine.left(80))));
            return false;
        }
        const int status = statusLine.split(' ').value(1).toInt();
        // 100 Continue and other interim answers come before the real one.
        if (status >= 100 && status < 200 && status != 101) {
            m_response->responseHead += head + "\r\n\r\n";
            if (m_response->responseHead.size() > MaximumHead) {
                over(QStringLiteral("The answer's headers are too long."));
                return false;
            }
            continue;
        }
        m_response->responseHead += head;
        const QString statusText = QString::fromUtf8(statusLine);
        m_response->httpVersion = statusText.section(QLatin1Char(' '), 0, 0);
        m_response->status = status;
        m_response->reason = statusText.section(QLatin1Char(' '), 2);
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines[i].trimmed();
            const qsizetype colon = line.indexOf(':');
            if (colon <= 0)
                continue;
            m_response->headers.append({line.left(colon).trimmed(), line.mid(colon + 1).trimmed()});
        }
        m_chunked = m_response->header("Transfer-Encoding").toLower().contains("chunked");
        bool ok = false;
        const qint64 length = m_response->header("Content-Length").toLongLong(&ok);
        m_contentLength = ok ? length : -1;
        // No body: HEAD, 1xx, 204, 304.
        if (m_method == QStringLiteral("HEAD") || status == 204 || status == 304)
            m_contentLength = 0, m_chunked = false;
        m_headDone = true;
        return true;
    }
}

bool HttpReader::readBody(bool closed)
{
    const auto take = [this](const QByteArray &bytes) {
        m_response->bodyBytesOnWire += bytes.size();
        const qint64 room = m_maximumBody - m_body.size();
        if (room > 0)
            m_body += bytes.left(room);
        if (bytes.size() > room)
            m_response->bodyTruncated = true;
    };
    if (m_chunked) {
        for (;;) {
            if (m_chunkLeft < 0) {
                const qsizetype lineEnd = m_buffer.indexOf("\r\n");
                if (lineEnd < 0) {
                    if (m_buffer.size() > MaximumChunkLine) {
                        over(QStringLiteral("The chunked body is malformed."));
                        return true;
                    }
                    break;
                }
                bool ok = false;
                const qint64 size = m_buffer.left(lineEnd).split(';').value(0).trimmed().toLongLong(&ok, 16);
                if (!ok || size < 0) {
                    over(QStringLiteral("The chunked body is malformed."));
                    return true;
                }
                m_buffer.remove(0, lineEnd + 2);
                if (size == 0) {
                    over(QString());
                    return true;
                }
                m_chunkLeft = size;
            }
            // As it comes, not when the chunk is whole: a server may announce
            // one of any size, and it would all be kept.
            const qint64 here = qMin<qint64>(m_chunkLeft, m_buffer.size());
            take(m_buffer.left(here));
            m_buffer.remove(0, here);
            m_chunkLeft -= here;
            if (m_response->bodyTruncated) {
                over(QString());
                return true;
            }
            // Its own line end follows.
            if (m_chunkLeft > 0 || m_buffer.size() < 2)
                break;
            m_buffer.remove(0, 2);
            m_chunkLeft = -1;
        }
        // Closed before the last chunk: incomplete.
        return !closed;
    }
    take(m_buffer);
    m_buffer.clear();
    if (m_contentLength >= 0 && m_response->bodyBytesOnWire >= m_contentLength) {
        over(QString());
        return true;
    }
    if (m_response->bodyTruncated) {
        over(QString());
        return true;
    }
    // Without a length, the body ends with the connection.
    if (closed) {
        if (m_contentLength >= 0)
            return false;
        over(QString());
    }
    return true;
}

QByteArray HttpReader::decompress(const QByteArray &data, const QByteArray &encoding, bool *ok)
{
    *ok = false;
    z_stream stream{};
    // 15 + 32: zlib or gzip, found from the header; -15: raw deflate.
    const bool deflate = encoding.trimmed().compare("deflate", Qt::CaseInsensitive) == 0;
    if (inflateInit2(&stream, deflate ? 15 : 15 + 32) != Z_OK)
        return {};
    QByteArray output;
    char buffer[65536];
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    stream.avail_in = uInt(data.size());
    int result = Z_OK;
    while (result == Z_OK) {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof buffer;
        result = inflate(&stream, Z_NO_FLUSH);
        if (result != Z_OK && result != Z_STREAM_END)
            break;
        output.append(buffer, int(sizeof buffer - stream.avail_out));
        if (output.size() > MaximumUnpacked)
            break; // a decompression bomb
    }
    inflateEnd(&stream);
    if (result != Z_STREAM_END && deflate && output.isEmpty()) {
        // Some servers send raw deflate under "deflate".
        z_stream raw{};
        if (inflateInit2(&raw, -15) != Z_OK)
            return {};
        raw.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
        raw.avail_in = uInt(data.size());
        result = Z_OK;
        while (result == Z_OK) {
            raw.next_out = reinterpret_cast<Bytef *>(buffer);
            raw.avail_out = sizeof buffer;
            result = inflate(&raw, Z_NO_FLUSH);
            if (result != Z_OK && result != Z_STREAM_END)
                break;
            output.append(buffer, int(sizeof buffer - raw.avail_out));
            if (output.size() > MaximumUnpacked)
                break;
        }
        inflateEnd(&raw);
    }
    *ok = result == Z_STREAM_END;
    return output;
}


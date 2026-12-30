// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
// A VNC server that sends broken screen updates must not make libvncclient
// write or read outside its buffers (packaging/libvncserver/patches 0006, 0008,
// 0009, 0010). This tests the library it runs with, so it is not part of ctest:
// a system's own may not have the fixes. Run it with the libraries we build
// (private/2-change/patches.md).

#include <QCoreApplication>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <memory>
#include <string>
#include <thread>

#include <zlib.h>

#include <rfb/rfbclient.h>

static constexpr int Side = 512;
static constexpr int TrleBuffer = 16 * 16 * 3 * 2; // what the library takes for a TRLE tile
static constexpr int Room = 65536;
static std::string said; // the library's own messages

static QByteArray number(quint32 value, int bytes)
{
    QByteArray result;
    for (int shift = 8 * (bytes - 1); shift >= 0; shift -= 8)
        result += char(value >> shift);
    return result;
}

// One screen update with one rectangle.
static QByteArray update(int width, int height, int encoding, const QByteArray &body)
{
    return number(0, 2) + number(1, 2) + number(0, 4) + number(width, 2) + number(height, 2) + number(encoding, 4) + body;
}

static QByteArray zrle(const QByteArray &tiles)
{
    z_stream stream{};
    deflateInit(&stream, Z_DEFAULT_COMPRESSION);
    QByteArray packed(int(deflateBound(&stream, uLong(tiles.size()))) + 64, '\0');
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(tiles.constData()));
    stream.avail_in = uInt(tiles.size());
    stream.next_out = reinterpret_cast<Bytef *>(packed.data());
    stream.avail_out = uInt(packed.size());
    deflate(&stream, Z_SYNC_FLUSH);
    packed.truncate(qsizetype(stream.total_out));
    deflateEnd(&stream);
    return number(quint32(packed.size()), 4) + packed;
}

// 512 x 512 in one colour, as a JPEG file.
static QByteArray jpeg()
{
    return qUncompress(number(4723, 4) + QByteArray::fromBase64(
        "eNr7f+P/AwYBLzdPNwZGRgYGRiBk+H+bwZlBWkhEXERQWlxMXE5GWkHDSVtDVVUj0MrWwCkhNDUlPjQ2OqtiZmNW4YTi6NjWrW0T5i1evXZ1esOek7uWHZ+5YvUSkCGM"
        "MnJyGsoaftrafkvyYvOWkAz+H2AQ5GBiYGJgZlRiYBJkZBZk/H+EQR7oTlZGMGCAAkYmZhZWNnYOTi5uoIKtAgxMjMzMTCzMrKwsLEDZWqA8A4sgq5CioSObcGAiu1Kh"
        "iFHjxIUcyk4bD4oGXfygYpxU1MTJJSYuISmlqqauoallYmpmbmFp5ezi6ubu4ekVHBIaFh4RGZWckpqWnpGZVVxSWlZeUVnV3NLa1t7R2TVp8pSp06bPmDlr0eIlS5ct"
        "X7Fy1abNW7Zu275j565Dh48cPXb8xMlTly5fuXrt+o2btx4+evzk6bPnL16++vjp85ev377/+PkL5C9GoD9hAKu/BIH+YmJhYWZhB/mLkakcpECQhVXRkE3IMZA9sVBY"
        "yaiRQ8Rp4sKNBzmVjYM+iCYVXeQSUzF5qPoR5DWwz4jzWBNZPoN7DOGvWww8zIzAyGMWZLBnaOrSWMPBpbGoYRSP4lE8ikfxKB7Fo3gUj+JRPIpH8SgexcMX2/+/CQAb"
        "00Wp"));
}

struct Case { const char *name; int depth; QByteArray answer; };

static QList<Case> cases()
{
    const QByteArray picture = jpeg();
    const quint32 size = quint32(picture.size());
    const char length[] = {char((size & 127) | 128), char(((size >> 7) & 127) | 128), char(size >> 14)};
    QByteArray runs("\x80");
    for (int i = 0; i < 250; ++i)
        runs += QByteArray("\x01\x02\x03\x00", 4);
    return {
        {"good", 32, update(16, 16, rfbEncodingTRLE, QByteArray("\x80\x01\x02\x03\xff\x00", 6))},
        {"trle-runs", 32, update(16, 16, rfbEncodingTRLE, runs + "\x01\x02\x03" + QByteArray(1500, '\xff') + QByteArray(1, '\0'))},
        {"zrle-palette", 32, update(64, 64, rfbEncodingZRLE, zrle('\x7f' + QByteArray(127 * 3, '\x11') + QByteArray(64 * 64, '\x05')))},
        {"zrle-raw", 16, update(Side, 64, rfbEncodingZRLE, zrle(QByteArray(1, '\0')))},
        {"tight-jpeg", 16, update(Side, Side, rfbEncodingTight, '\x90' + QByteArray(length, 3) + picture)}};
}

// The other side, step by step as the protocol goes, then the bad update.
static void serve(QTcpSocket *socket, const QByteArray &answer)
{
    auto step = std::make_shared<int>(0);
    socket->write("RFB 003.008\n");
    QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, step, answer] {
        const int wanted[] = {12, 1, 1};
        while (*step < 3 && socket->bytesAvailable() >= wanted[*step]) {
            socket->read(wanted[*step]);
            if (*step == 0)
                socket->write("\x01\x01"); // one way to log on: none
            else if (*step == 1)
                socket->write(number(0, 4));
            else
                socket->write(number(Side, 2) + number(Side, 2) + QByteArray("\x20\x18\x00\x01\x00\xff\x00\xff\x00\xff\x10\x08\x00\x00\x00\x00", 16)
                              + number(1, 4) + 'x' + answer);
            ++*step;
        }
        if (*step == 3)
            socket->readAll();
    });
}

static void keep(const char *format, ...)
{
    char line[1024];
    va_list values;
    va_start(values, format);
    std::vsnprintf(line, sizeof(line), format, values);
    va_end(values);
    said += line;
}

// The client, in a thread of its own as in the program. 0: as it should be.
static int client(const Case &tried, int port)
{
    rfbClientLog = keep;
    rfbClientErr = keep;
    auto *rfb = tried.depth == 16 ? rfbGetClient(5, 3, 2) : rfbGetClient(8, 3, 4);
    rfb->serverHost = strdup("127.0.0.1");
    rfb->serverPort = port;
    rfb->canHandleNewFBSize = TRUE;
    // More room than the library believes to have: what it writes past the end is seen.
    rfb->raw_buffer_size = TrleBuffer;
    rfb->raw_buffer = static_cast<char *>(std::malloc(Room));
    std::memset(rfb->raw_buffer, 0x5a, Room);
    const char *const marked = rfb->raw_buffer;
    if (!rfbInitClient(rfb, nullptr, nullptr)) {
        std::printf("no connection: %s\n", said.c_str());
        return 3;
    }
    // Not WaitForMessage(): the update may have been read ahead already.
    said.clear();
    const bool drawn = HandleRFBServerMessage(rfb);
    const std::string name = tried.name;
    const size_t bytes = size_t(Side) * Side * size_t(tried.depth / 8);
    const bool blank = std::all_of(rfb->frameBuffer, rfb->frameBuffer + bytes, [](uint8_t byte) { return byte == 0; });
    if (name == "good")
        return drawn && !blank ? 0 : 1;
    if (name == "trle-runs")
        return std::all_of(marked + TrleBuffer, marked + Room, [](char byte) { return byte == 0x5a; }) ? 0 : 1;
    if (name == "zrle-palette")
        return blank ? 0 : 1; // such a tile does not exist: nothing is drawn
    if (name == "zrle-raw")
        return said.find("got only 1 ") != std::string::npos ? 0 : 1;
    return !drawn && said.find("too large for decode buffer") != std::string::npos ? 0 : 1;
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const auto all = cases();
    if (argc == 1) { // each in a process of its own: a crash is an answer too
        int failed = 0;
        for (const Case &tried : all) {
            QProcess process;
            process.setProcessChannelMode(QProcess::ForwardedChannels);
            process.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(tried.name)});
            const bool ended = process.waitForFinished(30000);
            const bool good = ended && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
            if (!ended)
                process.kill();
            std::printf("%s %s%s\n", good ? "ok  " : "FAIL", tried.name,
                        good ? "" : !ended ? ": never ended" : process.exitStatus() == QProcess::CrashExit ? ": crashed" : ": outside its buffer, or not refused");
            std::fflush(stdout);
            failed += !good;
        }
        return failed ? 1 : 0;
    }
    const auto tried = std::find_if(all.begin(), all.end(), [&](const Case &one) { return std::strcmp(one.name, argv[1]) == 0; });
    if (tried == all.end())
        return 2;
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost))
        return 3;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] { serve(server.nextPendingConnection(), tried->answer); });
    std::atomic<int> result{3};
    std::thread worker([&, port = int(server.serverPort())] {
        result = client(*tried, port);
        QMetaObject::invokeMethod(&application, &QCoreApplication::quit, Qt::QueuedConnection);
    });
    application.exec();
    worker.join();
    std::fflush(stdout);
    std::_Exit(result); // the library's memory may be damaged: no cleaning up
}

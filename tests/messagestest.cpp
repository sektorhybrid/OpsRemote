// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Answers from the network that are damaged or made to do harm: the readers of
// DNS and SNMP messages take any bytes without reading past them or running
// for ever, and a forged SNMP answer is not taken for the agent's. The same
// for the greetings of TLS, SSH and STARTTLS and for what the programs on a
// server print.
// Damaged by chance, but the same way each time (a fixed start); most useful in
// the memory check (private/ci/run.sh --sanitize).
//   messages-test [ROUNDS]            how many damaged messages of each kind
//   messages-test --samples FOLDER    writes the sound messages, one folder for
//                                     each reader: the fuzzer starts from them
// The fuzzer (private/ci/fuzz.sh) compiles this file with OPSREMOTE_FUZZER.

#include "codedvalues.h"
#include "dnsmessage.h"
#include "greetings.h"
#include "httpreader.h"
#include "programreaders.h"
#include "remotefiles.h"
#include "sessionimport.h"
#include "snmpmessage.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <tuple>

namespace {

int failures = 0;

void check(const char *what, bool good, const QString &detail = {})
{
    std::printf("%s  %s%s\n", good ? "ok  " : "FAIL", what, good ? "" : qPrintable(QStringLiteral(": ") + detail));
    failures += good ? 0 : 1;
}

QByteArray two(int value) { return QByteArray(1, char(value >> 8)) + char(value & 0xff); }
QByteArray hex(const char *text) { return QByteArray::fromHex(text); }

// ---- DNS ----

QByteArray record(int type, const QByteArray &data, const QByteArray &name = hex("c00c"))
{
    return name + two(type) + two(1) + hex("00000e10") + two(int(data.size())) + data;
}

QByteArray dnsAnswer(const QList<QByteArray> &records)
{
    QByteArray message = two(0x1234) + two(0x8180) + two(1) + two(int(records.size())) + two(0) + two(0)
                         + QByteArray("\7example\4test\0", 14) + two(255) + two(1);
    for (const auto &one : records)
        message += one;
    return message;
}

// One record of every type the reader takes apart.
QByteArray everyRecord()
{
    const QByteArray name = hex("03777777c00c"), rest = hex("0102030405060708090a0b0c0d0e0f101112131415161718");
    return dnsAnswer({record(Dns::A, hex("0a000001")), record(Dns::AAAA, rest.left(16)), record(Dns::NS, name),
                      record(Dns::MX, two(10) + name), record(Dns::SOA, name + name + rest.left(20)),
                      record(Dns::TXT, QByteArray("\5hello\3abc")), record(Dns::SRV, rest.left(6) + name),
                      record(Dns::NAPTR, rest.left(4) + QByteArray("\1s\3sip\0", 7) + name),
                      record(Dns::CAA, QByteArray("\0\5issueca.test", 14)), record(Dns::DS, rest),
                      record(Dns::SSHFP, rest), record(Dns::TLSA, rest), record(Dns::DNSKEY, rest),
                      record(Dns::RRSIG, rest.left(18) + name + rest), record(Dns::NSEC, name + hex("000440010008")),
                      record(Dns::HTTPS, two(1) + QByteArray(1, '\0') + hex("000100030268320003000201bb000400040a000001")
                                             + two(6) + two(16) + rest.left(16)),
                      record(999, rest)});
}

// ---- SNMP ----

QByteArray tlv(int tag, const QByteArray &content)
{
    const auto size = content.size();
    return QByteArray(1, char(tag)) + (size < 128 ? QByteArray(1, char(size)) : char(0x82) + two(int(size))) + content;
}
QByteArray number(int value) { return tlv(2, two(value)); }

QByteArray pdu(int kind = 0xa2)
{
    const QByteArray oid = tlv(6, hex("2b06010201010100"));
    QByteArray list;
    for (const auto &value : {tlv(4, "a switch"), tlv(4, hex("00ff10")), number(5), tlv(6, hex("2b0601040182371f")), tlv(5, {}), tlv(0x40, hex("0a000001")),
                              tlv(0x41, hex("00ffffffff")), tlv(0x42, hex("05")), tlv(0x43, hex("0102030405")), tlv(0x46, hex("00ffffffffffffffff")),
                              tlv(0x44, hex("9f7804")), tlv(0x80, {}), tlv(0x82, {})})
        list += tlv(0x30, oid + value);
    return tlv(kind, number(7) + number(0) + number(0) + tlv(0x30, list));
}
QByteArray snmp2() { return tlv(0x30, number(1) + tlv(4, "public") + pdu()); }
QByteArray snmp3(int flags, const QByteArray &mac = {}, const QByteArray &salt = {}, int kind = 0xa2)
{
    const auto security = tlv(0x30, tlv(4, "agent-engine") + number(1) + number(100) + tlv(4, "user") + tlv(4, mac) + tlv(4, salt));
    const auto scoped = tlv(0x30, tlv(4, "agent-engine") + tlv(4, {}) + pdu(kind));
    return tlv(0x30, number(3) + tlv(0x30, number(7) + number(65000) + tlv(4, QByteArray(1, char(flags))) + number(3))
                         + tlv(4, security) + (flags & 2 ? tlv(4, scoped) : scoped));
}

Snmp::Settings settings3(bool secured)
{
    Snmp::Settings settings;
    settings.version = 3;
    settings.user = "user";
    if (secured) {
        settings.auth = Snmp::Auth::Sha1;
        settings.authPassword = "password-1";
        settings.encrypt = true;
        settings.encryptPassword = "password-2";
    }
    return settings;
}

// ---- TLS and SSH ----

QByteArray four(quint32 value) { return two(int(value >> 16)) + two(int(value & 0xffff)); }
QByteArray text(const QByteArray &content) { return four(quint32(content.size())) + content; }
QByteArray sshPacket(const QByteArray &payload) { return four(quint32(payload.size()) + 1 + 4) + char(4) + payload + QByteArray(4, '\0'); }

QByteArray tlsAnswer()
{
    const QByteArray body = two(0x0303) + QByteArray(32, 'r') + QByteArray(1, '\0') + two(0xc02f) + QByteArray(1, '\0') + two(0);
    const QByteArray hello = QByteArray("\2\0", 2) + two(int(body.size())) + body;
    return QByteArray(1, '\x16') + two(0x0303) + two(int(hello.size())) + hello;
}

QByteArray sshAnswer()
{
    QByteArray offer = char(20) + QByteArray(16, 'c');
    for (const char *one : {"curve25519-sha256,diffie-hellman-group14-sha256", "ssh-ed25519,ssh-rsa", "aes256-ctr", "aes256-ctr,3des-cbc", "hmac-sha2-256", "hmac-sha1", "none", "none", "", ""})
        offer += text(one);
    const QByteArray key = text(text("ssh-rsa") + text(QByteArray("\1\0\1", 3)) + text(QByteArray(1, '\0') + QByteArray(256, 'k')));
    return "Welcome\r\nSSH-2.0-Lab\r\n" + sshPacket(offer + QByteArray(5, '\0')) + sshPacket(char(31) + key + text("f") + text("s"));
}

// ---- The readers ----

// The same for the damaged messages here and for the fuzzer: which reader, and
// which of its kinds.
enum class Reader { Dns, Snmp, Tls, Ssh, StartTls, Programs, Http, Lists, Imports };
constexpr const char *readerNames[] = {"dns", "snmp", "tls", "ssh", "starttls", "programs", "http", "lists", "imports"};
constexpr quint16 tlsVersions[] = {Greetings::Tls10, Greetings::Tls11, Greetings::Tls12, Greetings::Tls13};
using Protocol = Greetings::StartTls::Protocol;
constexpr Protocol protocols[] = {Protocol::Smtp, Protocol::Imap, Protocol::Pop3, Protocol::Ftp, Protocol::Ldap, Protocol::PostgreSql, Protocol::Rdp, Protocol::Xmpp};
using namespace ProgramOutput;
const std::function<qsizetype(const QString &)> programReaders[] = {
    [](const QString &line) { return qsizetype(readPing(line).sequence); }, [](const QString &line) { return qsizetype(readPing(line).mtu); },
    [](const QString &line) { return qsizetype(readTraceroute(line).number); }, [](const QString &all) { return readSockets(all).size(); },
    [](const QString &all) { return readProcSockets(all).size(); }, [](const QString &all) { return readNeighbours(all).size(); },
    [](const QString &all) { return readProcArp(all).size(); }, [](const QString &all) { return readRoutes(all).size(); },
    [](const QString &all) { return readProcRoutes(all).size(); }, [](const QString &all) { return readInterfaces(all).size(); }};

// Sessions of other programs: 0 OpenSSH, 1 MobaXterm, 2 mRemoteNG, 3 Remmina.
SessionImport::Result importOf(unsigned kind, const QByteArray &data)
{
    static const QTemporaryDir folder;
    static quint64 number = 0; // a new name each time: QSettings keeps what it read
    const QString path = folder.filePath(QStringLiteral("%1.remmina").arg(++number));
    QFile file(path);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size())
        std::abort(); // nothing would be tested
    file.close();
    const auto result = kind % 4 == 0 ? SessionImport::fromOpenSshConfig(path) : kind % 4 == 1 ? SessionImport::fromMobaXterm(path)
                      : kind % 4 == 2 ? SessionImport::fromMRemoteNg(path) : SessionImport::fromRemmina(folder.path());
    file.remove();
    return result;
}

// Whether something was read.
bool readAs(Reader reader, unsigned kind, const QByteArray &data)
{
    QString problem;
    switch (reader) {
    case Reader::Dns: return Dns::parse(data).valid;
    case Reader::Snmp: { // 0: 2c, 1: 3, 2: 3 with passwords, the agent known
        // Who the agent is, once: its keys take 3 ms to make, a minute for all.
        static const Snmp::Client known = [] {
            Snmp::Client client(settings3(true));
            QString ignored;
            client.parse(snmp3(0, {}, {}, 0xa8), &ignored);
            return client;
        }();
        Snmp::Client client = kind % 3 == 2 ? known : Snmp::Client(kind % 3 == 0 ? Snmp::Settings{} : settings3(false));
        return client.parse(data, &problem).valid;
    }
    case Reader::Tls: return Greetings::readTlsReply(data, tlsVersions[kind % std::size(tlsVersions)]).complete;
    case Reader::Ssh: {
        const auto offer = Greetings::readSshOffer(data);
        Greetings::readSshKey(data);
        if (offer.complete)
            Greetings::sshKeyRequest(offer, offer.hostKeys.value(0));
        return offer.complete;
    }
    case Reader::StartTls: { // in pieces, as a network brings them
        Greetings::StartTls talk(protocols[kind % std::size(protocols)], QStringLiteral("lab.test"));
        talk.begin();
        for (qsizetype at = 0; at < data.size() && !talk.ready() && talk.problem().isEmpty(); at += 7)
            talk.feed(data.mid(at, 7));
        return talk.ready();
    }
    case Reader::Http: { // 0: GET, 1: HEAD, 2: in small pieces, 3: little is kept, 4: a packed body
        if (kind % 5 == 4) {
            bool whole = false;
            for (const char *packing : {"gzip", "deflate"})
                HttpReader::decompress(data, packing, &whole);
            return whole;
        }
        HttpResponse response;
        HttpReader http(&response, kind % 5 == 1 ? QStringLiteral("HEAD") : QStringLiteral("GET"), kind % 5 == 3 ? 5 : 1024 * 1024);
        const qsizetype piece = kind % 5 == 2 ? 3 : qMax<qsizetype>(1, data.size());
        bool over = false;
        for (qsizetype at = 0; at < data.size() && !over; at += piece)
            over = http.take(data.mid(at, piece));
        if (!over)
            http.close();
        // What is promised to the page: never more than was asked for or came.
        if (http.body().size() > (kind % 5 == 3 ? 5 : 1024 * 1024) || http.body().size() > data.size())
            std::abort();
        return http.error().isEmpty();
    }
    case Reader::Imports: return !importOf(kind, data).sessions.isEmpty();
    case Reader::Lists: {
        static constexpr bool (*lines[])(const QString &, SftpEntry *) = {RemotePaths::parseLsLine, RemotePaths::parseMlsdLine, RemotePaths::parseDosLine};
        SftpEntry entry;
        const bool read = lines[kind % std::size(lines)](QString::fromUtf8(data), &entry);
        // A name it gives is one it was given.
        if (read && (entry.name.isEmpty() || !QString::fromUtf8(data).contains(entry.name)))
            std::abort();
        return read;
    }
    case Reader::Programs: return programReaders[kind % std::size(programReaders)](QString::fromUtf8(data)) > 0;
    }
    return false;
}

#ifndef OPSREMOTE_FUZZER
// ---- Damaging ----

QByteArray damaged(QByteArray data, QRandomGenerator &chance)
{
    static const char edges[] = {'\0', '\1', '\x3f', '\x40', '\x7f', '\x80', '\x81', '\x82', '\x84', '\xc0', '\xfe', '\xff'};
    for (int times = 1 + int(chance.bounded(6)); times > 0 && !data.isEmpty(); --times) {
        const auto at = qsizetype(chance.bounded(quint32(data.size())));
        switch (chance.bounded(6)) {
        case 0: data[at] = char(chance.bounded(256)); break;
        case 1:
        case 2: data[at] = edges[chance.bounded(quint32(sizeof edges))]; break;
        case 3: data.truncate(at); break;
        case 4: data.remove(at, 1 + chance.bounded(4)); break;
        default: data.insert(at, data.mid(chance.bounded(quint32(data.size())), 1 + chance.bounded(16)));
        }
    }
    return data;
}

QString samples; // --samples: written there, nothing is damaged

void attack(const char *what, const QByteArray &sound, int rounds, Reader reader, unsigned kind = 0)
{
    if (!samples.isEmpty()) {
        const QString folder = samples + QLatin1Char('/') + QLatin1String(readerNames[int(reader)]);
        QDir().mkpath(folder);
        QFile file(folder + QStringLiteral("/sound-%1").arg(kind));
        check(what, file.open(QFile::WriteOnly) && file.write(char(kind) + sound) == sound.size() + 1, file.errorString());
        return;
    }
    QRandomGenerator chance(20261227);
    QElapsedTimer all, one;
    qint64 longest = 0;
    all.start();
    const auto take = [&](const QByteArray &data) {
        one.start();
        readAs(reader, kind, QByteArray(data.constData(), data.size())); // its own memory, exactly as long
        longest = qMax(longest, one.elapsed());
    };
    for (qsizetype size = 0; size <= sound.size(); ++size)
        take(sound.left(size));
    for (int i = 0; i < rounds; ++i)
        take(damaged(sound, chance));
    check(what, longest < 1000, QStringLiteral("one message took %1 ms").arg(longest));
    std::printf("      %d damaged messages in %lld ms, the slowest %lld ms\n", rounds, static_cast<long long>(all.elapsed()), static_cast<long long>(longest));
}

}

int main(int count, char **values)
{
    if (count == 3 && QByteArray(values[1]) == "--samples")
        samples = QString::fromLocal8Bit(values[2]);
    // The memory check is about ten times slower.
#ifdef __SANITIZE_ADDRESS__
    constexpr int usual = 2000;
#else
    constexpr int usual = 20000;
#endif
    const int rounds = count == 2 ? std::atoi(values[1]) : usual;

    const auto whole = Dns::parse(everyRecord());
    check("DNS: every kind of record is read", whole.valid && whole.answers.size() == 17, QString::number(whole.answers.size()));
    for (const auto &one : whole.answers)
        check(qPrintable(QStringLiteral("DNS: ") + Dns::typeName(one.type)), !one.data.isEmpty() && one.data != QStringLiteral("(damaged)"), one.data);
    const auto endless = Dns::parse(dnsAnswer({record(Dns::NS, hex("c02c"))}));
    check("DNS: a name that points to itself ends", endless.answers.isEmpty() || endless.answers.constFirst().data == QStringLiteral("(damaged)"));
    attack("DNS: damaged answers", everyRecord(), rounds, Reader::Dns);

    const auto read = [](const Snmp::Settings &settings, const QList<QByteArray> &answers, QString *problem) {
        Snmp::Client client(settings);
        Snmp::Response response;
        for (const auto &one : answers) {
            problem->clear();
            response = client.parse(one, problem);
        }
        return response;
    };
    QString problem;
    check("SNMP 2c: read", read({}, {snmp2()}, &problem).values.size() == 13, problem);
    check("SNMP 3: read", read(settings3(false), {snmp3(0)}, &problem).values.size() == 13, problem);
    const auto known = snmp3(0, {}, {}, 0xa8); // who the agent is
    check("SNMP 3: a forged SNMP 2c answer is refused", !read(settings3(true), {known, snmp2()}, &problem).valid, QStringLiteral("taken for the agent's"));
    check("SNMP 3: an answer without a signature is refused", !read(settings3(true), {known, snmp3(0)}, &problem).valid, QStringLiteral("taken for the agent's"));
    check("SNMP 3: a wrong signature is refused", !read(settings3(true), {known, snmp3(1, QByteArray(12, 'x'))}, &problem).valid, QStringLiteral("taken for the agent's"));
    check("SNMP 3: a signed answer before the agent is known is refused", !read(settings3(true), {snmp3(1, QByteArray(12, 'x'))}, &problem).valid, QStringLiteral("taken for the agent's"));
    read(settings3(false), {known, snmp3(2, {}, QByteArray(8, 's'))}, &problem);
    check("SNMP 3: encrypted, without a password for it", problem.contains(QStringLiteral("encrypted")), problem);
    read(settings3(true), {known, snmp3(2, {}, "s")}, &problem);
    check("SNMP 3: encrypted, with a salt that is too short", problem.contains(QStringLiteral("not SNMP 3")), problem);
    attack("SNMP 2c: damaged answers", snmp2(), rounds, Reader::Snmp, 0);
    attack("SNMP 3: damaged answers", snmp3(0), rounds, Reader::Snmp, 1);
    attack("SNMP 3: damaged encrypted answers", snmp3(2, {}, QByteArray(8, 's')), rounds, Reader::Snmp, 2);

    using namespace Greetings;
    const auto tls = readTlsReply(tlsAnswer(), Tls12);
    check("TLS: a hello is read", tls.complete && tls.accepted && !tls.cipher.isEmpty(), tls.reason);
    for (unsigned kind = 0; kind < std::size(tlsVersions); ++kind)
        attack(qPrintable(QStringLiteral("TLS: damaged hellos, ") + tlsVersionName(tlsVersions[kind])), tlsAnswer(), rounds, Reader::Tls, kind);
    const auto offer = readSshOffer(sshAnswer());
    check("SSH: an offer is read", offer.complete && offer.hostKeys.size() == 2 && offer.ciphers.size() == 2, offer.problem);
    const auto key = readSshKey(sshAnswer());
    check("SSH: a key is read", key.type == QStringLiteral("ssh-rsa") && key.bits == 2048, QStringLiteral("%1 %2").arg(key.type).arg(key.bits));
    attack("SSH: damaged offers and keys", sshAnswer(), rounds, Reader::Ssh);
    QElapsedTimer clock;
    clock.start();
    readSshOffer(QByteArray("hello\n").repeated(100000));
    check("SSH: 100,000 lines before the version", clock.elapsed() < 1000, QStringLiteral("%1 ms").arg(clock.elapsed()));

    const std::pair<const char *, QByteArray> talks[] = { // as in protocols[]
        {"SMTP", "220-lab\r\n220 lab\r\n250-SIZE\r\n250 STARTTLS\r\n220 go\r\n"}, {"IMAP", "* OK lab\r\n* note\r\na1 OK go\r\n"},
        {"POP3", "+OK lab\r\n+OK go\r\n"}, {"FTP", "220 lab\r\n234 go\r\n"},
        {"LDAP", hex("300c02010178070a010004000400")}, {"PostgreSQL", "S"},
        {"RDP", hex("030000130ed000001234000200080001000000")},
        {"XMPP", "<stream:features><starttls xmlns='urn:ietf:params:xml:ns:xmpp-tls'/></stream:features>"}};
    static_assert(std::size(talks) == std::size(protocols));
    for (unsigned kind = 0; kind < std::size(talks); ++kind) {
        const auto &[name, sound] = talks[kind];
        check(qPrintable(QStringLiteral("STARTTLS: %1 is ready").arg(QLatin1String(name))), protocols[kind] == Protocol::Xmpp || readAs(Reader::StartTls, kind, sound));
        attack(qPrintable(QStringLiteral("STARTTLS: damaged, ") + QLatin1String(name)), sound, rounds / 4, Reader::StartTls, kind);
    }

    const auto http = [](const QByteArray &answer, const char *method = "GET", qsizetype piece = 0) {
        HttpResponse response;
        HttpReader reader(&response, QString::fromLatin1(method), 1000);
        bool over = false;
        for (qsizetype at = 0; at < answer.size() && !over; at += qMax<qsizetype>(1, piece ? piece : answer.size()))
            over = reader.take(piece ? answer.mid(at, piece) : answer);
        if (!over)
            reader.close();
        return QStringLiteral("%1|%2|%3").arg(response.status).arg(QString::fromLatin1(reader.body()), reader.error());
    };
    const QByteArray head = "HTTP/1.1 200 OK\r\nX: y\r\n", chunkedHead = head + "Transfer-Encoding: chunked\r\n\r\n";
    const QByteArray chunks = "HTTP/1.1 100 Continue\r\n\r\n" + chunkedHead + "5;a=b\r\nhello\r\n6\r\n world\r\n0\r\n\r\n";
    const std::tuple<const char *, QString, QString> answers[] = {
        {"with its length", http(head + "Content-Length: 5\r\n\r\nhello, and more"), QStringLiteral("200|hello, and more|")},
        {"to the end of the connection", http(head + "\r\nhello"), QStringLiteral("200|hello|")},
        {"in chunks", http(chunks), QStringLiteral("200|hello world|")},
        {"in chunks, letter by letter", http(chunks, "GET", 1), QStringLiteral("200|hello world|")},
        {"HEAD has no body", http(head + "Content-Length: 5\r\n\r\n", "HEAD"), QStringLiteral("200||")},
        {"cut short", http(head + "Content-Length: 9\r\n\r\nhello"), QStringLiteral("200|hello|The connection ended before the whole body came.")},
        {"a chunk size below zero", http(chunkedHead + "-5\r\nhello"), QStringLiteral("200||The chunked body is malformed.")},
        {"nothing", http({}), QStringLiteral("0||The server closed the connection without answering.")},
        {"not HTTP", http("SSH-2.0-x\r\n\r\n"), QStringLiteral("0||The server's answer is not HTTP: SSH-2.0-x")}};
    for (const auto &[name, got, expected] : answers)
        check(qPrintable(QStringLiteral("HTTP: ") + QLatin1String(name)), got == expected, got);
    for (unsigned kind = 0; kind < 4; ++kind)
        attack(qPrintable(QStringLiteral("HTTP: damaged answers, %1").arg(kind)), chunks, rounds, Reader::Http, kind);
    attack("HTTP: damaged packed bodies", hex("1f8b0800000000000003cb48cdc9c95728cf2fca49010085114a0d0b000000"), rounds, Reader::Http, 4);

    // Lists of files (FTP, SFTP by commands).
    const std::tuple<const char *, QByteArray, unsigned> lists[] = { // the last: which of lines[]
        {"ls -l", "-rw-r--r-- 1 user group 1234 Jan 15 2024 a name", 0}, {"ls -l, seconds", "lrwxrwxrwx 1 user group 7 1700000000 link -> target", 0},
        {"MLSD", "type=file;size=1234;modify=20240115154500.123;UNIX.mode=0644; a name", 1}, {"IIS", "01-15-24  03:45PM  <DIR>  a name", 2}};
    for (const auto &[name, sound, kind] : lists) {
        check(qPrintable(QStringLiteral("%1: read").arg(QLatin1String(name))), readAs(Reader::Lists, kind, sound));
        attack(qPrintable(QStringLiteral("%1: damaged").arg(QLatin1String(name))), sound, rounds, Reader::Lists, kind);
        clock.start();
        readAs(Reader::Lists, kind, sound + sound.repeated(2000));
        readAs(Reader::Lists, kind, sound.left(sound.size() / 2) + QByteArray(200000, ' '));
        check(qPrintable(QStringLiteral("%1: a very long line").arg(QLatin1String(name))), clock.elapsed() < 1000, QStringLiteral("%1 ms").arg(clock.elapsed()));
    }

    const std::pair<const char *, QByteArray> imports[] = { // as in importOf()
        {"OpenSSH", "Host lab other\n  HostName 10.0.0.1\n  Port 2222\n  User root\n  ProxyJump other\n  IdentityFile ~/.ssh/id\nMatch all\nHost *\n  ForwardAgent yes\n"},
        {"MobaXterm", "[Bookmarks]\nSubRep=Lab\\Inner\nImgNum=42\nweb=#109#0%10.0.0.1%22%root%\nport=#131#8%COM3 (USB)%9%\n"},
        {"mRemoteNG", "<?xml version=\"1.0\"?><Connections FullFileEncryption=\"false\"><Node Name=\"Lab\" Type=\"Container\"><Node Name=\"a\" Type=\"Connection\" Protocol=\"RDP\" Hostname=\"10.0.0.1\" Port=\"3389\" Username=\"u\" Domain=\"d\"/></Node></Connections>"},
        {"Remmina", "[remmina]\nname=a\nprotocol=RDP\nserver=[::1]:3390\nusername=u\ndomain=d\ngroup=Lab/Inner\n"}};
    // Qt's own coded values in such a file: a list that claims four thousand million entries.
    attack("Remmina: coded values", "[remmina]\nprotocol=SSH\nname=@ByteArray(a\\0b)\nusername=@Rect(1 2 3 4)\nserver=@Variant(\\0\\0\\0\\t\\xff\\xff\\xff\\xf0\\0\\0\\0\\n)\n", rounds / 10, Reader::Imports, 7);
    const auto plain = importOf(3, "[other]\nname=no\n[remmina]\n#name=no\nname=a, b\\sc\nprotocol=SSH\nserver=10.0.0.1:2222\nssh_username=root\n").sessions;
    check("Remmina: a comma and a coded space in a name", plain.size() == 1 && plain[0].session.name == QStringLiteral("a, b c") && plain[0].session.port == 2222 && plain[0].session.username == QStringLiteral("root"),
          plain.isEmpty() ? QStringLiteral("nothing read") : plain[0].session.name);
    const auto coded = importOf(3, "[remmina]\nprotocol=SSH\nserver=@Variant(x)\n").sessions;
    check("Remmina: a coded value stays text", coded.size() == 1 && coded[0].session.host == QStringLiteral("@Variant(x)"));
    for (const char *value : {"@Variant(x)", "\"@Variant(x)", "1,@Rect(1 2 3 4),3", "\\x40Variant(x)", "\\x10040Variant(x)", "\\100Variant(x)"})
        check(qPrintable(QStringLiteral("Colour scheme: refused, ") + QLatin1String(value)), hasCodedValues(QByteArray("[Color0]\nColor=") + value));
    check("Colour scheme: an ordinary one is taken", !hasCodedValues("[General]\nDescription=My scheme \\xe9\nOpacity=1\n[Color0]\nColor=0,64,100\n"));
    for (unsigned kind = 0; kind < std::size(imports); ++kind) {
        const auto &[name, sound] = imports[kind];
        check(qPrintable(QStringLiteral("%1: sessions are read").arg(QLatin1String(name))), importOf(kind, sound).sessions.size() == (kind < 2 ? 2 : 1));
        attack(qPrintable(QStringLiteral("%1: damaged session files").arg(QLatin1String(name))), sound, rounds / 10, Reader::Imports, kind);
    }

    // The programs of a server in reach over SSH.
    const std::tuple<const char *, QByteArray, unsigned> programs[] = { // the last: which of programReaders[]
        {"ping", "64 bytes from lab (10.0.0.1): icmp_seq=1 ttl=64 time=0.5 ms", 0},
        {"ping, an error", "From 10.0.0.1 icmp_seq=1 Frag needed and DF set (mtu = 1400)", 1},
        {"traceroute", " 3  lab (10.0.0.1)  0.5 ms pmtu 1400", 2},
        {"ss", "tcp ESTAB 0 0 [::1]:22 10.0.0.1:4000 users:((\"sshd\",pid=12,fd=3))\ntcp LISTEN 0 0 *:22 *:*", 3},
        {"netstat", "tcp 0 0 0.0.0.0:22 0.0.0.0:* LISTEN 12/sshd\nudp 0 0 :::53 :::* 9/named", 3},
        {"/proc/net/tcp", "== tcp6\n0: 00000000000000000000000001000000:0016 0100007F:1F90 01 0:0 0:0 0 0 0 77", 4},
        {"ip neigh", "10.0.0.1 dev eth0 lladdr 02:00:00:00:00:01 REACHABLE", 5},
        {"/proc/net/arp", "10.0.0.1 0x1 0x2 02:00:00:00:00:01 * eth0", 6},
        {"ip route", "default via 10.0.0.1 dev eth0 metric 100\nunreachable 10.1.0.0/16", 7},
        {"/proc/net/route", "eth0 0000000A 0100000A 0003 0 0 100 000000FF 0 0 0", 8},
        {"ip addr", "2: eth0 inet 10.0.0.2/24 scope global\n2: eth0: <UP> mtu 1500 link/ether 02:00:00:00:00:02", 9}};
    for (const auto &[name, sound, kind] : programs) {
        const auto &read = programReaders[kind];
        const auto count = read(QString::fromUtf8(sound));
        check(qPrintable(QStringLiteral("%1: read").arg(QLatin1String(name))), count > 0, QString::number(count));
        attack(qPrintable(QStringLiteral("%1: damaged").arg(QLatin1String(name))), sound, rounds / 4, Reader::Programs, kind);
        // One endless line: the patterns must not try every way to read it.
        const QString longLine = QString::fromUtf8(sound) + QString::fromUtf8(sound.left(sound.size() / 2)).repeated(2000);
        clock.start();
        read(longLine);
        check(qPrintable(QStringLiteral("%1: a line of %2 letters").arg(QLatin1String(name)).arg(longLine.size())), clock.elapsed() < 1000, QStringLiteral("%1 ms").arg(clock.elapsed()));
    }
    return failures ? 1 : 0;
}

#else

}

// libFuzzer calls this with ever new bytes; the first says which kind. The
// reader is named by OPSREMOTE_FUZZ_READER, one process for each.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static const int reader = [] {
        const auto *found = std::find(std::begin(readerNames), std::end(readerNames), qgetenv("OPSREMOTE_FUZZ_READER"));
        if (found == std::end(readerNames)) {
            std::fputs("OPSREMOTE_FUZZ_READER: dns, snmp, tls, ssh, starttls, programs, http, lists or imports\n", stderr);
            std::exit(2);
        }
        return int(found - std::begin(readerNames));
    }();
    if (size > 0)
        readAs(Reader(reader), data[0], QByteArray(reinterpret_cast<const char *>(data) + 1, qsizetype(size) - 1));
    return 0;
}

#endif

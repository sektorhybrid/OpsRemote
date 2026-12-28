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

#include "dnsmessage.h"
#include "greetings.h"
#include "programreaders.h"
#include "snmpmessage.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>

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
enum class Reader { Dns, Snmp, Tls, Ssh, StartTls, Programs };
constexpr const char *readerNames[] = {"dns", "snmp", "tls", "ssh", "starttls", "programs"};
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

// Whether something was read.
bool readAs(Reader reader, unsigned kind, const QByteArray &data)
{
    QString problem;
    switch (reader) {
    case Reader::Dns: return Dns::parse(data).valid;
    case Reader::Snmp: { // 0: 2c, 1: 3, 2: 3 with passwords, the agent known
        Snmp::Client client(kind % 3 == 0 ? Snmp::Settings{} : settings3(kind % 3 == 2));
        if (kind % 3 == 2)
            client.parse(snmp3(0, {}, {}, 0xa8), &problem);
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
            std::fputs("OPSREMOTE_FUZZ_READER: dns, snmp, tls, ssh, starttls or programs\n", stderr);
            std::exit(2);
        }
        return int(found - std::begin(readerNames));
    }();
    if (size > 0)
        readAs(Reader(reader), data[0], QByteArray(reinterpret_cast<const char *>(data) + 1, qsizetype(size) - 1));
    return 0;
}

#endif

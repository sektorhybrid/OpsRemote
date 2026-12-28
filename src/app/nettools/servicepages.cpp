// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Network Tools, "Check a service": certificate, SSH server, mail domain,
// time server, SNMP.

#include "dnsclient.h"
#include "greetings.h"
#include "snmpmessage.h"
#include "systemtrust.h"
#include "toollogic.h"
#include "toolpage.h"
#include "tooltasks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSslCertificateExtension>
#include <QSslCipher>
#include <QSslKey>
#include <QSslSocket>
#include <QStackedWidget>
#include <QTimer>
#include <QUdpSocket>
#include <QVBoxLayout>

#include <openssl/objects.h>
#include <openssl/x509.h>

#include <cmath>
#include <memory>

namespace {

using Mark = ToolTable::Mark;
using Greetings::StartTls;

constexpr qsizetype MaximumGreeting = 1024 * 1024; // of a server that is asked who it is
constexpr int ConnectMs = 8000;
constexpr int ExpiresSoonDays = 30;

// Connects and says what comes before TLS. ready: TLS may start now.
void openForTls(ToolPlace *place, QObject *context, const QString &host, quint16 port, StartTls::Protocol protocol, const QString &name,
                std::function<void(QSslSocket *, const QString &error, const QString &greeting)> ready)
{
    openTcp(place, host, port, ConnectMs, context, [context, protocol, name, ready = std::move(ready)](QSslSocket *socket, const QString &error, double) {
        if (!socket) {
            ready(nullptr, error, {});
            return;
        }
        auto talk = std::make_shared<StartTls>(protocol, name);
        auto *guard = new QObject(context); // its connections, gone once TLS starts
        const auto end = [guard, socket, talk, ready](const QString &problem) {
            guard->deleteLater();
            socket->disconnect(guard);
            ready(problem.isEmpty() ? socket : nullptr, problem, talk->greeting());
        };
        const QByteArray first = talk->begin();
        if (talk->ready()) {
            end({});
            return;
        }
        QObject::connect(socket, &QSslSocket::readyRead, guard, [socket, talk, end] {
            const QByteArray answer = talk->feed(socket->readAll());
            if (!answer.isEmpty())
                socket->write(answer);
            if (talk->ready() || !talk->problem().isEmpty())
                end(talk->problem());
        });
        QObject::connect(socket, &QSslSocket::disconnected, guard, [end] { end(QStringLiteral("The server closed the connection before TLS started.")); });
        QTimer::singleShot(ConnectMs, guard, [end] { end(QStringLiteral("The server does not say what it should before TLS (another protocol?).")); });
        if (!first.isEmpty())
            socket->write(first);
    });
}

QString signatureName(const QSslCertificate &certificate)
{
    const QByteArray der = certificate.toDer();
    const auto *bytes = reinterpret_cast<const unsigned char *>(der.constData());
    X509 *native = d2i_X509(nullptr, &bytes, long(der.size()));
    const QString name = native ? QString::fromLatin1(OBJ_nid2ln(X509_get_signature_nid(native))) : QString();
    X509_free(native);
    return name;
}

QByteArray pemOf(const QList<QSslCertificate> &chain)
{
    QByteArray pem;
    for (const auto &certificate : chain)
        pem += certificate.toPem();
    return pem;
}

bool nameFits(const QStringList &names, const QString &host)
{
    for (const QString &name : names) {
        if (name.compare(host, Qt::CaseInsensitive) == 0)
            return true;
        if (name.startsWith(QStringLiteral("*.")) && host.section(QLatin1Char('.'), 1).compare(name.mid(2), Qt::CaseInsensitive) == 0
            && name.count(QLatin1Char('.')) > 1)
            return true;
        const QHostAddress a(name), b(host);
        if (!a.isNull() && a == b)
            return true;
    }
    return false;
}

QString named(const QSslCertificate &certificate, bool issuer = false)
{
    const QString name = issuer ? certificate.issuerDisplayName() : certificate.subjectDisplayName();
    return name.isEmpty() ? QStringLiteral("(no name)") : name;
}

// ---- Certificate check ----

class CertificatePage final : public ToolPage
{
public:
    CertificatePage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("certificate"), QStringLiteral("openssl s_client"), QStringLiteral("certificate"), QStringLiteral("What a server shows: HTTPS, mail, LDAP, RDP and others with TLS."),
                    QStringLiteral("tls ssl https x509 expiry chain cipher starttls openssl"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Check"));
        using P = StartTls::Protocol;
        mainHost("server");
        usePort(Greetings::startTlsPort(P::None));
        auto *row = options();
        m_start = addCombo(row, "starttls", {}, {{QStringLiteral("TLS at once"), int(P::None)}, {QStringLiteral("STARTTLS: SMTP"), int(P::Smtp)},
                                                 {QStringLiteral("STARTTLS: IMAP"), int(P::Imap)}, {QStringLiteral("STARTTLS: POP3"), int(P::Pop3)},
                                                 {QStringLiteral("STARTTLS: FTP"), int(P::Ftp)}, {QStringLiteral("STARTTLS: LDAP"), int(P::Ldap)},
                                                 {QStringLiteral("STARTTLS: XMPP"), int(P::Xmpp)}, {QStringLiteral("PostgreSQL"), int(P::PostgreSql)},
                                                 {QStringLiteral("RDP"), int(P::Rdp)}});
        connect(m_start, &QComboBox::currentIndexChanged, this, [this] { setUsualPort(Greetings::startTlsPort(P(m_start->currentData().toInt()))); });
        m_name = addEdit(row, "name", QStringLiteral("name"), QStringLiteral("the host's"));
        m_name->setToolTip(QStringLiteral("The name to ask for: another one than the host's, for a server with many sites"));
        m_versions = addCheck(row, "versions", QStringLiteral("Try every TLS version"), true);
        m_table = addTable({QStringLiteral("Check"), QStringLiteral("Result"), QStringLiteral("Detail")}, {150, 130, 400}, 3);
        m_chain = addTable({QStringLiteral("Chain"), QStringLiteral("Issued by"), QStringLiteral("Until")}, {260, 280, 100}, 1);
    }

protected:
    void start() override
    {
        const auto protocol = StartTls::Protocol(m_start->currentData().toInt());
        QString host;
        quint16 port = 0;
        if (!hostAndPort(&host, &port))
            return;
        QString problem;
        QString name = m_name->text().trimmed().isEmpty() ? host : ToolLogic::cleanHost(m_name->text(), &problem);
        if (name.isEmpty()) {
            setStatus(problem, true);
            return;
        }
        m_table->clear();
        m_chain->clear();
        m_rows.clear();
        auto *run = begin(QStringLiteral("Connecting to %1…").arg(host));
        m_left = 1 + (m_versions->isChecked() ? 4 : 0);
        m_failed.clear();
        m_verdict.clear();
        m_bad = m_soon = false;
        openForTls(place(), run, host, port, protocol, name, [this, run, name](QSslSocket *socket, const QString &error, const QString &greeting) {
            if (!greeting.isEmpty())
                put(0, QStringLiteral("Server"), QStringLiteral("Answers"), greeting, Mark::None);
            if (!socket) {
                m_failed = error;
                finish(error, true);
                return;
            }
            readCertificate(run, socket, name);
        });
        if (!m_versions->isChecked())
            return;
        int order = 20;
        for (const quint16 version : {Greetings::Tls13, Greetings::Tls12, Greetings::Tls11, Greetings::Tls10})
            tryVersion(run, host, port, protocol, name, version, order++);
    }

private:
    // Kept in this order, whatever comes first.
    void put(int order, const QString &check, const QString &result, const QString &detail, Mark mark)
    {
        m_table->addInOrder(m_rows, order, {check, result, detail}, mark);
    }
    void part()
    {
        if (--m_left == 0 && running())
            finish(m_failed.isEmpty() ? m_verdict : m_failed, m_bad || !m_failed.isEmpty() ? Mood::Bad : m_soon ? Mood::Doubtful : Mood::Good);
    }
    void readCertificate(QObject *run, QSslSocket *socket, const QString &name)
    {
        auto over = std::make_shared<bool>(false);
        const auto show = [this, socket, name, over](const QString &error) {
            if (std::exchange(*over, true))
                return;
            const auto chain = socket->peerCertificateChain();
            if (chain.isEmpty()) {
                m_failed = QStringLiteral("The certificate could not be read: %1").arg(error);
                put(1, QStringLiteral("Certificate"), QStringLiteral("Not shown"), error, Mark::Bad);
            } else {
                describe(chain, name, socket);
            }
            socket->abort();
            part();
        };
        connect(socket, &QSslSocket::sslErrors, run, [socket] { socket->ignoreSslErrors(); });
        connect(socket, &QSslSocket::encrypted, run, [show] { show({}); });
        connect(socket, &QSslSocket::errorOccurred, run, [show, socket] { show(socket->errorString()); });
        connect(socket, &QSslSocket::disconnected, run, [show] { show(QStringLiteral("the server closed the connection")); });
        QTimer::singleShot(ConnectMs, run, [show] { show(QStringLiteral("the server did not finish the handshake")); });
        socket->setPeerVerifyMode(QSslSocket::QueryPeer);
        socket->setPeerVerifyName(name);
        socket->startClientEncryption();
    }
    void describe(const QList<QSslCertificate> &chain, const QString &name, const QSslSocket *socket)
    {
        const auto &own = chain.constFirst();
        QStringList names;
        const auto alternatives = own.subjectAlternativeNames();
        for (auto it = alternatives.cbegin(); it != alternatives.cend(); ++it)
            names << it.value();
        if (names.isEmpty())
            names = own.subjectInfo(QSslCertificate::CommonName);
        const bool fits = nameFits(names, name);
        const auto now = QDateTime::currentDateTimeUtc();
        const qint64 left = now.daysTo(own.expiryDate());
        const bool expired = own.expiryDate() <= now, early = own.effectiveDate() > now;
        // For a name of its own, so a wrong name does not count here.
        QString ownName = names.value(0);
        if (ownName.startsWith(QStringLiteral("*.")))
            ownName.replace(0, 1, QStringLiteral("any"));
        const bool trusted = SystemTrust::isTrusted(pemOf(chain), fits ? name : ownName);
        const bool selfSigned = own.isSelfSigned();
        const auto key = own.publicKey();
        const bool rsa = key.algorithm() == QSsl::Rsa;
        const QString signature = signatureName(own);
        const bool weak = (rsa && key.length() < 2048) || signature.contains(QStringLiteral("sha1"), Qt::CaseInsensitive) || signature.contains(QStringLiteral("md5"), Qt::CaseInsensitive);
        const QString why = trusted ? QStringLiteral("by this computer's list of authorities")
            : expired ? QStringLiteral("it has expired") : early ? QStringLiteral("it is not valid yet")
            : selfSigned ? QStringLiteral("signed by itself, not by an authority")
            : weak ? QStringLiteral("its key or signature is too weak, or %1 is not in this computer's list").arg(named(chain.constLast(), true))
            : QStringLiteral("%1 is not in this computer's list, or the server leaves out a certificate between").arg(named(chain.constLast(), true));
        put(1, QStringLiteral("Trusted"), trusted ? QStringLiteral("Yes") : QStringLiteral("NO"), why, trusted ? Mark::Good : Mark::Bad);
        m_bad = !trusted || !fits;
        m_soon = left < 21;
        m_verdict = !trusted ? QStringLiteral("NOT trusted: %1.").arg(why) : !fits ? QStringLiteral("Trusted, but made out to another name.") : QStringLiteral("Trusted, for %1 more days.").arg(left);
        QString all = names.mid(0, 12).join(QStringLiteral(", "));
        if (names.size() > 12)
            all += QStringLiteral(" and %1 more").arg(names.size() - 12);
        put(2, QStringLiteral("Name"), fits ? QStringLiteral("Fits") : QStringLiteral("DOES NOT FIT"),
            fits ? all : QStringLiteral("asked for %1, made out to %2").arg(name, all), fits ? Mark::Good : Mark::Bad);
        put(3, QStringLiteral("Valid until"), expired ? QStringLiteral("EXPIRED") : early ? QStringLiteral("Not yet") : QStringLiteral("%1 days left").arg(left),
            QStringLiteral("%1 to %2").arg(own.effectiveDate().date().toString(Qt::ISODate), own.expiryDate().date().toString(Qt::ISODate)),
            expired || early ? Mark::Bad : left < ExpiresSoonDays ? Mark::Doubtful : Mark::Good);
        put(4, QStringLiteral("Key"), weak ? QStringLiteral("Weak") : QStringLiteral("Good"),
            QStringLiteral("%1 %2 bit, signed with %3").arg(rsa ? QStringLiteral("RSA") : key.algorithm() == QSsl::Ec ? QStringLiteral("EC") : QStringLiteral("other"))
                .arg(key.length()).arg(signature), weak ? Mark::Bad : Mark::Good);
        put(5, QStringLiteral("Fingerprint"), QStringLiteral("SHA-256"), QString::fromLatin1(own.digest(QCryptographicHash::Sha256).toHex(':')), Mark::None);
        if (socket->isEncrypted())
            put(6, QStringLiteral("Agreed with us"), socket->sessionProtocol() == QSsl::TlsV1_3 ? QStringLiteral("TLS 1.3") : QStringLiteral("TLS 1.2"), socket->sessionCipher().name(), Mark::None);
        for (const auto &certificate : chain) {
            const bool root = certificate.isSelfSigned();
            const bool over = certificate.expiryDate() <= now;
            m_chain->add({named(certificate), root ? QStringLiteral("itself") : named(certificate, true), certificate.expiryDate().date().toString(Qt::ISODate)}, over ? Mark::Bad : Mark::None, 2);
        }
    }
    void tryVersion(QObject *run, const QString &host, quint16 port, StartTls::Protocol protocol, const QString &name, quint16 version, int order)
    {
        const QString title = Greetings::tlsVersionName(version);
        const bool old = version < Greetings::Tls12;
        openForTls(place(), run, host, port, protocol, name, [this, run, name, version, title, old, order](QSslSocket *socket, const QString &error, const QString &) {
            if (!running())
                return;
            if (!socket) {
                put(order, title, QStringLiteral("Not known"), error, Mark::None);
                part();
                return;
            }
            auto data = std::make_shared<QByteArray>();
            auto over = std::make_shared<bool>(false);
            const auto done = [this, socket, title, old, order, over](const Greetings::TlsReply &reply) {
                if (std::exchange(*over, true))
                    return;
                if (reply.accepted)
                    put(order, title, QStringLiteral("Offered"), old ? reply.cipher + QStringLiteral(": old, should be switched off") : reply.cipher, old ? Mark::Doubtful : Mark::Good);
                else
                    put(order, title, QStringLiteral("Refused"), old ? QStringLiteral("as it should be") : reply.reason, old ? Mark::Good : Mark::None);
                socket->abort();
                part();
            };
            connect(socket, &QSslSocket::readyRead, run, [socket, data, version, done] {
                *data += socket->readAll();
                Greetings::TlsReply much;
                much.reason = QStringLiteral("the server sends no end of data");
                if (const auto reply = Greetings::readTlsReply(*data, version); reply.complete)
                    done(reply);
                else if (data->size() > MaximumGreeting)
                    done(much);
            });
            connect(socket, &QSslSocket::disconnected, run, [done] {
                Greetings::TlsReply reply;
                reply.reason = QStringLiteral("the server closed the connection");
                done(reply);
            });
            QTimer::singleShot(ConnectMs, run, [done] {
                Greetings::TlsReply reply;
                reply.reason = QStringLiteral("no answer");
                done(reply);
            });
            socket->write(Greetings::tlsHello(version, QHostAddress(name).isNull() ? name : QString()));
        });
    }

    QLineEdit *m_name;
    QComboBox *m_start;
    QCheckBox *m_versions;
    ToolTable *m_table, *m_chain;
    QList<int> m_rows;
    int m_left = 0;
    QString m_failed, m_verdict;
    bool m_bad = false, m_soon = false; // soon: it ends in less than three weeks
};

// ---- SSH server check ----

class SshServerPage final : public ToolPage
{
public:
    SshServerPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("sshcheck"), QStringLiteral("ssh-audit"), QStringLiteral("SSH server"), QStringLiteral("The server's version, its keys, and the methods it takes, weak ones marked. Nobody logs on."),
                    QStringLiteral("host key fingerprint algorithms ciphers kex keyscan audit"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Check"));
        mainHost("server");
        usePort(22);
        m_weak = addCheck(options(), "weak", QStringLiteral("Only what is weak"), false, QStringLiteral("Lists the methods that should be switched off, not all of them"));
        m_table = addTable({QStringLiteral("What"), QStringLiteral("Offered"), QStringLiteral("Remark")}, {140, 360, 260});
    }

protected:
    void start() override
    {
        QString host;
        quint16 port = 0;
        if (!hostAndPort(&host, &port))
            return;
        m_table->clear();
        m_weakCount = 0;
        auto *run = begin(QStringLiteral("Asking %1…").arg(host));
        talk(run, host, port, [this, run, host, port](QSslSocket *socket, const QByteArray &data, const QString &error) {
            const auto offer = Greetings::readSshOffer(data);
            if (!offer.complete && offer.problem.isEmpty() && error.isEmpty())
                return false;
            if (!offer.complete) {
                finish(offer.problem.isEmpty() ? error : offer.problem, true);
                return true;
            }
            socket->abort();
            m_table->add({QStringLiteral("Version"), offer.version.section(QLatin1Char('-'), 2), offer.version.startsWith(QStringLiteral("SSH-1")) ? QStringLiteral("also speaks SSH 1, which is broken") : QString()},
                         offer.version.startsWith(QStringLiteral("SSH-1")) ? Mark::Bad : Mark::None, 2);
            m_methodsAt = 1;
            list(QStringLiteral("Key exchange"), QStringLiteral("kex"), offer.keyExchange);
            list(QStringLiteral("Server key kinds"), QStringLiteral("key"), offer.hostKeys);
            list(QStringLiteral("Encryption"), QStringLiteral("cipher"), offer.ciphers);
            list(QStringLiteral("Integrity"), QStringLiteral("mac"), offer.macs);
            list(QStringLiteral("Compression"), QString(), offer.compression);
            keys(run, host, port, offer);
            return true;
        });
    }

private:
    // Says hello and hands over all that comes, until taken returns true.
    void talk(QObject *run, const QString &host, quint16 port, std::function<bool(QSslSocket *, const QByteArray &, const QString &error)> taken, const QByteArray &more = {})
    {
        openTcp(place(), host, port, ConnectMs, run, [run, taken = std::move(taken), more](QSslSocket *socket, const QString &error, double) {
            if (!socket) {
                taken(nullptr, {}, error);
                return;
            }
            auto data = std::make_shared<QByteArray>();
            auto over = std::make_shared<bool>(false);
            const auto tell = [socket, data, over, taken](const QString &problem) {
                *data += socket->readAll();
                // Set first: taken may close the socket, which tells again.
                if (std::exchange(*over, true))
                    return;
                *over = taken(socket, *data, problem) || !problem.isEmpty();
            };
            connect(socket, &QSslSocket::readyRead, run, [tell, data, socket] {
                tell(data->size() + socket->bytesAvailable() > MaximumGreeting ? QStringLiteral("The server sends more than any SSH server's greeting.") : QString());
            });
            connect(socket, &QSslSocket::disconnected, run, [tell] { tell(QStringLiteral("The server closed the connection.")); });
            QTimer::singleShot(ConnectMs, run, [tell] { tell(QStringLiteral("The server does not answer as SSH servers do.")); });
            socket->write(Greetings::sshHello() + more);
        });
    }
    void list(const QString &what, const QString &kind, const QStringList &methods)
    {
        for (const QString &method : methods) {
            // Signals between the programs, not methods.
            if (method.startsWith(QStringLiteral("ext-info-")) || method.startsWith(QStringLiteral("kex-strict-")))
                continue;
            const QString weakness = Greetings::sshWeakness(kind, method);
            m_weakCount += weakness.isEmpty() ? 0 : 1;
            if (weakness.isEmpty() && m_weak->isChecked())
                continue;
            m_table->add({what, method, weakness.isEmpty() ? QString() : QStringLiteral("weak: ") + weakness}, weakness.isEmpty() ? Mark::None : Mark::Doubtful, 2);
        }
        if (kind == QStringLiteral("kex") && !methods.contains(QStringLiteral("kex-strict-s-v00@openssh.com"))) {
            m_table->add({what, QStringLiteral("(no strict key exchange)"), QStringLiteral("open to the Terrapin attack (CVE-2023-48795)")}, Mark::Doubtful, 2);
            ++m_weakCount;
        }
    }
    void keys(QObject *run, const QString &host, quint16 port, const Greetings::SshOffer &offer)
    {
        // One of each kind: RSA keys are offered under several names.
        QStringList kinds;
        bool rsa = false;
        for (const QString &kind : offer.hostKeys) {
            const bool isRsa = kind == QStringLiteral("ssh-rsa") || kind.startsWith(QStringLiteral("rsa-sha2-"));
            if (kind.contains(QStringLiteral("-cert-")) || (isRsa && rsa))
                continue;
            rsa = rsa || isRsa;
            kinds << kind;
        }
        auto left = std::make_shared<int>(int(kinds.size()));
        const auto done = [this, left, host] {
            if (--*left > 0 || !running())
                return;
            finish(QStringLiteral("%1: %2.").arg(host, m_weakCount == 0 ? QStringLiteral("no weak methods") : QStringLiteral("%1 weak methods or gaps").arg(m_weakCount)), m_weakCount > 0 ? Mood::Doubtful : Mood::Good);
        };
        if (kinds.isEmpty()) {
            *left = 1;
            done();
        }
        for (const QString &kind : kinds) {
            const QByteArray request = Greetings::sshKeyRequest(offer, kind);
            if (request.isEmpty()) {
                QTimer::singleShot(0, run, done);
                continue;
            }
            talk(run, host, port, [this, kind, done](QSslSocket *socket, const QByteArray &data, const QString &error) {
                const auto key = Greetings::readSshKey(data);
                if (key.type.isEmpty() && error.isEmpty())
                    return false;
                if (!key.type.isEmpty()) {
                    const bool small = key.type == QStringLiteral("ssh-rsa") && key.bits < 2048;
                    auto *item = new ToolItem(QStringList{QStringLiteral("Key"), QStringLiteral("%1 %2").arg(key.type, key.fingerprint),
                                                          QStringLiteral("%1 bit%2").arg(key.bits).arg(small ? QStringLiteral(": too short") : QString())});
                    item->setToolTip(1, item->text(1));
                    m_table->insertTopLevelItem(m_methodsAt++, item);
                    ToolTable::mark(item, 2, small ? Mark::Bad : Mark::None);
                }
                if (socket)
                    socket->abort();
                done();
                return true;
            }, request);
        }
    }

    QCheckBox *m_weak;
    ToolTable *m_table;
    int m_weakCount = 0;
    int m_methodsAt = 1;
};

// ---- Mail domain check ----

class MailPage final : public ToolPage
{
public:
    MailPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("mail"), QStringLiteral("SPF, DKIM, DMARC"), QStringLiteral("mail domain"), QStringLiteral("Can a domain get mail, and can others tell its mail from forgeries?"),
                    QStringLiteral("mx spf dkim dmarc smtp mta-sts spam"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Check"));
        m_domain = mainEdit("domain", QStringLiteral("Domain:"), QStringLiteral("example.com, or a mail address"));
        m_port = usePort(25, QStringLiteral("The mail servers' port, when they are connected to"));
        auto *row = options();
        m_selector = addEdit(row, "selector", QStringLiteral("DKIM selector"), QStringLiteral("usual ones are tried"));
        m_selector->setToolTip(QStringLiteral("The s= in the DKIM-Signature line of a mail from there"));
        m_connect = addCheck(row, "connect", QStringLiteral("Connect to the mail servers"), false,
                             QStringLiteral("Says hello and looks at the certificate; sends no mail. Many providers block port 25 from homes."));
        m_port->setEnabled(false);
        connect(m_connect, &QCheckBox::toggled, m_port, &QWidget::setEnabled);
        m_dns = addEdit(moreRow(), "dns", QStringLiteral("DNS server"), QStringLiteral("the system's"));
        m_table = addTable({QStringLiteral("Check"), QStringLiteral("Result"), QStringLiteral("Detail")}, {170, 150, 420});
    }
    void setHost(const QString &host) override
    {
        if (!running() && QHostAddress(host).isNull())
            m_domain->setText(host);
    }

protected:
    void start() override
    {
        QString problem;
        m_name = ToolLogic::cleanHost(m_domain->text().section(QLatin1Char('@'), -1), &problem);
        if (m_name.isEmpty() || !QHostAddress(m_name).isNull()) {
            setStatus(problem.isEmpty() ? QStringLiteral("Enter a domain, not an address.") : problem, true);
            return;
        }
        m_table->clear();
        m_rows.clear();
        m_left = 1;
        m_bad = m_doubtful = 0;
        m_spfLookups = m_spfWaiting = 0;
        auto *run = begin(QStringLiteral("Asking about %1…").arg(m_name));
        look(run, m_name, Dns::MX, [this, run](const Dns::Message &message) { mailServers(run, message); });
        look(run, m_name, Dns::TXT, [this, run](const Dns::Message &message) { spf(run, message); });
        look(run, QStringLiteral("_dmarc.") + m_name, Dns::TXT, [this](const Dns::Message &message) { dmarc(message); });
        dkim(run);
        look(run, QStringLiteral("_mta-sts.") + m_name, Dns::TXT, [this](const Dns::Message &message) {
            const auto found = texts(message, "v=STSv1");
            put(50, QStringLiteral("MTA-STS"), found.isEmpty() ? QStringLiteral("None") : QStringLiteral("Yes"),
                found.isEmpty() ? QStringLiteral("others are not told to insist on encryption (optional)") : found.constFirst(), found.isEmpty() ? Mark::None : Mark::Good);
        });
        look(run, QStringLiteral("_smtp._tls.") + m_name, Dns::TXT, [this](const Dns::Message &message) {
            const auto found = texts(message, "v=TLSRPTv1");
            put(51, QStringLiteral("TLS reports"), found.isEmpty() ? QStringLiteral("None") : QStringLiteral("Yes"), found.isEmpty() ? QStringLiteral("(optional)") : found.constFirst(), found.isEmpty() ? Mark::None : Mark::Good);
        });
        part();
    }

private:
    void put(int order, const QString &check, const QString &result, const QString &detail, Mark mark)
    {
        m_bad += mark == Mark::Bad ? 1 : 0;
        m_doubtful += mark == Mark::Doubtful ? 1 : 0;
        m_table->addInOrder(m_rows, order, {check, result, detail}, mark);
    }
    void part()
    {
        if (--m_left > 0 || !running())
            return;
        finish(m_bad + m_doubtful == 0 ? QStringLiteral("%1: all well.").arg(m_name)
                                       : QStringLiteral("%1: %2 wrong, %3 could be better.").arg(m_name).arg(m_bad).arg(m_doubtful), m_bad > 0 ? Mood::Bad : m_doubtful > 0 ? Mood::Doubtful : Mood::Good);
    }
    void look(QObject *run, const QString &name, quint16 type, std::function<void(const Dns::Message &)> then)
    {
        ++m_left;
        Dns::Question question;
        question.server = m_dns->text().trimmed().isEmpty() ? Dns::systemServer(place()) : m_dns->text().trimmed();
        question.name = name;
        question.type = type;
        question.transport = QStringLiteral("udp");
        Dns::ask(place(), run, question, [this, then = std::move(then)](const Dns::Outcome &outcome) {
            if (!running())
                return;
            // "The name does not exist" is an answer; silence is none.
            if (!outcome.message.valid || (outcome.message.code != 0 && outcome.message.code != 3)) {
                finish(outcome.error.isEmpty() ? Dns::codeText(outcome.message.code) : outcome.error, true);
                return;
            }
            then(outcome.message);
            part();
        });
    }
    static QStringList texts(const Dns::Message &message, const char *start)
    {
        QStringList found;
        for (const auto &record : message.answers)
            if (record.type == Dns::TXT && record.text.trimmed().toLower().startsWith(QByteArray(start).toLower()))
                found << QString::fromUtf8(record.text);
        return found;
    }
    void mailServers(QObject *run, const Dns::Message &message)
    {
        QList<Dns::Record> servers;
        for (const auto &record : message.answers)
            if (record.type == Dns::MX)
                servers << record;
        std::sort(servers.begin(), servers.end(), [](const auto &a, const auto &b) { return a.preference < b.preference; });
        if (servers.isEmpty()) {
            put(0, QStringLiteral("Mail servers"), message.code == 3 ? QStringLiteral("No such domain") : QStringLiteral("None named"),
                message.code == 3 ? QString() : QStringLiteral("others then try %1 itself").arg(m_name), message.code == 3 ? Mark::Bad : Mark::Doubtful);
            return;
        }
        if (servers.size() == 1 && (servers[0].target == QStringLiteral(".") || servers[0].target.isEmpty())) {
            put(0, QStringLiteral("Mail servers"), QStringLiteral("No mail"), QStringLiteral("the domain says it takes no mail (RFC 7505)"), Mark::None);
            return;
        }
        int order = 0;
        for (const auto &server : std::as_const(servers)) {
            const int at = order++;
            const QString name = server.target, title = QStringLiteral("Mail server %1").arg(server.preference);
            look(run, name, Dns::A, [this, run, name, title, at](const Dns::Message &answer) {
                QStringList addresses;
                bool alias = false;
                for (const auto &record : answer.answers) {
                    if (record.type == Dns::A)
                        addresses << record.data;
                    alias = alias || record.type == Dns::CNAME;
                }
                if (addresses.isEmpty()) {
                    look(run, name, Dns::AAAA, [this, name, title, at](const Dns::Message &six) {
                        const bool found = std::any_of(six.answers.cbegin(), six.answers.cend(), [](const auto &record) { return record.type == Dns::AAAA; });
                        put(at, title, found ? QStringLiteral("IPv6 only") : QStringLiteral("NO ADDRESS"), name, found ? Mark::Doubtful : Mark::Bad);
                    });
                    return;
                }
                put(at, title, alias ? QStringLiteral("An alias") : QStringLiteral("Found"),
                    QStringLiteral("%1 (%2)%3").arg(name, addresses.join(QStringLiteral(", ")), alias ? QStringLiteral(": a mail server's name must not be an alias") : QString()),
                    alias ? Mark::Doubtful : Mark::Good);
                look(run, Dns::reverseName(QHostAddress(addresses.constFirst())), Dns::PTR, [this, run, at, address = addresses.constFirst()](const Dns::Message &back) {
                    QStringList names;
                    for (const auto &record : back.answers)
                        if (record.type == Dns::PTR)
                            names << record.target;
                    const QString title = QStringLiteral("Name of %1").arg(address);
                    if (names.isEmpty()) {
                        put(10 + at, title, QStringLiteral("None"), QStringLiteral("mail sent from it often counts as spam"), Mark::Doubtful);
                        return;
                    }
                    // Receivers look whether that name leads back to it.
                    look(run, names.constFirst(), Dns::A, [this, title, at, address, names](const Dns::Message &forth) {
                        const bool same = std::any_of(forth.answers.cbegin(), forth.answers.cend(), [&](const auto &record) { return record.type == Dns::A && record.data == address; });
                        put(10 + at, title, same ? QStringLiteral("Yes") : QStringLiteral("Does not fit"),
                            same ? names.join(QStringLiteral(", ")) : QStringLiteral("%1, which does not lead back to it: mail sent from it often counts as spam").arg(names.constFirst()),
                            same ? Mark::Good : Mark::Doubtful);
                    });
                });
                if (m_connect->isChecked())
                    greet(run, name, addresses.constFirst(), 20 + at);
            });
        }
    }
    void greet(QObject *run, const QString &name, const QString &address, int order)
    {
        ++m_left;
        openForTls(place(), run, address, quint16(m_port->value()), StartTls::Protocol::Smtp, name, [this, run, name, order](QSslSocket *socket, const QString &error, const QString &greeting) {
            if (!running())
                return;
            const QString title = QStringLiteral("Hello to %1").arg(name);
            if (!socket) {
                put(order, title, greeting.isEmpty() ? QStringLiteral("No answer") : QStringLiteral("Not encrypted"), greeting.isEmpty() ? error : greeting + QStringLiteral("; ") + error, greeting.isEmpty() ? Mark::Bad : Mark::Doubtful);
                part();
                return;
            }
            auto over = std::make_shared<bool>(false);
            const auto show = [this, socket, name, order, title, greeting, over](const QString &problem) {
                if (std::exchange(*over, true))
                    return;
                const auto chain = socket->peerCertificateChain();
                const bool trusted = !chain.isEmpty() && SystemTrust::isTrusted(pemOf(chain), name);
                put(order, title, chain.isEmpty() ? QStringLiteral("TLS failed") : trusted ? QStringLiteral("Encrypted") : QStringLiteral("Own certificate"),
                    chain.isEmpty() ? problem : QStringLiteral("%1; certificate of %2 until %3").arg(greeting, named(chain.constFirst()), chain.constFirst().expiryDate().date().toString(Qt::ISODate)),
                    trusted ? Mark::Good : chain.isEmpty() ? Mark::Bad : Mark::Doubtful);
                socket->abort();
                part();
            };
            connect(socket, &QSslSocket::encrypted, run, [show] { show({}); });
            connect(socket, &QSslSocket::sslErrors, run, [socket] { socket->ignoreSslErrors(); });
            connect(socket, &QSslSocket::errorOccurred, run, [show, socket] { show(socket->errorString()); });
            QTimer::singleShot(ConnectMs, run, [show] { show(QStringLiteral("no answer")); });
            socket->setPeerVerifyMode(QSslSocket::QueryPeer);
            socket->setPeerVerifyName(name);
            socket->startClientEncryption();
        });
    }
    void spf(QObject *run, const Dns::Message &message)
    {
        const auto found = texts(message, "v=spf1");
        if (found.isEmpty()) {
            put(30, QStringLiteral("SPF (who may send)"), QStringLiteral("None"), QStringLiteral("anyone can send mail in this domain's name"), Mark::Bad);
            return;
        }
        if (found.size() > 1) {
            put(30, QStringLiteral("SPF (who may send)"), QStringLiteral("%1 records").arg(found.size()), QStringLiteral("only one may exist: receivers ignore them all"), Mark::Bad);
            return;
        }
        const QString text = found.constFirst();
        const bool open = text.contains(QRegularExpression(QStringLiteral("(^|\\s)\\+?all\\b")));
        const bool redirected = text.contains(QStringLiteral("redirect="));
        const bool closed = text.contains(QRegularExpression(QStringLiteral("[-~]all\\b"))) || redirected;
        put(30, QStringLiteral("SPF (who may send)"), open ? QStringLiteral("Everyone may") : closed ? QStringLiteral("Yes") : QStringLiteral("Without an end"),
            text, open ? Mark::Bad : closed ? Mark::Good : Mark::Doubtful);
        // Counted when all are in: more than ten questions make it void.
        m_spfNames = {m_name};
        countSpf(run, text);
        checkSpf();
    }
    void countSpf(QObject *run, const QString &text)
    {
        for (QString term : text.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            term.remove(QRegularExpression(QStringLiteral("^[+?~-]")));
            const QString kind = term.section(QRegularExpression(QStringLiteral("[:=/]")), 0, 0).toLower();
            if (kind == QStringLiteral("include") || kind == QStringLiteral("redirect")) {
                ++m_spfLookups;
                const QString name = term.section(QRegularExpression(QStringLiteral("[:=]")), 1);
                // Names with macros differ from mail to mail.
                if (name.contains(QLatin1Char('%')) || m_spfNames.contains(name) || m_spfNames.size() > 30)
                    continue;
                m_spfNames << name;
                ++m_spfWaiting;
                look(run, name, Dns::TXT, [this, run](const Dns::Message &message) {
                    --m_spfWaiting;
                    for (const QString &inner : texts(message, "v=spf1"))
                        countSpf(run, inner);
                    checkSpf();
                });
            } else if (kind == QStringLiteral("a") || kind == QStringLiteral("mx") || kind == QStringLiteral("ptr") || kind == QStringLiteral("exists")) {
                ++m_spfLookups;
            }
        }
    }
    void checkSpf()
    {
        if (m_spfWaiting > 0)
            return;
        put(31, QStringLiteral("SPF lookups"), QStringLiteral("%1 of 10").arg(m_spfLookups), m_spfLookups > 10 ? QStringLiteral("too many: receivers take the record as broken") : QString(),
            m_spfLookups > 10 ? Mark::Bad : Mark::Good);
    }
    void dmarc(const Dns::Message &message)
    {
        const auto found = texts(message, "v=DMARC1");
        const QString title = QStringLiteral("DMARC (what if forged)");
        if (found.isEmpty()) {
            put(32, title, QStringLiteral("None"), QStringLiteral("receivers are not told what to do with forged mail"), Mark::Bad);
            return;
        }
        static const QRegularExpression policy(QStringLiteral("[;\\s]p\\s*=\\s*(\\w+)"));
        const QString action = policy.match(found.constFirst()).captured(1).toLower();
        const bool none = action == QStringLiteral("none") || action.isEmpty();
        put(32, title, found.size() > 1 ? QStringLiteral("%1 records").arg(found.size()) : none ? QStringLiteral("Only watched") : action == QStringLiteral("reject") ? QStringLiteral("Refused") : QStringLiteral("To spam"),
            found.join(QStringLiteral(" | ")), found.size() > 1 ? Mark::Bad : none ? Mark::Doubtful : Mark::Good);
    }
    void dkim(QObject *run)
    {
        const QString typed = m_selector->text().trimmed();
        const QStringList selectors = !typed.isEmpty() ? QStringList{typed}
                                                       : QStringList{QStringLiteral("default"), QStringLiteral("google"), QStringLiteral("selector1"), QStringLiteral("selector2"),
                                                                     QStringLiteral("k1"), QStringLiteral("s1"), QStringLiteral("mail"), QStringLiteral("dkim")};
        auto left = std::make_shared<int>(int(selectors.size()));
        auto any = std::make_shared<bool>(false);
        for (const QString &selector : selectors) {
            look(run, selector + QStringLiteral("._domainkey.") + m_name, Dns::TXT, [this, selector, left, any, typed](const Dns::Message &message) {
                for (const auto &record : message.answers) {
                    static const QRegularExpression key(QStringLiteral("(?:^|[;\\s])p\\s*=\\s*([A-Za-z0-9+/=\\s]*)"));
                    const auto match = key.match(QString::fromUtf8(record.text));
                    if (record.type != Dns::TXT || !match.hasMatch())
                        continue;
                    *any = true;
                    const QByteArray value = QByteArray::fromBase64(match.captured(1).toLatin1());
                    const bool ed = record.text.contains("k=ed25519");
                    const QSslKey parsed(value, QSsl::Rsa, QSsl::Der, QSsl::PublicKey);
                    const bool isShort = !ed && !parsed.isNull() && parsed.length() < 1024;
                    put(33, QStringLiteral("DKIM key \"%1\"").arg(selector), value.isEmpty() ? QStringLiteral("Withdrawn") : isShort ? QStringLiteral("Too short") : QStringLiteral("Yes"),
                        ed ? QStringLiteral("Ed25519") : parsed.isNull() ? QString::fromUtf8(record.text) : QStringLiteral("RSA %1 bit").arg(parsed.length()),
                        value.isEmpty() || isShort ? Mark::Bad : Mark::Good);
                }
                if (--*left == 0 && !*any)
                    put(33, QStringLiteral("DKIM (signatures)"), typed.isEmpty() ? QStringLiteral("Not known") : QStringLiteral("None"),
                        typed.isEmpty() ? QStringLiteral("not under the usual names; enter the selector from a mail (s= in DKIM-Signature)") : QStringLiteral("no key under \"%1\"").arg(selector),
                        typed.isEmpty() ? Mark::None : Mark::Bad);
            });
        }
    }

    QLineEdit *m_domain, *m_selector, *m_dns;
    QCheckBox *m_connect;
    QSpinBox *m_port;
    ToolTable *m_table;
    QString m_name;
    QList<int> m_rows;
    int m_left = 0, m_bad = 0, m_doubtful = 0;
    int m_spfLookups = 0, m_spfWaiting = 0;
    QStringList m_spfNames;
};

// ---- Time server check ----

class TimePage final : public ToolPage
{
public:
    TimePage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("time"), QStringLiteral("ntpdate"), QStringLiteral("time server"), QStringLiteral("Does a time server (NTP) answer, and how far off is this computer's clock?"),
                    QStringLiteral("ntp sntp clock offset stratum chrony"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Check"));
        mainEdit("server", QStringLiteral("Host:"), QStringLiteral("host name or IP address"), QStringLiteral("pool.ntp.org"));
        usePort(123);
        m_count = addSpin(options(), "count", QStringLiteral("ask"), 1, 20, 4, QStringLiteral(" times"));
        m_table = addTable({QStringLiteral("#"), QStringLiteral("Our clock"), QStringLiteral("Way there and back"), QStringLiteral("Level"), QStringLiteral("Takes its time from"), QStringLiteral("Server's time")},
                           {40, 170, 140, 70, 170, 190});
    }

protected:
    void start() override
    {
        QString host;
        quint16 port = 0;
        if (!hostAndPort(&host, &port))
            return;
        m_table->clear();
        m_best = 1e9;
        m_got = 0;
        auto *run = begin(QStringLiteral("Asking %1…").arg(host));
        ToolTasks::resolve(run, host, 0, [this, run, port](const QHostAddress &address, const QString &error) {
            if (address.isNull())
                finish(error, true);
            else
                ask(run, address, port, 1);
        });
    }

private:
    // Seconds since 1900 and their fraction, as NTP writes them.
    static double readStamp(const QByteArray &data, int at)
    {
        quint64 value = 0;
        for (int i = 0; i < 8; ++i)
            value = value << 8 | quint8(data.at(at + i));
        return double(value >> 32) - 2208988800.0 + double(value & 0xffffffff) / 4294967296.0;
    }
    void ask(QObject *run, const QHostAddress &address, quint16 port, int number)
    {
        auto *socket = new QUdpSocket(run);
        QByteArray packet(48, '\0');
        packet[0] = char(0x23); // version 4, a client
        // A random mark instead of our time: it comes back, and says nothing.
        for (int i = 40; i < 48; ++i)
            packet[i] = char(QRandomGenerator::system()->bounded(256));
        const double sent = double(QDateTime::currentMSecsSinceEpoch()) / 1000;
        auto clock = std::make_shared<QElapsedTimer>();
        clock->start();
        const auto next = [this, run, address, port, number, socket](const QString &error) {
            socket->disconnect();
            socket->deleteLater();
            if (!error.isEmpty())
                m_table->add({QString::number(number), error}, Mark::Bad, 1);
            if (number < m_count->value()) {
                QTimer::singleShot(300, run, [this, run, address, port, number] { ask(run, address, port, number + 1); });
                return;
            }
            if (m_got == 0) {
                finish(QStringLiteral("%1 does not answer as a time server.").arg(address.toString()), true);
                return;
            }
            const double off = std::abs(m_offset);
            finish(off < 0.001 ? QStringLiteral("This computer's clock is right (less than 1 ms off).")
                               : QStringLiteral("This computer's clock is %1 %2 (± %3).").arg(text(off), m_offset > 0 ? QStringLiteral("behind") : QStringLiteral("ahead"), millisecondsText(m_best * 500)),
                   off > 1);
        };
        connect(socket, &QUdpSocket::errorOccurred, run, [next, socket] { next(socket->errorString()); });
        connect(socket, &QUdpSocket::readyRead, run, [this, socket, packet, sent, clock, number, next] {
            QByteArray data(int(qMax<qint64>(48, socket->pendingDatagramSize())), '\0');
            const auto size = socket->readDatagram(data.data(), data.size());
            const double took = double(clock->nsecsElapsed()) / 1e9;
            if (size < 48 || data.mid(24, 8) != packet.mid(40, 8))
                return; // not an answer to this question
            const int level = quint8(data.at(1));
            const QByteArray source = data.mid(12, 4);
            if (level == 0) {
                next(QStringLiteral("The server refuses: %1").arg(QString::fromLatin1(source)));
                return;
            }
            if ((quint8(data.at(0)) >> 6) == 3) {
                next(QStringLiteral("The server's own clock is not set"));
                return;
            }
            const double received = readStamp(data, 32), answered = readStamp(data, 40);
            const double delay = qMax(0.0, took - (answered - received));
            const double offset = ((received - sent) + (answered - (sent + took))) / 2;
            ++m_got;
            if (delay < m_best) {
                m_best = delay;
                m_offset = offset;
            }
            QString from = QString::fromLatin1(source).remove(QLatin1Char('\0'));
            if (level > 1)
                from = QHostAddress(quint32(quint8(source.at(0))) << 24 | quint32(quint8(source.at(1))) << 16 | quint32(quint8(source.at(2))) << 8 | quint8(source.at(3))).toString();
            m_table->add({QString::number(number), std::abs(offset) < 0.001 ? QStringLiteral("right") : text(std::abs(offset)) + (offset > 0 ? QStringLiteral(" behind") : QStringLiteral(" ahead")),
                          millisecondsText(delay * 1000), QString::number(level), from,
                          QDateTime::fromMSecsSinceEpoch(qint64(answered * 1000)).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))},
                         std::abs(offset) > 1 ? Mark::Doubtful : Mark::Good, 1);
            next({});
        });
        QTimer::singleShot(3000, socket, [next] { next(QStringLiteral("no answer")); });
        socket->connectToHost(address, port);
        socket->write(packet);
    }
    static QString text(double seconds)
    {
        return seconds < 1 ? millisecondsText(seconds * 1000) : seconds < 120 ? QStringLiteral("%1 s").arg(seconds, 0, 'f', 1) : QStringLiteral("%1 min").arg(qRound(seconds / 60));
    }

    QSpinBox *m_count;
    ToolTable *m_table;
    double m_best = 0, m_offset = 0;
    int m_got = 0;
};

// ---- SNMP ----

class SnmpPage final : public ToolPage
{
public:
    SnmpPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("snmp"), QStringLiteral("snmpwalk, snmpget"), QStringLiteral("SNMP"), QStringLiteral("Reads what switches, printers and servers say about themselves. Changes nothing."),
                    QStringLiteral("snmpget snmpwalk oid mib community switch printer"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Read"));
        mainHost();
        usePort(161);
        auto *row = options();
        m_oid = addEdit(row, "oid", QStringLiteral("read"), QStringLiteral("1.3.6.1.2.1.1, or a name such as system, ifTable, sysDescr.0"), QStringLiteral("system"));
        m_action = addCombo(row, "action", {}, {{QStringLiteral("All below it"), QStringLiteral("walk")}, {QStringLiteral("One value"), QStringLiteral("get")}});
        m_version = addCombo(row, "version", QStringLiteral("version"), {{QStringLiteral("2c"), 2}, {QStringLiteral("1"), 1}, {QStringLiteral("3"), 3}});
        // One of two rows in the same place: the versions log on differently.
        auto *access = new QStackedWidget(this);
        moreRow()->addWidget(access);
        auto *simple = new QWidget(access), *secure = new QWidget(access);
        auto *simpleRow = new QHBoxLayout(simple), *secureRow = new QHBoxLayout(secure);
        simpleRow->setContentsMargins(0, 0, 0, 0);
        secureRow->setContentsMargins(0, 0, 0, 0);
        m_community = addEdit(simpleRow, "community", QStringLiteral("Community:"), {}, QStringLiteral("public"));
        m_user = addEdit(secureRow, "user", QStringLiteral("User:"), {});
        m_auth = addCombo(secureRow, "auth", {}, {{QStringLiteral("No password"), int(Snmp::Auth::None)}, {QStringLiteral("SHA-1"), int(Snmp::Auth::Sha1)}, {QStringLiteral("SHA-224"), int(Snmp::Auth::Sha224)},
                                                  {QStringLiteral("SHA-256"), int(Snmp::Auth::Sha256)}, {QStringLiteral("SHA-384"), int(Snmp::Auth::Sha384)}, {QStringLiteral("SHA-512"), int(Snmp::Auth::Sha512)}, {QStringLiteral("MD5"), int(Snmp::Auth::Md5)}});
        m_authPassword = addEdit(secureRow, "authpassword", {}, QStringLiteral("password"));
        m_encrypt = addCombo(secureRow, "encrypt", {}, {{QStringLiteral("Not encrypted"), false}, {QStringLiteral("AES-128"), true}});
        m_encryptPassword = addEdit(secureRow, "encryptpassword", {}, QStringLiteral("its password"));
        m_authPassword->setEchoMode(QLineEdit::Password);
        m_encryptPassword->setEchoMode(QLineEdit::Password);
        access->addWidget(simple);
        access->addWidget(secure);
        access->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        const auto update = [this, access] {
            access->setCurrentIndex(m_version->currentData().toInt() == 3 ? 1 : 0);
            const bool auth = m_auth->currentData().toInt() != 0;
            m_authPassword->setEnabled(auth);
            m_encrypt->setEnabled(auth);
            m_encryptPassword->setEnabled(auth && m_encrypt->currentData().toBool());
        };
        for (auto *combo : {m_version, m_auth, m_encrypt})
            connect(combo, &QComboBox::currentIndexChanged, this, update);
        update();
        m_table = addTable({QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("Value"), QStringLiteral("OID")}, {190, 80, 330, 190});
    }

protected:
    void start() override
    {
        QString host;
        quint16 port = 0;
        if (!hostAndPort(&host, &port))
            return;
        const QString oid = Snmp::oidFromText(m_oid->text());
        if (oid.isEmpty()) {
            setStatus(QStringLiteral("\"%1\" is not an OID (1.3.6.1…) or a name known here.").arg(m_oid->text().trimmed()), true);
            return;
        }
        Snmp::Settings settings;
        settings.version = m_version->currentData().toInt();
        settings.community = m_community->text().toUtf8();
        settings.user = m_user->text().toUtf8();
        settings.auth = Snmp::Auth(m_auth->currentData().toInt());
        settings.authPassword = m_authPassword->text().toUtf8();
        settings.encrypt = m_encrypt->currentData().toBool();
        settings.encryptPassword = m_encryptPassword->text().toUtf8();
        if (settings.version == 3 && settings.user.isEmpty()) {
            setStatus(QStringLiteral("SNMP 3 needs a user."), true);
            return;
        }
        if (settings.version == 3 && settings.auth != Snmp::Auth::None && (settings.authPassword.size() < 8 || (settings.encrypt && settings.encryptPassword.size() < 8))) {
            setStatus(QStringLiteral("SNMP 3 passwords have at least 8 characters."), true);
            return;
        }
        m_table->clear();
        m_client = std::make_shared<Snmp::Client>(settings);
        m_walk = m_action->currentData() == QStringLiteral("walk");
        m_root = oid;
        m_at = oid;
        m_retried = false;
        auto *run = begin(QStringLiteral("Asking %1…").arg(host));
        ToolTasks::resolve(run, host, 0, [this, run, port](const QHostAddress &address, const QString &error) {
            if (address.isNull()) {
                finish(error, true);
                return;
            }
            m_socket = new QUdpSocket(run);
            m_socket->connectToHost(address, port);
            m_timer = new QTimer(run);
            m_timer->setSingleShot(true);
            connect(m_timer, &QTimer::timeout, run, [this] {
                if (++m_tries < 3) {
                    m_socket->write(m_packet);
                    m_timer->start(2000);
                    return;
                }
                finish(m_table->topLevelItemCount() > 0 ? QStringLiteral("The agent stopped answering.")
                                                        : QStringLiteral("No answer: no SNMP there, a firewall, or another community."), true);
            });
            const QString refused = QStringLiteral("Nothing listens for SNMP there, on port %1.").arg(port);
            connect(m_socket, &QUdpSocket::errorOccurred, run, [this, refused] {
                finish(m_socket->error() == QAbstractSocket::ConnectionRefusedError ? refused : m_socket->errorString(), true);
            });
            connect(m_socket, &QUdpSocket::readyRead, run, [this, refused, heard = false]() mutable {
                if (!heard && !m_socket->hasPendingDatagrams()) { // woken by a refusal, which Qt keeps to itself
                    finish(refused, true);
                    return;
                }
                heard = true;
                while (running() && m_socket->hasPendingDatagrams()) {
                    QByteArray data(int(m_socket->pendingDatagramSize()), '\0');
                    m_socket->readDatagram(data.data(), data.size());
                    take(data);
                }
            });
            m_id = int(QRandomGenerator::system()->bounded(1, 0x3fffffff));
            send();
        });
    }

private:
    void send()
    {
        ++m_id;
        m_asking = m_client->known();
        m_packet = m_asking ? m_client->request(m_id, m_at, m_walk) : m_client->discovery(m_id);
        m_tries = 0;
        m_socket->write(m_packet);
        m_timer->start(2000);
    }
    void take(const QByteArray &data)
    {
        QString problem;
        const auto response = m_client->parse(data, &problem);
        if (!response.valid) {
            finish(problem, true);
            return;
        }
        if (!m_asking) {
            if (m_client->known())
                send();
            else
                finish(QStringLiteral("The agent did not say who it is (no SNMP 3?)."), true);
            return;
        }
        if (response.report) {
            // Its clock moved on since it introduced itself: once more.
            if (response.problem.contains(QStringLiteral("clock")) && !std::exchange(m_retried, true))
                send();
            else
                finish(response.problem, true);
            return;
        }
        if (response.requestId != m_id)
            return;
        // SNMP 1 says "no such name" at the end of its list.
        if (response.error != 0) {
            const bool atEnd = m_walk && response.error == 2 && m_table->topLevelItemCount() > 0;
            finish(atEnd ? count() : QStringLiteral("The agent says: %1.").arg(Snmp::errorText(response.error)), !atEnd);
            return;
        }
        const auto value = response.values.value(0);
        const bool inside = value.oid == m_root || value.oid.startsWith(m_root + QLatin1Char('.'));
        if (value.end || (m_walk && !inside) || value.oid.isEmpty()) {
            if (m_walk && m_table->topLevelItemCount() == 0 && !m_root.isEmpty()) {
                // Nothing below: perhaps it is a value itself.
                m_walk = false;
                m_at = m_root;
                send();
                return;
            }
            finish(m_table->topLevelItemCount() > 0 ? count() : QStringLiteral("The agent has nothing there (%1).").arg(value.text.isEmpty() ? QStringLiteral("no such object") : value.text), m_table->topLevelItemCount() == 0);
            return;
        }
        m_table->add({Snmp::oidName(value.oid), value.type, value.text, value.oid});
        // An agent that goes back would keep us forever.
        if (!m_walk || m_table->full() || value.oid == m_at) {
            finish(m_walk && m_table->full() ? QStringLiteral("%1 There may be more: the table is full (Preferences → Tools → Limits).").arg(count()) : count());
            return;
        }
        m_at = value.oid;
        if (m_table->topLevelItemCount() % 50 == 0)
            setStatus(QStringLiteral("%1 values…").arg(m_table->topLevelItemCount()));
        send();
    }
    QString count() const { return m_table->topLevelItemCount() == 1 ? QStringLiteral("1 value.") : QStringLiteral("%1 values.").arg(m_table->topLevelItemCount()); }

    QLineEdit *m_oid, *m_community, *m_user, *m_authPassword, *m_encryptPassword;
    QComboBox *m_action, *m_version, *m_auth, *m_encrypt;
    ToolTable *m_table;
    std::shared_ptr<Snmp::Client> m_client;
    QUdpSocket *m_socket = nullptr;
    QTimer *m_timer = nullptr;
    QByteArray m_packet;
    QString m_root, m_at;
    int m_id = 0, m_tries = 0;
    bool m_walk = false, m_asking = false, m_retried = false;
};

}

namespace ToolPages {
ToolPage *certificate(ToolPlace *place, QWidget *parent) { return new CertificatePage(place, parent); }
ToolPage *sshServer(ToolPlace *place, QWidget *parent) { return new SshServerPage(place, parent); }
ToolPage *mailDomain(ToolPlace *place, QWidget *parent) { return new MailPage(place, parent); }
ToolPage *timeServer(ToolPlace *place, QWidget *parent) { return new TimePage(place, parent); }
ToolPage *snmp(ToolPlace *place, QWidget *parent) { return new SnmpPage(place, parent); }
}

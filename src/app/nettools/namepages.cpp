// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Network Tools, "Names and addresses": DNS lookup, whois, my addresses,
// subnet calculator.

#include "dnsclient.h"
#include "networktables.h"
#include "programreaders.h"
#include "toollogic.h"
#include "toolpage.h"
#include "toolpreferences.h"
#include "tooltasks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QNetworkInterface>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QSslSocket>
#include <QTimer>
#include <QVBoxLayout>

#include <memory>

namespace {

using Mark = ToolTable::Mark;

// ---- DNS lookup ----

const std::pair<const char *, const char *> PublicServers[] = {{"1.1.1.1", "Cloudflare"}, {"8.8.8.8", "Google"}, {"9.9.9.9", "Quad9"}};

class DnsPage final : public ToolPage
{
public:
    DnsPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("dns"), QStringLiteral("dig, nslookup"), QStringLiteral("DNS lookup"), QStringLiteral("Asks a DNS server directly, like dig. The same on Linux, Windows and macOS."),
                    QStringLiteral("dig nslookup host name server record mx txt reverse dnssec"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Look up"));
        m_name = mainHost("name", QStringLiteral("Name:"), QStringLiteral("example.com, or an IP address for its name"));
        m_port = usePort(UsualPort, QStringLiteral("The DNS server's port"));
        auto *row = options();
        QList<QPair<QString, QVariant>> types{{QStringLiteral("All common"), QString()}};
        for (const char *type : {"A", "AAAA", "CNAME", "MX", "NS", "TXT", "SOA", "SRV", "PTR", "CAA", "HTTPS", "SVCB", "NAPTR", "TLSA", "SSHFP", "DS", "DNSKEY", "RRSIG", "NSEC", "ANY"})
            types << qMakePair(QString::fromLatin1(type), QVariant(QString::fromLatin1(type)));
        m_type = addCombo(row, "record", {}, types);
        m_type->setEditable(true);
        m_type->setToolTip(QStringLiteral("Any other type by its number: TYPE65"));
        m_type->setMaximumWidth(130);
        m_server = addCombo(row, "server", QStringLiteral("from"), {});
        m_server->setEditable(true);
        m_server->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_transport = addCombo(row, "transport", QStringLiteral("over"), {{QStringLiteral("UDP"), QStringLiteral("udp")}, {QStringLiteral("TCP"), QStringLiteral("tcp")},
                                                                          {QStringLiteral("TLS"), QStringLiteral("tls")}});
        connect(m_transport, &QComboBox::currentIndexChanged, this, [this] { setUsualPort(m_transport->currentData() == QStringLiteral("tls") ? UsualTlsPort : UsualPort); });
        row = moreRow();
        m_trace = addCheck(row, "trace", QStringLiteral("Trace from the root"), false, QStringLiteral("Asks the root servers, then whoever they name, down to the answer"));
        m_compare = addCheck(row, "compare", QStringLiteral("Compare servers"), false,
                             QStringLiteral("Asks this server and three public ones (Cloudflare, Google, Quad9) the same"));
        row->addStretch();
        connect(m_trace, &QCheckBox::toggled, this, [this](bool on) { if (on) m_compare->setChecked(false); });
        connect(m_compare, &QCheckBox::toggled, this, [this](bool on) { if (on) m_trace->setChecked(false); });
        m_table = addTable({QStringLiteral("Name"), QStringLiteral("Type"), QStringLiteral("Lives"), QStringLiteral("Answer"), QStringLiteral("From")}, {190, 70, 75, 300, 120});
        fillServers();
    }

protected:
    void updatePlace() override { fillServers(); }
    void start() override
    {
        QString name = m_name->text().trimmed();
        if (name.isEmpty()) {
            setStatus(QStringLiteral("Enter a name or an IP address."), true);
            return;
        }
        QList<quint16> types;
        const QString chosen = m_type->currentText().trimmed();
        if (const QHostAddress address(name); !address.isNull()) {
            name = Dns::reverseName(address);
            types << Dns::PTR;
        } else if (m_type->currentIndex() == 0 && chosen == m_type->itemText(0)) {
            types << Dns::A << Dns::AAAA << Dns::CNAME << Dns::MX << Dns::NS << Dns::TXT << Dns::SOA << Dns::CAA << Dns::HTTPS;
        } else if (const quint16 type = Dns::typeFromName(chosen); type != 0) {
            types << type;
        } else {
            setStatus(QStringLiteral("\"%1\" is not a record type.").arg(chosen), true);
            return;
        }
        m_table->clear();
        m_table->setColumnHidden(4, !m_trace->isChecked() && !m_compare->isChecked());
        auto *run = begin(QStringLiteral("Asking…"));
        if (m_trace->isChecked()) {
            const QString root = QStringLiteral("198.41.0.4"); // a.root-servers.net
            trace(run, {root}, QStringLiteral("the root"), name, types.size() > 1 ? quint16(Dns::A) : types.constFirst(), 0);
        } else if (m_compare->isChecked()) {
            compare(run, name, types.size() > 1 ? quint16(Dns::A) : types.constFirst());
        } else {
            lookUp(run, name, types);
        }
    }

private:
    static constexpr int UsualPort = 53, UsualTlsPort = 853;
    // "name:port", "1.2.3.4:port" or "[::1]:port", not an IPv6 address.
    static bool hasPort(const QString &server)
    {
        return QHostAddress(server).isNull() && server.contains(QLatin1Char(':'));
    }
    QString server() const
    {
        const int index = m_server->currentIndex();
        return index >= 0 && m_server->currentText() == m_server->itemText(index) ? m_server->itemData(index).toString() : m_server->currentText().trimmed();
    }
    void fillServers()
    {
        const QString before = m_server->count() > 0 ? m_server->currentText() : QString();
        const bool own = !before.isEmpty() && m_server->findText(before) < 0;
        const int index = m_server->currentIndex();
        m_server->clear();
        const QString system = Dns::systemServer(place());
        m_server->addItem(place()->remote() ? QStringLiteral("%1's own (%2)").arg(place()->name(), system.isEmpty() ? QStringLiteral("not known") : system)
                                            : QStringLiteral("The system's (%1)").arg(system.isEmpty() ? QStringLiteral("not known") : system), system);
        for (const auto &[address, name] : PublicServers)
            m_server->addItem(QStringLiteral("%1 (%2)").arg(QLatin1String(address), QLatin1String(name)), QString::fromLatin1(address));
        if (own)
            m_server->setEditText(before);
        else
            m_server->setCurrentIndex(qMax(0, index));
    }
    Dns::Question question(const QString &server, const QString &name, quint16 type) const
    {
        Dns::Question question;
        question.server = server;
        // Another port than usual; one written at the server goes before it.
        if (m_port->value() > 0 && m_port->value() != usualPort() && server == this->server() && !hasPort(server))
            question.server = (server.contains(QLatin1Char(':')) ? QStringLiteral("[%1]:%2") : QStringLiteral("%1:%2")).arg(server).arg(m_port->value());
        question.name = name;
        question.type = type;
        question.transport = m_transport->currentData().toString();
        return question;
    }
    void lookUp(QObject *run, const QString &name, const QList<quint16> &types)
    {
        struct State
        {
            QMap<int, Dns::Outcome> outcomes;
            QSet<QString> shown;
        };
        auto state = std::make_shared<State>();
        const QString from = server();
        for (int index = 0; index < types.size(); ++index) {
            Dns::ask(place(), run, question(from, name, types[index]), [this, state, index, types, from](const Dns::Outcome &outcome) {
                state->outcomes.insert(index, outcome);
                if (state->outcomes.size() < types.size() || !running())
                    return;
                // In the order of the types, whatever came first.
                bool isSigned = false, verified = true;
                int answers = 0, code = 0;
                double slowest = 0;
                QString error, transport, note;
                for (const auto &one : std::as_const(state->outcomes)) {
                    if (!one.message.valid) {
                        error = one.error;
                        continue;
                    }
                    transport = one.transport;
                    note = one.note;
                    slowest = qMax(slowest, one.milliseconds);
                    code = qMax(code, one.message.code);
                    verified = verified && one.message.verified;
                    for (const auto &record : one.message.answers) {
                        if (record.type == Dns::RRSIG && !types.contains(quint16(Dns::RRSIG)) && !types.contains(quint16(Dns::ANY))) {
                            isSigned = true;
                            continue;
                        }
                        const QString key = record.name + QLatin1Char('\t') + QString::number(record.type) + QLatin1Char('\t') + record.data;
                        if (state->shown.contains(key))
                            continue;
                        state->shown.insert(key);
                        m_table->add({record.name, Dns::typeName(record.type), Dns::lifeText(record.ttl), record.data, from});
                        ++answers;
                    }
                }
                if (transport.isEmpty()) {
                    finish(error, true);
                    return;
                }
                QString text = code != 0 && answers == 0 ? Dns::codeText(code)
                               : answers == 0 ? QStringLiteral("The name exists, but has no such record")
                                              : QStringLiteral("%1 answers").arg(answers);
                text += QStringLiteral(" (%1 from %2 over %3").arg(millisecondsText(slowest), from, transport);
                text += (note.isEmpty() ? QString() : QStringLiteral(", ") + note) + QLatin1Char(')');
                if (answers > 0)
                    text += verified ? QStringLiteral(". DNSSEC: signed, checked by the server")
                            : isSigned ? QStringLiteral(". DNSSEC: signed, not checked by this server") : QStringLiteral(". DNSSEC: not signed");
                finish(text, code != 0 && answers == 0);
            });
        }
    }
    void compare(QObject *run, const QString &name, quint16 type)
    {
        QStringList servers{server()};
        for (const auto &[address, ignored] : PublicServers)
            if (!servers.contains(QLatin1String(address)))
                servers << QString::fromLatin1(address);
        struct State
        {
            QMap<int, Dns::Outcome> outcomes;
        };
        auto state = std::make_shared<State>();
        for (int index = 0; index < servers.size(); ++index) {
            Dns::ask(place(), run, question(servers[index], name, type), [this, state, index, servers, name, type](const Dns::Outcome &outcome) {
                state->outcomes.insert(index, outcome);
                if (state->outcomes.size() < servers.size() || !running())
                    return;
                QStringList first;
                bool haveFirst = false;
                int different = 0, silent = 0;
                for (auto it = state->outcomes.cbegin(); it != state->outcomes.cend(); ++it) {
                    const auto &message = it->message;
                    if (!message.valid) {
                        m_table->add({name, Dns::typeName(type), QString(), it->error, servers[it.key()]}, Mark::Bad, 3);
                        ++silent;
                        continue;
                    }
                    QStringList values;
                    quint32 life = 0;
                    for (const auto &record : message.answers) {
                        if (record.type != type)
                            continue;
                        values << record.data;
                        life = record.ttl;
                    }
                    values.sort();
                    if (!haveFirst)
                        first = values;
                    haveFirst = true;
                    const bool same = values == first;
                    different += same ? 0 : 1;
                    m_table->add({name, Dns::typeName(type), values.isEmpty() ? QString() : Dns::lifeText(life),
                                  values.isEmpty() ? (message.code ? Dns::codeText(message.code) : QStringLiteral("no such record")) : values.join(QStringLiteral("; ")),
                                  servers[it.key()]}, same ? Mark::None : Mark::Doubtful, 3);
                }
                finish(different > 0 ? QStringLiteral("%1 of %2 servers answer differently: a recent change, or answers by place.").arg(different).arg(servers.size() - silent)
                                     : QStringLiteral("%1 servers answer the same%2.").arg(servers.size() - silent).arg(silent ? QStringLiteral(", %1 not at all").arg(silent) : QString()),
                       !haveFirst ? Mood::Bad : different > 0 ? Mood::Doubtful : Mood::Good);
            });
        }
    }
    void trace(QObject *run, const QStringList &servers, const QString &zone, const QString &name, quint16 type, int depth)
    {
        if (servers.isEmpty() || depth > 12) {
            finish(depth > 12 ? QStringLiteral("Sent on too often: the name's servers point in circles.") : QStringLiteral("No server of %1 answers.").arg(zone), true);
            return;
        }
        auto ask = question(servers.constFirst(), name, type);
        ask.recursion = false;
        if (ask.transport == QStringLiteral("tls"))
            ask.transport = QStringLiteral("tcp"); // these servers do not speak TLS
        setStatus(QStringLiteral("Asking %1 (%2)…").arg(servers.constFirst(), zone));
        Dns::ask(place(), run, ask, [this, run, servers, zone, name, type, depth](const Dns::Outcome &outcome) {
            const auto &message = outcome.message;
            const QString from = servers.constFirst();
            if (!message.valid) {
                m_table->add({zone, QString(), QString(), outcome.error, from}, Mark::Doubtful, 3);
                trace(run, servers.mid(1), zone, name, type, depth);
                return;
            }
            int answers = 0;
            for (const auto &record : message.answers) {
                if (record.type == Dns::RRSIG && type != Dns::RRSIG)
                    continue;
                m_table->add({record.name, Dns::typeName(record.type), Dns::lifeText(record.ttl), record.data, from}, Mark::Good, 3);
                ++answers;
            }
            if (answers > 0 || message.code != 0) {
                finish(answers > 0 ? QStringLiteral("Answered after %1 steps, by %2.").arg(depth + 1).arg(from) : QStringLiteral("%1 (said by %2)").arg(Dns::codeText(message.code), from), answers == 0);
                return;
            }
            QStringList names, addresses;
            QString next;
            for (const auto &record : message.authority) {
                if (record.type != Dns::NS)
                    continue;
                next = record.name;
                names << record.target;
                m_table->add({record.name, QStringLiteral("NS"), Dns::lifeText(record.ttl), record.data, from});
            }
            if (names.isEmpty()) {
                finish(QStringLiteral("The name exists, but has no such record (said by %1).").arg(from), true);
                return;
            }
            for (const auto &record : message.additional)
                if (record.type == Dns::A && names.contains(record.name, Qt::CaseInsensitive))
                    addresses << record.data;
            // Without addresses along: the servers by their names.
            trace(run, addresses.isEmpty() ? names : addresses, next == QStringLiteral(".") ? QStringLiteral("the root") : next, name, type, depth + 1);
        });
    }

    QLineEdit *m_name;
    QComboBox *m_type, *m_server, *m_transport;
    QSpinBox *m_port;
    QCheckBox *m_trace, *m_compare;
    ToolTable *m_table;
};

// ---- Whois ----

constexpr qsizetype MaximumAnswer = 1024 * 1024; // of a whois server

class WhoisPage final : public ToolPage
{
public:
    WhoisPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("whois"), QStringLiteral("whois"), {}, QStringLiteral("Who a domain, an address or an AS number belongs to, asked from its registry."),
                    QStringLiteral("domain owner registrar expiry asn"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Look up"));
        m_query = mainHost("query", QStringLiteral("Name:"), QStringLiteral("example.com, 192.0.2.1 or AS64500"));
        m_port = usePort(43, QStringLiteral("The port of the server asked first"));
        auto *row = options();
        m_server = addEdit(row, "server", QStringLiteral("server"), QStringLiteral("found by itself, beginning at whois.iana.org"));
        m_follow = addCheck(row, "follow", QStringLiteral("Go on to the registrar"), true, QStringLiteral("Asks the servers named in the answers too"));
        m_facts = addTable({QStringLiteral("What"), QStringLiteral("Answer")}, {170, 400}, 1);
        m_text = addText("answer", true, 2);
    }

protected:
    void start() override
    {
        QString query = m_query->text().trimmed();
        static const QRegularExpression as(QStringLiteral("^(AS)?\\d+$"), QRegularExpression::CaseInsensitiveOption);
        if (as.match(query).hasMatch()) {
            query = query.toUpper();
            if (!query.startsWith(QStringLiteral("AS")))
                query.prepend(QStringLiteral("AS"));
        } else {
            QString problem;
            query = ToolLogic::cleanHost(query, &problem);
            if (query.isEmpty()) {
                setStatus(problem, true);
                return;
            }
        }
        QString server = m_server->text().trimmed();
        m_text->clear();
        m_facts->clear();
        m_known.clear();
        m_asked.clear();
        auto *run = begin(QStringLiteral("Asking…"));
        askServer(run, server.isEmpty() ? QStringLiteral("whois.iana.org") : server, query);
    }

private:
    void askServer(QObject *run, const QString &server, const QString &query)
    {
        QString host, problem;
        quint16 port = 0;
        if (!ToolLogic::splitHostPort(server, m_asked.isEmpty() ? quint16(m_port->value()) : quint16(usualPort()), &host, &port, &problem)) {
            finish(problem, true);
            return;
        }
        m_asked << server.toLower() + QLatin1Char(' ') + query;
        setStatus(QStringLiteral("Asking %1…").arg(server));
        openTcp(place(), host, port, 10000, run, [this, run, server, host, query](QSslSocket *socket, const QString &error, double) {
            if (!socket) {
                end(QStringLiteral("%1: %2").arg(server, error));
                return;
            }
            // Some registries want it said their way.
            QString line = query;
            if (host == QStringLiteral("whois.denic.de"))
                line = QStringLiteral("-T dn,ace ") + query;
            else if (host == QStringLiteral("whois.jprs.jp"))
                line = query + QStringLiteral("/e");
            else if (host == QStringLiteral("whois.arin.net") && !QHostAddress(query).isNull())
                line = QStringLiteral("n + ") + query;
            auto answer = std::make_shared<QByteArray>();
            auto over = std::make_shared<bool>(false);
            const auto done = [this, run, server, query, answer, over, socket] {
                if (std::exchange(*over, true))
                    return;
                socket->disconnect(run);
                *answer += socket->readAll();
                QString text = QString::fromUtf8(answer->left(MaximumAnswer));
                if (answer->size() > MaximumAnswer)
                    text += QStringLiteral("\n(The server said more than 1 MB; the rest is left out.)");
                take(run, server, query, text);
            };
            connect(socket, &QSslSocket::readyRead, run, [socket, answer, done] {
                *answer += socket->readAll();
                if (answer->size() > MaximumAnswer)
                    done();
            });
            connect(socket, &QSslSocket::disconnected, run, done);
            QTimer::singleShot(15000, run, done);
            socket->write(line.toUtf8() + "\r\n");
        });
    }
    void take(QObject *run, const QString &server, const QString &query, const QString &text)
    {
        QString shown = QStringLiteral("== %1 ==\n%2\n").arg(server, QString(text).remove(QLatin1Char('\r')).trimmed());
        // Only the lines the box keeps: laying out the others first took longer
        // than all the rest.
        qsizetype from = shown.size();
        for (int left = m_text->maximumBlockCount(); left > 0 && from > 0; --left)
            from = shown.lastIndexOf(QLatin1Char('\n'), from - 1);
        if (m_text->maximumBlockCount() > 0 && from > 0)
            shown.remove(0, from + 1);
        m_text->appendPlainText(shown);
        // A name below the registered one: try without its first part.
        static const QRegularExpression none(QStringLiteral("no match|not found|no entries found|no data found|status:\\s*free|nothing found"), QRegularExpression::CaseInsensitiveOption);
        const auto parts = query.split(QLatin1Char('.'));
        if (parts.size() > 2 && QHostAddress(query).isNull() && none.match(text.left(2000)).hasMatch() && !m_asked.contains(server.toLower() + QLatin1Char(' ') + query.section(QLatin1Char('.'), 1))) {
            askServer(run, server, query.section(QLatin1Char('.'), 1));
            return;
        }
        static const QRegularExpression referral(QStringLiteral("^\\s*(?:refer|whois|Registrar WHOIS Server|ReferralServer|WHOIS Server):[ \\t]*(?:r?whois://)?([A-Za-z0-9.:-]+)"),
                                                 QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
        if (const auto match = referral.match(text); match.hasMatch() && (m_follow->isChecked() || m_asked.size() == 1)) {
            const QString next = match.captured(1);
            // The start server only knows whom to ask; the rest is "go on".
            const bool first = server == QStringLiteral("whois.iana.org");
            if ((first || m_follow->isChecked()) && m_asked.size() < 6 && !m_asked.contains(next.toLower() + QLatin1Char(' ') + query)) {
                if (!first)
                    facts(text);
                askServer(run, next, query);
                return;
            }
        }
        facts(text);
        end({});
    }
    void facts(const QString &text)
    {
        static const std::pair<const char *, const char *> keys[] = {
            {"Domain", "Domain Name|domain"}, {"Registrar", "Registrar|registrar name"}, {"Registered", "Creation Date|created|Registered on|RegDate|registered"},
            {"Changed", "Updated Date|last-modified|changed|Updated|modified"}, {"Expires", "Registry Expiry Date|Registrar Registration Expiration Date|Expiry Date|Expiration Date|expires|paid-till"},
            {"Status", "Domain Status|status"}, {"Name server", "Name Server|nserver|Nameservers"}, {"DNSSEC", "DNSSEC"}, {"Holder", "Registrant Organization|OrgName|org-name|owner|holder"},
            {"Network", "NetName|netname"}, {"Addresses", "NetRange|inetnum|inet6num|CIDR"}, {"AS", "ASName|as-name|ASNumber|aut-num"}, {"Country", "Registrant Country|Country|country"},
            {"Report abuse to", "Registrar Abuse Contact Email|OrgAbuseEmail|abuse-mailbox"}};
        for (const auto &[label, names] : keys) {
            const QRegularExpression line(QStringLiteral("^\\s*(?:%1):[ \\t]*(\\S.*)$").arg(QLatin1String(names)),
                                          QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
            for (auto it = line.globalMatch(text); it.hasNext();) {
                const QString value = it.next().captured(1).trimmed();
                const QString what = QString::fromLatin1(label);
                // Looked up, not searched for in the table: an answer can have
                // tens of thousands of lines, and that took minutes.
                const QString key = what + QLatin1Char('\n') + value.toCaseFolded();
                if (m_known.contains(key))
                    continue;
                m_known.insert(key);
                m_facts->add({what, value});
            }
        }
    }
    void end(const QString &error)
    {
        QStringList servers;
        for (const QString &asked : std::as_const(m_asked))
            servers << asked.section(QLatin1Char(' '), 0, 0);
        servers.removeDuplicates();
        m_text->moveCursor(QTextCursor::Start);
        if (!error.isEmpty() && m_text->toPlainText().isEmpty())
            finish(error, true);
        else
            finish(QStringLiteral("Answered by %1.").arg(servers.join(QStringLiteral(", then "))) + (error.isEmpty() ? QString() : QLatin1Char(' ') + error), !error.isEmpty());
    }

    QLineEdit *m_query, *m_server;
    QSpinBox *m_port;
    QCheckBox *m_follow;
    ToolTable *m_facts;
    QSet<QString> m_known; // what m_facts has been given
    QPlainTextEdit *m_text;
    QStringList m_asked;
};

// ---- My addresses ----

class AddressesPage final : public ToolPage
{
public:
    AddressesPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("addresses"), QStringLiteral("ip addr, ifconfig"), QStringLiteral("my addresses"), QStringLiteral("The network cards, their addresses, and how the internet sees this computer."),
                    QStringLiteral("ip ifconfig ipconfig public external gateway mac interface"), Runs::Programs}, place, parent)
    {
        setStartText(QStringLiteral("Show"));
        m_public = mainList("public", QStringLiteral("Service:"));
        for (const auto &[text, value] : ToolPreferences::publicAddressServices())
            m_public->addItem(text, value);
        m_public->setToolTip(QStringLiteral("That service then sees your address, as every website does. Your own: name@DNS server"));
        const QString saved = ToolPreferences::load().publicAddress;
        if (const int index = m_public->findData(saved); index >= 0)
            m_public->setCurrentIndex(index);
        else
            m_public->setEditText(saved);
        m_table = addTable({QStringLiteral("Card"), QStringLiteral("Address"), QStringLiteral("Reaches"), QStringLiteral("MAC address"), QStringLiteral("Packet"), QStringLiteral("Remark")},
                           {130, 250, 110, 140, 70, 100});
    }
    Fitness fitness() const override { return needs({QStringLiteral("ip")}, {}); }

protected:
    void start() override
    {
        m_table->clear();
        auto *run = begin(QStringLiteral("Looking…"));
        if (!place()->remote()) {
            QList<InterfaceEntry> entries;
            for (const auto &card : QNetworkInterface::allInterfaces()) {
                for (const auto &address : card.addressEntries()) {
                    InterfaceEntry entry;
                    entry.name = card.humanReadableName();
                    QHostAddress plain = address.ip();
                    plain.setScopeId({});
                    entry.address = plain.toString();
                    entry.prefix = address.prefixLength();
                    entry.mac = card.hardwareAddress().toLower();
                    entry.mtu = card.maximumTransmissionUnit();
                    entry.up = card.flags().testFlag(QNetworkInterface::IsUp);
                    entries << entry;
                }
            }
            QString ignored;
            show(run, entries, NetworkTables::routes(&ignored));
            return;
        }
        auto text = std::make_shared<QString>();
        auto *program = new ServerProgram(place(), run);
        connect(program, &ServerProgram::finished, run, [this, run](int, const QString &output, const QString &error) {
            if (!error.isEmpty()) {
                finish(error, true);
                return;
            }
            const auto halves = output.split(QStringLiteral("== routes\n"));
            show(run, ProgramOutput::readInterfaces(halves.value(0)), ProgramOutput::readRoutes(halves.value(1)));
        });
        program->startScript(QStringLiteral("ip -o addr; ip -o link; echo '== routes'; ip route; ip -6 route"));
    }

private:
    void show(QObject *run, const QList<InterfaceEntry> &entries, const QList<RouteEntry> &routes)
    {
        QSet<QString> gateways;
        for (const auto &entry : entries) {
            const QHostAddress address(entry.address);
            const QString reach = address.isLoopback() ? QStringLiteral("itself") : address.isLinkLocal() ? QStringLiteral("this link")
                                  : address.isPrivateUse() || address.isUniqueLocalUnicast() ? QStringLiteral("private") : QStringLiteral("internet");
            m_table->add({entry.name, QStringLiteral("%1/%2").arg(entry.address).arg(entry.prefix), reach, entry.mac, entry.mtu > 0 ? QString::number(entry.mtu) : QString(),
                          entry.up ? QString() : QStringLiteral("switched off")}, entry.up && !address.isLoopback() ? Mark::None : Mark::Quiet);
        }
        for (const auto &route : routes) {
            if (route.destination != QStringLiteral("default") || route.gateway.isEmpty() || gateways.contains(route.gateway))
                continue;
            gateways.insert(route.gateway);
            m_table->add({route.card, route.gateway, QStringLiteral("gateway"), QString(), QString(), QStringLiteral("the way out")});
        }
        const auto servers = place()->remote() ? place()->dnsServers() : NetworkTables::dnsServers();
        for (const QString &server : servers)
            m_table->add({QString(), server, QStringLiteral("DNS server")});
        const QString chosen = m_public->currentIndex() >= 0 && m_public->currentText() == m_public->itemText(m_public->currentIndex())
                                   ? m_public->currentData().toString() : m_public->currentText().trimmed();
        auto preferences = ToolPreferences::load();
        if (preferences.publicAddress != chosen) {
            preferences.publicAddress = chosen;
            ToolPreferences::save(preferences);
        }
        const QString found = QStringLiteral("%1 addresses.").arg(entries.size());
        if (chosen.isEmpty()) {
            finish(found + QStringLiteral(" The public address was not asked for."));
            return;
        }
        Dns::Question question;
        question.transport = QStringLiteral("udp");
        question.type = Dns::TXT;
        if (chosen == QStringLiteral("cloudflare")) {
            question.server = QStringLiteral("1.1.1.1");
            question.name = QStringLiteral("whoami.cloudflare");
            question.chaos = true;
        } else if (chosen == QStringLiteral("google")) {
            question.server = QStringLiteral("216.239.32.10"); // ns1.google.com
            question.name = QStringLiteral("o-o.myaddr.l.google.com");
        } else if (chosen == QStringLiteral("opendns")) {
            question.server = QStringLiteral("208.67.222.222");
            question.name = QStringLiteral("myip.opendns.com");
            question.type = Dns::A;
        } else {
            question.name = chosen.section(QLatin1Char('@'), 0, 0);
            question.server = chosen.section(QLatin1Char('@'), 1);
        }
        setStatus(QStringLiteral("Asking for the public address…"));
        Dns::ask(place(), run, question, [this, found, own = entries](const Dns::Outcome &outcome) {
            for (const auto &record : outcome.message.answers) {
                const QString address = record.type == Dns::TXT ? QString::fromLatin1(record.text) : record.data;
                if (QHostAddress(address).isNull())
                    continue;
                const bool direct = std::any_of(own.cbegin(), own.cend(), [&](const InterfaceEntry &entry) { return entry.address == address; });
                m_table->insertTopLevelItem(0, new ToolItem(QStringList{QStringLiteral("Internet"), address, QStringLiteral("public"), QString(), QString(),
                                                                       direct ? QStringLiteral("one of our own") : QStringLiteral("behind a router")}));
                ToolTable::mark(m_table->topLevelItem(0), 1, Mark::Good);
                finish(found + QStringLiteral(" The internet sees %1.").arg(address));
                return;
            }
            finish(found + QStringLiteral(" The public address is not known: %1").arg(outcome.error.isEmpty() ? QStringLiteral("no answer to that name.") : outcome.error), true);
        });
    }

    QComboBox *m_public;
    ToolTable *m_table;
};

// ---- Subnet calculator ----

class SubnetPage final : public ToolPage
{
public:
    SubnetPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("subnet"), QStringLiteral("ipcalc"), QStringLiteral("subnet calculator"), QStringLiteral("What an IPv4 or IPv6 network holds, and how it divides."),
                    QStringLiteral("cidr netmask mask prefix broadcast split ipcalc"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Calculate"));
        m_text = mainEdit("address", QStringLiteral("Address:"), QStringLiteral("10.0.0.5/22, 10.0.0.5 255.255.252.0 or 2001:db8::/48"));
        auto *row = options();
        m_split = addCheck(row, "split", QStringLiteral("Divide into networks of /"), false);
        m_prefix = addSpin(row, "prefix", {}, 0, 128, 24);
        m_table = addTable({QStringLiteral("What"), QStringLiteral("Value")}, {170, 400}, 3);
        m_parts = addTable({QStringLiteral("Network"), QStringLiteral("First computer"), QStringLiteral("Last computer")}, {200, 200, 200}, 2);
        startsAtOnce();
        connect(m_text, &QLineEdit::textChanged, this, [this] { start(); });
        connect(m_split, &QCheckBox::toggled, this, [this] { start(); });
        connect(m_prefix, &QSpinBox::valueChanged, this, [this] { start(); });
        m_prefix->setEnabled(false);
        connect(m_split, &QCheckBox::toggled, m_prefix, &QWidget::setEnabled);
    }

protected:
    void start() override
    {
        m_table->clear();
        m_parts->clear();
        if (m_text->text().trimmed().isEmpty()) {
            setStatus({});
            return;
        }
        QString problem, total;
        for (const auto &[name, value] : ToolLogic::subnet(m_text->text(), &problem))
            m_table->add({name, value});
        if (!problem.isEmpty() || !m_split->isChecked()) {
            setStatus(problem, !problem.isEmpty());
            return;
        }
        const auto parts = ToolLogic::splitSubnet(m_text->text(), m_prefix->value(), 1024, &total, &problem);
        for (const QString &part : parts) {
            QString ignored, first, last;
            for (const auto &[name, value] : ToolLogic::subnet(part, &ignored)) {
                first = name == QStringLiteral("First computer") ? value : first;
                last = name == QStringLiteral("Last computer") ? value : last;
            }
            m_parts->add({part, first, last});
        }
        setStatus(!problem.isEmpty() ? problem
                                     : QStringLiteral("%1 networks of /%2%3").arg(total).arg(m_prefix->value())
                                           .arg(parts.size() == 1024 ? QStringLiteral(", the first 1024 listed") : QString()), !problem.isEmpty());
    }

private:
    QLineEdit *m_text;
    QCheckBox *m_split;
    QSpinBox *m_prefix;
    ToolTable *m_table, *m_parts;
};

}

namespace ToolPages {
ToolPage *dnsLookup(ToolPlace *place, QWidget *parent) { return new DnsPage(place, parent); }
ToolPage *whois(ToolPlace *place, QWidget *parent) { return new WhoisPage(place, parent); }
ToolPage *myAddresses(ToolPlace *place, QWidget *parent) { return new AddressesPage(place, parent); }
ToolPage *subnet(ToolPlace *place, QWidget *parent) { return new SubnetPage(place, parent); }
}

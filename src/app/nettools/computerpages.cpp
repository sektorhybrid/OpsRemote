// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Network Tools, "This computer" (or "On <server>"): open ports, ARP table
// and routes.

#include "networktables.h"
#include "programreaders.h"
#include "toolpage.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace {

using Mark = ToolTable::Mark;

// Every line of a list the user may filter by.
bool fits(const QStringList &cells, const QString &wanted)
{
    if (wanted.isEmpty())
        return true;
    for (const QString &cell : cells)
        if (cell.contains(wanted, Qt::CaseInsensitive))
            return true;
    return false;
}

class OpenPortsPage final : public ToolPage
{
public:
    OpenPortsPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("openports"), QStringLiteral("ss, netstat"), QStringLiteral("open ports"), QStringLiteral("Which programs listen for connections, and which are connected."),
                    QStringLiteral("netstat ss lsof listening process pid socket"), Runs::Programs}, place, parent)
    {
        setStartText(QStringLiteral("List"));
        m_find = mainEdit("find", QStringLiteral("Find:"), QStringLiteral("everything, or only a port, a program or an address"));
        m_connected = addCheck(options(), "connected", QStringLiteral("Connections too"), false, QStringLiteral("Off: only ports that wait for connections"));
        m_table = addTable({QStringLiteral("Port"), QStringLiteral("Protocol"), QStringLiteral("On address"), QStringLiteral("Program"), QStringLiteral("Process"), QStringLiteral("State"), QStringLiteral("Connected with")},
                           {70, 80, 190, 160, 80, 120, 180});
        m_table->setSortingEnabled(true);
        m_table->sortByColumn(0, Qt::AscendingOrder);
        connect(m_find, &QLineEdit::textChanged, this, [this] { fill(); });
        connect(m_connected, &QCheckBox::toggled, this, [this] { fill(); });
    }
    Fitness fitness() const override
    {
        if (!place()->remote() || place()->checking() || !place()->problem().isEmpty() || place()->has(QStringLiteral("ss")) || place()->has(QStringLiteral("netstat")))
            return needs({QStringLiteral("ss"), QStringLiteral("netstat")}, QStringLiteral("%1 has no ss: %2 is used instead, which shows the same."));
        Fitness fitness;
        fitness.instead = QStringLiteral("%1 has neither ss nor netstat: the system's own lists are read instead, without the programs' names.").arg(place()->name());
        return fitness;
    }

protected:
    void updatePlace() override
    {
        if (running())
            return;
        m_entries.clear();
        m_loaded = false;
        fill();
    }
    void start() override
    {
        auto *run = begin(QStringLiteral("Looking…"));
        if (!place()->remote()) {
            QString remark;
            const auto entries = NetworkTables::sockets(&remark);
            loaded(entries, remark);
            return;
        }
        const bool ss = place()->has(QStringLiteral("ss")), netstat = place()->has(QStringLiteral("netstat"));
        auto *program = new ServerProgram(place(), run);
        connect(program, &ServerProgram::finished, run, [this, ss, netstat](int, const QString &output, const QString &error) {
            if (!error.isEmpty()) {
                finish(error, true);
                return;
            }
            auto entries = ss || netstat ? ProgramOutput::readSockets(output) : ProgramOutput::readProcSockets(output);
            bool unnamed = false;
            for (auto &entry : entries) {
                entry.pid = qMax<qint64>(0, entry.pid); // else a number of the kernel's
                unnamed = unnamed || entry.program.isEmpty();
            }
            loaded(entries, unnamed && (ss || netstat) ? QStringLiteral("Programs of other users are not named.") : QString());
        });
        program->startScript(ss ? QStringLiteral("ss -tunap") : netstat ? QStringLiteral("netstat -tunap 2> /dev/null || netstat -tuna")
                                                                       : QStringLiteral("for f in tcp tcp6 udp udp6; do echo \"== $f\"; cat /proc/net/$f 2> /dev/null; done"));
    }

private:
    void loaded(const QList<SocketEntry> &entries, const QString &remark)
    {
        m_entries = entries;
        m_remark = remark;
        m_loaded = true;
        fill();
        finish(status());
    }
    QString status() const
    {
        return QStringLiteral("%1 shown. %2").arg(m_table->topLevelItemCount()).arg(m_remark).trimmed();
    }
    void fill()
    {
        m_table->clear();
        m_table->setColumnHidden(5, !m_connected->isChecked());
        m_table->setColumnHidden(6, !m_connected->isChecked());
        QSet<QString> seen;
        for (const auto &entry : std::as_const(m_entries)) {
            const bool waits = entry.remotePort == 0 && (entry.state.isEmpty() || entry.state == QStringLiteral("LISTEN"));
            if (!waits && !m_connected->isChecked())
                continue;
            const bool any = entry.address == QStringLiteral("0.0.0.0") || entry.address == QStringLiteral("::");
            const QStringList cells{QString::number(entry.port), entry.protocol, any ? QStringLiteral("all (%1)").arg(entry.address) : entry.address, entry.program,
                                    entry.pid > 0 ? QString::number(entry.pid) : QString(), waits ? QStringLiteral("waits") : entry.state.toLower().replace(QLatin1Char('_'), QLatin1Char(' ')),
                                    entry.remotePort > 0 ? QStringLiteral("%1 port %2").arg(entry.remote).arg(entry.remotePort) : QString()};
            const QString key = cells.join(QLatin1Char('\t'));
            if (seen.contains(key) || !fits(cells, m_find->text().trimmed()))
                continue;
            seen.insert(key);
            m_table->add(cells);
        }
        if (m_loaded && !running())
            setStatus(status());
    }

    QLineEdit *m_find;
    QCheckBox *m_connected;
    ToolTable *m_table;
    QList<SocketEntry> m_entries;
    QString m_remark;
    bool m_loaded = false;
};

class RoutesPage final : public ToolPage
{
public:
    RoutesPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("routes"), QStringLiteral("ip route, arp"), QStringLiteral("routes, neighbours"), QStringLiteral("The neighbours known by their hardware addresses, and which way packets take."),
                    QStringLiteral("arp ndp neighbour gateway route mac ip"), Runs::Programs}, place, parent)
    {
        setStartText(QStringLiteral("List"));
        m_find = mainEdit("find", QStringLiteral("Find:"), QStringLiteral("everything, or only an address, a MAC address or a network card"));
        m_neighbours = addTable({QStringLiteral("Neighbour"), QStringLiteral("MAC address"), QStringLiteral("Card"), QStringLiteral("State")}, {260, 160, 130, 150});
        m_neighbours->setSortingEnabled(true);
        m_neighbours->sortByColumn(0, Qt::AscendingOrder);
        m_routes = addTable({QStringLiteral("To"), QStringLiteral("By way of"), QStringLiteral("Card"), QStringLiteral("Metric")}, {260, 260, 130, 80});
        connect(m_find, &QLineEdit::textChanged, this, [this] { fill(); });
    }
    Fitness fitness() const override
    {
        if (!place()->remote() || place()->checking() || !place()->problem().isEmpty() || place()->has(QStringLiteral("ip")))
            return needs({QStringLiteral("ip")}, {});
        Fitness fitness;
        fitness.instead = QStringLiteral("%1 has no ip: the system's own lists are read instead, IPv4 only.").arg(place()->name());
        return fitness;
    }

protected:
    void updatePlace() override
    {
        if (running())
            return;
        m_arp.clear();
        m_ways.clear();
        fill();
    }
    void start() override
    {
        auto *run = begin(QStringLiteral("Looking…"));
        if (!place()->remote()) {
            QString problem;
            m_arp = NetworkTables::neighbours(&problem);
            m_ways = NetworkTables::routes(&problem);
            fill();
            finish(problem.isEmpty() ? status() : problem, !problem.isEmpty());
            return;
        }
        const bool ip = place()->has(QStringLiteral("ip"));
        auto *program = new ServerProgram(place(), run);
        connect(program, &ServerProgram::finished, run, [this, ip](int, const QString &output, const QString &error) {
            if (!error.isEmpty()) {
                finish(error, true);
                return;
            }
            const auto halves = output.split(QStringLiteral("== routes\n"));
            m_arp = ip ? ProgramOutput::readNeighbours(halves.value(0)) : ProgramOutput::readProcArp(halves.value(0));
            m_ways = ip ? ProgramOutput::readRoutes(halves.value(1)) : ProgramOutput::readProcRoutes(halves.value(1));
            fill();
            finish(status());
        });
        program->startScript(ip ? QStringLiteral("ip neigh; echo '== routes'; ip route; ip -6 route") : QStringLiteral("cat /proc/net/arp; echo '== routes'; cat /proc/net/route"));
    }

private:
    QString status() const { return QStringLiteral("%1 neighbours, %2 routes.").arg(m_neighbours->topLevelItemCount()).arg(m_routes->topLevelItemCount()); }
    void fill()
    {
        const QString wanted = m_find->text().trimmed();
        m_neighbours->clear();
        m_routes->clear();
        for (const auto &entry : std::as_const(m_arp)) {
            const QStringList cells{entry.address, entry.mac, entry.card, entry.state};
            if (fits(cells, wanted))
                m_neighbours->add(cells, entry.mac.isEmpty() ? Mark::Quiet : Mark::None);
        }
        for (const auto &entry : std::as_const(m_ways)) {
            const QStringList cells{entry.destination, entry.gateway.isEmpty() ? QStringLiteral("directly") : entry.gateway, entry.card, entry.metric > 0 ? QString::number(entry.metric) : QString()};
            if (fits(cells, wanted))
                m_routes->add(cells);
        }
    }

    QLineEdit *m_find;
    ToolTable *m_neighbours, *m_routes;
    QList<NeighbourEntry> m_arp;
    QList<RouteEntry> m_ways;
};

}

namespace ToolPages {
ToolPage *openPorts(ToolPlace *place, QWidget *parent) { return new OpenPortsPage(place, parent); }
ToolPage *routes(ToolPlace *place, QWidget *parent) { return new RoutesPage(place, parent); }
}

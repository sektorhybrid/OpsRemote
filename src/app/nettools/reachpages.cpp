// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Network Tools, "Reach a host": ping, path and loss, port scan, largest
// packet, devices on the network, Wake-on-LAN.

#include "networktables.h"
#include "programreaders.h"
#include "toollogic.h"
#include "toolpage.h"
#include "tooltasks.h"
#include "wakeonlan.h"

#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkInterface>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSpinBox>
#include <QSslSocket>
#include <QStandardItemModel>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <memory>

namespace {

using Kind = Icmp::Reply::Kind;
using Mark = ToolTable::Mark;

constexpr qsizetype MaximumPorts = 65535;
constexpr int MaximumHops = 30;
constexpr int V4Headers = 28; // IPv4 and ICMP
constexpr int V6Headers = 48;


// A program that may not do its work for this user says so in one of its
// first lines; its last word is what counts otherwise.
bool refused(const QString &said)
{
    return said.contains(QStringLiteral("not permitted")) || said.contains(QStringLiteral("ermission denied")) || said.contains(QStringLiteral("cap_net_raw"));
}

void keep(QString &said, const QString &line)
{
    if (!line.trimmed().isEmpty() && !refused(said))
        said = line.trimmed();
}

QString lastWord(const QString &said, const ToolPlace *place)
{
    return refused(said) ? QStringLiteral("%1 does not let this user send such packets: %2").arg(place->name(), said) : said;
}

QLabel *quiet(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

void enableItem(QComboBox *combo, int index, bool on, const QString &why)
{
    auto *item = qobject_cast<QStandardItemModel *>(combo->model())->item(index);
    item->setEnabled(on);
    item->setToolTip(on ? QString() : why);
}

// ---- Ping ----

class PingPage final : public ToolPage
{
public:
    PingPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("ping"), QStringLiteral("ping"), {}, QStringLiteral("Does a host answer, how fast, and does it answer every time?"),
                    QStringLiteral("icmp echo latency reachable"), Runs::Programs}, place, parent)
    {
        setStartText(QStringLiteral("Ping"));
        mainHost();
        m_family = useFamily();
        auto *row = options();
        m_count = addSpin(row, "count", QStringLiteral("send"), 0, 100000, 8, QStringLiteral(" times"));
        m_count->setToolTip(QStringLiteral("0: until stopped"));
        m_count->setSpecialValueText(QStringLiteral("until stopped"));
        m_every = addSpin(row, "every", QStringLiteral("every"), 200, 60000, 1000, QStringLiteral(" ms"));
        m_every->setSingleStep(100);
        m_size = addSpin(row, "size", QStringLiteral("with"), 0, 65000, 56, QStringLiteral(" bytes"));
        m_table = addTable({QStringLiteral("#"), QStringLiteral("Answer from"), QStringLiteral("Time"), QStringLiteral("Hops left"), QStringLiteral("Remark")},
                           {60, 220, 90, 90, 200});
        m_table->keepNewest();
        m_graph = new ToolGraph(this);
        body()->addWidget(m_graph);
    }
    Fitness fitness() const override { return needs({QStringLiteral("ping")}, {}); }

protected:
    void start() override
    {
        const QString host = ToolPage::host();
        if (host.isEmpty())
            return;
        m_table->clear();
        m_graph->clear();
        m_sent = m_got = 0;
        m_sum = m_squares = m_worst = 0;
        m_best = 1e9;
        auto *run = begin(QStringLiteral("Asking %1…").arg(host));
        QString ignored;
        if (place()->remote() || !Icmp::allowed(&ignored)) {
            withProgram(run, host);
            return;
        }
        ToolTasks::resolve(run, host, m_family->currentData().toInt(), [this, run](const QHostAddress &address, const QString &error) {
            if (address.isNull()) {
                finish(error, true);
                return;
            }
            auto *timer = new QTimer(run);
            auto next = [this, run, address, timer] {
                const int number = ++m_sent;
                if (m_count->value() > 0 && number >= m_count->value())
                    timer->stop();
                Icmp::Probe probe;
                probe.to = address;
                probe.size = m_size->value();
                probe.timeoutMs = 2000;
                ToolTasks::probe(run, probe, [this, number](const Icmp::Reply &reply) { take(number, reply); });
            };
            connect(timer, &QTimer::timeout, run, next);
            timer->start(m_every->value());
            next();
        });
    }
    void ended(bool stopped) override
    {
        if (stopped)
            setStatus(summary(), m_answered == 0 ? Mood::Ready : mood());
        m_answered = 0;
    }

private:
    // Lost packets are worth a look.
    Mood mood() const { return m_got < m_answered ? Mood::Doubtful : Mood::Good; }
    QString summary() const
    {
        const int asked = m_answered;
        if (asked == 0)
            return QStringLiteral("Stopped.");
        QString text = QStringLiteral("%1 sent, %2 lost (%3 %)").arg(asked).arg(asked - m_got).arg(qRound(1000.0 * (asked - m_got) / asked) / 10.0);
        if (m_got > 0) {
            const double mean = m_sum / m_got;
            text += QStringLiteral(". Fastest %1, average %2, slowest %3, spread %4").arg(millisecondsText(m_best), millisecondsText(mean), millisecondsText(m_worst),
                                                                                           millisecondsText(std::sqrt(qMax(0.0, m_squares / m_got - mean * mean))));
        }
        return text;
    }
    void take(int number, const Icmp::Reply &reply)
    {
        ++m_answered;
        const bool good = reply.kind == Kind::Answer;
        QString remark = reply.text;
        if (reply.kind == Kind::Lost)
            remark = QStringLiteral("no answer");
        else if (reply.kind == Kind::Expired)
            remark = QStringLiteral("the way there is too long, or a loop");
        else if (reply.kind == Kind::TooBig)
            remark = QStringLiteral("too big for the way there");
        if (good) {
            ++m_got;
            m_sum += reply.milliseconds;
            m_squares += reply.milliseconds * reply.milliseconds;
            m_best = qMin(m_best, reply.milliseconds);
            m_worst = qMax(m_worst, reply.milliseconds);
        }
        m_graph->add(good ? reply.milliseconds : -1);
        const bool atEnd = m_table->verticalScrollBar()->value() >= m_table->verticalScrollBar()->maximum() - 1;
        auto *item = m_table->add({QString::number(number), reply.from, good ? millisecondsText(reply.milliseconds) : QString(),
                                   reply.hops > 0 ? QString::number(reply.hops) : QString(), remark}, good ? Mark::None : Mark::Bad, 4);
        if (atEnd)
            m_table->scrollToItem(item);
        setStatus(summary());
        if (m_count->value() > 0 && m_answered >= m_count->value())
            finish(summary(), mood());
    }
    // The server's ping, or this computer's where Linux keeps ICMP from us.
    void withProgram(QObject *run, const QString &host)
    {
        QStringList arguments{QStringLiteral("ping")};
        if (const int family = m_family->currentData().toInt(); family != 0)
            arguments << QStringLiteral("-%1").arg(family);
        const bool simple = place()->remote() && place()->simplePing();
        if (!simple)
            arguments << QStringLiteral("-n") << QStringLiteral("-O");
        arguments << QStringLiteral("-W") << QStringLiteral("2") << QStringLiteral("-i")
                  << (simple ? QString::number(qMax(1, m_every->value() / 1000)) : QString::number(m_every->value() / 1000.0))
                  << QStringLiteral("-s") << QString::number(m_size->value());
        if (m_count->value() > 0)
            arguments << QStringLiteral("-c") << QString::number(m_count->value());
        arguments << host;
        auto last = std::make_shared<QString>();
        auto seen = std::make_shared<QSet<int>>();
        ToolTasks::runProgram(place(), run, arguments, [this, last, seen](const QString &line) {
            const auto read = ProgramOutput::readPing(line);
            if (read.kind == ProgramOutput::PingLine::Kind::Problem)
                keep(*last, read.text);
            if (read.sequence < 0 || seen->contains(read.sequence)
                || (read.kind != ProgramOutput::PingLine::Kind::Answer && read.kind != ProgramOutput::PingLine::Kind::Lost))
                return;
            seen->insert(read.sequence);
            Icmp::Reply reply;
            const bool good = read.kind == ProgramOutput::PingLine::Kind::Answer;
            reply.kind = good ? Kind::Answer : read.from.isEmpty() ? Kind::Lost : Kind::Unreachable;
            reply.from = read.from;
            reply.milliseconds = read.milliseconds;
            reply.hops = read.ttl;
            reply.text = good ? QString() : read.text;
            take(int(seen->size()), reply);
        }, [this, last](int, const QString &error) {
            // The last ones without an answer are not named one by one.
            while (error.isEmpty() && last->isEmpty() && running() && m_count->value() > 0 && m_answered < m_count->value())
                take(m_answered + 1, {});
            if (running())
                finish(!error.isEmpty() ? error : !last->isEmpty() ? lastWord(last->section(QStringLiteral(": "), 1), place()) : summary(), !error.isEmpty() || !last->isEmpty() ? Mood::Bad : mood());
        });
    }

    QSpinBox *m_count, *m_every, *m_size;
    QComboBox *m_family;
    ToolTable *m_table;
    ToolGraph *m_graph;
    int m_sent = 0, m_answered = 0, m_got = 0;
    double m_sum = 0, m_squares = 0, m_best = 0, m_worst = 0;
};

// ---- Path and loss ----

class PathPage final : public ToolPage
{
public:
    PathPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("path"), QStringLiteral("mtr, traceroute"), QStringLiteral("path and loss"),
                    QStringLiteral("Traceroute and ping in one: every step on the way, measured again each second."),
                    QStringLiteral("traceroute tracert tracepath route hops packet loss"), Runs::Programs}, place, parent)
    {
        setStartText(QStringLiteral("Trace"));
        mainHost();
        m_port = usePort(443, QStringLiteral("The port for TCP"));
        m_family = useFamily();
        auto *row = options();
        m_method = addCombo(row, "method", QStringLiteral("with"), {{QStringLiteral("ICMP"), QStringLiteral("icmp")}, {QStringLiteral("UDP"), QStringLiteral("udp")},
                                                                    {QStringLiteral("TCP port"), QStringLiteral("tcp")}});
        m_rounds = addSpin(row, "rounds", QStringLiteral("measure"), 0, 100000, 10, QStringLiteral(" rounds"));
        m_rounds->setToolTip(QStringLiteral("0: until stopped"));
        m_rounds->setSpecialValueText(QStringLiteral("until stopped"));
        m_table = addTable({QStringLiteral("Step"), QStringLiteral("Address"), QStringLiteral("Name"), QStringLiteral("Loss"), QStringLiteral("Last"),
                            QStringLiteral("Average"), QStringLiteral("Best"), QStringLiteral("Worst")}, {50, 150, 200, 60, 70, 75, 70, 70});
        m_table->setLimit(0); // a row for every step, 255 at most
        m_graph = new ToolGraph(this);
        body()->addWidget(m_graph);
        connect(m_method, &QComboBox::currentIndexChanged, this, [this] { m_port->setEnabled(m_method->currentData() == QStringLiteral("tcp")); });
        updatePlace();
    }
    Fitness fitness() const override
    {
        return needs({QStringLiteral("mtr"), QStringLiteral("traceroute"), QStringLiteral("tracepath")},
                     QStringLiteral("%1 has no mtr that works for this user: %2 is used instead, with UDP. Slower, same table."));
    }

protected:
    void updatePlace() override
    {
        const bool remote = place()->remote();
        const bool mtr = remote && place()->has(QStringLiteral("mtr"));
        QString why;
        const bool icmp = remote ? mtr : Icmp::allowed(&why);
        const QString needsMtr = QStringLiteral("Needs mtr on the server.");
        enableItem(m_method, 0, icmp, remote ? needsMtr : why);
        enableItem(m_method, 1, remote || Icmp::udpPossible(), QStringLiteral("This system gives the answers to UDP only to its administrator."));
        enableItem(m_method, 2, mtr, remote ? needsMtr : QStringLiteral("From this computer only an administrator may; from a server with mtr it works."));
        const auto usable = [this](int index) { return qobject_cast<QStandardItemModel *>(m_method->model())->item(index)->isEnabled(); };
        if (!usable(m_method->currentIndex()))
            m_method->setCurrentIndex(usable(0) ? 0 : 1);
        m_port->setEnabled(m_method->currentData() == QStringLiteral("tcp"));
    }
    void start() override
    {
        const QString host = ToolPage::host();
        if (host.isEmpty())
            return;
        m_table->clear();
        m_graph->clear();
        m_steps = {};
        m_round = 0;
        m_end = 0;
        auto *run = begin(QStringLiteral("Looking for the way to %1…").arg(host));
        if (place()->remote()) {
            if (place()->has(QStringLiteral("mtr")))
                withMtr(run, host);
            else
                withTraceroute(run, host);
            return;
        }
        ToolTasks::resolve(run, host, m_family->currentData().toInt(), [this, run](const QHostAddress &address, const QString &error) {
            if (address.isNull()) {
                finish(error, true);
                return;
            }
            auto *timer = new QTimer(run);
            timer->setInterval(1000);
            const auto next = [this, run, address, timer] {
                const int round = ++m_round;
                const int steps = m_end > 0 ? m_end : MaximumHops;
                if (m_rounds->value() > 0 && round >= m_rounds->value())
                    timer->stop();
                auto left = std::make_shared<int>(steps);
                for (int step = 1; step <= steps; ++step) {
                    // Not all at once: many routers answer only so often.
                    QTimer::singleShot(step * 15, run, [this, run, address, step, left, round] {
                        Icmp::Probe probe;
                        probe.to = address;
                        probe.hops = step;
                        probe.udp = m_method->currentData() == QStringLiteral("udp");
                        probe.timeoutMs = 2000;
                        ToolTasks::probe(run, probe, [this, run, step, left, round](const Icmp::Reply &reply) {
                            if (reply.kind == Kind::Problem) {
                                finish(QStringLiteral("Could not send: %1").arg(reply.text), true);
                                return;
                            }
                            take(run, step, reply.from, {}, reply.kind == Kind::Lost ? -1 : reply.milliseconds, reply.kind != Kind::Expired && reply.kind != Kind::Lost);
                            if (--*left == 0)
                                roundOver(round);
                        });
                    });
                }
            };
            connect(timer, &QTimer::timeout, run, next);
            timer->start();
            next();
        });
    }
    void ended(bool) override
    {
        if (m_round > 0 && !m_steps.isEmpty())
            setStatus(summary());
    }

private:
    struct Step
    {
        QString address, name;
        int sent = 0, got = 0;
        double last = -1, sum = 0, best = 1e9, worst = 0;
        bool asked = false; // for its name
    };

    // Steps that count: up to the host, or to the last that answered.
    int shown() const
    {
        if (m_end > 0)
            return m_end;
        int last = 0;
        for (auto it = m_steps.cbegin(); it != m_steps.cend(); ++it)
            if (it->got > 0)
                last = qMax(last, it.key());
        return last;
    }
    // A packet can take 255 steps at most. A server's program may name others:
    // they are left out, else they would be rows that do not exist.
    static bool possible(int number) { return number >= 1 && number <= 255; }
    void take(QObject *run, int number, const QString &address, const QString &name, double milliseconds, bool isEnd)
    {
        if (!possible(number))
            return;
        auto &step = m_steps[number];
        ++step.sent;
        if (milliseconds >= 0) {
            ++step.got;
            step.last = milliseconds;
            step.sum += milliseconds;
            step.best = qMin(step.best, milliseconds);
            step.worst = qMax(step.worst, milliseconds);
        }
        if (!address.isEmpty() && address != step.address) {
            step.address = address;
            step.name.clear();
            step.asked = false;
        }
        if (!name.isEmpty())
            step.name = name;
        if (run && !step.address.isEmpty() && !step.asked) {
            step.asked = true;
            ToolTasks::nameOf(run, step.address, [this, number, address = step.address](const QString &found) {
                if (m_steps.value(number).address == address)
                    m_steps[number].name = found;
                show(number);
            });
        }
        if (isEnd && (m_end == 0 || number < m_end))
            m_end = number;
        if (number == m_end)
            m_graph->add(milliseconds);
        show(number);
    }
    void show(int number)
    {
        const int count = shown();
        while (m_table->topLevelItemCount() > count)
            delete m_table->takeTopLevelItem(count);
        while (m_table->topLevelItemCount() < count)
            m_table->add({QString::number(m_table->topLevelItemCount() + 1), QStringLiteral("* * *"), QStringLiteral("does not answer")}, Mark::Quiet);
        if (number > count)
            return;
        const auto step = m_steps.value(number);
        auto *item = m_table->topLevelItem(number - 1);
        if (step.got == 0)
            return;
        const double loss = 100.0 * (step.sent - step.got) / step.sent;
        const QStringList cells{QString::number(number), step.address, step.name, QStringLiteral("%1 %").arg(loss, 0, 'f', 0), millisecondsText(step.last),
                                millisecondsText(step.sum / step.got), millisecondsText(step.best), millisecondsText(step.worst)};
        for (int column = 0; column < cells.size(); ++column) {
            item->setText(column, cells[column]);
            ToolTable::mark(item, column, column != 3 || loss < 1 ? Mark::None : loss < 50 ? Mark::Doubtful : Mark::Bad);
        }
    }
    Mood mood() const
    {
        const auto end = m_steps.value(shown());
        return m_end == 0 || end.got < end.sent ? Mood::Doubtful : Mood::Good;
    }
    QString summary() const
    {
        const auto end = m_steps.value(shown());
        QString text = QStringLiteral("%1 rounds").arg(m_round);
        if (m_end == 0)
            return text + QStringLiteral(", the host itself has not answered");
        const int lost = end.sent - end.got;
        if (lost == 0)
            return text + QStringLiteral(", no answers lost");
        // Loss that begins at a step and stays until the end began there; loss
        // in between only is a router too busy to answer.
        int first = m_end;
        while (first > 1 && m_steps.value(first - 1).got > 0 && m_steps.value(first - 1).got < m_steps.value(first - 1).sent)
            --first;
        return text + QStringLiteral(", %1 answers lost, first at step %2").arg(lost).arg(first);
    }
    void roundOver(int round)
    {
        setStatus(summary());
        if (m_rounds->value() > 0 && round >= m_rounds->value())
            finish(summary(), mood());
    }
    void withMtr(QObject *run, const QString &host)
    {
        QStringList arguments{QStringLiteral("mtr"), QStringLiteral("--raw"), QStringLiteral("-i"), QStringLiteral("1"), QStringLiteral("-c"),
                              QString::number(m_rounds->value() > 0 ? m_rounds->value() : 1000000)};
        if (const int family = m_family->currentData().toInt(); family != 0)
            arguments << QStringLiteral("-%1").arg(family);
        const QString method = m_method->currentData().toString();
        if (method == QStringLiteral("udp"))
            arguments << QStringLiteral("-u");
        else if (method == QStringLiteral("tcp"))
            arguments << QStringLiteral("-T") << QStringLiteral("-P") << QString::number(m_port->value());
        arguments << host;
        auto rest = std::make_shared<QString>();
        // What was sent and not yet answered, by step.
        ToolTasks::runProgram(place(), run, arguments, [this, rest](const QString &line) {
            // x STEP SEQUENCE: sent; h STEP ADDRESS; d STEP NAME; p STEP MICROSECONDS SEQUENCE
            const auto parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            bool number = false;
            const int before = parts.value(1).toInt(&number), step = number && before < 255 ? before + 1 : 0;
            if (parts.size() < 3 || !possible(step) || parts[0].size() != 1) {
                keep(*rest, line);
                return;
            }
            auto &entry = m_steps[step];
            if (parts[0] == QStringLiteral("x")) {
                ++entry.sent;
                m_round = qMax(m_round, entry.sent);
            } else if (parts[0] == QStringLiteral("h")) {
                entry.address = parts[2];
            } else if (parts[0] == QStringLiteral("d")) {
                entry.name = parts[2] == entry.address ? QString() : parts[2];
            } else if (parts[0] == QStringLiteral("p")) {
                const double took = parts[2].toDouble() / 1000;
                ++entry.got;
                entry.last = took;
                entry.sum += took;
                entry.best = qMin(entry.best, took);
                entry.worst = qMax(entry.worst, took);
                findEnd();
                if (step == m_end)
                    m_graph->add(took);
            }
            show(step);
            setStatus(summary());
        }, [this, rest, host](int, const QString &error) {
            const bool nothing = shown() == 0;
            if (error.isEmpty() && nothing && !rest->isEmpty() && (place()->has(QStringLiteral("traceroute")) || place()->has(QStringLiteral("tracepath")))
                && refused(*rest)) {
                // It is there, but not for this user.
                place()->forget(QStringLiteral("mtr"));
                begin(QStringLiteral("mtr does not work for this user; trying again…"));
                start();
                return;
            }
            // Without the right to see all packets, mtr sends UDP but never
            // sees an answer, and says nothing about it.
            const bool silent = std::none_of(m_steps.cbegin(), m_steps.cend(), [](const auto &step) { return step.got > 0; });
            if (error.isEmpty() && silent && m_method->currentData() == QStringLiteral("udp") && place()->has(QStringLiteral("traceroute"))) {
                m_table->clear();
                m_steps = {};
                m_round = m_end = 0;
                withTraceroute(begin(QStringLiteral("mtr got no answers; trying with traceroute…")), host);
                return;
            }
            finish(!error.isEmpty() ? error : nothing && !rest->isEmpty() ? lastWord(*rest, place()) : summary(), !error.isEmpty() || nothing ? Mood::Bad : mood());
        });
    }
    // Behind the host mtr shows it again: the end is where it is first.
    void findEnd()
    {
        int last = 0;
        for (auto it = m_steps.cbegin(); it != m_steps.cend(); ++it)
            if (it->got > 0)
                last = qMax(last, it.key());
        const QString address = m_steps.value(last).address;
        int first = last;
        while (first > 1 && m_steps.value(first - 1).address == address)
            --first;
        m_end = first;
    }
    void withTraceroute(QObject *run, const QString &host)
    {
        const bool path = !place()->has(QStringLiteral("traceroute"));
        QStringList arguments{path ? QStringLiteral("tracepath") : QStringLiteral("traceroute")};
        if (const int family = m_family->currentData().toInt(); family != 0)
            arguments << QStringLiteral("-%1").arg(family);
        if (path)
            arguments << QStringLiteral("-b");
        else
            arguments << QStringLiteral("-q") << QStringLiteral("1") << QStringLiteral("-w") << QStringLiteral("2");
        arguments << host;
        const int round = ++m_round;
        auto seen = std::make_shared<QHash<int, ProgramOutput::Hop>>();
        auto rest = std::make_shared<QString>();
        ToolTasks::runProgram(place(), run, arguments, [this, seen, rest](const QString &line) {
            const auto hop = ProgramOutput::readTraceroute(line);
            if (!possible(hop.number)) {
                keep(*rest, line);
                return;
            }
            // tracepath repeats a step when the packet size changed.
            if (seen->contains(hop.number) && hop.address.isEmpty())
                return;
            const bool again = seen->contains(hop.number);
            seen->insert(hop.number, hop);
            if (!again)
                take(nullptr, hop.number, hop.address, hop.name, hop.milliseconds, false);
            else if (hop.milliseconds >= 0 && m_steps[hop.number].got == 0) {
                --m_steps[hop.number].sent;
                take(nullptr, hop.number, hop.address, hop.name, hop.milliseconds, false);
            }
        }, [this, run, host, round, seen, rest](int, const QString &error) {
            if (!error.isEmpty() || seen->isEmpty()) {
                finish(error.isEmpty() ? lastWord(*rest, place()) : error, true);
                return;
            }
            // Both programs stop at the host, or after 30 steps without it.
            int last = 0;
            for (auto it = seen->cbegin(); it != seen->cend(); ++it)
                if (!it->address.isEmpty())
                    last = qMax(last, it.key());
            if (last > 0 && seen->size() < MaximumHops) {
                m_end = last;
                m_graph->add(m_steps.value(last).last);
            }
            show(last);
            setStatus(summary());
            if (m_rounds->value() > 0 && round >= m_rounds->value())
                finish(summary(), mood());
            else
                QTimer::singleShot(1000, run, [this, run, host] { withTraceroute(run, host); });
        });
    }

    QComboBox *m_method, *m_family;
    QSpinBox *m_port, *m_rounds;
    ToolTable *m_table;
    ToolGraph *m_graph;
    QMap<int, Step> m_steps;
    int m_round = 0;
    int m_end = 0; // the step that is the host; 0: not reached yet
};

// ---- Port scan ----

QString serviceName(quint16 port)
{
    static const QHash<quint16, const char *> names{
        {21, "FTP"}, {22, "SSH"}, {23, "Telnet"}, {25, "SMTP"}, {53, "DNS"}, {69, "TFTP"},
        {80, "HTTP"}, {88, "Kerberos"}, {110, "POP3"}, {111, "RPC"}, {135, "MS RPC"},
        {139, "NetBIOS"}, {143, "IMAP"}, {161, "SNMP"}, {389, "LDAP"}, {443, "HTTPS"},
        {445, "SMB"}, {465, "SMTPS"}, {514, "Syslog"}, {587, "SMTP submission"},
        {636, "LDAPS"}, {873, "rsync"}, {993, "IMAPS"}, {995, "POP3S"}, {1433, "MS SQL"},
        {1521, "Oracle"}, {2049, "NFS"}, {2222, "SSH (alt)"}, {3000, "HTTP (dev)"},
        {3306, "MySQL"}, {3389, "RDP"}, {5000, "HTTP (dev)"}, {5432, "PostgreSQL"},
        {5900, "VNC"}, {5901, "VNC :1"}, {5902, "VNC :2"}, {5985, "WinRM"}, {5986, "WinRM (TLS)"},
        {6379, "Redis"}, {8000, "HTTP (alt)"}, {8080, "HTTP (alt)"}, {8443, "HTTPS (alt)"},
        {9000, "HTTP (alt)"}, {9090, "Web console"}, {9200, "Elasticsearch"}, {11211, "Memcached"},
        {27017, "MongoDB"}};
    const auto name = names.value(port);
    return name ? QString::fromLatin1(name) : QString();
}

// "22,80,443,8000-8100" → the ports, in order, without duplicates; empty on error.
QList<quint16> parsePorts(const QString &text, QString *error)
{
    QList<quint16> ports;
    QSet<quint16> seen;
    for (const auto &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const auto range = part.trimmed().split(QLatin1Char('-'));
        bool okFirst = false, okLast = true;
        const int first = range.value(0).trimmed().toInt(&okFirst);
        const int last = range.size() == 2 ? range.value(1).trimmed().toInt(&okLast) : first;
        if (range.size() > 2 || !okFirst || !okLast || first < 1 || last > 65535 || first > last) {
            *error = QStringLiteral("\"%1\" is not a port or range (1–65535).").arg(part.trimmed());
            return {};
        }
        for (int port = first; port <= last && ports.size() < MaximumPorts; ++port) {
            if (!seen.contains(quint16(port))) {
                seen.insert(quint16(port));
                ports.append(quint16(port));
            }
        }
    }
    if (ports.isEmpty())
        *error = QStringLiteral("Enter ports, for example 22,80,443 or 1-1024.");
    return ports;
}

class PortScanPage final : public ToolPage
{
public:
    PortScanPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("ports"), QStringLiteral("nmap"), QStringLiteral("port scan"), QStringLiteral("Which TCP ports of a host are open."),
                    QStringLiteral("nmap tcp open closed"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Scan"));
        mainHost();
        auto *row = options();
        m_ports = addEdit(row, "ports", QStringLiteral("ports"), QStringLiteral("22,80,443 or 1-1024"),
                          QStringLiteral("21,22,23,25,53,80,110,135,139,143,443,445,993,995,1433,3306,3389,5432,5900-5902,5985,6379,8080,8443"));
        m_ports->setCursorPosition(0);
        m_wait = addSpin(row, "wait", QStringLiteral("wait for each"), 100, 30000, 1500, QStringLiteral(" ms"));
        m_wait->setSingleStep(100);
        m_table = addTable({QStringLiteral("Port"), QStringLiteral("State"), QStringLiteral("Usually")}, {90, 110, 300});
        m_table->setSortingEnabled(true);
        m_table->sortByColumn(0, Qt::AscendingOrder);
        body()->addWidget(quiet(QStringLiteral("Only open ports are listed (a TCP connection could be made). Scan only computers you are allowed to: "
                                               "on other networks a port scan can count as an attack."), this));
    }

protected:
    void start() override
    {
        const QString host = ToolPage::host();
        if (host.isEmpty())
            return;
        QString problem;
        m_queue = parsePorts(m_ports->text(), &problem);
        if (m_queue.isEmpty()) {
            setStatus(problem, true);
            return;
        }
        m_total = m_queue.size();
        m_done = m_open = 0;
        m_table->clear();
        m_clock.start();
        auto *run = begin(QStringLiteral("Scanning %1…").arg(host));
        if (place()->remote()) {
            for (int i = 0; i < 16; ++i)
                next(run, host);
            return;
        }
        // One address for every port, so a name is not looked up thousands of times.
        ToolTasks::resolve(run, host, 0, [this, run](const QHostAddress &address, const QString &error) {
            if (address.isNull()) {
                finish(error, true);
                return;
            }
            for (int i = 0; i < 64; ++i)
                next(run, address.toString());
        });
    }
    void ended(bool stopped) override
    {
        if (stopped)
            setStatus(QStringLiteral("Stopped. ") + summary(), Mood::Ready);
    }

private:
    QString summary() const
    {
        return QStringLiteral("%1 open of %2 ports scanned in %3 s.").arg(m_open).arg(m_done).arg(m_clock.elapsed() / 1000.0, 0, 'f', 1);
    }
    void next(QObject *run, const QString &address)
    {
        if (m_queue.isEmpty())
            return;
        const quint16 port = m_queue.takeFirst();
        openTcp(place(), address, port, m_wait->value(), run, [this, run, address, port](QSslSocket *socket, const QString &error, double) {
            if (!running())
                return;
            if (socket) {
                ++m_open;
                m_table->add({QString::number(port), QStringLiteral("open"), serviceName(port)}, Mark::Good, 1);
                socket->abort();
                socket->deleteLater();
            } else if (error.contains(QStringLiteral("AllowTcpForwarding"))) {
                finish(error, true);
                return;
            }
            ++m_done;
            if (m_done == m_total) {
                finish(summary());
                return;
            }
            if (m_done % 16 == 0)
                setStatus(QStringLiteral("Scanning %1: %2 of %3 ports, %4 open…").arg(address).arg(m_done).arg(m_total).arg(m_open));
            next(run, address);
        });
    }

    QLineEdit *m_ports;
    QSpinBox *m_wait;
    ToolTable *m_table;
    QList<quint16> m_queue;
    qsizetype m_total = 0, m_done = 0;
    int m_open = 0;
    QElapsedTimer m_clock;
};

// ---- Largest packet ----

class LargestPacketPage final : public ToolPage
{
public:
    LargestPacketPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("packet"), QStringLiteral("ping -M do"), QStringLiteral("largest packet, MTU"),
                    QStringLiteral("The biggest packet that reaches a host whole (path MTU). VPNs and tunnels often let less through."),
                    QStringLiteral("mtu mss fragmentation df size vpn"), Runs::Programs}, place, parent)
    {
        setStartText(QStringLiteral("Measure"));
        mainHost();
        m_family = useFamily();
        m_most = addSpin(options(), "most", QStringLiteral("try up to"), 600, 65535, 1500, QStringLiteral(" bytes"));
        m_most->setToolTip(QStringLiteral("9000 for networks with jumbo frames"));
        m_table = addTable({QStringLiteral("Packet"), QStringLiteral("Result"), QStringLiteral("Said by")}, {110, 300, 200});
    }
    Fitness fitness() const override
    {
        auto fitness = needs({QStringLiteral("ping"), QStringLiteral("tracepath")}, QStringLiteral("%1 has no ping: %2 is used instead, which finds the same."));
        if (place()->remote() && place()->simplePing() && fitness.works && fitness.instead.isEmpty()) {
            // BusyBox's ping cannot forbid cutting packets up.
            if (place()->has(QStringLiteral("tracepath"))) {
                fitness.instead = QStringLiteral("%1 has only a simple ping: tracepath is used instead, which finds the same.").arg(place()->name());
            } else {
                fitness.works = false;
                fitness.headline = QStringLiteral("%1 has only a simple ping (BusyBox).").arg(place()->name());
                fitness.detail = QStringLiteral("Needed: the full ping, or tracepath.");
                fitness.command = place()->installCommand(QStringLiteral("ping"));
            }
        }
        return fitness;
    }

protected:
    void start() override
    {
        const QString host = ToolPage::host();
        if (host.isEmpty())
            return;
        m_table->clear();
        m_target = host;
        auto *run = begin(QStringLiteral("Measuring the way to %1…").arg(host));
        if (place()->remote() && (!place()->has(QStringLiteral("ping")) || place()->simplePing())) {
            withTracepath(run);
            return;
        }
        if (place()->remote() && m_family->currentData().toInt() == 0) {
            // Which kind the server's ping takes decides the headers' size.
            m_v6 = QHostAddress(host).protocol() == QAbstractSocket::IPv6Protocol;
            search(run);
            return;
        }
        if (place()->remote()) {
            m_v6 = m_family->currentData().toInt() == 6;
            search(run);
            return;
        }
        ToolTasks::resolve(run, host, m_family->currentData().toInt(), [this, run](const QHostAddress &address, const QString &error) {
            if (address.isNull()) {
                finish(error, true);
                return;
            }
            m_address = address;
            m_v6 = address.protocol() == QAbstractSocket::IPv6Protocol;
            search(run);
        });
    }

private:
    int headers() const { return m_v6 ? V6Headers : V4Headers; }
    void search(QObject *run)
    {
        // The smallest every network must carry.
        m_low = 0;
        m_high = m_most->value() + 1;
        attempt(run, m_v6 ? 1280 : 576, 1);
    }
    void next(QObject *run, int hint)
    {
        if (m_high - m_low <= 1) {
            const int tcp = m_low - (m_v6 ? 60 : 40);
            const bool all = m_low == m_most->value();
            finish(QStringLiteral("%1 bytes%2 reach it whole. TCP then carries at most %3 bytes a packet (MSS).")
                       .arg(m_low).arg(all ? QStringLiteral(" (all that was tried)") : QString()).arg(tcp));
            return;
        }
        int size = hint > m_low && hint < m_high ? hint : m_low < 1000 && m_high > m_most->value() ? m_most->value() : (m_low + m_high) / 2;
        attempt(run, size, 1);
    }
    void attempt(QObject *run, int size, int number)
    {
        const auto take = [this, run, size, number](Kind kind, const QString &from, int mtu, const QString &text) {
            if (kind == Kind::Answer) {
                m_table->add({QStringLiteral("%1 bytes").arg(size), QStringLiteral("arrives whole"), from}, Mark::Good, 1);
                m_low = size;
                next(run, 0);
                return;
            }
            if (kind == Kind::TooBig) {
                m_table->add({QStringLiteral("%1 bytes").arg(size), mtu > 0 ? QStringLiteral("too big: %1 at most").arg(mtu) : QStringLiteral("too big"),
                              from.isEmpty() ? QStringLiteral("this side") : from}, Mark::Doubtful, 1);
                m_high = size;
                if (m_low == 0)
                    finish(QStringLiteral("Not even %1 bytes go through whole.").arg(size), true);
                else
                    next(run, mtu);
                return;
            }
            if (kind == Kind::Lost && number < 3) {
                attempt(run, size, number + 1);
                return;
            }
            if (m_low == 0) {
                finish(kind == Kind::Lost ? QStringLiteral("%1 does not answer pings, so this cannot be measured.").arg(m_target) : text, true);
                return;
            }
            // Lost without a word: a router on the way drops it silently.
            m_table->add({QStringLiteral("%1 bytes").arg(size), QStringLiteral("does not arrive, nobody says why"), QString()}, Mark::Bad, 1);
            m_high = size;
            next(run, 0);
        };
        if (!place()->remote()) {
            Icmp::Probe probe;
            probe.to = m_address;
            probe.size = size - headers();
            probe.whole = true;
            QString ignored;
            probe.udp = !Icmp::allowed(&ignored) && Icmp::udpPossible();
            ToolTasks::probe(run, probe, [take](const Icmp::Reply &reply) { take(reply.kind, reply.from, reply.mtu, reply.text); });
            return;
        }
        QStringList arguments{QStringLiteral("ping"), QStringLiteral("-n"), QStringLiteral("-c"), QStringLiteral("1"), QStringLiteral("-W"), QStringLiteral("1"),
                              QStringLiteral("-M"), QStringLiteral("do"), QStringLiteral("-s"), QString::number(size - headers())};
        if (const int family = m_family->currentData().toInt(); family != 0)
            arguments << QStringLiteral("-%1").arg(family);
        arguments << m_target;
        auto reply = std::make_shared<Icmp::Reply>();
        ToolTasks::runProgram(place(), run, arguments, [reply](const QString &line) {
            const auto read = ProgramOutput::readPing(line);
            using Line = ProgramOutput::PingLine::Kind;
            if (read.kind == Line::Answer) {
                reply->kind = Kind::Answer;
                reply->from = read.from;
            } else if (read.mtu > 0 || read.text.contains(QStringLiteral("too long"), Qt::CaseInsensitive)) {
                reply->kind = Kind::TooBig;
                reply->from = read.from;
                reply->mtu = read.mtu;
            } else if (read.kind == Line::Problem && reply->kind == Kind::Lost) {
                reply->kind = Kind::Problem;
                reply->text = read.text.section(QStringLiteral(": "), 1);
            } else if (read.kind == Line::Lost && !read.from.isEmpty()) {
                reply->kind = Kind::Unreachable;
                reply->text = read.text;
            }
        }, [this, take, reply](int, const QString &error) {
            if (!error.isEmpty())
                finish(error, true);
            else
                take(reply->kind, reply->from, reply->mtu, reply->text);
        });
    }
    void withTracepath(QObject *run)
    {
        QStringList arguments{QStringLiteral("tracepath"), QStringLiteral("-n"), QStringLiteral("-l"), QString::number(m_most->value())};
        if (const int family = m_family->currentData().toInt(); family != 0)
            arguments << QStringLiteral("-%1").arg(family);
        arguments << m_target;
        auto smallest = std::make_shared<int>(0);
        auto reached = std::make_shared<bool>(false);
        auto rest = std::make_shared<QString>();
        ToolTasks::runProgram(place(), run, arguments, [this, smallest, reached, rest](const QString &line) {
            *reached = *reached || line.contains(QStringLiteral("reached"));
            const auto hop = ProgramOutput::readTraceroute(line);
            const int mtu = hop.pathMtu;
            if (mtu == 0) {
                keep(*rest, line);
                return;
            }
            if (*smallest == 0 || mtu < *smallest) {
                *smallest = mtu;
                m_table->add({QStringLiteral("%1 bytes").arg(mtu), QStringLiteral("the most up to here"),
                              hop.address.isEmpty() ? QStringLiteral("the server itself") : hop.address}, Mark::Doubtful, 1);
            }
        }, [this, smallest, reached, rest](int, const QString &error) {
            if (!error.isEmpty() || *smallest == 0) {
                finish(error.isEmpty() ? lastWord(*rest, place()) : error, true);
                return;
            }
            const bool v6 = m_target.contains(QLatin1Char(':'));
            finish(*reached ? QStringLiteral("%1 bytes reach it whole. TCP then carries at most %2 bytes a packet (MSS).").arg(*smallest).arg(*smallest - (v6 ? 60 : 40))
                            : QStringLiteral("At most %1 bytes; the host itself did not answer.").arg(*smallest), !*reached);
        });
    }

    QSpinBox *m_most;
    QComboBox *m_family;
    ToolTable *m_table;
    QString m_target;
    QHostAddress m_address;
    bool m_v6 = false;
    int m_low = 0;  // arrives
    int m_high = 0; // does not
};

// ---- Devices on the network ----

class DevicesPage final : public ToolPage
{
public:
    DevicesPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("devices"), QStringLiteral("arp-scan"), QStringLiteral("devices on the network"),
                    QStringLiteral("Asks every address of a network of this computer who is there."),
                    QStringLiteral("lan arp scan discover ip mac"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Search"));
        m_network = mainList("network", QStringLiteral("Network:"));
        for (const auto &card : QNetworkInterface::allInterfaces()) {
            if (!card.flags().testFlag(QNetworkInterface::IsUp) || card.flags().testFlag(QNetworkInterface::IsLoopBack))
                continue;
            for (const auto &entry : card.addressEntries()) {
                if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol || entry.prefixLength() > 30)
                    continue;
                const quint32 mask = entry.netmask().toIPv4Address();
                m_network->addItem(QStringLiteral("%1/%2").arg(QHostAddress(entry.ip().toIPv4Address() & mask).toString()).arg(entry.prefixLength()));
                m_network->setItemData(m_network->count() - 1, card.humanReadableName(), Qt::ToolTipRole);
            }
        }
        m_names = addCheck(options(), "names", QStringLiteral("Look up names"), true);
        m_table = addTable({QStringLiteral("Address"), QStringLiteral("Name"), QStringLiteral("MAC address"), QStringLiteral("Answers in"), QStringLiteral("Remark")},
                           {140, 230, 150, 90, 150});
        m_table->setSortingEnabled(true);
        m_table->sortByColumn(0, Qt::AscendingOrder);
        body()->addWidget(quiet(QStringLiteral("Computers with a firewall may not answer; on the same cable or Wi-Fi they are found all the same."), this));
    }

protected:
    void start() override
    {
        QString problem;
        const QString text = m_network->currentText().trimmed();
        const auto subnet = QHostAddress::parseSubnet(text);
        if (subnet.first.protocol() != QAbstractSocket::IPv4Protocol || subnet.second < 20) {
            setStatus(QStringLiteral("Enter an IPv4 network of at most 4096 addresses, for example 192.168.1.0/24."), true);
            return;
        }
        const quint32 size = 1u << (32 - subnet.second);
        const quint32 first = subnet.first.toIPv4Address() & ~(size - 1);
        m_queue.clear();
        for (quint32 i = 0; i < size; ++i)
            if (size <= 2 || (i != 0 && i != size - 1))
                m_queue << first + i;
        m_total = m_queue.size();
        m_done = 0;
        m_table->clear();
        m_rows.clear();
        for (const auto &address : QNetworkInterface::allAddresses())
            m_own.insert(address.toString());
        auto *run = begin(QStringLiteral("Asking %1 addresses…").arg(m_total));
        m_first = first;
        m_size = size;
        for (int i = 0; i < 64; ++i)
            next(run);
    }

private:
    void next(QObject *run)
    {
        if (m_queue.isEmpty())
            return;
        const QHostAddress address(m_queue.takeFirst());
        Icmp::Probe probe;
        probe.to = address;
        probe.timeoutMs = 1000;
        QString ignored;
        probe.udp = !Icmp::allowed(&ignored) && Icmp::udpPossible();
        ToolTasks::probe(run, probe, [this, run, address](const Icmp::Reply &reply) {
            if (!running())
                return;
            if (reply.kind == Kind::Answer)
                show(run, address.toString(), millisecondsText(reply.milliseconds));
            ++m_done;
            if (m_done % 32 == 0)
                setStatus(QStringLiteral("%1 of %2 addresses asked, %3 found…").arg(m_done).arg(m_total).arg(m_rows.size()));
            if (m_done == m_total)
                last(run);
            else
                next(run);
        });
    }
    QTreeWidgetItem *row(const QString &address) const { return m_table->itemFromIndex(m_rows.value(address)); }
    // Null: the table is full.
    QTreeWidgetItem *show(QObject *run, const QString &address, const QString &time)
    {
        auto *item = row(address);
        if (!m_rows.contains(address)) {
            item = m_table->add({address, QString(), QString(), time, m_own.contains(address) ? QStringLiteral("this computer") : QString()});
            // By its place in the table: a row that is not in it (the table is
            // full) or no longer is found then, not a memory address.
            m_rows.insert(address, m_table->indexFromItem(item));
            if (m_names->isChecked()) {
                ToolTasks::nameOf(run, address, [this, address](const QString &name) {
                    if (auto *found = row(address))
                        found->setText(1, name);
                });
            }
        }
        return row(address);
    }
    // Who did not answer the ping still had to say its hardware address.
    void last(QObject *run)
    {
        QString problem;
        for (const auto &neighbour : NetworkTables::neighbours(&problem)) {
            const QHostAddress address(neighbour.address);
            if (neighbour.mac.isEmpty() || neighbour.mac == QStringLiteral("00:00:00:00:00:00") || address.protocol() != QAbstractSocket::IPv4Protocol
                || address.toIPv4Address() - m_first >= m_size)
                continue;
            const bool silent = !m_rows.contains(neighbour.address);
            auto *item = show(run, neighbour.address, {});
            if (!item)
                continue;
            item->setText(2, neighbour.mac);
            if (silent)
                item->setText(4, QStringLiteral("does not answer pings"));
        }
        for (const auto &card : QNetworkInterface::allInterfaces())
            for (const auto &entry : card.addressEntries())
                if (auto *item = row(entry.ip().toString()))
                    item->setText(2, card.hardwareAddress().toLower());
        const QString found = QStringLiteral("%1 devices found, %2 addresses asked.").arg(m_rows.size()).arg(m_total);
        // The names still under way have a moment.
        setStatus(found);
        QTimer::singleShot(m_names->isChecked() && !m_rows.isEmpty() ? 1500 : 0, run, [this, found] { finish(found); });
    }

    QComboBox *m_network;
    QCheckBox *m_names;
    ToolTable *m_table;
    QList<quint32> m_queue;
    qsizetype m_total = 0, m_done = 0;
    quint32 m_first = 0, m_size = 0;
    QSet<QString> m_own;
    QHash<QString, QPersistentModelIndex> m_rows; // invalid: found, but the table is full
};

// ---- Wake-on-LAN ----

class WakePage final : public ToolPage
{
public:
    WakePage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("wake"), QStringLiteral("wakeonlan"), QStringLiteral("switch on a computer"), QStringLiteral("Switches on a computer that waits for it (a \"magic packet\")."),
                    QStringLiteral("wol magic packet power on"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Wake up"));
        m_mac = mainEdit("mac", QStringLiteral("MAC:"), QStringLiteral("aa:bb:cc:dd:ee:ff"));
        m_port = usePort(9);
        startsAtOnce();
        m_broadcast = addEdit(options(), "broadcast", QStringLiteral("send to"), QStringLiteral("255.255.255.255 (this network), or another network's broadcast address"));
        m_table = addTable({QStringLiteral("Sent at"), QStringLiteral("MAC address"), QStringLiteral("To"), QStringLiteral("Result")}, {110, 170, 220, 200});
        body()->addWidget(quiet(QStringLiteral("Nobody answers such a packet: ping the computer to see it start. Wake-on-LAN must be switched on in its "
                                               "firmware and its network card. Sessions can do this by themselves: session window, tab Wake-on-LAN."), this));
    }

protected:
    void start() override
    {
        WakeOnLan wake;
        if (parseMacAddress(m_mac->text()).isEmpty()) {
            setStatus(QStringLiteral("Enter the computer's MAC address, for example aa:bb:cc:dd:ee:ff."), true);
            return;
        }
        wake.mac = m_mac->text().trimmed();
        wake.broadcast = m_broadcast->text().trimmed();
        if (!wake.broadcast.isEmpty() && QHostAddress(wake.broadcast).isNull()) {
            setStatus(QStringLiteral("\"%1\" is not an IP address.").arg(wake.broadcast), true);
            return;
        }
        wake.port = quint16(m_port->value());
        QString error;
        const bool sent = wake.send(&error);
        m_table->add({QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), wake.mac,
                      QStringLiteral("%1 port %2").arg(wake.broadcast.isEmpty() ? QStringLiteral("255.255.255.255") : wake.broadcast).arg(wake.port),
                      sent ? QStringLiteral("sent") : error}, sent ? Mark::Good : Mark::Bad, 3);
        setStatus(sent ? QStringLiteral("Sent.") : error, !sent);
    }

private:
    QLineEdit *m_mac, *m_broadcast;
    QSpinBox *m_port;
    ToolTable *m_table;
};

}

namespace ToolPages {
ToolPage *ping(ToolPlace *place, QWidget *parent) { return new PingPage(place, parent); }
ToolPage *path(ToolPlace *place, QWidget *parent) { return new PathPage(place, parent); }
ToolPage *portScan(ToolPlace *place, QWidget *parent) { return new PortScanPage(place, parent); }
ToolPage *largestPacket(ToolPlace *place, QWidget *parent) { return new LargestPacketPage(place, parent); }
ToolPage *devices(ToolPlace *place, QWidget *parent) { return new DevicesPage(place, parent); }
ToolPage *wakeOnLan(ToolPlace *place, QWidget *parent) { return new WakePage(place, parent); }
}

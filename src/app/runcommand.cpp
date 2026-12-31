// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "runcommand.h"
#include "panelmenu.h"
#include "tablebox.h"

#include "accentbutton.h"
#include "checktitle.h"
#include "picturecolours.h"
#include "readable.h"
#include "seethrough.h"
#include "jumphost.h"
#include "lookchange.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

enum Column { HostColumn, ResultColumn, ExitColumn, TimeColumn, OutputColumn };

enum Role { JobRole = Qt::UserRole, LinesRole };

QString seconds(qint64 milliseconds)
{
    const double all = double(milliseconds) / 1000.0;
    return QStringLiteral("%1 s").arg(all, 0, 'f', all < 9.95 ? 1 : 0);
}

QStringList linesOf(const QByteArray &output)
{
    QStringList lines;
    for (const auto &line : QString::fromUtf8(output).split(QLatin1Char('\n')))
        if (const QString trimmed = line.trimmed(); !trimmed.isEmpty())
            lines << trimmed;
    return lines;
}

// The line shown, and how many there are at its right.
class OutputCells final : public TableCells
{
public:
    using TableCells::TableCells;
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        TableCells::initStyleOption(option, index);
        const QString more = moreOf(index);
        if (!more.isEmpty())
            option->text = option->fontMetrics.elidedText(option->text, Qt::ElideRight, option->rect.width() - option->fontMetrics.horizontalAdvance(more) - 30);
    }
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        TableCells::paint(painter, option, index);
        const QString more = moreOf(index);
        if (more.isEmpty())
            return;
        const QColor base = option.palette.color(QPalette::Base);
        const QColor ground = option.state & QStyle::State_Selected ? mixed(base, accentColour(option.palette), 0.24) : base;
        painter->save();
        painter->setPen(Readable::quieter(option.palette.color(QPalette::Active, QPalette::Text), ground, 0.65, Readable::Texts));
        painter->drawText(option.rect.adjusted(0, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, more);
        painter->restore();
    }

private:
    static QString moreOf(const QModelIndex &index)
    {
        const int lines = index.data(LinesRole).toInt();
        return lines > 1 ? QStringLiteral("%1 lines").arg(lines) : QString();
    }
};

// A part of the window on a panel: its title, what belongs to it at the
// right, and the rest below.
QVBoxLayout *newPart(QFrame *panel, QLabel *title, QHBoxLayout **line)
{
    SeeThrough::card(panel, {.ground = QPalette::AlternateBase});
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    *line = new QHBoxLayout;
    (*line)->addWidget(title);
    layout->addLayout(*line);
    return layout;
}

}

RunCommandWindow::RunCommandWindow(const QString &folder, const QList<Host> &hosts, int skipped,
                                   Resolver resolver, SnippetSource snippets, QWidget *parent)
    : QWidget(parent, Qt::Window), m_resolver(std::move(resolver)), m_snippets(std::move(snippets)),
      m_folder(folder), m_skipped(skipped)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QStringLiteral("Run on Hosts: %1").arg(folder));
    resize(1000, 720);
    const auto defaults = loadRunCommandPreferences();
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(8);

    // The command, with recent ones and snippets to start from, and how it
    // runs: this window's choices, starting from Preferences → Run on Hosts.
    auto *commandPart = new QFrame(this);
    QHBoxLayout *line = nullptr;
    auto *commandTitle = new QLabel(QStringLiteral("Command"), commandPart);
    auto *commandLayout = newPart(commandPart, commandTitle, &line);
    m_recent = new QPushButton(commandPart);
    m_recent->setAutoDefault(false);
    m_recent->setText(QStringLiteral("Recent, Snippets, Scripts"));
    m_recent->setMenu(new QMenu(m_recent));
    connect(m_recent->menu(), &QMenu::aboutToShow, this, &RunCommandWindow::fillRecentMenu);
    line->addStretch();
    line->addWidget(m_recent);
    m_commandEdit = new QPlainTextEdit(commandPart);
    m_commandEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_commandEdit->setPlaceholderText(QStringLiteral("uptime; df -h /"));
    m_commandEdit->setAccessibleName(QStringLiteral("Command"));
    m_commandEdit->setToolTip(QStringLiteral(
        "Runs through each account's shell, as \"ssh host command\" does; several lines run one after another."));
    LookChange::follow(m_commandEdit, "lines", [this] { m_commandEdit->setFixedHeight(m_commandEdit->fontMetrics().lineSpacing() * 4 + 12); });
    commandLayout->addWidget(m_commandEdit);
    auto *options = new QHBoxLayout;
    m_parallel = new QSpinBox(commandPart);
    m_parallel->setRange(1, 50);
    const auto fitSuffix = [this](int number) { m_parallel->setSuffix(number == 1 ? QStringLiteral(" host") : QStringLiteral(" hosts")); };
    connect(m_parallel, &QSpinBox::valueChanged, this, fitSuffix);
    m_parallel->setValue(defaults.parallel);
    fitSuffix(defaults.parallel);
    m_parallel->setToolTip(QStringLiteral("How many hosts run the command at the same time"));
    m_timeout = new QSpinBox(commandPart);
    m_timeout->setRange(1, 24 * 3600);
    m_timeout->setSuffix(QStringLiteral(" s"));
    m_timeout->setValue(defaults.timeoutSeconds);
    m_timeout->setToolTip(QStringLiteral("A command still running after this is stopped on that host"));
    m_terminal = new QCheckBox(QStringLiteral("Use a terminal (pty)"), commandPart);
    m_terminal->setChecked(defaults.terminal);
    m_terminal->setToolTip(QStringLiteral(
        "For commands that need one, such as some sudo setups. Output then comes as a terminal "
        "shows it, and a command waiting for input waits until the time limit."));
    m_again = new QPushButton(QStringLiteral("Run Again Where It Failed"), commandPart);
    m_again->setEnabled(false);
    m_run = new AccentButton(commandPart);
    m_run->setObjectName(QStringLiteral("runButton"));
    m_run->setText(QStringLiteral("Run"));
    m_run->setMinimumWidth(110);
    options->addWidget(new QLabel(QStringLiteral("In parallel:"), commandPart));
    options->addWidget(m_parallel);
    options->addSpacing(8);
    options->addWidget(new QLabel(QStringLiteral("Time limit per host:"), commandPart));
    options->addWidget(m_timeout);
    options->addSpacing(8);
    options->addWidget(m_terminal);
    options->addStretch();
    options->addWidget(m_again);
    options->addWidget(m_run);
    commandLayout->addLayout(options);
    layout->addWidget(commandPart);

    // One row per host; the checked ones run.
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);
    auto *hostsPart = new QFrame(splitter);
    auto *hostsLayout = newPart(hostsPart, new QLabel(QStringLiteral("Hosts"), hostsPart), &line);
    m_summary = new QLabel(hostsPart);
    m_shown = new QComboBox(hostsPart);
    m_shown->addItems({QStringLiteral("Last line"), QStringLiteral("First line")});
    m_shown->setToolTip(QStringLiteral("Which line of each host's output the table shows"));
    auto *shownLabel = new QLabel(QStringLiteral("Output column:"), hostsPart);
    shownLabel->setBuddy(m_shown);
    line->addSpacing(4);
    line->addWidget(m_summary, 1);
    line->addWidget(shownLabel);
    line->addWidget(m_shown);
    m_table = new QTreeWidget(hostsPart);
    m_table->setRootIsDecorated(false);
    m_table->setUniformRowHeights(true);
    m_table->setAccessibleName(QStringLiteral("Hosts"));
    m_table->setHeaderLabels({QStringLiteral("Host"), QStringLiteral("Result"), QStringLiteral("Exit"),
                              QStringLiteral("Time"), QStringLiteral("Output")});
    addCheckTitle(m_table);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(HostColumn, Qt::AscendingOrder);
    for (const auto &host : hosts) {
        Job job;
        job.host = host;
        job.item = new QTreeWidgetItem(m_table);
        job.item->setText(HostColumn, QStringLiteral("%1 (%2)").arg(host.name, host.address));
        job.item->setCheckState(HostColumn, Qt::Checked);
        job.item->setData(HostColumn, JobRole, int(m_jobs.size()));
        m_jobs.append(job);
    }
    for (int column = HostColumn; column < OutputColumn; ++column)
        m_table->resizeColumnToContents(column);
    hostsLayout->addWidget(new TableBox(m_table), 1);
    m_table->setItemDelegateForColumn(OutputColumn, new OutputCells(m_table));
    splitter->addWidget(hostsPart);
    const auto name = [this] { return QStringList{QStringLiteral("run"), m_folder}; };
    new PanelMenu(m_table, name);

    auto *outputPart = new QFrame(splitter);
    m_outputTitle = new QLabel(outputPart);
    auto *outputLayout = newPart(outputPart, m_outputTitle, &line);
    m_output = new QPlainTextEdit(outputPart);
    new PanelMenu(m_output, name);
    m_output->setReadOnly(true);
    m_output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_output->setPlaceholderText(QStringLiteral("Choose a host to see all of its output."));
    m_output->setAccessibleName(QStringLiteral("Output"));
    outputLayout->addWidget(m_output, 1);
    splitter->addWidget(outputPart);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);

    connect(m_shown, &QComboBox::currentIndexChanged, this, [this] {
        for (auto &job : m_jobs)
            showJob(job);
    });
    connect(m_run, &QPushButton::clicked, this, [this] {
        if (running())
            stop();
        else
            run(false);
    });
    connect(m_again, &QPushButton::clicked, this, [this] { run(true); });
    connect(m_table, &QTreeWidget::currentItemChanged, this, &RunCommandWindow::showSelected);
    connect(m_table, &QTreeWidget::itemChanged, this, [this] { updateSummary(); });
    showSelected();
    updateSummary();
}

RunCommandWindow::~RunCommandWindow()
{
    for (auto &job : m_jobs)
        closeJob(job);
}

void RunCommandWindow::closeEvent(QCloseEvent *event)
{
    if (running()
        && QMessageBox::question(this, QStringLiteral("Run on Hosts"),
                                 QStringLiteral("The command is still running on some hosts. Stop it and close?"))
               != QMessageBox::Yes) {
        event->ignore();
        return;
    }
    stop();
    event->accept();
}

bool RunCommandWindow::running() const
{
    for (const auto &job : m_jobs) {
        if (job.state == State::Waiting || job.state == State::Connecting || job.state == State::Running)
            return true;
    }
    return false;
}

void RunCommandWindow::run(bool failedOnly)
{
    const QString command = m_commandEdit->toPlainText().trimmed();
    if (command.isEmpty() || running())
        return;
    QStringList ids;
    QList<int> chosen;
    for (int index = 0; index < m_jobs.size(); ++index) {
        const auto &job = m_jobs[index];
        const bool failed = job.state == State::Failed || job.state == State::Error || job.state == State::Stopped;
        if (failedOnly ? failed : job.item->checkState(HostColumn) == Qt::Checked) {
            chosen << index;
            ids << job.host.id;
        }
    }
    if (chosen.isEmpty()) {
        m_summary->setText(QStringLiteral("Check the hosts to run on first."));
        return;
    }
    m_script.reset();
    if (const auto name = scriptFromMarker(command); !name.isEmpty()) {
        auto script = findSavedScript(name);
        const auto preferences = loadScriptPreferences();
        if (!preferences.enabled) {
            m_summary->setText(QStringLiteral("Saved scripts are turned off (Preferences → Tools → Scripts)."));
            return;
        }
        if (!script) {
            m_summary->setText(QStringLiteral("There is no saved script called %1 (Tools → Scripts).").arg(name));
            return;
        }
        QHash<QString, QString> values;
        if (!askScriptParameters(*script, &values, this))
            return;
        if (preferences.confirmAbove > 0 && chosen.size() > preferences.confirmAbove
            && QMessageBox::question(this, windowTitle(),
                                     QStringLiteral("Run the script %1 on %2 hosts?").arg(name).arg(chosen.size()))
                   != QMessageBox::Yes)
            return;
        m_script = *script;
        m_scriptValues = values;
    }
    rememberCommand(command);
    m_command = command;
    const auto resolved = m_resolver(ids);
    for (int at = 0; at < chosen.size(); ++at) {
        auto &job = m_jobs[chosen[at]];
        closeJob(job);
        job.output = KeptOutput();
        job.exitStatus = -1;
        job.milliseconds = 0;
        job.message.clear();
        const auto result = resolved.value(at);
        job.settings = result.settings;
        job.settings.openShell = false;
        job.settings.filesOnly = false;
        job.state = State::Waiting;
        if (!result.problem.isEmpty()) {
            job.state = State::Error;
            job.message = result.problem;
        }
        showJob(job);
    }
    m_run->setText(QStringLiteral("Stop"));
    m_again->setEnabled(false);
    startNext();
    updateSummary();
}

void RunCommandWindow::stop()
{
    for (int index = 0; index < m_jobs.size(); ++index) {
        auto &job = m_jobs[index];
        if (job.state == State::Waiting || job.state == State::Connecting || job.state == State::Running)
            finishJob(index, State::Stopped, QStringLiteral("Stopped."));
    }
}

void RunCommandWindow::startNext()
{
    for (int index = 0; index < m_jobs.size() && m_running < m_parallel->value(); ++index) {
        auto &job = m_jobs[index];
        if (job.state != State::Waiting)
            continue;
        ++m_running;
        job.state = State::Connecting;
        job.timer.start();
        showJob(job);
        if (job.settings.jumps.empty()) {
            connectJob(index, 0);
            continue;
        }
        job.chain = new JumpChain(this);
        connect(job.chain, &JumpChain::ready, this, [this, index](quint16 port) { connectJob(index, port); });
        connect(job.chain, &JumpChain::failed, this, [this, index](const QString &reason, bool) {
            finishJob(index, State::Error, reason);
        });
        job.chain->open(job.settings.jumps, job.settings.host, job.settings.port);
    }
    if (m_running == 0 && !running()) {
        m_run->setText(QStringLiteral("Run"));
        bool failures = false;
        for (const auto &job : std::as_const(m_jobs))
            failures = failures || job.state == State::Failed || job.state == State::Error
                       || job.state == State::Stopped;
        m_again->setEnabled(failures);
        // Room for the results; a long reason is in full below and in its tooltip.
        for (int column = HostColumn; column < OutputColumn; ++column)
            m_table->resizeColumnToContents(column);
        m_table->setColumnWidth(ResultColumn, qMin(m_table->columnWidth(ResultColumn), 320)); // size: by the content, TableBox fits the columns
    }
    updateSummary();
}

void RunCommandWindow::connectJob(int index, quint16 viaLocalPort)
{
    auto &job = m_jobs[index];
    auto settings = job.settings;
    settings.jumps.clear();
    settings.viaLocalPort = viaLocalPort;
    const QString server = job.host.name;
    auto *ssh = new SshSession(this);
    job.ssh = ssh;
    connect(ssh, &SshSession::hostKeyVerificationRequired, this,
            [this, ssh, server](SshHostKeyStatus status, const QString &keyType, const QString &fingerprint) {
                askSshHostKey(this, ssh, server, status, keyType, fingerprint);
            });
    connect(ssh, &SshSession::inputRequired, this,
            [this, ssh, server](const QString &instruction, const QStringList &prompts, const QList<bool> &echo) {
                askSshLogOn(this, ssh, server, instruction, prompts, echo);
            });
    connect(ssh, &SshSession::connected, this, [this, index, ssh] {
        auto &job = m_jobs[index];
        if (job.ssh != ssh)
            return;
        job.state = State::Running;
        showJob(job);
        const auto preferences = loadRunCommandPreferences();
        auto command = m_command;
        QByteArray file;
        if (m_script) {
            auto values = m_scriptValues;
            values.insert(QStringLiteral("user"), job.settings.username);
            values.insert(QStringLiteral("host"), job.settings.host);
            command = runScriptCommand(*m_script);
            file = scriptFile(filledScript(*m_script, values));
        }
        ssh->runCommand(command, m_terminal->isChecked(), m_timeout->value(), preferences.outputKb * 1024, file);
    });
    connect(ssh, &SshSession::commandFinished, this,
            [this, index, ssh](int, int exitStatus, const KeptOutput &output,
                               const QString &error, int) {
                auto &job = m_jobs[index];
                if (job.ssh != ssh)
                    return;
                job.exitStatus = exitStatus;
                job.output = output;
                if (!error.isEmpty())
                    finishJob(index, State::Error, error);
                else
                    finishJob(index, exitStatus == 0 ? State::Done : State::Failed, QString());
            });
    connect(ssh, &SshSession::disconnected, this, [this, index, ssh](const QString &reason, bool) {
        auto &job = m_jobs[index];
        if (job.ssh != ssh)
            return;
        finishJob(index, State::Error, reason.isEmpty() ? QStringLiteral("The connection ended.") : reason);
    });
    ssh->connectToHost(settings);
    settings.password.fill(QChar(0));
}

void RunCommandWindow::finishJob(int index, State state, const QString &message)
{
    auto &job = m_jobs[index];
    const bool wasActive = job.state == State::Connecting || job.state == State::Running;
    if (job.state != State::Waiting && !wasActive)
        return;
    if (job.ssh && job.state == State::Running && state == State::Stopped)
        job.ssh->cancelCommands();
    closeJob(job);
    job.state = state;
    job.message = message;
    job.milliseconds = wasActive ? job.timer.elapsed() : 0;
    job.settings.password.fill(QChar(0));
    showJob(job);
    if (wasActive)
        --m_running;
    if (m_table->currentItem() == job.item)
        showSelected();
    startNext();
}

void RunCommandWindow::closeJob(Job &job)
{
    for (QObject *object : {static_cast<QObject *>(job.chain.data()), static_cast<QObject *>(job.ssh.data())}) {
        if (object) {
            object->disconnect(this);
            object->deleteLater();
        }
    }
    job.chain = nullptr;
    job.ssh = nullptr;
}

void RunCommandWindow::showJob(Job &job)
{
    QString result;
    QColor colour;
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    const QColor bad = dark ? QColor(0xf2, 0x7a, 0x6e) : QColor(0xb3, 0x26, 0x1e);
    switch (job.state) {
    case State::Idle:
        break;
    case State::Waiting:
        result = QStringLiteral("Waiting");
        break;
    case State::Connecting:
        result = QStringLiteral("Connecting");
        break;
    case State::Running:
        result = QStringLiteral("Running");
        break;
    case State::Done:
        result = QStringLiteral("Done");
        break;
    case State::Failed:
        result = QStringLiteral("Failed");
        colour = bad;
        break;
    case State::Error:
        result = job.message.section(QLatin1Char('\n'), 0, 0);
        colour = bad;
        break;
    case State::Stopped:
        result = QStringLiteral("Stopped");
        break;
    }
    job.item->setText(ResultColumn, result);
    job.item->setForeground(ResultColumn, colour.isValid() ? QBrush(colour) : palette().text());
    job.item->setText(ExitColumn, job.exitStatus >= 0 ? QString::number(job.exitStatus) : QString());
    job.item->setText(TimeColumn, job.milliseconds > 0 ? seconds(job.milliseconds) : QString());
    const auto lines = linesOf(job.output.text());
    job.item->setText(OutputColumn, lines.isEmpty() ? QString() : (m_shown->currentIndex() == 0 ? lines.constLast() : lines.constFirst()).left(200));
    job.item->setData(OutputColumn, LinesRole, int(lines.size() - (job.output.isWhole() ? 0 : 1) + job.output.linesLeftOut()));
    // As CSV all of it.
    job.item->setData(OutputColumn, PanelMenu::WholeRole, QString::fromUtf8(job.output.text()).trimmed());
    job.item->setToolTip(ResultColumn, job.message);
    updateSummary();
}

void RunCommandWindow::showSelected()
{
    auto *item = m_table->currentItem();
    if (!item) {
        m_output->clear();
        m_outputTitle->setText(QStringLiteral("Output"));
        return;
    }
    const auto &job = m_jobs[item->data(HostColumn, JobRole).toInt()];
    m_outputTitle->setText(QStringLiteral("Output of %1").arg(job.host.name));
    QString text = QString::fromUtf8(job.output.text());
    if (!job.message.isEmpty())
        text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + QStringLiteral("[%1]").arg(job.message);
    m_output->setPlainText(text);
}

void RunCommandWindow::updateSummary()
{
    int done = 0, failed = 0, errors = 0, active = 0, checked = 0;
    for (const auto &job : std::as_const(m_jobs)) {
        done += job.state == State::Done ? 1 : 0;
        failed += job.state == State::Failed ? 1 : 0;
        errors += job.state == State::Error || job.state == State::Stopped ? 1 : 0;
        active += job.state == State::Waiting || job.state == State::Connecting || job.state == State::Running ? 1 : 0;
        checked += job.item->checkState(HostColumn) == Qt::Checked ? 1 : 0;
    }
    QStringList parts;
    parts << QStringLiteral("%1 of %2 checked").arg(checked).arg(m_jobs.size());
    if (active)
        parts << QStringLiteral("%1 running or waiting").arg(active);
    if (done)
        parts << QStringLiteral("%1 done").arg(done);
    if (failed)
        parts << QStringLiteral("%1 failed").arg(failed);
    if (errors)
        parts << QStringLiteral("%1 could not run").arg(errors);
    if (m_skipped)
        parts << (m_skipped == 1 ? QStringLiteral("1 non-SSH session left out")
                                 : QStringLiteral("%1 non-SSH sessions left out").arg(m_skipped));
    m_summary->setText(parts.join(QStringLiteral(" · ")));
}

void RunCommandWindow::rememberCommand(const QString &command)
{
    auto preferences = loadRunCommandPreferences();
    preferences.recent.removeAll(command);
    preferences.recent.prepend(command);
    while (preferences.recent.size() > preferences.keepRecent)
        preferences.recent.removeLast();
    saveRunCommandPreferences(preferences);
}

void RunCommandWindow::fillRecentMenu()
{
    auto *menu = m_recent->menu();
    menu->clear();
    const auto use = [this](const QString &text) { m_commandEdit->setPlainText(text); };
    const auto recent = loadRunCommandPreferences().recent;
    menu->addSection(QStringLiteral("Recent"));
    if (recent.isEmpty())
        menu->addAction(QStringLiteral("(none yet)"))->setEnabled(false);
    for (const auto &command : recent) {
        QString label = command.simplified();
        if (label.size() > 80)
            label = label.left(77) + QStringLiteral("…");
        menu->addAction(label, this, [use, command] { use(command); });
    }
    menu->addSection(QStringLiteral("Snippets"));
    const auto snippets = m_snippets ? m_snippets() : QList<Snippet>();
    if (snippets.isEmpty())
        menu->addAction(QStringLiteral("(none: Preferences → Snippets)"))->setEnabled(false);
    for (const auto &snippet : snippets)
        menu->addAction(snippet.name, this, [use, text = snippet.text] { use(text); });
    menu->addSection(QStringLiteral("Saved scripts"));
    const auto scripts = loadSavedScripts();
    if (scripts.isEmpty())
        menu->addAction(QStringLiteral("(none: Tools → Scripts)"))->setEnabled(false);
    for (const auto &script : scripts)
        menu->addAction(script.group.isEmpty() ? script.name : QStringLiteral("%1 › %2").arg(script.group, script.name),
                        this, [use, name = script.name] { use(scriptMarker(name)); });
}

void RunCommandWindow::setCommand(const QString &command)
{
    m_commandEdit->setPlainText(command);
}

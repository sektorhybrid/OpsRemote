// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "filespage.h"

#include "growthlimits.h"
#include "panelmenu.h"
#include "statusindicators.h"

#include "jumphost.h"
#include "reconnect.h"

#include "sftppanel.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
}

FilesPage::FilesPage(const FtpConnectionSettings &settings, bool canSavePassword, QWidget *parent)
    : QWidget(parent), m_ftp(true), m_ftpSettings(settings), m_canSavePassword(canSavePassword)
{
    build(settings.username.isEmpty() ? QStringLiteral("anonymous") : settings.username,
          settings.host, true);
}

FilesPage::FilesPage(const SshConnectionSettings &settings, QWidget *parent)
    : QWidget(parent), m_ftp(false), m_sshSettings(settings)
{
    build(settings.username, settings.host, false);
}

void FilesPage::build(const QString &user, const QString &host, bool log)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *bar = new QWidget(this);
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(8, 4, 8, 4);
    m_state = new QLabel(bar);
    m_state->setWordWrap(true);
    m_state->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_reconnect = new QPushButton(QStringLiteral("Reconnect"), bar);
    m_reconnect->setVisible(false);
    connect(m_reconnect, &QPushButton::clicked, this, &FilesPage::start);
    // The strip turned on or off: the button hands over, or takes over.
    connect(TabPrompt::hub(), &TabPrompt::changed, this, [this] {
        if (m_reconnectOffered && m_reconnect->isHidden() != TabPrompt::inStrip())
            m_reconnect->setVisible(!TabPrompt::inStrip());
    });
    barLayout->addWidget(m_state, 1);
    barLayout->addWidget(m_reconnect);
    layout->addWidget(bar);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    m_panel = new SftpPanel(splitter);
    m_panel->setMenuExtension([this](QMenu *menu) {
        if (!m_connectionInfoItem)
            return;
        menu->addSeparator();
        menu->addAction(QStringLiteral("Connection Info…"), this, &FilesPage::connectionInfoRequested);
    });
    m_panel->setOwnerPage(this);
    m_panel->setTitle(user.isEmpty() ? host : QStringLiteral("%1@%2").arg(user, host));
    m_panel->setDisconnectedText(QStringLiteral("Disconnected."));
    splitter->addWidget(m_panel);
    if (log) {
        m_logButton = new QToolButton(bar);
        m_logButton->setText(QStringLiteral("Protocol Log"));
        m_logButton->setCheckable(true);
        m_logButton->setToolTip(QStringLiteral("Shows the commands and the server's answers "
                                               "(passwords hidden)."));
        barLayout->addWidget(m_logButton);
        m_log = new QPlainTextEdit(splitter);
        m_log->setReadOnly(true);
        m_log->setMaximumBlockCount(Limits::load().textLines);
        m_log->setLineWrapMode(QPlainTextEdit::NoWrap);
        m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_log->setVisible(false);
        splitter->addWidget(m_log);
        new PanelMenu(m_log, [this] { return QStringList{QStringLiteral("ftp"), m_ftpSettings.host}; });
        splitter->setStretchFactor(0, 3);
        splitter->setStretchFactor(1, 1);
        connect(m_logButton, &QToolButton::toggled, m_log, &QWidget::setVisible);
    }
    layout->addWidget(splitter, 1);

    // After the tab is shown, so a prompt has a window to sit on.
    QMetaObject::invokeMethod(this, &FilesPage::start, Qt::QueuedConnection);
}

FilesPage::~FilesPage()
{
    m_ftpSettings.password.fill(QChar(0));
    m_sshSettings.password.fill(QChar(0));
    for (auto &jump : m_sshSettings.jumps)
        jump.password.fill(QChar(0));
    delete m_ftpSession.data();
    delete m_sshSession.data();
}

void FilesPage::refreshIcons()
{
    m_panel->refreshIcons();
}

void FilesPage::setState(const QString &text, bool error)
{
    m_state->setText(text);
    m_state->setStyleSheet(error ? QStringLiteral("color: #c62828;") : QString());
    m_stateError = error;
}

// Reconnect, in the tab strip when it is on, else beside the state line.
void FilesPage::offerReconnect(bool offer)
{
    m_reconnectOffered = offer;
    if (offer) {
        TabPrompt::of(this)->set(m_state->text(), m_stateError,
                                 {{QStringLiteral("Reconnect"), QStringLiteral("Connect again"), [this] { start(); }}});
    } else {
        TabPrompt::of(this)->clear();
    }
    m_reconnect->setVisible(offer && !TabPrompt::inStrip());
}

void FilesPage::ended(const QString &reason, bool error)
{
    setState(reason, error);
    offerReconnect(true);
    m_panel->setSession(nullptr);
    // SFTP/SCP: a dropped connection (not a failed log-on or a clean end)
    // reconnects by itself when the session's SSH settings say so. FTP
    // reopens its connection itself at the next action (ftpclient.cpp).
    const auto &policy = m_sshSettings.reconnect;
    if (m_ftp || policy.autoReconnect != 1 || !error || !m_wasConnected)
        return;
    const QString attempt = m_reconnector.retry(policy, this, QStringLiteral("files on %1").arg(m_sshSettings.host), [this] {
        if (m_reconnectOffered) // not reconnected by hand meanwhile
            start();
    });
    if (!attempt.isEmpty())
        setState(QStringLiteral("%1 Reconnecting in %2 s (%3)…").arg(reason).arg(policy.delay).arg(attempt), error);
}

void FilesPage::start()
{
    offerReconnect(false);
    if (m_ftp)
        startFtp();
    else
        startSsh();
}

void FilesPage::startSsh()
{
    if (m_sshSession) {
        m_panel->setSession(nullptr);
        m_sshSession->disconnect(this);
        m_sshSession->deleteLater();
    }
    if (m_jumpChain)
        m_jumpChain->deleteLater();
    const QString server = m_sshSettings.port == 22
        ? m_sshSettings.host
        : QStringLiteral("%1:%2").arg(m_sshSettings.host).arg(m_sshSettings.port);
    m_sshSession = new SshSession(this);
    setConnectionInfo({});
    connect(m_sshSession, &SshSession::connectionInfoChanged, this,
            [this] { setConnectionInfo(m_sshSession->connectionInfo()); });
    setState(QStringLiteral("Connecting to %1…").arg(server), false);
    connect(m_sshSession, &SshSession::statusMessage, this, [this](const QString &message) {
        setState(message, false);
    });
    connect(m_sshSession, &SshSession::hostKeyVerificationRequired, this,
            [this, server](SshHostKeyStatus status, const QString &type, const QString &fingerprint) {
                askSshHostKey(this, m_sshSession, server, status, type, fingerprint);
            });
    connect(m_sshSession, &SshSession::typedPasswordWorked, this, [this](const QString &password, bool replaces) {
        emit typedPasswordWorked({}, password, replaces);
    });
    connect(m_sshSession, &SshSession::inputRequired, this,
            [this, server](const QString &instruction, const QStringList &prompts,
                           const QList<bool> &echo) {
                askSshLogOn(this, m_sshSession, server, instruction, prompts, echo);
            });
    connect(m_sshSession, &SshSession::sftpReady, this, [this, server] {
        m_wasConnected = true;
        m_reconnector.worked();
        qInfo("Connection: files on %s work", qUtf8Printable(m_sshSettings.host));
        setState(QStringLiteral("Connected to %1 (files over %2).")
                     .arg(server, m_sshSession ? m_sshSession->fileProtocol() : QString()), false);
        emit statusMessage({}); // connected: an earlier disconnect reason is old news
    });
    connect(m_sshSession, &SshSession::sftpUnavailable, this, [this](const QString &error) {
        setState(error, true);
        offerReconnect(true);
    });
    connect(m_sshSession, &SshSession::disconnected, this, &FilesPage::ended);
    m_panel->setSession(m_sshSession);
    if (m_sshSettings.jumps.empty()) {
        m_sshSession->connectToHost(m_sshSettings);
        return;
    }
    // Through jump hosts: the chain's local port stands in for the server.
    m_jumpChain = new JumpChain(this);
    connect(m_jumpChain, &JumpChain::typedPasswordWorked, this, &FilesPage::typedPasswordWorked);
    connect(m_jumpChain, &JumpChain::statusMessage, this, [this](const QString &message) {
        setState(message, false);
    });
    connect(m_jumpChain, &JumpChain::ready, this, [this](quint16 localPort) {
        if (!m_sshSession)
            return;
        auto settings = m_sshSettings;
        settings.jumps.clear();
        settings.viaLocalPort = localPort;
        m_sshSession->connectToHost(settings);
        settings.password.fill(QChar(0));
    });
    connect(m_jumpChain, &JumpChain::failed, this, [this](const QString &reason, bool error) {
        if (m_sshSession)
            m_sshSession->disconnect(this);
        ended(reason, error);
    });
    m_jumpChain->open(m_sshSettings.jumps, m_sshSettings.host, m_sshSettings.port);
}

void FilesPage::startFtp()
{
    if (!m_ftpSettings.username.isEmpty() && m_ftpSettings.password.isEmpty()
        && !askPassword(QString())) {
        ended(QStringLiteral("Not connected: no password given."), true);
        return;
    }
    if (m_ftpSession) {
        m_panel->setSession(nullptr);
        m_ftpSession->disconnect(this);
        m_ftpSession->deleteLater();
    }
    m_ftpSession = new FtpSession(this);
    setConnectionInfo({});
    setState(QStringLiteral("Connecting to %1…").arg(m_ftpSettings.host), false);
    connect(m_ftpSession, &FtpSession::logLine, this, [this](const QString &line) {
        m_log->appendPlainText(line);
    });
    connect(m_ftpSession, &FtpSession::statusMessage, this, [this](const QString &message) {
        setState(message, false); // the page's own status line, not the tab strip
    });
    connect(m_ftpSession, &FtpSession::connected, this, [this](const QString &protocol) {
        setConnectionInfo(m_ftpSession->connectionInfo());
        // An earlier status message says when only the log-on is encrypted.
        if (protocol == QStringLiteral("FTPS") && m_state->text().startsWith(QStringLiteral("Connecting")))
            setState(QStringLiteral("Connected to %1 over FTPS (encrypted).").arg(m_ftpSettings.host), false);
        else if (protocol != QStringLiteral("FTPS"))
            setState(QStringLiteral("Connected to %1 over plain FTP: passwords and files travel "
                                    "unencrypted.").arg(m_ftpSettings.host), true);
        emit statusMessage({}); // connected: an earlier disconnect reason is old news
    });
    connect(m_ftpSession, &FtpSession::disconnected, this, &FilesPage::ended);
    connect(m_ftpSession, &FtpSession::loginFailed, this, [this](const QString &message) {
        if (askPassword(message))
            m_ftpSession->retryLogin(m_ftpSettings.password);
        else
            ended(message, true);
    });
    connect(m_ftpSession, &FtpSession::certificateQuestion, this, &FilesPage::askCertificate);
    connect(m_ftpSession, &FtpSession::plainTextQuestion, this, [this](const QString &message) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("No Encryption"), message,
                        QMessageBox::NoButton, this);
        box.setInformativeText(QStringLiteral("Anyone on the network path can read the password and "
                                              "the files. Choose \"Require TLS\" in the session's "
                                              "settings to never connect this way."));
        auto *once = box.addButton(QStringLiteral("Connect This Time"), QMessageBox::AcceptRole);
        auto *always = box.addButton(QStringLiteral("Always for This Server"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (m_ftpSession)
            m_ftpSession->answerPlainText(box.clickedButton() == once || box.clickedButton() == always,
                                          box.clickedButton() == always);
    });
    m_panel->setSession(m_ftpSession);
    m_ftpSession->connectToHost(m_ftpSettings);
}

bool FilesPage::askPassword(const QString &problem)
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("FTP Log-on"));
    auto *form = new QFormLayout(&dialog);
    if (!problem.isEmpty()) {
        auto *label = new QLabel(problem, &dialog);
        label->setWordWrap(true);
        label->setStyleSheet(QStringLiteral("color: #c62828;"));
        form->addRow(label);
    }
    form->addRow(new QLabel(QStringLiteral("Password for %1 on %2:")
                                .arg(m_ftpSettings.username, m_ftpSettings.host), &dialog));
    auto *password = new QLineEdit(&dialog);
    password->setEchoMode(QLineEdit::Password);
    form->addRow(password);
    QCheckBox *save = nullptr;
    if (m_canSavePassword) {
        save = new QCheckBox(QStringLiteral("Remember the password"), &dialog);
        form->addRow(save);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    m_ftpSettings.password = password->text();
    if (save && save->isChecked())
        emit passwordSaveRequested(m_ftpSettings.password);
    return true;
}

void FilesPage::askCertificate(const QString &problems, const QString &fingerprint,
                             const QString &details, bool changed)
{
    QMessageBox box(changed ? QMessageBox::Warning : QMessageBox::Question,
                    QStringLiteral("Server Certificate"),
                    changed ? QStringLiteral("The certificate of %1 has changed since it was last "
                                             "accepted. This can mean that someone is intercepting "
                                             "the connection.").arg(m_ftpSettings.host)
                            : QStringLiteral("The certificate of %1 is not trusted.").arg(m_ftpSettings.host),
                    QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("%1\n\n%2\n\nSHA-256: %3").arg(problems, details, fingerprint));
    auto *once = box.addButton(QStringLiteral("Accept Once"), QMessageBox::AcceptRole);
    auto *always = box.addButton(QStringLiteral("Accept Always"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (!m_ftpSession)
        return;
    if (box.clickedButton() == once)
        m_ftpSession->answerCertificate(FtpCertificateDecision::AcceptOnce);
    else if (box.clickedButton() == always)
        m_ftpSession->answerCertificate(FtpCertificateDecision::AcceptAndSave);
    else
        m_ftpSession->answerCertificate(FtpCertificateDecision::Reject);
}

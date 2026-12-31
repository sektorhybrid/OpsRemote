// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Network Tools, "Connect and transfer": HTTP request, raw connection,
// download, bandwidth.

#include "appdirs.h"
#include "tabactivity.h"
#include "filedialogs.h"
#include "ftpclient.h"
#include "ftpoptions.h"
#include "httprequestpage.h"
#include "iperf.h"
#include "listenaddress.h"
#include "toollogic.h"
#include "growthlimits.h"
#include "lookchange.h"
#include "toolpage.h"

#include "panelmenu.h"
#include "tooltasks.h"
#include "transfers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QSslCertificate>
#include <QSslCipher>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslSocket>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>
#include <QVBoxLayout>

#include <memory>

namespace {

constexpr int LongLine = 64 * 1024; // of a raw connection: broken here

// The last minute of a bandwidth test, as bars.
class BandwidthGraph final : public QWidget
{
public:
    explicit BandwidthGraph(QWidget *parent) : QWidget(parent) { setMinimumHeight(90); }
    void add(double bitsPerSecond)
    {
        m_values.append(bitsPerSecond);
        if (m_values.size() > 60)
            m_values.removeFirst();
        update();
    }
    void clear()
    {
        m_values.clear();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().base());
        double top = 0;
        for (const double value : std::as_const(m_values))
            top = qMax(top, value);
        if (top <= 0)
            return;
        const double width = double(rect().width()) / 60;
        for (int i = 0; i < m_values.size(); ++i) {
            const double height = (rect().height() - 16) * m_values.at(i) / top;
            painter.fillRect(QRectF(i * width + 1, rect().height() - height, width - 2, height),
                             markColour(palette(), palette().color(QPalette::Base)));
        }
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(rect().adjusted(4, 0, 0, 0), Qt::AlignTop | Qt::AlignLeft,
                         QStringLiteral("peak %1 Mbit/s").arg(top / 1e6, 0, 'f', 0));
    }

private:
    QList<double> m_values;
};

QLabel *hint(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

// ---- HTTP request ----

class HttpPage final : public ToolPage
{
public:
    HttpPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("http"), QStringLiteral("curl"), QStringLiteral("HTTP request"), QStringLiteral("Any request to a web server or an API, with its answer, times and certificate."),
                    QStringLiteral("https url rest api curl web header post"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Send"));
        HttpRequestPage::Top top;
        top.url = mainEdit("url", QStringLiteral("URL:"), QStringLiteral("https://example.com/path?query"));
        usePortOfUrl();
        top.options = options();
        top.saved = moreRow();
        top.connection = moreRow();
        m_page = new HttpRequestPage(top, this);
        if (m_page->layout())
            m_page->layout()->setContentsMargins(0, 0, 0, 0);
        body()->addWidget(m_page);
        connect(m_page, &HttpRequestPage::said, this, [this](const QString &text, HttpRequestPage::Tone tone) {
            using Tone = HttpRequestPage::Tone;
            setStatus(text, tone == Tone::Busy ? Mood::Running : tone == Tone::Good ? Mood::Good : tone == Tone::Doubtful ? Mood::Doubtful : Mood::Bad, tone == Tone::Failed);
            // Said before or after it began or ended: looked at a moment later.
            QMetaObject::invokeMethod(this, [this] { updateStart(); emit runningChanged(); }, Qt::QueuedConnection);
        });
        updatePlace();
    }
    QString report() const override { return m_page->report(); }
    bool running() const override { return m_page && m_page->busy(); }
    void stop() override { m_page->stop(); }

protected:
    void start() override { m_page->send(); }
    void updatePlace() override
    {
        m_page->setConnector(place()->remote() ? place()->name() : QString(),
                             [this](const QString &host, quint16 port, QObject *context, HttpRequester::Connected connected) {
                                 openTcp(place(), host, port, 30000, context, std::move(connected));
                             });
    }

private:
    HttpRequestPage *m_page = nullptr; // asked while it is built
};

// ---- Raw connection ----

class RawPage final : public ToolPage
{
public:
    RawPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("raw"), QStringLiteral("nc, telnet"), QStringLiteral("raw connection"), QStringLiteral("Talk to any port yourself: what you type is sent, what comes back is shown."),
                    QStringLiteral("telnet netcat nc socket tcp udp tls openssl s_client port"), Runs::Connection}, place, parent)
    {
        setStartText(QStringLiteral("Connect"));
        mainHost("server");
        usePort(0);
        auto *row = options();
        m_transport = addCombo(row, "transport", {}, {{QStringLiteral("TCP"), QStringLiteral("tcp")}, {QStringLiteral("TLS"), QStringLiteral("tls")}, {QStringLiteral("UDP"), QStringLiteral("udp")}});
        m_form = addCombo(row, "form", QStringLiteral("as"), {{QStringLiteral("Text"), QStringLiteral("text")}, {QStringLiteral("Hexadecimal"), QStringLiteral("hex")}});
        m_ending = addCombo(row, "ending", QStringLiteral("each line ends with"),
                            {{QStringLiteral("CR LF (most servers)"), QByteArray("\r\n")}, {QStringLiteral("LF"), QByteArray("\n")}, {QStringLiteral("CR"), QByteArray("\r")}, {QStringLiteral("Nothing"), QByteArray()}});
        m_log = addText("log", true);
        row = addRow();
        m_line = new QLineEdit(this);
        m_line->setObjectName(QStringLiteral("line"));
        m_line->setPlaceholderText(QStringLiteral("what to send"));
        m_line->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        row->addWidget(m_line, 1);
        m_send = addSideButton(row, "send", QStringLiteral("Send"));
        connect(m_send, &QPushButton::clicked, this, &RawPage::sendLine);
        connect(m_line, &QLineEdit::returnPressed, this, &RawPage::sendLine);
        connect(m_form, &QComboBox::currentIndexChanged, this, [this] { m_ending->setEnabled(!hex()); });
        setOpen(nullptr);
    }

protected:
    void updatePlace() override
    {
        auto *udp = qobject_cast<QStandardItemModel *>(m_transport->model())->item(2);
        udp->setEnabled(!place()->remote());
        udp->setToolTip(place()->remote() ? QStringLiteral("SSH connections carry TCP only.") : QString());
        if (place()->remote() && m_transport->currentIndex() == 2)
            m_transport->setCurrentIndex(0);
    }
    void start() override
    {
        QString host;
        quint16 port = 0;
        if (!hostAndPort(&host, &port))
            return;
        m_log->clear();
        m_received = m_sent = 0;
        auto *run = begin(QStringLiteral("Connecting to %1 port %2…").arg(host).arg(port));
        const QString transport = m_transport->currentData().toString();
        if (transport == QStringLiteral("udp")) {
            ToolTasks::resolve(run, host, 0, [this, run, port](const QHostAddress &address, const QString &error) {
                if (address.isNull()) {
                    finish(error, true);
                    return;
                }
                auto *socket = new QUdpSocket(run);
                socket->connectToHost(address, port);
                connect(socket, &QUdpSocket::readyRead, run, [this, socket] {
                    while (socket->hasPendingDatagrams()) {
                        QByteArray data(int(socket->pendingDatagramSize()), '\0');
                        data.truncate(int(qMax<qint64>(0, socket->readDatagram(data.data(), data.size()))));
                        received(data);
                    }
                });
                connect(socket, &QUdpSocket::errorOccurred, run, [this, socket] { note(QStringLiteral("** %1").arg(socket->errorString())); });
                setOpen(socket);
                setStatus(QStringLiteral("Ready to send to %1 port %2.").arg(address.toString()).arg(port));
            });
            return;
        }
        openTcp(place(), host, port, 10000, run, [this, run, host, transport](QSslSocket *socket, const QString &error, double took) {
            if (!socket) {
                finish(error, true);
                return;
            }
            connect(socket, &QSslSocket::readyRead, run, [this, socket] { received(socket->readAll()); });
            connect(socket, &QSslSocket::disconnected, run, [this, socket] {
                if (const auto rest = socket->readAll(); !rest.isEmpty())
                    received(rest);
                finish(QStringLiteral("The server closed the connection. %1").arg(counts()));
            });
            const QString connected = QStringLiteral("Connected in %1").arg(millisecondsText(took));
            if (transport == QStringLiteral("tcp")) {
                setOpen(socket);
                setStatus(connected + QLatin1Char('.'));
                return;
            }
            connect(socket, &QSslSocket::sslErrors, run, [this, socket](const QList<QSslError> &errors) {
                note(QStringLiteral("** The certificate is NOT trusted: %1").arg(errors.constFirst().errorString()));
                socket->ignoreSslErrors();
            });
            connect(socket, &QSslSocket::errorOccurred, run, [this, socket](QAbstractSocket::SocketError code) {
                if (code == QAbstractSocket::SslHandshakeFailedError)
                    finish(QStringLiteral("TLS did not start: %1").arg(socket->errorString()), true);
            });
            connect(socket, &QSslSocket::encrypted, run, [this, socket, connected] {
                setOpen(socket);
                setStatus(QStringLiteral("%1, encrypted with %2.").arg(connected, socket->sessionCipher().name()));
            });
            socket->setPeerVerifyName(host);
            socket->startClientEncryption();
        });
    }
    void ended(bool stopped) override
    {
        setOpen(nullptr);
        if (stopped)
            setStatus(QStringLiteral("Closed. %1").arg(counts()), Mood::Ready);
    }

private:
    bool hex() const { return m_form->currentData() == QStringLiteral("hex"); }
    QString counts() const { return QStringLiteral("%1 bytes sent, %2 received.").arg(m_sent).arg(m_received); }
    void setOpen(QIODevice *socket)
    {
        m_socket = socket;
        m_line->setEnabled(socket);
        m_send->setEnabled(socket);
        if (socket)
            m_line->setFocus();
    }
    void note(const QString &text)
    {
        if (!m_log->toPlainText().isEmpty() && m_log->document()->lastBlock().length() > 1)
            m_log->appendPlainText(QString());
        m_log->moveCursor(QTextCursor::End);
        m_log->insertPlainText(text + QLatin1Char('\n'));
    }
    void received(const QByteArray &data)
    {
        m_received += data.size();
        const auto *bar = m_log->verticalScrollBar();
        const bool atEnd = bar->value() >= bar->maximum() - 2;
        QTextCursor cursor(m_log->document());
        cursor.movePosition(QTextCursor::End);
        if (hex()) {
            for (qsizetype at = 0; at < data.size(); at += 16) {
                const QByteArray part = data.mid(at, 16);
                QString readable;
                for (const char c : part)
                    readable += c >= 32 && c < 127 ? QLatin1Char(c) : QLatin1Char('.');
                cursor.insertText(QStringLiteral("%1  %2\n").arg(QString::fromLatin1(part.toHex(' ')), -47).arg(readable));
            }
        } else {
            QString text = QString::fromUtf8(data);
            text.remove(QLatin1Char('\r'));
            for (QChar &c : text)
                if (c < QLatin1Char(' ') && c != QLatin1Char('\n') && c != QLatin1Char('\t'))
                    c = QChar(0x2400 + c.unicode()); // shown, not obeyed
            // One endless line would make the window slow, and no limit of
            // lines would hold.
            int length = cursor.block().length() - 1;
            QString broken;
            for (const QChar c : std::as_const(text)) {
                if (c == QLatin1Char('\n'))
                    length = -1;
                else if (length >= LongLine) {
                    broken += QLatin1Char('\n');
                    length = 0;
                }
                broken += c;
                ++length;
            }
            cursor.insertText(broken);
        }
        if (atEnd)
            m_log->verticalScrollBar()->setValue(m_log->verticalScrollBar()->maximum());
        // Until something is sent, how it is connected stays readable.
        if (m_sent > 0)
            setStatus(counts());
    }
    void sendLine()
    {
        if (!m_socket)
            return;
        QByteArray data;
        if (hex()) {
            QString problem;
            data = ToolLogic::decode(ToolLogic::Encoding::Hex, m_line->text().toLatin1(), &problem);
            if (!problem.isEmpty()) {
                setStatus(problem, true);
                return;
            }
        } else {
            data = m_line->text().toUtf8() + m_ending->currentData().toByteArray();
        }
        note(QStringLiteral("> %1").arg(m_line->text()));
        m_sent += data.size();
        m_socket->write(data);
        setStatus(counts());
        m_line->clear();
    }

    QLineEdit *m_line;
    QComboBox *m_transport, *m_form, *m_ending;
    QPlainTextEdit *m_log;
    QPushButton *m_send;
    QIODevice *m_socket = nullptr;
    qint64 m_sent = 0, m_received = 0;
};

// ---- Download ----

class DownloadPage final : public ToolPage
{
public:
    DownloadPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("download"), QStringLiteral("wget"), QStringLiteral("download"), QStringLiteral("A file from the web or an FTP server, resumed where it stopped."),
                    QStringLiteral("wget curl http ftp file fetch"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Download"));
        build();
    }
    ~DownloadPage() override
    {
        if (m_download) {
            m_download->disconnect(this);
            m_download->abort();
        }
    }
    QString report() const override { return status(); }

protected:
    void start() override;
    void ended(bool stopped) override;

private:
    void build();
    void finishDownload(const QString &message, Mood mood);
    void startDownloadTransfer(const QString &name);
    void startFtpDownload(const QUrl &url, const QString &folder);

    int m_downloadTransfer = 0; // TransferList id, 0 when none
    QLineEdit *m_downloadUrl = nullptr;
    QComboBox *m_downloadFolder = nullptr;
    QLineEdit *m_downloadCustom = nullptr;
    QCheckBox *m_downloadResume = nullptr;
    QCheckBox *m_downloadInsecure = nullptr;
    QByteArray m_accepted; // the certificate the user allowed, for this download
    QProgressBar *m_downloadProgress = nullptr;
    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_download;
    QPointer<FtpSession> m_ftpDownload;
    QFile *m_downloadFile = nullptr;
    QElapsedTimer m_downloadClock;
};

void DownloadPage::build()
{
    m_downloadUrl = mainEdit("url", QStringLiteral("URL:"), QStringLiteral("https://… or http://…"));
    usePortOfUrl();
    auto *row = options();
    m_downloadFolder = addCombo(row, "folder", QStringLiteral("save to"), {{QStringLiteral("My Downloads folder"), QStringLiteral("downloads")},
                                                                           {QStringLiteral("The package's shared folder (Local Servers)"), QStringLiteral("shared")},
                                                                           {QStringLiteral("Another folder"), QStringLiteral("custom")}});
    m_downloadFolder->setMinimumContentsLength(18);
    m_downloadFolder->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_downloadCustom = addEdit(row, "custom", {}, {});
    auto *browse = addButton(row, "browseFolder", QStringLiteral("Browse…"));
    row = moreRow();
    m_downloadResume = addCheck(row, "resume", QStringLiteral("Resume a partly downloaded file"), true);
    m_downloadInsecure = addCheck(row, "insecure", QStringLiteral("Ignore certificate errors"), false, QStringLiteral("Only for lab equipment with self-signed certificates"));
    row->addStretch();
    m_downloadProgress = new QProgressBar(this);
    body()->addWidget(m_downloadProgress);
    body()->addStretch();
    const auto updateFolder = [this, browse] {
        const bool custom = m_downloadFolder->currentData().toString() == QStringLiteral("custom");
        m_downloadCustom->setEnabled(custom);
        browse->setEnabled(custom);
    };
    connect(m_downloadFolder, &QComboBox::currentIndexChanged, this, updateFolder);
    updateFolder();
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString folder = FileDialogs::existingDirectory(this, QStringLiteral("Save Downloads In"),
                                                                 m_downloadCustom->text());
        if (!folder.isEmpty())
            m_downloadCustom->setText(folder);
    });
}

void DownloadPage::ended(bool stopped)
{
    if (!stopped)
        return;
    if (m_download)
        m_download->abort(); // its "finished" cleans up
    if (m_ftpDownload) {
        m_ftpDownload->cancelTransfers();
        finishDownload(QStringLiteral("Stopped."), Mood::Ready);
    }
}

void DownloadPage::start()
{
    const QUrl url = QUrl::fromUserInput(m_downloadUrl->text().trimmed());
    const QString scheme = url.scheme().toLower();
    const bool ftp = scheme == QStringLiteral("ftp") || scheme == QStringLiteral("ftps")
                     || scheme == QStringLiteral("ftpes");
    if (!url.isValid() || (scheme != QStringLiteral("http") && scheme != QStringLiteral("https") && !ftp)) {
        setStatus(QStringLiteral("Enter an address to download. It begins with http://, https://, ftp://, ftps:// "
                                 "(implicit TLS) or ftpes:// (explicit TLS)."), true);
        return;
    }
    // HTTPS needs a TLS library (bundled).
    if (scheme == QStringLiteral("https") && !QSslSocket::supportsSsl()) {
        setStatus(QStringLiteral("HTTPS is not available. No TLS library could be loaded; http:// still works."), true);
        return;
    }
    QString folder;
    const QString choice = m_downloadFolder->currentData().toString();
    if (choice == QStringLiteral("shared"))
        folder = portableFilePath(QStringLiteral("shared"));
    else if (choice == QStringLiteral("custom"))
        folder = m_downloadCustom->text().trimmed();
    else
        folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        setStatus(QStringLiteral("Choose a folder to save in."), true);
        return;
    }
    if (ftp) {
        startFtpDownload(url, folder);
        return;
    }
    QString name = QFileInfo(url.path()).fileName();
    if (name.isEmpty())
        name = QStringLiteral("download");
    m_downloadFile = new QFile(QDir(folder).filePath(name), this);
    const bool resume = m_downloadResume->isChecked() && m_downloadFile->exists() && m_downloadFile->size() > 0;
    if (!m_downloadFile->open(resume ? QIODevice::Append : QIODevice::WriteOnly)) {
        setStatus(QStringLiteral("Cannot write %1: %2")
                      .arg(QDir::toNativeSeparators(m_downloadFile->fileName()), m_downloadFile->errorString()), true);
        delete m_downloadFile;
        m_downloadFile = nullptr;
        return;
    }
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    // HTTP/1.1 only: Qt's HTTP/2 client has a use-after-free a server can
    // trigger (CVE-2026-95620, Qt 6.9.0 to 6.11.2: both packages' Qt). A
    // single download gains nothing from HTTP/2.
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpsRemote"));
    // The file as the server has it. Unpacked on the way, it would not be that
    // file, Resume would count wrong, and Qt's reading of Brotli can be crashed
    // by a server (CVE-2026-134929, CVE-2026-134930: the Linux package's Qt).
    request.setRawHeader("Accept-Encoding", "identity");
    const qint64 already = resume ? m_downloadFile->size() : 0;
    if (already > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(already) + '-');
    m_download = m_network->get(request);
    startDownloadTransfer(QFileInfo(m_downloadFile->fileName()).fileName());
    m_downloadClock.start();
    m_downloadProgress->setValue(0);
    begin(QStringLiteral("Downloading %1. To %2").arg(name, QDir::toNativeSeparators(m_downloadFile->fileName())));
    // Not trusted: only with the setting, or the very certificate the user
    // allowed when asked.
    auto refused = std::make_shared<QPair<QSslCertificate, QString>>();
    connect(m_download, &QNetworkReply::sslErrors, m_download,
            [reply = m_download, refused, insecure = m_downloadInsecure->isChecked(), accepted = std::exchange(m_accepted, {})](const QList<QSslError> &errors) {
                const auto certificate = reply->sslConfiguration().peerCertificate();
                if (insecure || (!accepted.isEmpty() && certificate.digest(QCryptographicHash::Sha256) == accepted))
                    reply->ignoreSslErrors();
                else
                    *refused = {certificate, errors.constFirst().errorString()};
            });
    connect(m_download, &QNetworkReply::metaDataChanged, this, [this, already] {
        // A server that ignores the range sends the whole file again.
        const int status = m_download->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (already > 0 && status == 200) {
            m_downloadFile->resize(0);
            m_downloadFile->seek(0);
        }
    });
    connect(m_download, &QNetworkReply::readyRead, this, [this] {
        m_downloadFile->write(m_download->readAll());
    });
    connect(m_download, &QNetworkReply::downloadProgress, this, [this, already](qint64 received, qint64 total) {
        const double seconds = qMax(0.001, m_downloadClock.elapsed() / 1000.0);
        if (total > 0) {
            m_downloadProgress->setMaximum(1000);
            m_downloadProgress->setValue(int(1000 * (already + received) / qMax<qint64>(1, already + total)));
        } else {
            m_downloadProgress->setMaximum(0); // unknown size
        }
        if (!running())
            return; // being stopped
        setStatus(QStringLiteral("%1 MB at %2 MB/s")
                      .arg((already + received) / 1048576.0, 0, 'f', 1)
                      .arg(received / 1048576.0 / seconds, 0, 'f', 1));
        TransferList::instance()->update(m_downloadTransfer, {}, quint64(already + received),
                                         total > 0 ? quint64(already + total) : 0, status());
    });
    connect(m_download, &QNetworkReply::finished, this, [this, refused] {
        m_downloadFile->write(m_download->readAll());
        const auto error = m_download->error();
        const int status = m_download->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // For OPSREMOTE_LOG: which protocol the download used (never HTTP/2).
        qInfo().noquote() << "Download: status" << status << "HTTP/2"
                          << m_download->attribute(QNetworkRequest::Http2WasUsedAttribute).toBool();
        if (error == QNetworkReply::OperationCanceledError)
            finishDownload(QStringLiteral("Stopped. The part downloaded is kept for resuming."), Mood::Ready);
        else if (!refused->first.isNull()) {
            const QString host = m_download->url().host();
            const QByteArray digest = refused->first.digest(QCryptographicHash::Sha256);
            finishDownload(QStringLiteral("The certificate of %1 is not trusted. %2").arg(host, refused->second), Mood::Bad);
            ask(QStringLiteral("The certificate of %1 is not trusted. Download anyway?").arg(host),
                QStringLiteral("%1 SHA-256: %2").arg(refused->second, QString::fromLatin1(digest.toHex(':'))), QStringLiteral("Download"), [this, digest](bool yes) {
                    if (!yes || running())
                        return;
                    m_accepted = digest;
                    start();
                });
        }
        else if (error != QNetworkReply::NoError && status != 416)
            finishDownload(QStringLiteral("The download failed. %1").arg(m_download->errorString()), Mood::Bad);
        else
            finishDownload(QStringLiteral("Saved %1 (%2 MB).")
                               .arg(QDir::toNativeSeparators(m_downloadFile->fileName()))
                               .arg(m_downloadFile->size() / 1048576.0, 0, 'f', 1), Mood::Good);
    });
}

// FTP addresses: the same client as FTP sessions, for one file. An existing
// file is replaced (FTP downloads do not resume).
void DownloadPage::startFtpDownload(const QUrl &url, const QString &folder)
{
    const QString path = url.path(QUrl::FullyDecoded);
    if (path.isEmpty() || path.endsWith(QLatin1Char('/'))) {
        setStatus(QStringLiteral("The address needs a file, as in ftp://server/folder/file."), true);
        return;
    }
    const auto defaults = loadFtpDefaults();
    FtpConnectionSettings settings;
    settings.host = url.host();
    const QString scheme = url.scheme().toLower();
    settings.security = scheme == QStringLiteral("ftps")    ? QStringLiteral("implicit")
                        : scheme == QStringLiteral("ftpes") ? QStringLiteral("explicit")
                                                            : defaults.security;
    settings.port = quint16(url.port(settings.security == QStringLiteral("implicit") ? 990 : 21));
    settings.username = url.userName(QUrl::FullyDecoded);
    settings.password = url.password(QUrl::FullyDecoded);
    settings.passive = defaults.mode != QStringLiteral("active");
    settings.listing = defaults.listing;
    settings.connectTimeout = defaults.connectTimeout;
    settings.keepaliveSeconds = 0;
    settings.knownCertificatesPath = portableFilePath(QStringLiteral("settings/ftp_certificates"));
    if (!settings.username.isEmpty() && settings.password.isEmpty()) {
        bool ok = false;
        settings.password = QInputDialog::getText(this, QStringLiteral("FTP Log-on"),
                                                  QStringLiteral("Password for %1 on %2:")
                                                      .arg(settings.username, settings.host),
                                                  QLineEdit::Password, QString(), &ok);
        if (!ok)
            return;
    }
    auto *session = new FtpSession(this);
    m_ftpDownload = session;
    startDownloadTransfer(QFileInfo(path).fileName());
    m_downloadClock.start();
    m_downloadProgress->setMaximum(1000);
    m_downloadProgress->setValue(0);
    begin(QStringLiteral("Connecting to %1…").arg(settings.host));
    const bool insecure = m_downloadInsecure->isChecked();
    connect(session, &FtpSession::certificateQuestion, this,
            [this, session, insecure](const QString &problems, const QString &fingerprint,
                                      const QString &details, bool) {
                if (insecure) {
                    session->answerCertificate(FtpCertificateDecision::AcceptOnce);
                    return;
                }
                ask(QStringLiteral("The server's certificate is not trusted. Download anyway?"),
                    QStringLiteral("%1 %2 SHA-256: %3").arg(problems, details, fingerprint).simplified(), QStringLiteral("Download"),
                    [session = QPointer(session)](bool yes) {
                        if (session)
                            session->answerCertificate(yes ? FtpCertificateDecision::AcceptOnce : FtpCertificateDecision::Reject);
                    });
            });
    connect(session, &FtpSession::plainTextQuestion, this, [this, session](const QString &message) {
        ask(QStringLiteral("The connection is not encrypted. Download anyway?"), message.simplified(), QStringLiteral("Download"), [session = QPointer(session)](bool yes) {
            if (session)
                session->answerPlainText(yes, false);
        });
    });
    connect(session, &FtpSession::loginFailed, this, [this](const QString &message) {
        finishDownload(QStringLiteral("The log-on failed. %1").arg(message), Mood::Bad);
    });
    connect(session, &FtpSession::disconnected, this, [this](const QString &reason, bool) {
        finishDownload(QStringLiteral("The download failed. %1").arg(reason), Mood::Bad);
    });
    connect(session, &RemoteFileSession::sftpReady, this, [this, session, path, folder] {
        setStatus(QStringLiteral("Downloading %1…").arg(path));
        session->download({path}, folder, SftpConflictResolution::Overwrite);
    });
    connect(session, &RemoteFileSession::transferProgress, this,
            [this](int, const QString &, quint64 done, quint64 total) {
                const double seconds = qMax(0.001, m_downloadClock.elapsed() / 1000.0);
                m_downloadProgress->setValue(total > 0 ? int(1000 * done / total) : 0);
                setStatus(QStringLiteral("%1 MB at %2 MB/s")
                              .arg(done / 1048576.0, 0, 'f', 1)
                              .arg(done / 1048576.0 / seconds, 0, 'f', 1));
                TransferList::instance()->update(m_downloadTransfer, {}, done, total, status());
            });
    connect(session, &RemoteFileSession::transferFinished, this,
            [this, path, folder](int, bool, const QString &, int files, int, const QStringList &errors,
                                 bool cancelled) {
                const QString saved = QDir(folder).filePath(QFileInfo(path).fileName());
                if (cancelled)
                    finishDownload(QStringLiteral("Stopped."), Mood::Ready);
                else if (!errors.isEmpty() || files == 0)
                    finishDownload(QStringLiteral("The download failed. %1").arg(errors.isEmpty()
                                                                                     ? QStringLiteral("Nothing was downloaded.")
                                                                                     : errors.join(QLatin1Char(' '))), Mood::Bad);
                else
                    finishDownload(QStringLiteral("Saved %1 (%2 MB).")
                                       .arg(QDir::toNativeSeparators(saved))
                                       .arg(QFileInfo(saved).size() / 1048576.0, 0, 'f', 1), Mood::Good);
            });
    session->connectToHost(settings);
    settings.password.fill(QChar(0));
}

// In the Transfers list too (as "Network Tools"); ✕ there is Stop here.
void DownloadPage::startDownloadTransfer(const QString &name)
{
    const QPointer<DownloadPage> window(this);
    m_downloadTransfer = TransferList::instance()->start(
        this, name, false,
        [window] {
            if (window)
                window->stop();
        },
        QStringLiteral("Stop the download (Network Tools)"));
}


void DownloadPage::finishDownload(const QString &message, Mood mood)
{
    TransferList::instance()->finish(m_downloadTransfer, mood == Mood::Good    ? TransferList::State::Done
                                                         : mood == Mood::Ready ? TransferList::State::Cancelled
                                                                               : TransferList::State::Failed);
    m_downloadTransfer = 0;
    if (m_ftpDownload) {
        disconnect(m_ftpDownload, nullptr, this, nullptr);
        m_ftpDownload->deleteLater();
        m_ftpDownload = nullptr;
    }
    if (m_downloadFile) {
        m_downloadFile->close();
        m_downloadFile->deleteLater();
        m_downloadFile = nullptr;
    }
    if (m_download)
        m_download->deleteLater();
    m_download = nullptr;
    m_downloadProgress->setMaximum(1000);
    if (running())
        finish(message, mood);
    else
        setStatus(message, mood); // stopped by the user
}

// ---- Bandwidth ----

class BandwidthPage final : public ToolPage
{
public:
    BandwidthPage(ToolPlace *place, QWidget *parent)
        : ToolPage({QStringLiteral("bandwidth"), QStringLiteral("iperf3"), QStringLiteral("bandwidth"), QStringLiteral("How much fits through the way to another computer with iperf3."),
                    QStringLiteral("speed throughput iperf mbit"), Runs::Here}, place, parent)
    {
        setStartText(QStringLiteral("Measure"));
        build();
    }
    ~BandwidthPage() override
    {
        if (m_bandwidth)
            m_bandwidth->stop();
    }
    QString report() const override { return m_bandwidthOutput->toPlainText(); }

protected:
    void start() override;
    void ended(bool stopped) override
    {
        if (stopped && m_bandwidth)
            m_bandwidth->stop();
    }

private:
    void build();

    QComboBox *m_bandwidthMode = nullptr;
    QLineEdit *m_bandwidthHost = nullptr;
    QSpinBox *m_bandwidthPort = nullptr;
    QSpinBox *m_bandwidthSeconds = nullptr;
    QSpinBox *m_bandwidthStreams = nullptr;
    QComboBox *m_bandwidthDirection = nullptr;
    QComboBox *m_bandwidthListen = nullptr;
    QPlainTextEdit *m_bandwidthOutput = nullptr;
    QWidget *m_bandwidthGraph = nullptr;
    QPointer<IperfTest> m_bandwidth;
};

void BandwidthPage::build()
{
    auto *page = this;
    auto *layout = body();
    m_bandwidthHost = mainHost("host", QStringLiteral("Host:"), QStringLiteral("host running iperf3 -s"));
    m_bandwidthPort = usePort(5201);
    auto *row = options();
    m_bandwidthMode = addCombo(row, "mode", {}, {{QStringLiteral("Test against a server"), QStringLiteral("client")}, {QStringLiteral("Be the server"), QStringLiteral("server")}});
    m_bandwidthMode->setItemData(1, QStringLiteral("iperf3 -c on other computers tests against this one"), Qt::ToolTipRole);
    m_bandwidthDirection = addCombo(row, "direction", {}, {{QStringLiteral("Upload"), false}, {QStringLiteral("Download"), true}});
    m_bandwidthDirection->setToolTip(QStringLiteral("Upload: this computer sends. Download: the server sends."));
    auto *seconds = addLabel(row, QStringLiteral("at most"));
    LookChange::follow(seconds, "width", [seconds] {
        QLabel longest(QStringLiteral("at most")); // "for" is shorter
        longest.setFont(seconds->font());
        seconds->setMinimumWidth(longest.sizeHint().width());
    });
    seconds->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_bandwidthSeconds = addSpin(row, "seconds", {}, 1, 3600, 10, QStringLiteral(" s"));
    row = moreRow();
    m_bandwidthStreams = addSpin(row, "streams", QStringLiteral("Parallel streams:"), 1, 64, 1);
    m_bandwidthListen = ListenAddress::makeBox(ListenAddress::All, page);
    m_bandwidthListen->setObjectName(QStringLiteral("listen"));
    addLabel(row, QStringLiteral("As the server, listen on:"), m_bandwidthListen);
    row->addWidget(m_bandwidthListen);
    row->addStretch();
    m_bandwidthGraph = new BandwidthGraph(page);
    layout->addWidget(m_bandwidthGraph);
    m_bandwidthOutput = new QPlainTextEdit(page);
    m_bandwidthOutput->setMaximumBlockCount(Limits::load().textLines);
    m_bandwidthOutput->setReadOnly(true);
    m_bandwidthOutput->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(m_bandwidthOutput, 1);
    new PanelMenu(m_bandwidthOutput, [this] { return nameParts(); });
    layout->addWidget(hint(QStringLiteral(
        "Speaks the iperf3 protocol (TCP), so it works with iperf3 on servers, routers, and "
        "phones without an iperf3 program here. As the server, other computers run "
        "iperf3 -c <this computer>; the firewall may ask the first time."), page));
    m_bandwidthOutput->setObjectName(QStringLiteral("output"));
    // The client's fields have no meaning for the server, which follows its
    // clients; there the duration is the longest test it accepts.
    const auto updateMode = [this, seconds] {
        const bool client = m_bandwidthMode->currentData().toString() == QStringLiteral("client");
        for (QWidget *field : {static_cast<QWidget *>(m_bandwidthHost), static_cast<QWidget *>(m_bandwidthStreams),
                               static_cast<QWidget *>(m_bandwidthDirection)})
            field->setEnabled(client);
        m_bandwidthListen->setEnabled(!client);
        setStartText(client ? QStringLiteral("Measure") : QStringLiteral("Listen"));
        seconds->setText(client ? QStringLiteral("for") : QStringLiteral("at most"));
        m_bandwidthSeconds->setToolTip(client ? QString()
                                              : QStringLiteral("Clients asking for a longer test are refused, "
                                                               "and a test is stopped after it."));
    };
    connect(m_bandwidthMode, &QComboBox::currentIndexChanged, page, updateMode);
    updateMode();
}

void BandwidthPage::start()
{
    if (m_bandwidth) {
        // The one stopped just now still takes its leave.
        connect(m_bandwidth, &QObject::destroyed, this, [this] {
            if (!running())
                start();
        }, Qt::QueuedConnection);
        return;
    }
    IperfTest::Settings settings;
    settings.server = m_bandwidthMode->currentData().toString() == QStringLiteral("server");
    settings.seconds = m_bandwidthSeconds->value();
    settings.streams = m_bandwidthStreams->value();
    settings.reverse = m_bandwidthDirection->currentData().toBool();
    settings.listen = m_bandwidthListen->currentData().toString();
    settings.port = quint16(m_bandwidthPort->value());
    if (!settings.server && !hostAndPort(&settings.host, &settings.port))
        return;
    if (settings.port == 0) {
        setStatus(QStringLiteral("Enter the port to listen on."), true);
        return;
    }
    m_bandwidthOutput->clear();
    static_cast<BandwidthGraph *>(m_bandwidthGraph)->clear();
    begin(settings.server ? QStringLiteral("Waiting for iperf3 clients on port %1.").arg(settings.port) : QStringLiteral("Measuring with %1…").arg(settings.host));
    m_bandwidth = IperfTest::start(settings, [this](IperfTest *test) {
        connect(test, &IperfTest::line, m_bandwidthOutput, &QPlainTextEdit::appendPlainText);
        connect(test, &IperfTest::interval, this, [this](double, double bits) {
            static_cast<BandwidthGraph *>(m_bandwidthGraph)->add(bits);
            if (running())
                setStatus(QStringLiteral("%1 Mbit/s").arg(bits / 1e6, 0, 'f', 0));
        });
        connect(test, &IperfTest::finished, this, [this](const QString &summary, bool error) {
            m_bandwidthOutput->appendPlainText(error ? QStringLiteral("Error: %1").arg(summary) : summary);
            finish(summary, error);
        });
    });
}

}

namespace ToolPages {
ToolPage *httpRequest(ToolPlace *place, QWidget *parent) { return new HttpPage(place, parent); }
ToolPage *rawConnection(ToolPlace *place, QWidget *parent) { return new RawPage(place, parent); }
ToolPage *download(ToolPlace *place, QWidget *parent) { return new DownloadPage(place, parent); }
ToolPage *bandwidth(ToolPlace *place, QWidget *parent) { return new BandwidthPage(place, parent); }
}

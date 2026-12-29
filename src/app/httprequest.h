// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "httpreader.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

class QSslSocket;
class QTimer;

// One HTTP request as the HTTP Request tool sends it. Where the connection
// goes, the TLS server name (SNI) and the Host header can each differ from
// the URL's host, like curl's --connect-to and -H Host:.
struct HttpRequestSpec
{
    struct Header
    {
        bool enabled = true;
        QString name;
        QString value;
        bool operator==(const Header &) const = default;
    };

    QString method = QStringLiteral("GET");
    QString url;
    QString connectTo; // host[:port]; empty: the URL's
    QString sni; // empty: the URL's host (none for an IP address)
    QString hostHeader; // empty: the URL's host[:port]
    QList<Header> headers;
    QByteArray body;
    QString contentType; // sent when the headers have none and there is a body
    bool verifyCertificates = true;
    bool followRedirects = true;
    int maxRedirects = 10;
    int timeoutSeconds = 30;
    qint64 maxBodyBytes = 50LL * 1024 * 1024;
    QString userAgent;

    bool operator==(const HttpRequestSpec &) const = default;
};

// Sends one request (and follows redirects when asked), measuring each step.
class HttpRequester final : public QObject
{
    Q_OBJECT

public:
    explicit HttpRequester(QObject *parent = nullptr);
    ~HttpRequester() override;

    // Connections are made by this instead (Network Tools: from a server);
    // through: its name, empty for this computer (then connections are made
    // here).
    using Connected = std::function<void(QSslSocket *socket, const QString &error, double milliseconds)>;
    using Connector = std::function<void(const QString &host, quint16 port, QObject *context, Connected connected)>;
    void setConnector(const QString &through, Connector connector);

    void send(const HttpRequestSpec &spec);
    void cancel();
    bool busy() const { return m_busy; }

signals:
    void finished(const HttpResponse &response);

private:
    void start(const QUrl &url);
    void connectTo(const QHostAddress &address);
    void takeSocket(QSslSocket *socket);
    void startTls();
    void sendRequest();
    void readSocket();
    void complete(const QString &error);
    void cleanup();

    QString m_through;
    Connector m_connector;
    QObject *m_link = nullptr; // a connection being made by m_connector
    HttpRequestSpec m_spec;
    QUrl m_url;
    QString m_method;
    QByteArray m_body;
    bool m_overridesApply = true; // still on the URL the overrides were for
    QString m_connectHost;
    quint16 m_connectPort = 0;
    HttpResponse m_response;
    QStringList m_redirects;
    QSslSocket *m_socket = nullptr;
    QTimer *m_timeout = nullptr;
    QElapsedTimer m_clock;
    int m_lookupId = -1;
    HttpReader m_reader;
    bool m_busy = false;
    int m_generation = 0;
};

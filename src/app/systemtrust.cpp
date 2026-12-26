// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "systemtrust.h"
#include "appdirs.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QMutex>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QTemporaryDir>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <memory>

namespace {

QList<QSslCertificate> systemAuthorities()
{
    static const QList<QSslCertificate> authorities = [] {
        auto found = QSslConfiguration::systemCaCertificates();
        // OPSREMOTE_TEST_CA=file: one more, for tests (nothing is installed).
        if (const auto file = qEnvironmentVariable("OPSREMOTE_TEST_CA"); !file.isEmpty())
            found += QSslCertificate::fromPath(file);
        return found;
    }();
    return authorities;
}

struct Free
{
    void operator()(BIO *bio) const { BIO_free(bio); }
    void operator()(X509 *certificate) const { X509_free(certificate); }
    void operator()(X509_STORE *store) const { X509_STORE_free(store); }
    void operator()(X509_STORE_CTX *context) const { X509_STORE_CTX_free(context); }
    void operator()(STACK_OF(X509) *chain) const { sk_X509_pop_free(chain, X509_free); }
};
template<typename T>
using Owned = std::unique_ptr<T, Free>;

X509_STORE *trustedStore()
{
    static const Owned<X509_STORE> store = [] {
        Owned<X509_STORE> made(X509_STORE_new());
        for (const auto &authority : systemAuthorities()) {
            const QByteArray der = authority.toDer();
            auto *data = reinterpret_cast<const unsigned char *>(der.constData());
            const Owned<X509> certificate(d2i_X509(nullptr, &data, long(der.size())));
            if (made && certificate)
                X509_STORE_add_cert(made.get(), certificate.get());
        }
        return made;
    }();
    return store.get();
}

}

bool SystemTrust::isTrusted(const QByteArray &chainPem, const QString &host)
{
    const Owned<BIO> input(BIO_new_mem_buf(chainPem.constData(), int(chainPem.size())));
    const Owned<X509> server(input ? PEM_read_bio_X509(input.get(), nullptr, nullptr, nullptr) : nullptr);
    const Owned<STACK_OF(X509)> chain(sk_X509_new_null());
    const Owned<X509_STORE_CTX> context(X509_STORE_CTX_new());
    bool trusted = false;
    if (server && chain && context && trustedStore() && !host.isEmpty()) {
        while (X509 *issuer = PEM_read_bio_X509(input.get(), nullptr, nullptr, nullptr)) {
            if (sk_X509_push(chain.get(), issuer) <= 0)
                X509_free(issuer);
        }
        const QByteArray name = host.toUtf8();
        const bool named = QHostAddress(host).isNull()
                               ? X509_check_host(server.get(), name.constData(), size_t(name.size()), 0, nullptr) == 1
                               : X509_check_ip_asc(server.get(), name.constData(), 0) == 1;
        trusted = named && X509_STORE_CTX_init(context.get(), trustedStore(), server.get(), chain.get()) == 1
                  && X509_STORE_CTX_set_purpose(context.get(), X509_PURPOSE_SSL_SERVER) == 1
                  && X509_verify_cert(context.get()) == 1;
    }
    // Left behind, they would be taken for a later connection's error.
    ERR_clear_error();
    return trusted;
}

namespace {
// The name pattern of the file with the authorities.
const QString AuthoritiesFolder = QStringLiteral("opsremote-authorities-XXXXXX");
constexpr int LeftoverSeconds = 3600;
QMutex authoritiesMutex;
std::unique_ptr<QTemporaryDir> authorities; // private folder holding the file
QDateTime authoritiesMade;
}

QString SystemTrust::authoritiesFile()
{
    const QMutexLocker lock(&authoritiesMutex);
    const QString name = QStringLiteral("authorities.pem");
    // A new one well before another OpsRemote's start may take it for a
    // leftover: once it is removed from a temporary folder all users share,
    // someone else could put their own under the same name.
    const qint64 age = authoritiesMade.isValid() ? authoritiesMade.secsTo(QDateTime::currentDateTime()) : 0;
    if (!authorities || age < 0 || age > LeftoverSeconds / 2 || !QFile::exists(authorities->filePath(name))) {
        authorities.reset();
        QByteArray all;
        for (const auto &authority : systemAuthorities())
            all += authority.toPem();
        auto made = std::make_unique<QTemporaryDir>(QDir::temp().filePath(AuthoritiesFolder));
        if (!all.isEmpty() && made->isValid()) {
            restrictToOwner(made->path());
            if (savePrivateFile(made->filePath(name), all)) {
                authorities = std::move(made);
                authoritiesMade = QDateTime::currentDateTime();
            }
        }
    }
    return authorities ? QDir::toNativeSeparators(authorities->filePath(name)) : QString();
}

void SystemTrust::removeAuthoritiesFile()
{
    // The process is ending, perhaps with a thread stuck: never wait for it.
    if (!authoritiesMutex.tryLock())
        return;
    authorities.reset();
    authoritiesMutex.unlock();
}

void SystemTrust::removeLeftoverFiles()
{
    removeOldTemporaryFiles(AuthoritiesFolder, LeftoverSeconds);
    // As 0.7.1's test versions left them: a file without a folder.
    removeOldTemporaryFiles(AuthoritiesFolder + QStringLiteral(".pem"), LeftoverSeconds);
}

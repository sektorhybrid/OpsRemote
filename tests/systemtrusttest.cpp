// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
// Which server certificates src/app/systemtrust accepts: an authority made
// here stands in for one the system trusts (OPSREMOTE_TEST_CA). Also that the
// system's own list is there, and the file made of it. Nothing is installed.

#include "appdirs.h"
#include "systemtrust.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QTemporaryDir>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>

#include <cstdio>
#include <memory>

static int failures = 0;

static void check(const char *name, bool good)
{
    std::printf("%s %s\n", good ? "ok  " : "FAIL", name);
    std::fflush(stdout);
    failures += good ? 0 : 1;
}

struct Issued
{
    std::shared_ptr<X509> certificate;
    std::shared_ptr<EVP_PKEY> key;
};

// A certificate for names ("DNS:…,IP:…"; empty: an authority), signed by
// issuer (itself when null), valid from 1 day ago for days.
static Issued issue(const char *commonName, const char *names, const Issued *issuer, int days = 30)
{
    static long serial = 1;
    EVP_PKEY *key = EVP_RSA_gen(2048);
    X509 *certificate = X509_new();
    X509_set_version(certificate, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(certificate), ++serial);
    X509_gmtime_adj(X509_getm_notBefore(certificate), -5 * 86400L);
    X509_gmtime_adj(X509_getm_notAfter(certificate), days * 86400L);
    X509_NAME *subject = X509_NAME_new();
    X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
                               reinterpret_cast<const unsigned char *>(commonName), -1, -1, 0);
    X509_set_subject_name(certificate, subject);
    X509_set_issuer_name(certificate, issuer ? X509_get_subject_name(issuer->certificate.get()) : subject);
    X509_NAME_free(subject);
    X509_set_pubkey(certificate, key);
    const auto add = [certificate](int kind, const char *value) {
        if (X509_EXTENSION *extension = X509V3_EXT_conf_nid(nullptr, nullptr, kind, value)) {
            X509_add_ext(certificate, extension, -1);
            X509_EXTENSION_free(extension);
        }
    };
    if (*names)
        add(NID_subject_alt_name, names);
    else
        add(NID_basic_constraints, "critical,CA:TRUE");
    X509_sign(certificate, issuer ? issuer->key.get() : key, EVP_sha256());
    return {{certificate, X509_free}, {key, EVP_PKEY_free}};
}

static QByteArray pem(const Issued &issued)
{
    BIO *out = BIO_new(BIO_s_mem());
    PEM_write_bio_X509(out, issued.certificate.get());
    char *data = nullptr;
    const long size = BIO_get_mem_data(out, &data);
    const QByteArray text(data, qsizetype(size));
    BIO_free(out);
    return text;
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const Issued authority = issue("Test authority", "", nullptr);
    const Issued between = issue("Test authority 2", "", &authority);
    const Issued stranger = issue("Unknown authority", "", nullptr);
    QTemporaryDir folder;
    const QString file = folder.filePath(QStringLiteral("authority.pem"));
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly) || out.write(pem(authority)) <= 0)
        return 2;
    out.close();
    qputenv("OPSREMOTE_TEST_CA", QFile::encodeName(file));

    const auto trusted = [](const QByteArray &chain, const char *host) {
        return SystemTrust::isTrusted(chain, QString::fromUtf8(host));
    };
    const QByteArray good = pem(issue("server", "DNS:server.example,DNS:*.lab.example,IP:192.0.2.7", &authority));
    check("trusted, right name", trusted(good, "server.example"));
    check("trusted, capital letters", trusted(good, "Server.Example"));
    check("trusted, by wildcard", trusted(good, "pc.lab.example"));
    check("trusted, by address", trusted(good, "192.0.2.7"));
    check("wrong name refused", !trusted(good, "other.example"));
    check("wrong address refused", !trusted(good, "192.0.2.8"));
    check("no name refused", !trusted(good, ""));
    const Issued viaSecond = issue("server", "DNS:server.example", &between);
    check("trusted through the chain sent", trusted(pem(viaSecond) + pem(between), "server.example"));
    check("a gap in the chain refused", !trusted(pem(viaSecond), "server.example"));
    check("unknown authority refused", !trusted(pem(issue("server", "DNS:server.example", &stranger)), "server.example"));
    check("self-signed refused", !trusted(pem(issue("server", "DNS:server.example", nullptr)), "server.example"));
    check("expired refused", !trusted(pem(issue("server", "DNS:server.example", &authority, -1)), "server.example"));
    check("not a certificate refused", !trusted("nonsense", "server.example"));

    const auto system = QSslConfiguration::systemCaCertificates().size();
    std::printf("     the system trusts %d authorities\n", int(system));
    check("the system's own list is there", system > 0);
    const QString path = SystemTrust::authoritiesFile();
    const auto written = QSslCertificate::fromPath(path).size();
    check("the file holds all of them and the test's", written == system + 1);
    // Nobody else on this computer may put a file of their own there.
    const QString inside = QFileInfo(path).absolutePath();
    std::printf("     its folder: %s\n", qPrintable(ownerOnlyReport(inside)));
#ifndef Q_OS_WIN
    check("in a folder only this user can use", ownerOnlyReport(inside) == QStringLiteral("700"));
#endif
    check("the same file again", SystemTrust::authoritiesFile() == path);
    SystemTrust::removeAuthoritiesFile();
    check("file and folder gone at the end", !QFileInfo::exists(path) && !QFileInfo::exists(inside));
    return failures ? 1 : 0;
}

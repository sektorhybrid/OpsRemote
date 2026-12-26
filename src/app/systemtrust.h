// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QString>

// The certificate authorities this computer trusts, for the libraries that
// do not find them by themselves: the OpenSSL in the package looks in a folder
// of the computer it was built on, which exists only on Red Hat-type systems.
namespace SystemTrust {

// Whether the server certificate (PEM, first in chainPem, then the ones it
// was issued by) is valid now, issued by a trusted authority, and made out to
// host: a name or an IP address, without a port.
bool isTrusted(const QByteArray &chainPem, const QString &host);

// A file with all of them (PEM), for a library that wants a file. In a
// folder only this user can use, made on first use and removed when the program ends; empty when the system
// gave none.
QString authoritiesFile();
// Before the process is ended at once (endProcess()), which skips the usual
// cleaning up; Windows always ends that way.
void removeAuthoritiesFile();
// At start: such files left by an OpsRemote that crashed or was killed.
void removeLeftoverFiles();

}

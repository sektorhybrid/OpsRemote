// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The portable folder around OpsRemote.app (macOS).

#include "appdirs.h"

#include <QDir>
#include <QFile>

#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>

namespace {

// A downloaded .app (marked by the browser as from the internet) is run from
// a read-only copy in a random folder ("App Translocation") until the user
// moves it; data/ and settings/ are only beside the original. Security
// exports the lookup without a public header, so it is looked up by name.
QString originalPath(const QString &path)
{
    if (!path.contains(QStringLiteral("/AppTranslocation/")))
        return path;
    using Lookup = CFURLRef (*)(CFURLRef, CFErrorRef *);
    static const auto lookup = reinterpret_cast<Lookup>(
        dlsym(RTLD_DEFAULT, "SecTranslocateCreateOriginalPathForURL"));
    if (!lookup)
        return path;
    const QByteArray encoded = QFile::encodeName(path);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8 *>(encoded.constData()), encoded.size(), true);
    QString original = path;
    if (CFURLRef found = lookup(url, nullptr)) {
        char buffer[PATH_MAX];
        if (CFURLGetFileSystemRepresentation(found, true, reinterpret_cast<UInt8 *>(buffer), sizeof buffer))
            original = QFile::decodeName(buffer);
        CFRelease(found);
    }
    CFRelease(url);
    return original;
}

}

QString bundleHome(const QString &executableFolder)
{
    // OpsRemote.app/Contents/MacOS: the home is the folder holding the .app
    // (writing inside it would break its signature).
    if (!executableFolder.endsWith(QStringLiteral(".app/Contents/MacOS")))
        return {};
    QDir app(originalPath(QDir::cleanPath(executableFolder + QStringLiteral("/../.."))));
    app.cdUp();
    return app.absolutePath();
}

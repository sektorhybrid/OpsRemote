// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The macOS login keychain: generic passwords, service "OpsRemote", the
// vault's key as the account.

#include "systemcredentials.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <cstring>

namespace {

void fail(QString *error, OSStatus status)
{
    if (!error)
        return;
    QString text;
    if (CFStringRef message = SecCopyErrorMessageString(status, nullptr)) {
        text = QString::fromCFString(message);
        CFRelease(message);
    }
    *error = text.isEmpty() ? QStringLiteral("Keychain error %1").arg(status)
                            : QStringLiteral("Keychain error %1: %2").arg(status).arg(text);
}

// The query naming one entry; the caller adds what it needs and releases it.
CFMutableDictionaryRef query(const QString &key)
{
    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(
        nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(dictionary, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(dictionary, kSecAttrService, CFSTR("OpsRemote"));
    CFStringRef account = key.toCFString();
    CFDictionarySetValue(dictionary, kSecAttrAccount, account);
    CFRelease(account);
    return dictionary;
}

}

namespace SystemCredentials {

QString name()
{
    return QStringLiteral("the macOS keychain");
}

bool isAvailable(QString *)
{
    return true;
}

QStringList keys(QString *error)
{
    QStringList found;
    CFMutableDictionaryRef search = query(QString());
    CFDictionaryRemoveValue(search, kSecAttrAccount);
    CFDictionarySetValue(search, kSecReturnAttributes, kCFBooleanTrue);
    CFDictionarySetValue(search, kSecMatchLimit, kSecMatchLimitAll);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(search, &result);
    CFRelease(search);
    if (status != errSecSuccess) {
        if (status != errSecItemNotFound)
            fail(error, status);
        return found;
    }
    const auto items = static_cast<CFArrayRef>(result);
    for (CFIndex i = 0; i < CFArrayGetCount(items); ++i) {
        const auto item = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(items, i));
        if (const auto account = static_cast<CFStringRef>(CFDictionaryGetValue(item, kSecAttrAccount)))
            found << QString::fromCFString(account);
    }
    CFRelease(result);
    return found;
}

QString read(const QString &key, QString *error)
{
    CFMutableDictionaryRef search = query(key);
    CFDictionarySetValue(search, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(search, kSecMatchLimit, kSecMatchLimitOne);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(search, &result);
    CFRelease(search);
    if (status != errSecSuccess) {
        if (status != errSecItemNotFound)
            fail(error, status);
        return {};
    }
    // The keychain's copy is read-only, so it cannot be cleared here.
    const auto data = static_cast<CFDataRef>(result);
    const QString password = QString::fromUtf8(reinterpret_cast<const char *>(CFDataGetBytePtr(data)),
                                               CFDataGetLength(data));
    CFRelease(result);
    return password.isNull() ? QString(QLatin1String("")) : password;
}

bool write(const QString &key, const QString &password, QString *error)
{
    QByteArray bytes = password.toUtf8();
    CFDataRef data = CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(bytes.constData()), bytes.size());
    std::memset(bytes.data(), 0, size_t(bytes.size()));
    CFMutableDictionaryRef search = query(key);
    CFMutableDictionaryRef change = CFDictionaryCreateMutable(
        nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(change, kSecValueData, data);
    OSStatus status = SecItemUpdate(search, change);
    if (status == errSecItemNotFound) {
        CFDictionarySetValue(search, kSecValueData, data);
        // Only on this Mac, and readable while the user is logged on.
        CFDictionarySetValue(search, kSecAttrAccessible, kSecAttrAccessibleWhenUnlockedThisDeviceOnly);
        status = SecItemAdd(search, nullptr);
    }
    CFRelease(change);
    CFRelease(search);
    CFRelease(data);
    if (status != errSecSuccess)
        fail(error, status);
    return status == errSecSuccess;
}

bool remove(const QString &key, QString *error)
{
    CFMutableDictionaryRef search = query(key);
    const OSStatus status = SecItemDelete(search);
    CFRelease(search);
    if (status == errSecSuccess || status == errSecItemNotFound)
        return true;
    fail(error, status);
    return false;
}

}

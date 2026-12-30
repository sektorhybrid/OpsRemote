// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The Secret Service through libsecret, loaded when first used.

#include "systemcredentials.h"

#include <dlfcn.h>

namespace {

void fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

}

namespace SystemCredentials {

namespace {

// libsecret's simple password API and the structures it takes (stable ABI).
struct SchemaAttribute
{
    const char *name;
    int type; // 0: string
};

struct Schema
{
    const char *name;
    int flags;
    SchemaAttribute attributes[32];
    int reserved;
    void *reserved1, *reserved2, *reserved3, *reserved4, *reserved5, *reserved6, *reserved7;
};

struct GlibError
{
    quint32 domain;
    int code;
    char *message;
};

using StoreFunction = int (*)(const Schema *, const char *, const char *, const char *, void *,
                              GlibError **, ...);
using LookupFunction = char *(*)(const Schema *, void *, GlibError **, ...);
using ClearFunction = int (*)(const Schema *, void *, GlibError **, ...);
// For the list of keys: GLib's hash tables and lists, and the service's search.
struct List
{
    void *data;
    List *next, *previous;
};
using HashFunction = unsigned (*)(const void *);
using EqualFunction = int (*)(const void *, const void *);
using TableNewFunction = void *(*)(HashFunction, EqualFunction);
using TableInsertFunction = int (*)(void *, void *, void *);
using TableLookupFunction = void *(*)(void *, const void *);
using PointerFunction = void (*)(void *);
using ListFreeFunction = void (*)(List *, PointerFunction);
using SearchFunction = List *(*)(void *, const Schema *, void *, int, void *, GlibError **);
using AttributesFunction = void *(*)(void *);

using FreeFunction = void (*)(char *);
using ErrorFreeFunction = void (*)(GlibError *);

struct Library
{
    StoreFunction store = nullptr;
    LookupFunction lookup = nullptr;
    ClearFunction clear = nullptr;
    FreeFunction free = nullptr;
    ErrorFreeFunction errorFree = nullptr;
    SearchFunction search = nullptr;
    AttributesFunction attributes = nullptr;
    HashFunction stringHash = nullptr;
    EqualFunction stringEqual = nullptr;
    TableNewFunction tableNew = nullptr;
    TableInsertFunction tableInsert = nullptr;
    TableLookupFunction tableLookup = nullptr;
    PointerFunction tableUnref = nullptr, objectUnref = nullptr;
    ListFreeFunction listFree = nullptr;
    bool loaded() const
    {
        return store && lookup && clear && free && errorFree && search && attributes && stringHash && stringEqual && tableNew
               && tableInsert && tableLookup && tableUnref && objectUnref && listFree;
    }
    QString problem; // why it could not be loaded (dlerror), if so
};

const Library &library()
{
    static const Library loaded = [] {
        Library result;
        void *secret = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!secret)
            result.problem = QString::fromLocal8Bit(dlerror());
        void *glib = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!glib && result.problem.isEmpty())
            result.problem = QString::fromLocal8Bit(dlerror());
        if (!secret || !glib)
            return result;
        result.store = reinterpret_cast<StoreFunction>(dlsym(secret, "secret_password_store_sync"));
        result.lookup = reinterpret_cast<LookupFunction>(dlsym(secret, "secret_password_lookup_sync"));
        result.clear = reinterpret_cast<ClearFunction>(dlsym(secret, "secret_password_clear_sync"));
        result.free = reinterpret_cast<FreeFunction>(dlsym(secret, "secret_password_free"));
        result.errorFree = reinterpret_cast<ErrorFreeFunction>(dlsym(glib, "g_error_free"));
        result.search = reinterpret_cast<SearchFunction>(dlsym(secret, "secret_service_search_sync"));
        result.attributes = reinterpret_cast<AttributesFunction>(dlsym(secret, "secret_item_get_attributes"));
        result.stringHash = reinterpret_cast<HashFunction>(dlsym(glib, "g_str_hash"));
        result.stringEqual = reinterpret_cast<EqualFunction>(dlsym(glib, "g_str_equal"));
        result.tableNew = reinterpret_cast<TableNewFunction>(dlsym(glib, "g_hash_table_new"));
        result.tableInsert = reinterpret_cast<TableInsertFunction>(dlsym(glib, "g_hash_table_insert"));
        result.tableLookup = reinterpret_cast<TableLookupFunction>(dlsym(glib, "g_hash_table_lookup"));
        result.tableUnref = reinterpret_cast<PointerFunction>(dlsym(glib, "g_hash_table_unref"));
        result.listFree = reinterpret_cast<ListFreeFunction>(dlsym(glib, "g_list_free_full"));
        // From GObject, which libsecret brings with it.
        result.objectUnref = reinterpret_cast<PointerFunction>(dlsym(secret, "g_object_unref"));
        return result;
    }();
    return loaded;
}

const Schema *schema()
{
    static const Schema value{"org.opsremote.Password", 0, {{"key", 0}, {nullptr, 0}}, 0,
                              nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    return &value;
}

bool check(GlibError *glibError, QString *error)
{
    if (!glibError)
        return true;
    fail(error, QStringLiteral("System keyring: %1").arg(QString::fromUtf8(glibError->message)));
    library().errorFree(glibError);
    return false;
}

}

QString name()
{
    return QStringLiteral("the system keyring");
}

bool isAvailable(QString *why)
{
    if (library().loaded())
        return true;
    // Not found at all, or found but not loadable (the reason, e.g. a
    // library version mismatch, helps more than "not installed").
    const auto &problem = library().problem;
    fail(why, problem.contains(QStringLiteral("cannot open shared object file"))
                  ? QStringLiteral("libsecret is not installed (the package libsecret, with GNOME "
                                   "Keyring, KWallet, or KeePassXC as the keyring).")
                  : QStringLiteral("libsecret could not be loaded: %1").arg(problem));
    return false;
}

QStringList keys(QString *error)
{
    QStringList found;
    if (!isAvailable(error))
        return found;
    const auto &lib = library();
    GlibError *glibError = nullptr;
    // Without a schema, but by its name: libsecret refuses to search for a
    // schema without one of its attributes.
    void *wanted = lib.tableNew(lib.stringHash, lib.stringEqual);
    char name[] = "xdg:schema", value[] = "org.opsremote.Password";
    lib.tableInsert(wanted, name, value);
    constexpr int All = 1 << 1;
    List *items = lib.search(nullptr, nullptr, wanted, All, nullptr, &glibError);
    lib.tableUnref(wanted);
    if (!check(glibError, error))
        return found;
    for (const List *item = items; item; item = item->next) {
        void *attributes = lib.attributes(item->data);
        if (!attributes)
            continue;
        if (const auto *key = static_cast<const char *>(lib.tableLookup(attributes, "key")))
            found << QString::fromUtf8(key);
        lib.tableUnref(attributes);
    }
    if (items)
        lib.listFree(items, lib.objectUnref);
    return found;
}

QString read(const QString &key, QString *error)
{
    if (!isAvailable(error))
        return {};
    GlibError *glibError = nullptr;
    const QByteArray name = key.toUtf8();
    char *secret = library().lookup(schema(), nullptr, &glibError, "key", name.constData(), nullptr);
    if (!check(glibError, error) || !secret)
        return {};
    const QString password = QString::fromUtf8(secret);
    library().free(secret); // also wipes it
    return password.isNull() ? QString(QLatin1String("")) : password;
}

bool write(const QString &key, const QString &password, QString *error)
{
    if (!isAvailable(error))
        return false;
    GlibError *glibError = nullptr;
    const QByteArray name = key.toUtf8();
    QByteArray secret = password.toUtf8();
    const QByteArray label = QStringLiteral("OpsRemote: %1").arg(key).toUtf8();
    const int stored = library().store(schema(), "default", label.constData(), secret.constData(),
                                       nullptr, &glibError, "key", name.constData(), nullptr);
    secret.fill('\0');
    return check(glibError, error) && stored;
}

bool remove(const QString &key, QString *error)
{
    if (!isAvailable(error))
        return false;
    GlibError *glibError = nullptr;
    const QByteArray name = key.toUtf8();
    library().clear(schema(), nullptr, &glibError, "key", name.constData(), nullptr);
    return check(glibError, error);
}

}

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "taskbarpin.h"

#include "appdirs.h"

#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QWidget>

#include <windows.h>

#include <propsys.h>
#include <shellapi.h>
#include <shlobj.h>

#include <string>

namespace {

// System.AppUserModel.* (propkey.h)
constexpr GUID AppUserModel = {0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}};
constexpr PROPERTYKEY RelaunchCommand = {AppUserModel, 2};
constexpr PROPERTYKEY RelaunchIcon = {AppUserModel, 3};
constexpr PROPERTYKEY RelaunchName = {AppUserModel, 4};
constexpr PROPERTYKEY Identity = {AppUserModel, 5};
constexpr GUID PropertyStore = {0x886D8EEB, 0x8CF2, 0x4446, {0x8D, 0x02, 0xCD, 0xBA, 0x1D, 0xBD, 0xCF, 0x99}};

class PinFilter final : public QObject
{
public:
    PinFilter(const QString &launcher, QObject *parent) : QObject(parent), m_launcher(launcher.toStdWString()) {}

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide) {
            auto *widget = qobject_cast<QWidget *>(object);
            if (widget && widget->isWindow() && widget->internalWinId()
                && (widget->windowType() == Qt::Window || widget->windowType() == Qt::Dialog))
                describe(reinterpret_cast<HWND>(widget->internalWinId()), event->type() == QEvent::Show);
        }
        return false;
    }

private:
    // Windows wants them taken back before the window goes.
    void describe(HWND window, bool shown) const
    {
        IPropertyStore *store = nullptr;
        if (FAILED(SHGetPropertyStoreForWindow(window, PropertyStore, reinterpret_cast<void **>(&store))))
            return;
        const auto set = [store, shown](const PROPERTYKEY &key, const std::wstring &text) {
            PROPVARIANT value;
            PropVariantInit(&value);
            if (shown) {
                value.vt = VT_LPWSTR;
                value.pwszVal = const_cast<wchar_t *>(text.c_str()); // SetValue copies it
            }
            store->SetValue(key, value);
        };
        // The identity last: the others count only once it is there.
        set(RelaunchCommand, L"\"" + m_launcher + L"\"");
        set(RelaunchIcon, m_launcher + L",0");
        set(RelaunchName, L"OpsRemote");
        set(Identity, L"OpsRemote.OpsRemote");
        store->Commit();
        store->Release();
    }

    std::wstring m_launcher;
};

}

void pinStartsLauncher()
{
    const QFileInfo launcher(portableFilePath(QStringLiteral("OpsRemote.exe")));
    // Not from a build folder, where the program is the only OpsRemote.exe.
    if (!launcher.isFile() || launcher == QFileInfo(QCoreApplication::applicationFilePath()))
        return;
    qApp->installEventFilter(new PinFilter(QDir::toNativeSeparators(launcher.absoluteFilePath()), qApp));
}

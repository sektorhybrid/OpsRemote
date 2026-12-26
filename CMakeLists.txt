# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
cmake_minimum_required(VERSION 3.21)

project(OpsRemote VERSION 0.7.1 LANGUAGES CXX)
# A pre-release label ("beta.1", "rc.1"; empty for a release): the version
# is then 0.6.6-beta.1 (About page, archive names, tag v0.6.6-beta.1).
set(OPSREMOTE_VERSION_LABEL "")
if(OPSREMOTE_VERSION_LABEL)
    set(OPSREMOTE_FULL_VERSION "${PROJECT_VERSION}-${OPSREMOTE_VERSION_LABEL}")
else()
    set(OPSREMOTE_FULL_VERSION "${PROJECT_VERSION}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# QTermWidget is linked with -Bsymbolic-functions, so the executable must be
# position independent: otherwise &QTermWidget::sendData in the executable is
# a different address from the one the library uses, and signal connections
# fail at runtime with "signal not found". Arch's GCC builds PIE by default,
# AlmaLinux 9's does not.
include(CheckPIESupported)
check_pie_supported()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Network Svg SerialPort)
find_package(yaml-cpp REQUIRED)
# yaml-cpp before 0.8 exports its target without a namespace.
if(NOT TARGET yaml-cpp::yaml-cpp AND TARGET yaml-cpp)
    add_library(yaml-cpp::yaml-cpp ALIAS yaml-cpp)
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(LIBSSH REQUIRED IMPORTED_TARGET libssh>=0.12)
# gzip and deflate bodies in the HTTP Request tool.
pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
# OpenSSL itself: main() turns on its default provider first (see there), and
# a VNC session asks TLS for data already read (vncsession.cpp).
pkg_check_modules(LIBCRYPTO REQUIRED IMPORTED_TARGET libcrypto>=3.0 libssl>=3.0)
# Remote desktop (RDP) through FreeRDP 3's library and its software GDI.
pkg_check_modules(FREERDP REQUIRED IMPORTED_TARGET freerdp3>=3.5 freerdp-client3>=3.5 winpr3>=3.5)
# VNC through LibVNCServer's client library (UTF-8 clipboard and desktop
# resizing need 0.9.14 or newer).
pkg_check_modules(LIBVNCCLIENT REQUIRED IMPORTED_TARGET libvncclient>=0.9.14)
# Some distributions build it with GnuTLS instead of OpenSSL; vncsession.cpp
# asks that library for data already read, so it is linked then.
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_LIBRARIES PkgConfig::LIBVNCCLIENT)
check_cxx_source_compiles("#include <rfb/rfbclient.h>
#ifndef LIBVNCSERVER_HAVE_GNUTLS
#error not GnuTLS
#endif
int main() { return 0; }" OPSREMOTE_VNC_USES_GNUTLS)
unset(CMAKE_REQUIRED_LIBRARIES)
if(OPSREMOTE_VNC_USES_GNUTLS)
    pkg_check_modules(GNUTLS REQUIRED IMPORTED_TARGET gnutls)
endif()

# QTermWidget is bundled so the portable build does not rely on a distribution package.
add_subdirectory(third_party/lxqt-build-tools EXCLUDE_FROM_ALL)
list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_BINARY_DIR}")
# Cross toolchains (MinGW) search only their sysroot for packages; point
# QTermWidget at the build-tools config generated in this build directly.
set(lxqt2-build-tools_DIR "${CMAKE_BINARY_DIR}")
add_subdirectory(third_party/qtermwidget EXCLUDE_FROM_ALL)

# Settings from earlier versions migrated (tests/settings-migration): built
# only when asked for, not part of the package.
#   cmake --build build/dev --target opsremote settings-migration-test credential-vault-test tcp-socket-test && ctest --test-dir build/dev
enable_testing()
add_executable(settings-migration-test EXCLUDE_FROM_ALL
    tests/settingsmigrationtest.cpp
    src/app/settingsmigrations.cpp
)
target_include_directories(settings-migration-test PRIVATE src/app src/platform)
target_link_libraries(settings-migration-test PRIVATE Qt6::Gui yaml-cpp::yaml-cpp)
add_test(NAME settings-migration
         COMMAND settings-migration-test "${CMAKE_CURRENT_SOURCE_DIR}/tests/settings-migration")
# The credential vault file: old PTVAULT1 files, re-keying, both strengths.
add_executable(credential-vault-test EXCLUDE_FROM_ALL
    tests/credentialvaulttest.cpp
    src/app/credentialvault.cpp
    src/platform/appdirs.cpp
    $<IF:$<BOOL:${WIN32}>,src/platform/appdirs_windows.cpp,src/platform/appdirs_unix.cpp>
)
target_include_directories(credential-vault-test PRIVATE src/app src/platform)
target_link_libraries(credential-vault-test PRIVATE Qt6::Core yaml-cpp::yaml-cpp PkgConfig::SODIUM)
if(APPLE)
    target_sources(credential-vault-test PRIVATE src/platform/appdirs_macos.cpp)
    target_link_libraries(credential-vault-test PRIVATE "-framework CoreFoundation")
endif()
add_test(NAME credential-vault COMMAND credential-vault-test)
# Opening connections: refused, no answer, several addresses.
add_executable(tcp-socket-test EXCLUDE_FROM_ALL
    tests/tcpsockettest.cpp
    src/platform/tcpsocket.cpp
    $<IF:$<BOOL:${WIN32}>,src/platform/tcpsocket_windows.cpp,src/platform/tcpsocket_unix.cpp>
)
target_include_directories(tcp-socket-test PRIVATE src/platform)
target_link_libraries(tcp-socket-test PRIVATE Qt6::Network $<$<BOOL:${WIN32}>:ws2_32>)
add_test(NAME tcp-socket COMMAND tcp-socket-test)
# Labels, message boxes and tooltips show texts as they are.
add_executable(plain-texts-test EXCLUDE_FROM_ALL
    tests/plaintextstest.cpp
    src/app/plaintexts.cpp
)
target_include_directories(plain-texts-test PRIVATE src/app)
target_link_libraries(plain-texts-test PRIVATE Qt6::Widgets)
add_test(NAME plain-texts COMMAND plain-texts-test)
set_tests_properties(plain-texts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Server certificates: issuer, name, dates, chain.
add_executable(system-trust-test EXCLUDE_FROM_ALL
    tests/systemtrusttest.cpp
    src/app/systemtrust.cpp
    src/platform/appdirs.cpp
    $<IF:$<BOOL:${WIN32}>,src/platform/appdirs_windows.cpp,src/platform/appdirs_unix.cpp>
)
target_include_directories(system-trust-test PRIVATE src/app src/platform)
target_link_libraries(system-trust-test PRIVATE Qt6::Network PkgConfig::LIBCRYPTO)
if(APPLE)
    target_sources(system-trust-test PRIVATE src/platform/appdirs_macos.cpp)
    target_link_libraries(system-trust-test PRIVATE "-framework CoreFoundation")
endif()
add_test(NAME system-trust COMMAND system-trust-test)
# Every saved setting with its default, against the committed snapshot.
add_test(NAME settings-schema
         COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_FILE:opsremote>"
                 "-DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/tests/settings-migration/schema.yaml"
                 "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/settings-schema.yaml"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/settings-schema.cmake")
# Operating-system headers only in src/platform (and the files allowed there).
add_test(NAME platform-includes
         COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/platform-includes.cmake")

qt_add_executable(opsremote
    src/app/main.cpp
    src/app/resources/opsremote.qrc
    src/app/mainwindow.cpp
    src/app/mainwindow_looks.cpp
    src/app/mainwindow_p.cpp
    src/app/mainwindow_p.h
    src/app/mainwindow_panes.cpp
    src/app/mainwindow_sessions.cpp
    src/app/mainwindow_sessionwindow.cpp
    src/app/mainwindow_tabs.cpp
    src/app/mainwindow_connectioninfo.cpp
    src/app/mainwindow_tools.cpp
    src/app/mainwindow.h
    src/app/session.cpp
    src/app/panebars.cpp
    src/app/panedrag.cpp
    src/app/panebars.h
    src/app/panedrag.h
    src/app/roundedcorners.cpp
    src/app/roundedcorners.h
    src/app/statusindicators.cpp
    src/app/statusindicators.h
    src/app/transfers.cpp
    src/app/transfers.h
    src/app/session.h
    src/app/remotescreenpage.cpp
    src/app/remotescreenpage.h
    src/app/sessionendedpanel.cpp
    src/app/sessionendedpanel.h
    src/app/vncoptions.cpp
    src/app/vncoptions.h
    src/app/vncpage.cpp
    src/app/vncpage.h
    src/app/vncsession.cpp
    src/app/vncsession.h
    src/app/sshoptions.cpp
    src/app/sshauth.cpp
    src/app/connectioninfo.cpp
    src/app/automation.cpp
    src/app/scripts.cpp
    src/app/sidepanels.cpp
    src/app/kubecredentials.cpp
    src/app/statusline.cpp
    src/app/fieldcheck.cpp
    src/app/formcard.cpp
    src/app/filedrop.cpp
    src/app/filedialogs.cpp
    src/app/clipboard.cpp
    src/app/fieldcheck.h
    src/app/inheritance.cpp
    src/app/inheritance.h
    src/app/programpicker.cpp
    src/app/programpicker.h
    src/app/reconnect.cpp
    src/app/reconnect.h
    src/app/settingsmigrations.cpp
    src/app/settingsmigrations.h
    src/app/tabactivity.cpp
    src/app/tabactivity.h
    src/app/localsessions.cpp
    src/app/sshoptions.h
    src/app/terminalpage.cpp
    src/app/terminalpage.h
    src/app/credentialvault.cpp
    src/app/credentialvault.h
    src/app/sshsession.cpp
    src/app/sshsession.h
    src/app/sftppanel.cpp
    src/app/sftppanel.h
    src/app/terminalappearance.cpp
    src/app/terminalappearance.h
    src/app/icons.cpp
    src/app/icons.h
    src/app/yamlfile.h
    src/app/yamlfile.cpp
    src/platform/appdirs.cpp
    src/platform/appdirs.h
    src/platform/commandline.h
    src/platform/capabilities.cpp
    src/platform/capabilities.h
    src/app/jumphost.cpp
    src/app/keymanager.cpp
    src/app/kvantumthemes.cpp
    src/app/kvantumthemes.h
    src/app/networktools.cpp
    src/app/networktools.h
    src/app/looks.cpp
    src/app/looks.h
    src/app/opsremotestyle.cpp
    src/app/opsremotestyle.h
    src/app/keymanager.h
    src/platform/pageant.h
    src/platform/processinfo.h
    src/platform/programoutput.h
    src/platform/stayactive.h
    src/platform/taskbarpin.h
    src/app/systemtrust.cpp
    src/app/systemtrust.h
    src/app/plaintexts.cpp
    src/app/plaintexts.h
    src/app/portforward.cpp
    src/app/proxy.cpp
    src/app/proxy.h
    src/app/portforward.h
    src/app/tunnels.cpp
    src/app/tunnels.h
    src/app/tunneleditor.cpp
    src/app/elidedcombobox.h
    src/app/tunneleditor.h
    src/app/splittab.cpp
    src/app/splittab.h
    src/app/sessionimport.cpp
    src/app/sessionimport.h
    src/app/serialoptions.cpp
    src/app/serialoptions.h
    src/app/streamconnection.cpp
    src/app/streamconnection.h
    src/app/castrecorder.cpp
    src/app/castrecorder.h
    src/app/availabilitynote.cpp
    src/app/availabilitynote.h
    src/app/localresources.cpp
    src/app/localresources.h
    src/platform/systemcredentials.h
    src/platform/tcpconnected.h
    src/platform/tcpkeepalive.h
    src/platform/tcpsocket.cpp
    src/platform/tcpsocket.h
    src/platform/tcpsocket_p.h
    src/platform/threadtimes.h
    src/app/sftpsync.cpp
    src/app/sftpsync.h
    src/app/iperf.cpp
    src/app/iperf.h
    src/app/remotefiles.cpp
    src/app/remotefiles.h
    src/app/sshfiles.cpp
    src/app/sshfiles.h
    src/app/ftpclient.cpp
    src/app/ftpclient.h
    src/app/listenaddress.cpp
    src/app/newentry.cpp
    src/app/httprequest.cpp
    src/app/httprequestpage.cpp
    src/app/runcommand.cpp
    src/app/listenaddress.h
    src/app/ftpoptions.cpp
    src/app/ftpoptions.h
    src/app/filespage.cpp
    src/app/filespage.h
    src/app/filetransfertest.cpp
    src/app/filetransfertest.h
    src/app/localservers.cpp
    src/app/localservers.h
    src/app/hoststatus.cpp
    src/app/hoststatus.h
    src/app/stallwatch.cpp
    src/app/workerthreads.cpp
    src/app/workerthreads.h
    src/app/stallwatch.h
    src/app/quickconnect.cpp
    src/app/quickconnect.h
    src/app/wakeonlan.cpp
    src/app/wakeonlan.h
    src/app/jumphost.h
    src/app/windowborder.cpp
    src/app/windowborder.h
    src/app/windowfit.cpp
    src/app/windowfit.h
    src/app/desktopentry.cpp
    src/app/desktopentry.h
    src/app/sessionthread.h
    src/app/masterpassworddialog.cpp
    src/app/masterpassworddialog.h
    src/app/preferences.cpp
    src/app/preferences.h
    src/app/preferenceswindow.cpp
    src/app/preferenceswindow.h
    src/app/rdpclipboard.cpp
    src/app/rdpclipboard.h
    src/app/rdpoptions.cpp
    src/app/rshoptions.cpp
    src/app/telnetoptions.cpp
    src/app/formstyle.cpp
    src/app/formstyle.h
    src/app/layoutcheck.cpp
    src/app/layoutcheck.h
    src/app/testhooks.cpp
    src/app/testhooks.h
    src/app/telnetoptions.h
    src/app/xdmcp.cpp
    src/app/rdpoptions.h
    src/app/rdpsession.cpp
    src/app/rdpsession.h
    src/app/rdppage.cpp
    src/app/rdppage.h
)

# A GUI program on Windows: no console window behind it.
set_target_properties(opsremote PROPERTIES WIN32_EXECUTABLE ON)
target_compile_definitions(opsremote PRIVATE
    OPSREMOTE_VERSION="${OPSREMOTE_FULL_VERSION}")

target_link_libraries(opsremote PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::SerialPort
    yaml-cpp::yaml-cpp
    PkgConfig::SODIUM
    PkgConfig::LIBSSH
    PkgConfig::ZLIB
    PkgConfig::LIBCRYPTO
    PkgConfig::FREERDP
    PkgConfig::LIBVNCCLIENT
    qtermwidget6
)
if(OPSREMOTE_VNC_USES_GNUTLS)
    target_link_libraries(opsremote PRIVATE PkgConfig::GNUTLS)
endif()
if(WIN32)
    # The executable's own icon (Explorer, shortcuts).
    target_sources(opsremote PRIVATE src/app/resources/opsremote.rc)
    # Sockets for SSH connections through jump hosts.
    target_link_libraries(opsremote PRIVATE ws2_32 psapi)
endif()

option(OPSREMOTE_BUNDLE
       "Find shared libraries in ./lib next to the executable (see scripts/make-bundle.sh)" OFF)
if(OPSREMOTE_BUNDLE)
    # An old-style DT_RPATH, not RUNPATH: glibc also searches the executable's
    # DT_RPATH for dependencies of bundled libraries that have no search path
    # of their own (libssh, ICU, ...). Bundled Qt libraries and plugins already
    # carry relative RUNPATHs that match the bundle's lib/ layout.
    set_target_properties(opsremote PROPERTIES
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH "$ORIGIN/lib")
    target_link_options(opsremote PRIVATE "LINKER:--disable-new-dtags")
    set_target_properties(qtermwidget6 PROPERTIES
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH "$ORIGIN")
endif()
if(APPLE)
    # QTermWidget names itself by its install folder (/usr/local/lib); found
    # through the executable's search path instead, which CMake points at the
    # build folder (and macdeployqt at the .app's Frameworks).
    set_target_properties(qtermwidget6 PROPERTIES INSTALL_NAME_DIR "@rpath")
endif()

# Kvantum's style engine (GPL-3.0-or-later, see third_party/kvantum), built in
# rather than loaded as a plugin. Its own warnings are not ours to fix.
file(GLOB_RECURSE KVANTUM_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kvantum/style/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kvantum/style/*.h")
add_library(kvantumstyle STATIC ${KVANTUM_SOURCES}
    third_party/kvantum/style/themeconfig/defaulttheme.qrc)
set_target_properties(kvantumstyle PROPERTIES AUTOMOC ON AUTORCC ON)
target_include_directories(kvantumstyle PUBLIC third_party/kvantum/style)
target_compile_definitions(kvantumstyle PRIVATE NO_KF KVANTUM_NO_X11
    "KVANTUM_CONFIG_HOME=opsremoteKvantumConfigHome()"
    "DATADIR=opsremoteKvantumDataDir()")
target_compile_options(kvantumstyle PRIVATE -w
    -include "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kvantum/opsremote-paths.h")
target_link_libraries(kvantumstyle PUBLIC Qt6::Widgets Qt6::Svg)
target_link_libraries(opsremote PRIVATE kvantumstyle)

# Data next to the program, refreshed on every build (a step after linking
# would leave changed themes or icons stale when no code changed). Folders
# are replaced, so files removed from the sources go too.
set(OPSREMOTE_DATA "$<TARGET_FILE_DIR:opsremote>/data")
add_custom_target(opsremote-data ALL
    COMMAND ${CMAKE_COMMAND} -E rm -rf
        "${OPSREMOTE_DATA}/qtermwidget" "${OPSREMOTE_DATA}/color-schemes"
        "${OPSREMOTE_DATA}/icons" "${OPSREMOTE_DATA}/Kvantum"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qtermwidget/lib/kb-layouts"
        "${OPSREMOTE_DATA}/qtermwidget/kb-layouts"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qtermwidget/lib/color-schemes"
        "${OPSREMOTE_DATA}/qtermwidget/color-schemes"
    # Curated extra schemes (MIT, see third_party/iterm2-color-schemes).
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/iterm2-color-schemes"
        "${OPSREMOTE_DATA}/color-schemes"
    # Icon theme subsets (see third_party/icon-themes/README.md).
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/icon-themes"
        "${OPSREMOTE_DATA}/icons"
    # Kvantum themes (GPL-3.0-or-later, see third_party/kvantum).
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kvantum/themes"
        "${OPSREMOTE_DATA}/Kvantum"
    # The program's icon as a file, for the Linux taskbar entry (desktopentry.h).
    COMMAND ${CMAKE_COMMAND} -E copy
        "${CMAKE_CURRENT_SOURCE_DIR}/src/app/resources/icons/opsremote-256.png"
        "${OPSREMOTE_DATA}/opsremote.png"
    VERBATIM)
add_dependencies(opsremote-data opsremote)

# Operating-system services (src/platform): one file per system for the
# parts that call its APIs; everything else stays in src/app.
# src/app too: platform files use a few of its headers (conpty.h: streamconnection.h).
target_include_directories(opsremote PRIVATE src/platform src/app)
if(WIN32)
    target_sources(opsremote PRIVATE
        src/platform/appdirs_windows.cpp
        src/platform/commandline_windows.cpp
        src/platform/pageant_windows.cpp
        src/platform/programoutput_windows.cpp
        src/platform/stayactive_none.cpp
        src/platform/taskbarpin_windows.cpp
        src/platform/processinfo_windows.cpp
        src/platform/systemcredentials_windows.cpp
        src/platform/tcpkeepalive_windows.cpp
        src/platform/tcpsocket_windows.cpp
        src/platform/threadtimes_windows.cpp)
else()
    target_sources(opsremote PRIVATE
        src/platform/appdirs_unix.cpp
        src/platform/commandline_unix.cpp
        src/platform/pageant_none.cpp
        src/platform/programoutput_unix.cpp
        src/platform/taskbarpin_none.cpp
        src/platform/tcpkeepalive_unix.cpp
        src/platform/tcpsocket_unix.cpp)
    if(APPLE)
        target_sources(opsremote PRIVATE
            src/platform/appdirs_macos.cpp
            src/platform/processinfo_libproc.cpp
            src/platform/stayactive_macos.cpp
            src/platform/systemcredentials_keychain.cpp
            src/platform/threadtimes_mach.cpp)
        target_link_libraries(opsremote PRIVATE "-framework Security" "-framework CoreFoundation")
    else()
        target_sources(opsremote PRIVATE
            src/platform/processinfo_proc.cpp
            src/platform/stayactive_none.cpp
            src/platform/systemcredentials_libsecret.cpp
            src/platform/threadtimes_posix.cpp)
    endif()
endif()

# Local terminals on Windows: a pseudo console (ConPTY).
if(WIN32)
    target_sources(opsremote PRIVATE src/platform/conpty.cpp src/platform/conpty.h)
    target_link_libraries(opsremote PRIVATE shell32 advapi32)
endif()

install(TARGETS opsremote RUNTIME DESTINATION bin)

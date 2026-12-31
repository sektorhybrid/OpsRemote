# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
cmake_minimum_required(VERSION 3.21)

project(OpsRemote VERSION 0.8.0 LANGUAGES CXX)
# A pre-release label ("beta.1", "rc.1"; empty for a release): the version
# is then 0.6.6-beta.1 (About page, archive names, tag v0.6.6-beta.1).
set(OPSREMOTE_VERSION_LABEL "rc.2")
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

# Protections against faults in memory, for OpsRemote and what is built with
# it: a damaged stack or an overflowing copy ends the program instead of
# running foreign code, and the table of library functions is read-only. The
# libraries of the build images get the same in packaging/*/Dockerfile and
# build-deps-macos.sh. Not in the memory check, which looks for itself.
if(NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
    # Copies are only checked in optimised code.
    add_compile_options(-fstack-protector-strong
        "$<$<CONFIG:Release,RelWithDebInfo>:-U_FORTIFY_SOURCE;-D_FORTIFY_SOURCE=2>")
    if(MINGW)
        add_link_options(-fstack-protector-strong)
    elseif(NOT APPLE)
        add_compile_options(-fstack-clash-protection)
        add_link_options(-Wl,-z,relro,-z,now)
    endif()
endif()
# Builds for tests stop at an index outside a list of the C++ library;
# packages (Release) go on, as users would only see a crash.
add_compile_definitions("$<$<NOT:$<CONFIG:Release>>:_GLIBCXX_ASSERTIONS>")
# These look at pictures one pixel at a time: in a build for tests the visual
# check took five times as long as with them optimised.
if(NOT CMAKE_CXX_FLAGS MATCHES "--coverage")
    set_source_files_properties(src/app/picturecolours.cpp src/app/visualrules.cpp src/app/paintedtexts.cpp
        PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O2>")
endif()

# Names of source files that end up in a program are written from the project's
# folder on: nobody has to read where it was built.
add_compile_options("-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=")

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
    src/app/longwords.cpp
    src/app/picturecolours.cpp
    src/app/plaintexts.cpp
)
target_include_directories(plain-texts-test PRIVATE src/app)
target_link_libraries(plain-texts-test PRIVATE Qt6::Widgets)
add_test(NAME plain-texts COMMAND plain-texts-test)
set_tests_properties(plain-texts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# A very long word does not hold up a text box.
add_executable(long-words-test EXCLUDE_FROM_ALL
    tests/longwordstest.cpp
    src/app/longwords.cpp
)
target_include_directories(long-words-test PRIVATE src/app)
target_link_libraries(long-words-test PRIVATE Qt6::Widgets)
add_test(NAME long-words COMMAND long-words-test)
set_tests_properties(long-words PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The main button's colour in every kind of look.
add_executable(accent-colour-test EXCLUDE_FROM_ALL
    tests/accentcolourtest.cpp
    src/app/accentbutton.cpp
    src/app/picturecolours.cpp
    src/app/readable.cpp
    src/app/lookchange.cpp
    src/app/tabactivity.cpp
    src/app/tabactivity.h
)
target_include_directories(accent-colour-test PRIVATE src/app)
target_link_libraries(accent-colour-test PRIVATE Qt6::Widgets)
# What cannot be used here: a warning icon beside the option.
add_executable(availability-test EXCLUDE_FROM_ALL
    tests/availabilitynotetest.cpp
    src/app/availabilitynote.cpp
    src/app/formlabels.cpp
    src/app/infoicon.cpp
    src/app/longwords.cpp
    src/app/lookchange.cpp
    src/app/picturecolours.cpp
    src/app/plaintexts.cpp
    src/app/readable.cpp
    src/app/tabactivity.cpp
    src/app/windowfit.cpp
    src/app/workerthreads.cpp
    src/platform/capabilities.cpp
    $<$<PLATFORM_ID:Linux>:src/platform/compositing_linux.cpp>
)
target_include_directories(availability-test PRIVATE src/app src/platform)
target_link_libraries(availability-test PRIVATE Qt6::Widgets)
add_test(NAME availability COMMAND availability-test)
set_tests_properties(availability PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The themes' files, and every look an older version may have saved.
add_executable(themes-test EXCLUDE_FROM_ALL
    tests/themestest.cpp
    src/app/listarrow.cpp
    src/app/looknames.cpp
    src/app/themes.cpp
    themes/themes.qrc
)
target_include_directories(themes-test PRIVATE src/app)
target_link_libraries(themes-test PRIVATE Qt6::Gui yaml-cpp::yaml-cpp)
add_test(NAME themes COMMAND themes-test "${CMAKE_CURRENT_SOURCE_DIR}/tests/looks-0.7.1.tsv")
# The icons of the project's folder: drawn where Qt's SVG icons are installed.
if(UNIX AND NOT APPLE)
    add_test(NAME accent-colour COMMAND accent-colour-test "${CMAKE_SOURCE_DIR}/third_party/icon-themes")
else()
    add_test(NAME accent-colour COMMAND accent-colour-test)
endif()
set_tests_properties(accent-colour PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The list of Preferences: what a click, a key and a search open.
add_executable(settings-navigation-test EXCLUDE_FROM_ALL
    tests/settingsnavigationtest.cpp
    src/app/lookchange.cpp
    src/app/picturecolours.cpp
    src/app/readable.cpp
    src/app/resources/opsremote.qrc
    src/app/settingsnavigation.cpp
    src/app/settingsnavigation.h
    src/app/tabactivity.cpp
)
target_include_directories(settings-navigation-test PRIVATE src/app)
target_link_libraries(settings-navigation-test PRIVATE Qt6::Widgets Qt6::Svg)
add_test(NAME settings-navigation COMMAND settings-navigation-test)
set_tests_properties(settings-navigation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# Tables as CSV: quotes, no formulas.
add_executable(csv-test EXCLUDE_FROM_ALL
    tests/csvtest.cpp
    src/app/csv.cpp
)
target_include_directories(csv-test PRIVATE src/app)
target_link_libraries(csv-test PRIVATE Qt6::Core)
add_test(NAME csv COMMAND csv-test)
# The saved passwords of all places side by side.
add_executable(password-list-test EXCLUDE_FROM_ALL
    tests/passwordlisttest.cpp
    src/app/passwordlist.cpp
)
target_include_directories(password-list-test PRIVATE src/app)
target_link_libraries(password-list-test PRIVATE Qt6::Core)
add_test(NAME password-list COMMAND password-list-test)
# What is kept of a long output.
add_executable(kept-output-test EXCLUDE_FROM_ALL
    tests/keptoutputtest.cpp
    src/app/keptoutput.cpp
)
target_include_directories(kept-output-test PRIVATE src/app)
target_link_libraries(kept-output-test PRIVATE Qt6::Core)
add_test(NAME kept-output COMMAND kept-output-test)
# Which session logs are deleted, and input a server does not take.
add_executable(limits-test EXCLUDE_FROM_ALL
    tests/limitstest.cpp
    src/app/sessionlogs.cpp
)
target_include_directories(limits-test PRIVATE src/app)
target_link_libraries(limits-test PRIVATE Qt6::Core)
add_test(NAME limits COMMAND limits-test)
# Damaged and forged answers from the network (DNS, SNMP, TLS, SSH, STARTTLS,
# and what the programs on a server print).
add_executable(messages-test EXCLUDE_FROM_ALL
    tests/messagestest.cpp
    src/app/httpreader.cpp
    src/app/listinglines.cpp
    src/app/nettools/dnsmessage.cpp
    src/app/nettools/greetings.cpp
    src/app/nettools/snmpmessage.cpp
    src/app/sessionimport.cpp
    src/platform/programreaders.cpp
)
target_include_directories(messages-test PRIVATE src/app src/app/nettools src/platform)
target_link_libraries(messages-test PRIVATE Qt6::Widgets Qt6::Network yaml-cpp::yaml-cpp PkgConfig::LIBCRYPTO PkgConfig::SODIUM PkgConfig::ZLIB)
add_test(NAME messages COMMAND messages-test)
# Web servers whose answer never ends: tests the Qt it runs with, not in ctest
# (private/2-change/patches.md).
add_executable(endless-answer-test EXCLUDE_FROM_ALL tests/endlessanswertest.cpp)
target_link_libraries(endless-answer-test PRIVATE Qt6::Network)
# A VNC server with broken screen updates: the same, for libvncclient.
add_executable(hostile-vnc-test EXCLUDE_FROM_ALL tests/hostilevnctest.cpp)
target_link_libraries(hostile-vnc-test PRIVATE Qt6::Network PkgConfig::LIBVNCCLIENT PkgConfig::ZLIB)
# Choosing files and folders.
add_executable(file-dialogs-test EXCLUDE_FROM_ALL
    tests/filedialogstest.cpp
    src/app/filedialogs.cpp
)
target_include_directories(file-dialogs-test PRIVATE src/app)
target_link_libraries(file-dialogs-test PRIVATE Qt6::Widgets)
add_test(NAME file-dialogs COMMAND file-dialogs-test)
set_tests_properties(file-dialogs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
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
# Sizes worked out from a font or a style follow a change of look.
add_test(NAME followed-sizes
         COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/followed-sizes.cmake")
# A change of look is one step: nothing is put off until after it.
add_test(NAME one-step
         COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/one-step.cmake")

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
    src/app/mainwindow_passwords.cpp
    src/app/mainwindow_tools.cpp
    src/app/mainwindow.h
    src/app/session.cpp
    src/app/panebars.cpp
    src/app/panedrag.cpp
    src/app/panebars.h
    src/app/panedrag.h
    src/app/keptoutput.cpp
    src/app/keptoutput.h
    src/app/listarrow.cpp
    src/app/listarrow.h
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
    src/app/formlabels.cpp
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
    src/app/lookchange.cpp
    src/app/lookchange.h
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
    src/app/nettools/computerpages.cpp
    src/app/nettools/dnsclient.cpp
    src/app/nettools/dnsclient.h
    src/app/nettools/dnsmessage.cpp
    src/app/nettools/dnsmessage.h
    src/app/nettools/greetings.cpp
    src/app/nettools/greetings.h
    src/app/nettools/namepages.cpp
    src/app/nettools/nettoolstest.cpp
    src/app/nettools/nettoolstest.h
    src/app/nettools/networktools.cpp
    src/app/nettools/networktools.h
    src/app/nettools/reachpages.cpp
    src/app/nettools/servicepages.cpp
    src/app/nettools/snmpmessage.cpp
    src/app/nettools/snmpmessage.h
    src/app/nettools/textpages.cpp
    src/app/nettools/statuspanel.cpp
    src/app/nettools/statuspanel.h
    src/app/nettools/toollogic.cpp
    src/app/nettools/toollogic.h
    src/app/nettools/toolpage.cpp
    src/app/nettools/toolpage.h
    src/app/nettools/toolplace.cpp
    src/app/nettools/toolplace.h
    src/app/nettools/toolpreferences.cpp
    src/app/nettools/toolpreferences.h
    src/app/nettools/tooltasks.cpp
    src/app/nettools/tooltasks.h
    src/app/nettools/transferpages.cpp
    src/platform/icmp.h
    src/platform/networktables.h
    src/platform/programreaders.cpp
    src/platform/programreaders.h
    src/app/lineicons.cpp
    src/app/tablebox.cpp
    src/app/tabletest.cpp
    src/app/tabletest.h
    src/app/looknamedialog.cpp
    src/app/looknamedialog.h
    src/app/looknames.cpp
    src/app/looks.cpp
    src/app/themes.cpp
    src/app/themes.h
    themes/themes.qrc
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
    src/app/longwords.cpp
    src/app/longwords.h
    src/app/plaintexts.cpp
    src/app/plaintexts.h
    src/app/accentbutton.cpp
    src/app/picturecolours.cpp
    src/app/seethrough.cpp
    src/app/seethroughtest.cpp
    src/app/onesteptest.cpp
    src/app/themetest.cpp
    src/app/checktitle.cpp
    src/app/checktitle.h
    src/app/panelmenu.cpp
    src/app/passworddialogs.cpp
    src/app/passworddialogs.h
    src/app/passwordlist.cpp
    src/app/passwordlist.h
    src/app/passwordspanel.cpp
    src/app/passwordspanel.h
    src/app/passwordstest.cpp
    src/app/passwordstest.h
    src/app/secretcopy.cpp
    src/app/secretcopy.h
    src/app/panelmenu.h
    src/app/portforward.cpp
    src/app/proxy.cpp
    src/app/proxy.h
    src/app/portforward.h
    src/app/tunnels.cpp
    src/app/tunnels.h
    src/app/infoicon.cpp
    src/app/infoicon.h
    src/app/settingsnavigation.cpp
    src/app/settingsnavigation.h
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
    src/app/listinglines.cpp
    src/app/remotefiles.cpp
    src/app/remotefiles.h
    src/app/sshfiles.cpp
    src/app/sshfiles.h
    src/app/ftpclient.cpp
    src/app/ftpclient.h
    src/app/growthlimits.cpp
    src/app/growthlimits.h
    src/app/listenaddress.cpp
    src/app/newentry.cpp
    src/app/csv.cpp
    src/app/csv.h
    src/app/hostlookup.h
    src/app/httpreader.cpp
    src/app/httprequest.cpp
    src/app/httprequestpage.cpp
    src/app/runcommand.cpp
    src/app/sessionlogs.cpp
    src/app/sessionlogs.h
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
    src/app/paintedtexts.cpp
    src/app/paintedtexts.h
    src/app/visualrules.cpp
    src/app/readable.cpp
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
    target_link_libraries(opsremote PRIVATE ws2_32 psapi iphlpapi)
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
    # Kvantum themes (GPL-3.0-or-later, see third_party/kvantum), as published;
    # those that are ours are inside the program (themes/themes.qrc).
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kvantum/vendor"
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
target_include_directories(opsremote PRIVATE src/platform src/app src/app/nettools)
if(WIN32)
    target_sources(opsremote PRIVATE
        src/platform/appdirs_windows.cpp
        src/platform/commandline_windows.cpp
        src/platform/icmp_windows.cpp
        src/platform/networktables_windows.cpp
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
        src/platform/icmp_unix.cpp
        src/platform/pageant_none.cpp
        src/platform/programoutput_unix.cpp
        src/platform/taskbarpin_none.cpp
        src/platform/tcpkeepalive_unix.cpp
        src/platform/tcpsocket_unix.cpp)
    if(APPLE)
        target_sources(opsremote PRIVATE
            src/platform/appdirs_macos.cpp
            src/platform/networktables_macos.cpp
            src/platform/processinfo_libproc.cpp
            src/platform/stayactive_macos.cpp
            src/platform/systemcredentials_keychain.cpp
            src/platform/threadtimes_mach.cpp)
        target_link_libraries(opsremote PRIVATE "-framework Security" "-framework CoreFoundation")
    else()
        target_sources(opsremote PRIVATE
            src/platform/compositing_linux.cpp
            src/platform/networktables_linux.cpp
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

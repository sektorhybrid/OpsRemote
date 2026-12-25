# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# The oldest macOS the program runs on, in one place: compilers and CMake
# read this variable. Without it everything is built for the Mac's own
# version (found 2026-12-25: the program and FreeRDP asked for macOS 15 while
# the app promised 12). make-bundle-macos.sh checks every file for it.
export MACOSX_DEPLOYMENT_TARGET=12.0

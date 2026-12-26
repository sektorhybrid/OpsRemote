# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
# How many compilers to run at once (sourced by the build scripts): one per
# processor, but no more than one per 2 GB of memory available now. Without a
# limit a build can use up the memory, and the system then ends other programs.

# build_jobs [MEMINFO]: prints the number; status 1 and a message when less
# than 4 GB are available. Where there is no /proc/meminfo (macOS), only the
# processors count.
build_jobs() {
    local meminfo="${1:-/proc/meminfo}" processors available jobs
    processors="$(getconf _NPROCESSORS_ONLN)"
    if [[ ! -r "${meminfo}" ]]; then
        echo "${processors}"
        return 0
    fi
    available="$(awk '/^MemAvailable:/ { print int($2 / 1024 / 1024) }' "${meminfo}")"
    if ((available < 4)); then
        echo "Only ${available} GB of memory available, a build needs 4: close programs or virtual machines first." >&2
        return 1
    fi
    jobs=$((available / 2))
    echo $((jobs < processors ? jobs : processors))
}

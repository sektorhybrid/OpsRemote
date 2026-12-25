// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
//
// OpsRemote: the Linux launcher of the combined package, a native program
// doing what legacy/OpsRemote.sh does (which stays as a fallback). It can be
// double-clicked in a file manager, where a .sh often opens in an editor.
//
// The program is stored compressed (compressed/linux-x86_64.tar.zst). The first start
// of a version extracts it into runtime/ next to this launcher with
// tools/zstd-linux-x86_64 (or the system's zstd) and the system's tar; later
// starts reuse that copy, and copies of older versions are removed. It then
// runs the bundle's own opsremote.sh, which checks the system's libraries,
// and stays to watch it: if OpsRemote crashes, it says so, with the last
// lines the program wrote.
//
// On a text console without a graphical session it only says that it needs
// one. It never crashes itself: every path is length-checked, every missing file
// is explained, and every failure ends in a message, not undefined behaviour.

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PLATFORM "linux-x86_64"
// The program's last output kept for a crash report.
#define TAIL_SIZE 1500

static char here[PATH_MAX];

// Every message says this: what is wrong never touches the user's data.
#define SAFE "Your settings, sessions and saved passwords are not affected: they are kept in the " \
             "\"settings\" folder, which is not changed."

// The package itself lacks what the program is unpacked from: only getting
// it again helps (the runtime copy is rebuilt by the launcher on its own).
#define PACKAGE_DAMAGED                                                                        \
    "Some of OpsRemote's own files are missing or damaged: %s.\n\n"                           \
    "OpsRemote unpacks its program from these files whenever it needs to, so without them it " \
    "cannot. This happens when a download was cut short or only part of the archive was "      \
    "extracted.\n\n" SAFE "\n\n"    \
    "To fix it, download OpsRemote again and extract the whole archive in the same place, so " \
    "that it replaces the files of this OpsRemote folder. The download contains no settings, " \
    "so yours stay as they are."

// The package's folder must be writable: the program is unpacked next to it.
#define NOT_WRITABLE                                                                           \
    "OpsRemote cannot write to its own folder:\n%s\n\n"                                       \
    "OpsRemote is portable and unpacks its program files next to itself, so its folder must "  \
    "be writable. A read-only place, such as a system folder or a write-protected USB stick, " \
    "does not work.\n\n" SAFE "\n\nMove the whole OpsRemote folder to a place you can write " \
    "to, for example your home folder, and start it from there."

#define PATH_TOO_LONG                                                                          \
    "The path of the OpsRemote folder is too long:\n%s\n\n" SAFE "\n\nMove the whole "        \
    "OpsRemote folder to a shorter path, for example ~/OpsRemote, and start it from there."
static volatile pid_t program = 0;

static int has_display(void)
{
    return getenv("DISPLAY") || getenv("WAYLAND_DISPLAY");
}

// A dialog with the usual desktop tools, when started without a terminal.
static void show_dialog(const char *text, int error)
{
    if (isatty(STDERR_FILENO) || !has_display())
        return;
    const char *dialogs[][7] = {
        {"zenity", error ? "--error" : "--warning", "--title=OpsRemote", "--width=560", "--text", text, NULL},
        {"kdialog", "--title", "OpsRemote", error ? "--error" : "--sorry", text, NULL, NULL},
        {"xmessage", "-center", text, NULL, NULL, NULL, NULL},
    };
    for (size_t i = 0; i < sizeof dialogs / sizeof dialogs[0]; ++i) {
        pid_t child = fork();
        if (child < 0)
            return;
        if (child == 0) {
            int null = open("/dev/null", O_WRONLY);
            if (null >= 0) {
                dup2(null, STDOUT_FILENO);
                dup2(null, STDERR_FILENO);
            }
            execvp(dialogs[i][0], (char *const *)dialogs[i]);
            _exit(127);
        }
        int status = 0;
        if (waitpid(child, &status, 0) > 0 && WIFEXITED(status) && WEXITSTATUS(status) != 127)
            return; // that tool was there and showed it
    }
}

static char version_id[128]; // this package's program id, for the log

// settings/logs/launcher.log: every problem the launcher shows, with the
// time and the version, so a later report need not rely on memory. Best
// effort: a folder that cannot be written to only loses the log line.
static void log_path(char *out, size_t size)
{
    snprintf(out, size, "%s/settings/logs/launcher.log", here);
}
static void launcher_log(const char *text)
{
    char folder[PATH_MAX + 32];
    snprintf(folder, sizeof folder, "%s/settings", here);
    mkdir(folder, 0700);
    snprintf(folder, sizeof folder, "%s/settings/logs", here);
    mkdir(folder, 0700);
    char file[PATH_MAX + 32];
    log_path(file, sizeof file);
    FILE *log = fopen(file, "a");
    if (!log)
        return;
    char stamp[32] = "";
    const time_t now = time(NULL);
    struct tm local;
    if (localtime_r(&now, &local))
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &local);
    fprintf(log, "%s linux %s: ", stamp, version_id[0] ? version_id : "?");
    for (const char *c = text; *c; ++c) // one line per entry
        fputc(*c == '\n' ? ' ' : *c, log);
    fputc('\n', log);
    fclose(log);
}

// Appends where the details are written, if they could be.
static void with_log_path(char *text, size_t size)
{
    char file[PATH_MAX + 32];
    log_path(file, sizeof file);
    if (access(file, W_OK) != 0)
        return;
    const size_t used = strlen(text);
    snprintf(text + used, size - used, "\n\nDetails are written to:\n%s", file);
}

// Explains the problem (stderr and, without a terminal, a dialog) and ends.
static void fail(const char *format, ...)
{
    char message[2048];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    launcher_log(message);
    fprintf(stderr, "OpsRemote: %s\n", message);
    char text[2600 + PATH_MAX];
    snprintf(text, sizeof text, "OpsRemote cannot start.\n\n%s", message);
    with_log_path(text, sizeof text);
    show_dialog(text, 1);
    exit(1);
}

// Preparing the program files did not finish (unpacking, the final rename,
// or files gone right after). Logs it and asks, Try Again or Close (in a
// terminal it explains and ends); returns only to try again.
static void ask_try_again(const char *what)
{
    launcher_log(what);
    char text[2600 + PATH_MAX];
    snprintf(text, sizeof text,
             "OpsRemote could not finish preparing its program files for this version.\n\n"
             "This can happen on the first start after an update, for example while an antivirus "
             "program is still checking the new files. Trying again usually works.\n\n" SAFE);
    with_log_path(text, sizeof text);
    fprintf(stderr, "OpsRemote: %s\n", text);
    if (!isatty(STDERR_FILENO) && has_display()) {
        const char *dialogs[][10] = {
            {"zenity", "--question", "--title=OpsRemote", "--width=560", "--ok-label=Try Again",
             "--cancel-label=Close", "--text", text, NULL, NULL},
            {"kdialog", "--title", "OpsRemote", "--yes-label", "Try Again", "--no-label", "Close",
             "--warningyesno", text, NULL},
            {"xmessage", "-center", "-buttons", "Try Again:0,Close:1", text, NULL, NULL, NULL, NULL, NULL},
        };
        for (size_t i = 0; i < sizeof dialogs / sizeof dialogs[0]; ++i) {
            const pid_t child = fork();
            if (child < 0)
                break;
            if (child == 0) {
                const int null = open("/dev/null", O_WRONLY);
                if (null >= 0) {
                    dup2(null, STDOUT_FILENO);
                    dup2(null, STDERR_FILENO);
                }
                execvp(dialogs[i][0], (char *const *)dialogs[i]);
                _exit(127);
            }
            int status = 0;
            if (waitpid(child, &status, 0) > 0 && WIFEXITED(status) && WEXITSTATUS(status) != 127) {
                if (WEXITSTATUS(status) == 0) {
                    launcher_log("trying again (user's choice)");
                    return;
                }
                break;
            }
        }
    }
    launcher_log("closed");
    exit(1);
}

// out = a/b, or a clear message when the result would not fit.
static void join(char *out, size_t size, const char *a, const char *b)
{
    int written = snprintf(out, size, "%s/%s", a, b);
    if (written < 0 || (size_t)written >= size)
        fail(PATH_TOO_LONG, a);
}

static void copy(char *out, size_t size, const char *text)
{
    int written = snprintf(out, size, "%s", text);
    if (written < 0 || (size_t)written >= size)
        fail(PATH_TOO_LONG, text);
}

static int is_executable(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISREG(info.st_mode) && access(path, X_OK) == 0;
}

static int remove_entry(const char *path, const struct stat *info, int type, struct FTW *walk)
{
    (void)info;
    (void)type;
    (void)walk;
    remove(path);
    return 0; // keep going whatever fails
}

static void remove_tree(const char *path)
{
    nftw(path, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

// The first line of a small file; empty if missing or unreadable.
static void read_line(const char *path, char *out, size_t size)
{
    out[0] = '\0';
    FILE *file = fopen(path, "r");
    if (!file)
        return;
    if (!fgets(out, (int)size, file))
        out[0] = '\0';
    out[strcspn(out, "\r\n")] = '\0';
    fclose(file);
}

// The marker, unpacked.ok, is written last after unpacking and lists every
// file and link with its size ("f<size>" or "l<size>", a tab, the relative
// path). A start checks the copy against it, so a copy that lost files
// (removing it was cut short, a cleaner) is found and rebuilt instead of
// failing.
static FILE *listing;
static size_t listing_root;

static int list_entry(const char *path, const struct stat *info, int type, struct FTW *walk)
{
    (void)walk;
    if ((type != FTW_F && type != FTW_SL) || strlen(path) <= listing_root)
        return 0;
    const char *relative = path + listing_root + 1;
    if (strcmp(relative, "unpacked.ok") != 0 && strcmp(relative, "remove-on-exit") != 0)
        fprintf(listing, "%c%lld\t%s\n", type == FTW_SL ? 'l' : 'f', (long long)info->st_size,
                relative);
    return 0;
}

static void write_marker(const char *folder)
{
    char marker[PATH_MAX];
    if (snprintf(marker, sizeof marker, "%s/unpacked.ok", folder) >= (int)sizeof marker)
        return;
    listing = fopen(marker, "w");
    if (!listing)
        return;
    listing_root = strlen(folder);
    nftw(folder, list_entry, 16, FTW_PHYS);
    fclose(listing);
    listing = NULL;
}

// True when every file and link the marker lists is there with its size.
// A copy without a marker (from earlier launchers) counts as not checked.
static int copy_complete(const char *folder)
{
    char marker[PATH_MAX];
    if (snprintf(marker, sizeof marker, "%s/unpacked.ok", folder) >= (int)sizeof marker)
        return 0;
    FILE *file = fopen(marker, "r");
    if (!file)
        return 0;
    char line[PATH_MAX + 64];
    int complete = 1, entries = 0;
    while (complete && fgets(line, sizeof line, file)) {
        line[strcspn(line, "\n")] = '\0';
        char *tab = strchr(line, '\t');
        char path[PATH_MAX];
        struct stat info;
        complete = tab && (line[0] == 'f' || line[0] == 'l')
                   && snprintf(path, sizeof path, "%s/%s", folder, tab + 1) < (int)sizeof path
                   && lstat(path, &info) == 0
                   && (line[0] == 'l' ? S_ISLNK(info.st_mode) : S_ISREG(info.st_mode))
                   && info.st_size == strtoll(line + 1, NULL, 10);
        ++entries;
    }
    fclose(file);
    return complete && entries > 0;
}

// Less free space than unpacking needs (with some room to spare).
static int disk_nearly_full(void)
{
    struct statvfs disk;
    return statvfs(here, &disk) == 0
           && (unsigned long long)disk.f_bavail * disk.f_frsize < 300ull * 1024 * 1024;
}

// A version id is a short hex hash: nothing that could leave runtime/.
static int is_safe_id(const char *id)
{
    if (!id[0] || strlen(id) > 64)
        return 0;
    for (const char *c = id; *c; ++c) {
        if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z')))
            return 0;
    }
    return 1;
}

static int waited_ok(pid_t child)
{
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR)
            return 0;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// zstd -dcq <archive> | tar -xf - -C <folder>; true on success.
static int unpack(const char *zstd, const char *archive, const char *folder)
{
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0)
        return 0;
    pid_t decompress = fork();
    if (decompress == 0) {
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        execl(zstd, zstd, "-dcq", archive, (char *)NULL);
        _exit(127);
    }
    pid_t extract = decompress > 0 ? fork() : -1;
    if (extract == 0) {
        dup2(pipe_fds[0], STDIN_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        execlp("tar", "tar", "-xf", "-", "-C", folder, (char *)NULL);
        _exit(127);
    }
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    int ok = decompress > 0 && extract > 0;
    if (decompress > 0 && !waited_ok(decompress))
        ok = 0;
    if (extract > 0 && !waited_ok(extract))
        ok = 0;
    return ok;
}

// Removes runtime/<platform>-* except keep (empty: all of them).
// Running programs keep their open files on Linux, so this is safe.
static void remove_other_versions(const char *runtime_root, const char *keep)
{
    DIR *dir = opendir(runtime_root);
    if (!dir)
        return;
    const size_t prefix = strlen(PLATFORM "-");
    const struct dirent *entry;
    while ((entry = readdir(dir))) {
        // Not another start's unpacking still under way (.partial.<pid>).
        if (strncmp(entry->d_name, PLATFORM "-", prefix) != 0 || strcmp(entry->d_name, keep) == 0
            || strstr(entry->d_name, ".partial."))
            continue;
        char path[PATH_MAX];
        if (snprintf(path, sizeof path, "%s/%s", runtime_root, entry->d_name) < (int)sizeof path)
            remove_tree(path);
    }
    closedir(dir);
}

// Whether a process other than this launcher runs a program from folder.
// Unknown (no /proc) counts as yes: the copy is then kept.
static int other_process_runs_from(const char *folder)
{
    DIR *proc = opendir("/proc");
    if (!proc)
        return 1;
    const size_t length = strlen(folder);
    const struct dirent *entry;
    int found = 0;
    while (!found && (entry = readdir(proc))) {
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9' || atoi(entry->d_name) == (int)getpid())
            continue;
        char link[300], target[PATH_MAX];
        snprintf(link, sizeof link, "/proc/%s/exe", entry->d_name);
        const ssize_t size = readlink(link, target, sizeof target - 1);
        if (size <= 0)
            continue;
        target[size] = '\0';
        found = strncmp(target, folder, length) == 0 && target[length] == '/';
    }
    closedir(proc);
    return found;
}

// After OpsRemote ended in any way (closed, crashed, or killed), its unpacked
// copy goes when the program marked it (Preferences: remove the unpacked
// program when closing), unless another OpsRemote runs from it. Renamed
// first, so a start meanwhile unpacks a copy of its own; a removal cut short
// leaves a ".removing" folder that the next start's sweep deletes.
static void remove_if_marked(const char *runtime, const char *runtime_root)
{
    char marker[PATH_MAX], removing[PATH_MAX];
    join(marker, sizeof marker, runtime, "remove-on-exit");
    if (access(marker, F_OK) != 0 || other_process_runs_from(runtime))
        return;
    if (snprintf(removing, sizeof removing, "%s.removing.%d", runtime, (int)getpid()) >= (int)sizeof removing)
        return;
    if (rename(runtime, removing) == 0)
        remove_tree(removing);
    rmdir(runtime_root);
}

// Ctrl+C or a termination request reaches OpsRemote, not only this launcher.
static void pass_on(int signal_number)
{
    if (program > 0)
        kill(program, signal_number);
}

// Runs OpsRemote (through the bundle's opsremote.sh) and waits for it. Its
// error output still reaches the terminal, and its last part is kept for a
// crash report. Returns its exit code.
static int run_and_watch(char *script, char **arguments)
{
    int output[2];
    const int capture = pipe(output) == 0;
    pid_t child = fork();
    if (child < 0)
        fail("Linux could not start OpsRemote's program (%s: %s).\n\n" SAFE
             "\n\nClose some programs and start OpsRemote again.", script, strerror(errno));
    if (child == 0) {
        if (capture) {
            dup2(output[1], STDERR_FILENO);
            close(output[0]);
            close(output[1]);
        }
        // If this launcher went away, writing to the pipe must not kill OpsRemote.
        signal(SIGPIPE, SIG_IGN);
        execv(script, arguments);
        fprintf(stderr, "cannot run %s: %s\n", script, strerror(errno));
        _exit(126);
    }
    program = child;
    struct sigaction forward;
    memset(&forward, 0, sizeof forward);
    forward.sa_handler = pass_on;
    sigaction(SIGINT, &forward, NULL);
    sigaction(SIGTERM, &forward, NULL);
    sigaction(SIGHUP, &forward, NULL);

    char tail[TAIL_SIZE + 1] = {0};
    size_t kept = 0;
    if (capture) {
        close(output[1]);
        char buffer[4096];
        for (;;) {
            const ssize_t count = read(output[0], buffer, sizeof buffer);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            (void)!write(STDERR_FILENO, buffer, (size_t)count);
            // Keep the last TAIL_SIZE bytes.
            const size_t n = (size_t)count;
            if (n >= TAIL_SIZE) {
                memcpy(tail, buffer + n - TAIL_SIZE, TAIL_SIZE);
                kept = TAIL_SIZE;
            } else {
                if (kept + n > TAIL_SIZE) {
                    const size_t drop = kept + n - TAIL_SIZE;
                    memmove(tail, tail + drop, kept - drop);
                    kept -= drop;
                }
                memcpy(tail + kept, buffer, n);
                kept += n;
            }
        }
        close(output[0]);
    }
    tail[kept] = '\0';

    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR)
            return 1;
    }
    program = 0;
    // Exit code 0 is a normal end; 1 is opsremote.sh's own explained error.
    if (WIFEXITED(status) && WEXITSTATUS(status) <= 1)
        return WEXITSTATUS(status);
    char reason[128];
    if (WIFSIGNALED(status)) {
        const int number = WTERMSIG(status);
        if (number == SIGINT || number == SIGTERM || number == SIGHUP || number == SIGKILL)
            return 128 + number; // ended on purpose, not a crash
        snprintf(reason, sizeof reason, "OpsRemote crashed (%s).", strsignal(number));
    } else {
        snprintf(reason, sizeof reason, "OpsRemote ended with an error (exit code %d).",
                 WEXITSTATUS(status));
    }
    launcher_log(reason);
    fprintf(stderr, "OpsRemote: %s\n", reason);
    char text[TAIL_SIZE + 512];
    snprintf(text, sizeof text,
             "%s\n\nYour settings are kept. If it happens again, start OpsRemote from a terminal with "
             "OPSREMOTE_LOG=1 and report what settings/logs/opsremote.log shows.%s%s",
             reason, kept ? "\n\nIts last messages:\n" : "", tail);
    show_dialog(text, 1);
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
}

int main(int argc, char **argv)
{
    // A desktop program: on a text console (no X11 or Wayland session, e.g.
    // runlevel 3) say so instead of failing later. QT_QPA_PLATFORM set by
    // hand (such as "offscreen" for tests) is respected.
    if (!has_display() && !getenv("QT_QPA_PLATFORM")) {
        fprintf(stderr, "OpsRemote needs a graphical desktop (X11 or Wayland). Start it from a "
                        "desktop session.\n");
        return 1;
    }

    // Where this launcher is (symbolic links resolved), as legacy/OpsRemote.sh does.
    char self[PATH_MAX];
    const ssize_t length = readlink("/proc/self/exe", self, sizeof self - 1);
    if (length <= 0)
        fail("Linux did not say where this launcher is (/proc is not available).\n\n" SAFE);
    self[length] = '\0';
    char *slash = strrchr(self, '/');
    if (!slash)
        fail("Linux did not say where this launcher is.\n\n" SAFE
             "\n\nStart OpsRemote again from its folder.");
    *slash = '\0';
    copy(here, sizeof here, self[0] ? self : "/");

    char data[PATH_MAX], archive[PATH_MAX], app[PATH_MAX], script[PATH_MAX];
    join(data, sizeof data, here, "data");
    struct stat info;
    if (stat(data, &info) != 0 || !S_ISDIR(info.st_mode))
        fail(PACKAGE_DAMAGED, "the \"data\" folder");
    join(archive, sizeof archive, here, "compressed/" PLATFORM ".tar.zst");
    // The unpacked copy (empty for an uncompressed package).
    char runtime_root[PATH_MAX] = "", runtime[PATH_MAX] = "";
    if (access(archive, R_OK) == 0) {
        char id_file[PATH_MAX], id[128];
        join(id_file, sizeof id_file, here, "compressed/" PLATFORM ".id");
        read_line(id_file, id, sizeof id);
        if (!is_safe_id(id))
            fail(PACKAGE_DAMAGED, "compressed/" PLATFORM ".id");
        snprintf(version_id, sizeof version_id, "%s", id);

        char name[96];
        join(runtime_root, sizeof runtime_root, here, "runtime");
        snprintf(name, sizeof name, PLATFORM "-%s", id);
        join(runtime, sizeof runtime, runtime_root, name);
        join(script, sizeof script, runtime, "opsremote.sh");
        // A copy that is not complete is rebuilt: it holds only program
        // files, the user's data is in settings/. Renamed away first; a
        // copy still running from it keeps its open files on Linux.
        struct stat folder_info;
        if (lstat(runtime, &folder_info) == 0 && !(is_executable(script) && copy_complete(runtime))) {
            char broken[PATH_MAX];
            const int length = snprintf(broken, sizeof broken, "%s.removing.%d", runtime, (int)getpid());
            if (length < 0 || (size_t)length >= sizeof broken)
                fail(PATH_TOO_LONG, here);
            if (rename(runtime, broken) == 0)
                remove_tree(broken);
        }
        // Preparing again after "Try Again"; a second failure to unpack
        // means the archive itself is damaged.
        int attempts = 0;
    prepare:
        ++attempts;
        if (!is_executable(script)) {
            if (mkdir(runtime_root, 0755) != 0 && errno != EEXIST)
                fail(NOT_WRITABLE, here);
            char zstd[PATH_MAX];
            join(zstd, sizeof zstd, here, "tools/zstd-" PLATFORM);
            if (!is_executable(zstd)) {
                // A copy without execute permission (some file systems): the system's.
                if (is_executable("/usr/bin/zstd"))
                    copy(zstd, sizeof zstd, "/usr/bin/zstd");
                else if (is_executable("/bin/zstd"))
                    copy(zstd, sizeof zstd, "/bin/zstd");
                else
                    fail(PACKAGE_DAMAGED, "tools/zstd-" PLATFORM " (and the system has no zstd)");
            }
            fprintf(stderr, "OpsRemote: preparing this version (first start only)...\n");
            char partial[PATH_MAX];
            const int written = snprintf(partial, sizeof partial, "%s.partial.%d", runtime, (int)getpid());
            if (written < 0 || (size_t)written >= sizeof partial)
                fail(PATH_TOO_LONG, here);
            remove_tree(partial);
            if (mkdir(partial, 0755) != 0)
                fail(NOT_WRITABLE, here);
            char check[PATH_MAX];
            join(check, sizeof check, partial, "opsremote.sh");
            if (!unpack(zstd, archive, partial) || !is_executable(check)) {
                remove_tree(partial);
                if (disk_nearly_full())
                    fail("OpsRemote could not unpack its program files (about 100 MB) into the "
                         "\"runtime\" folder next to it: the disk is nearly full.\n\n" SAFE
                         "\n\nFree some space on this drive and start OpsRemote again.");
                if (attempts > 1)
                    fail(PACKAGE_DAMAGED, "compressed/" PLATFORM ".tar.zst cannot be unpacked (or "
                         "the system has no tar)");
                ask_try_again("unpacking compressed/" PLATFORM ".tar.zst failed");
                goto prepare;
            }
            write_marker(partial);
            // Another start may have finished first; either copy is complete.
            // Tried for 10 s, as on Windows (a scanner may hold the files).
            int moved = 0, error = 0;
            for (int wait = 0; wait < 20 && !moved; ++wait) {
                moved = rename(partial, runtime) == 0;
                const int reason = errno; // before the next check changes it
                if (moved || is_executable(script))
                    break;
                error = reason;
                usleep(500 * 1000);
            }
            if (!moved)
                remove_tree(partial);
            if (!is_executable(script)) {
                char what[PATH_MAX + 120];
                snprintf(what, sizeof what, "start script %s missing after preparing (rename: %s)", script,
                         error ? strerror(error) : "done");
                ask_try_again(what);
                goto prepare;
            }
            if (attempts > 1 || error)
                launcher_log("prepared after waiting or trying again");
        }
        remove_other_versions(runtime_root, name);
        // Earlier packages unpacked into a hidden .runtime folder.
        char old_root[PATH_MAX];
        join(old_root, sizeof old_root, here, ".runtime");
        remove_other_versions(old_root, "");
        rmdir(old_root);
        copy(app, sizeof app, runtime);
        // The program marks the copy again when it should go (see
        // remove_if_marked); one left by an earlier start is no longer meant.
        char marker[PATH_MAX];
        join(marker, sizeof marker, runtime, "remove-on-exit");
        unlink(marker);
    } else {
        // An uncompressed package (make-package.sh --uncompressed).
        join(app, sizeof app, here, PLATFORM);
        join(script, sizeof script, app, "opsremote.sh");
        if (!is_executable(script))
            fail(PACKAGE_DAMAGED, "compressed/" PLATFORM ".tar.zst");
    }

    if (setenv("OPSREMOTE_HOME", here, 1) != 0)
        fail("OpsRemote could not prepare its environment (OPSREMOTE_HOME).\n\n" SAFE);
    char **arguments = calloc((size_t)argc + 1, sizeof *arguments);
    if (!arguments)
        fail("There is not enough memory to start OpsRemote.\n\n" SAFE);
    arguments[0] = script;
    for (int i = 1; i < argc; ++i)
        arguments[i] = argv[i];
    const int code = run_and_watch(script, arguments);
    if (runtime[0])
        remove_if_marked(runtime, runtime_root);
    return code;
}

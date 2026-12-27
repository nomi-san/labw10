// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-lock locks the screen and returns as soon as it is locked. These processes stay behind:
//   a guard, which starts the lock screen again if it crashes, and swaylock if it keeps crashing
//   labw10-lock --screen <file descriptor>, the lock screen itself
//   labw10-lock --check, which asks PAM about one password and ends
// labw10-lock --login is the login screen. labw10-session starts it for greetd, in a labwc of its own.
//   labw10-lock --sign-in <user> <desktop>, which signs a user in with greetd and ends
#include "check.h"
#include "common/data.h"
#include "common/frames.h"
#include "greetd.h"
#include "lockscreen.h"

#include <QGuiApplication>
#include <QIcon>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

static int showScreen(int argc, char **argv, bool login)
{
    qputenv("QT_QPA_PLATFORM", "wayland");
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("labw10-lock"));
    Frames::install(&app);
    QGuiApplication::setQuitOnLastWindowClosed(false);
    QIcon::setThemeName(QStringLiteral("labw10"));
    Labw10::setGreyText(true);
    LockScreen screen(argc > 2 ? std::atoi(argv[2]) : -1, login);
    if (screen.start())
        return app.exec();
    std::fprintf(stderr, "labw10-lock: the screen can only be locked inside labwc or another desktop with ext-session-lock-v1\n");
    return LockScreen::CannotLock;
}

// Waits for the end of a program and returns its exit code, or -1 if it crashed. keep is a file that the program may use too.
static int run(const char *program, const char *const *arguments, int keep = -1)
{
    const pid_t child = fork();
    if (child == 0) {
        if (keep >= 0)
            fcntl(keep, F_SETFD, 0);
        execvp(program, const_cast<char *const *>(arguments));
        _exit(127);
    }
    int status = -1;
    while (child > 0 && waitpid(child, &status, 0) < 0 && errno == EINTR) { }
    return child > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int guard()
{
    int ready[2]; // a byte arrives here when the screen is locked
    if (pipe2(ready, O_CLOEXEC))
        return 1;
    if (const pid_t behind = fork()) {
        close(ready[1]);
        char c;
        return behind > 0 && read(ready[0], &c, 1) == 1 ? 0 : 1;
    }
    setsid();
    close(ready[0]);
    const auto tell = [&] { [[maybe_unused]] const ssize_t n = write(ready[1], "L", 1); };

    const std::string fd = std::to_string(ready[1]);
    const char *const screen[] = {"labw10-lock", "--screen", fd.c_str(), nullptr};
    for (int crashes = 0; crashes < 3; ++crashes) {
        const time_t started = time(nullptr);
        switch (run("/proc/self/exe", screen, ready[1])) {
        case LockScreen::AlreadyLocked: tell(); return 0;
        case LockScreen::Unlocked: return 0;
        case LockScreen::CannotLock: return 1;
        }
        // It ended without unlocking. labwc keeps the screen covered until the next one takes over.
        if (time(nullptr) - started > 60)
            crashes = 0;
    }
    const char *const plain[] = {"swaylock", "-f", "-c", "004e8c", nullptr};
    if (run(plain[0], plain))
        return 1;
    tell();
    return 0;
}

int main(int argc, char **argv)
{
    std::signal(SIGPIPE, SIG_IGN); // the shell may be gone when something is written to its log
    const std::string_view mode = argc > 1 ? argv[1] : "";
    if (mode.empty())
        return guard();
    prctl(PR_SET_DUMPABLE, 0); // other programs of the user cannot read the password from this one's memory
    if (mode == "--sign-in" && argc > 2)
        return signIn(argv[2], argc > 3 ? argv[3] : "");
    return mode == "--check" ? checkPassword() : mode == "--screen" || mode == "--login" ? showScreen(argc, argv, mode == "--login") : 2;
}

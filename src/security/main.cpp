// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-security asks for the password of a user. labw10-polkit starts it and writes the question to its standard input.
// The exit code is 0 if the password was right.
#include "common/data.h"
#include "common/frames.h"
#include "question.h"
#include "window.h"

#include <QApplication>
#include <QFile>
#include <csignal>
#include <sys/prctl.h>

int main(int argc, char **argv)
{
    prctl(PR_SET_DUMPABLE, 0); // so that no other program of the user can look into this one while the password is typed
    std::signal(SIGPIPE, SIG_IGN);
    qunsetenv("QT_NO_GLIB"); // the library of polkit needs the event loop of GLib
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("labw10-security"));
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-security"));
    Labw10::setGreyText(true);
    QApplication::setFont(Labw10::uiFont());
    Frames::install(&app);

    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly))
        return SecurityWindow::Dismissed;
    const Question question = Question::read(in.readAll());
    if (question.users.isEmpty())
        return SecurityWindow::Dismissed;
    SecurityWindow w(question);
    w.show();
    return QApplication::exec();
}

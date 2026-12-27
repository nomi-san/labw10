// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-files: the windows for files and shortcuts. It runs only while one of them is open.
//   labw10-files rename <address> <name>   gives a file another name and asks what has to be asked
//   labw10-files run <address>             starts a program, a script or a shortcut, and asks before the first time
//   labw10-files lost <address>            for a shortcut that leads to nothing
//   labw10-files failed <what> <error> <name>   says that a new folder, file or shortcut, or another name, did not work. The error is
//                                          a number of the system.
//   labw10-files open-with <address>...    asks for the program that opens these files, which are all of one kind
//   labw10-files new-shortcut <address of a folder> [<x>,<y>]   makes a shortcut there. The desktop puts it at this place.
//   labw10-files shortcut <address>        the properties of a shortcut
// An address is like file:///home/anna/A%20photo.jpg, because file names need not be valid text.
#include "common/apps.h"
#include "common/appscope.h"
#include "common/fileops.h"
#include "common/filetype.h"
#include "common/frames.h"
#include "common/mimeapps.h"
#include "common/runnable.h"
#include "messages.h"
#include "openwith.h"
#include "renaming.h"
#include "runquestion.h"
#include "shortcutwindow.h"
#include "wizard.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QTimer>
#include <climits>
#include <cstdio>
#include <unistd.h>

static QString tr(const char *text) { return QCoreApplication::translate("Files", text); }

static QByteArray fileAt(const QString &address)
{
    if (address.startsWith(u"file://"))
        return QByteArray::fromPercentEncoding(address.mid(7).toLatin1());
    return QFile::encodeName(QDir::current().absoluteFilePath(address));
}

// Whether something was started
static bool run(const QByteArray &file)
{
    const QString type = FileType::of(file).name();
    Runnable r = Runnable::of(file, type);
    if (r.kind == Runnable::No || (r.kind == Runnable::Guest && !Runnable::isRunner(MimeApps::usual(type))))
        return Apps::open(MimeApps::usual(type), {file});
    while (!r.allowed) {
        const int answer = RunQuestion(r).exec();
        if (answer == RunQuestion::Edit) {
            const App *with = MimeApps::usual(type);
            return Apps::open(with ? with : MimeApps::usual(QStringLiteral("text/plain")), {r.file});
        }
        if (answer != QDialog::Accepted)
            return false;
        const Runnable now = Runnable::of(file, type); // Somebody can have changed it in the meantime. Then the question comes again.
        const bool same = now.isSame(r);
        r = now;
        if (same)
            r.allow();
    }
    if (r.start())
        return true;
    const QString name = Messages::shown(r.isStarter() ? r.name : FileType::nameOf(r.file));
    if (!r.missing.isEmpty())
        Messages::tell(name, tr("This script needs the program \"%1\", which is not installed.").arg(Messages::shown(r.missing)));
    else if (r.isStarter())
        Messages::tell(name, tr("The program of this shortcut cannot be found or started:\n%1").arg(Messages::shown(r.command)));
    else
        Messages::tell(name, tr("This app can't run on your PC.\n\nTo find a version for your PC, check with the software publisher."));
    return false;
}

static void lost(const QByteArray &link)
{
    char to[PATH_MAX];
    const ssize_t n = readlink(link.constData(), to, sizeof to);
    if (n <= 0 || !access(link.constData(), F_OK)) // It is no longer broken.
        return;
    if (!Messages::deleteLost(FileType::nameOf(QByteArray(to, n))))
        return;
    if (const int error = FileOps::toBin(link).error)
        Messages::tell(tr("Problem with Shortcut"), tr("The shortcut could not be deleted.") + QStringLiteral("\n\n") + Messages::reason(error));
}

static void failed(const QString &what, int error, const QString &name)
{
    const auto [title, text] = what == u"folder" ? std::pair(tr("Unable to create folder"), tr("Unable to create the folder '%1'"))
        : what == u"file" ? std::pair(tr("Unable to create file"), tr("Unable to create the file '%1'"))
        : what == u"shortcut" ? std::pair(tr("Create Shortcut"), tr("Unable to create the shortcut '%1'"))
                              : std::pair(tr("Rename"), tr("\"%1\" could not be renamed."));
    Messages::tell(title, text.arg(Messages::shown(name)) + QStringLiteral("\n\n") + Messages::reason(error));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("labw10-files"));
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-question")); // labwc keeps these out of the taskbar
    AppScope::install();
    const QStringList words = QApplication::arguments().mid(1);
    const QString what = words.value(0);
    if (what == u"rename" && words.size() == 3)
        Renaming::rename(fileAt(words[1]), words[2]);
    else if (what == u"lost" && words.size() == 2)
        lost(fileAt(words[1]));
    else if (what == u"failed" && words.size() == 4)
        failed(words[1], words[2].toInt(), words[3]);
    else if (what == u"run" && words.size() == 2) {
        if (run(fileAt(words[1]))) {
            QTimer::singleShot(500, &app, &QCoreApplication::quit); // It takes a moment until the new program has its group in systemd.
            return QApplication::exec();
        }
    } else if (what == u"new-shortcut" && words.size() > 1) {
        QGuiApplication::setDesktopFileName(QStringLiteral("labw10-files"));
        Wizard w(fileAt(words[1]));
        if (w.exec() == QDialog::Accepted && words.size() > 2) {
            const auto shell = QStringLiteral("org.labw10.Shell");
            QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Run"));
            m << QStringLiteral("created ") + words[2] + u' ' + QString::fromLatin1(w.made().toPercentEncoding());
            QDBusConnection::sessionBus().call(m, QDBus::Block, 2000);
        }
    } else if (what == u"shortcut" && words.size() == 2) {
        QGuiApplication::setDesktopFileName(QStringLiteral("labw10-files"));
        ShortcutWindow(fileAt(words[1])).exec();
    } else if (what == u"open-with" && words.size() > 1) {
        QGuiApplication::setDesktopFileName(QStringLiteral("labw10-open-with")); // It draws its own border.
        Frames::install(&app);
        QByteArrayList files;
        for (const QString &a : words.mid(1))
            files << fileAt(a);
        OpenWith w(files, FileType::of(files.first()));
        w.show();
        QApplication::exec();
        QTimer::singleShot(500, &app, &QCoreApplication::quit);
        return QApplication::exec();
    } else {
        std::fprintf(stderr, "Usage: labw10-files rename <address> <name> | run <address> | lost <address> | failed <what> <error> <name> | open-with <address>... | new-shortcut <address> [<x>,<y>] | shortcut <address>\n");
        return 2;
    }
    return 0;
}

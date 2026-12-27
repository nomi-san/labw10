// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-files: the windows for files and shortcuts. It runs only while one of them is open.
//   labw10-files rename <address> <name>   gives a file another name and asks what has to be asked
//   labw10-files run <address>             starts a program, a script or a shortcut, and asks before the first time
//   labw10-files lost <address>            for a shortcut that leads to nothing
//   labw10-files failed <what> <error> <name>   says that a new folder, file or shortcut, or another name, did not work. The error is
//                                          a number of the system.
//   labw10-files open-with <address>...    asks for the program that opens these files, which are all of one kind
//   labw10-files new-shortcut <address of a folder>   makes a shortcut there
//   labw10-files shortcut <address>        the properties of a shortcut
//   labw10-files copy|move <address of a folder> <address>...   copies or moves files there
//   labw10-files bin <address>...          puts files into the Recycle Bin
//   labw10-files delete <address>...       deletes them for good, after a question
//   labw10-files empty-bin                 the same with everything in the Recycle Bin
//   labw10-files undo                      takes back what was done last, also by the desktop
// An address is like file:///home/anna/A%20photo.jpg, because file names need not be valid text. "@<file>" stands for a list of them, one
// in each line, because a command cannot be very long. In $XDG_RUNTIME_DIR/labw10 that file is deleted.
#include "common/apps.h"
#include "common/appscope.h"
#include "common/bins.h"
#include "common/fileclip.h"
#include "common/fileops.h"
#include "common/filetype.h"
#include "common/frames.h"
#include "common/mimeapps.h"
#include "common/runnable.h"
#include "common/undo.h"
#include "deletequestion.h"
#include "jobwindow.h"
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
#include <QStandardPaths>
#include <QTimer>
#include <climits>
#include <cstdio>
#include <unistd.h>

static QString tr(const char *text) { return QCoreApplication::translate("Files", text); }

// Without a name if only the file manager knows this place, such as the memory of a phone
static QByteArray fileAt(const QString &address)
{
    if (address.startsWith(u"file:"))
        return FileClip::fileOf(address.toUtf8());
    if (address.startsWith(u"trash:"))
        return Bins::fileOf(address.toUtf8());
    if (address.section(u'/', 0, 0).endsWith(u':'))
        return {};
    return QFile::encodeName(QDir::current().absoluteFilePath(address));
}

static QList<QByteArray> filesOf(const QStringList &words)
{
    QList<QByteArray> files;
    bool strange = false;
    const auto add = [&](const QString &address) {
        if (const QByteArray file = fileAt(address); !file.isEmpty())
            files << file;
        else
            strange = true;
    };
    for (const QString &w : words) {
        if (!w.startsWith(u'@')) {
            add(w);
            continue;
        }
        QFile list(w.mid(1));
        if (list.open(QIODevice::ReadOnly))
            for (const QByteArray &line : list.readAll().split('\n'))
                if (!line.isEmpty())
                    add(QString::fromLatin1(line));
        if (list.fileName().startsWith(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/labw10/")))
            list.remove();
    }
    if (strange)
        Messages::tell(tr("Files"), tr("Some of these files are at a place that only the file manager can reach. Open the folder where you want to have them in the file manager, and paste them there."));
    return files;
}

// The desktop shows what is new there.
static void tellShell(const QByteArray &folder, const QByteArrayList &made)
{
    QByteArrayList names;
    for (const QByteArray &file : made)
        if (const qsizetype end = file.lastIndexOf('/'); file.left(end) == folder && names.size() < 1000)
            names << file.mid(end + 1).toPercentEncoding();
    const auto shell = QStringLiteral("org.labw10.Shell");
    QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Run"));
    m << QStringLiteral("arrived ") + QString::fromLatin1(FileClip::addressOf(folder) + ' ' + names.join('/'));
    QDBusConnection::sessionBus().call(m, QDBus::Block, 2000);
}

// --- copying, moving and deleting ---

// Returns what has got a new place.
static QList<FileJob::Task> work(FileJob::Kind kind, const QList<FileJob::Task> &tasks)
{
    if (tasks.isEmpty())
        return {};
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-progress"));
    JobWindow w(kind, tasks);
    QObject::connect(&w, &JobWindow::finished, qApp, &QCoreApplication::quit);
    QApplication::exec();
    return w.job().made();
}

static void remember(Undo::Kind kind, const QList<FileJob::Task> &tasks)
{
    QList<Undo::Step> steps;
    for (const FileJob::Task &t : tasks)
        steps << Undo::Step{t.from, t.to};
    Undo::add(kind, steps);
}

static void bring(FileJob::Kind kind, const QByteArray &folder, const QList<QByteArray> &files)
{
    const QList<FileJob::Task> made = work(kind, FileJob::into(folder, files, kind));
    remember(kind == FileJob::Copy ? Undo::Copy : Undo::Move, made);
    if (kind == FileJob::Move)
        Bins::forget(files);
    QByteArrayList names;
    for (const FileJob::Task &t : made)
        names << t.to;
    tellShell(folder, names);
}

static void deleteForGood(const QList<QByteArray> &files)
{
    if (files.isEmpty() || DeleteQuestion(files).exec() != QDialog::Accepted)
        return;
    QList<FileJob::Task> tasks;
    for (const QByteArray &file : files)
        tasks << FileJob::Task{file, {}};
    work(FileJob::Delete, tasks);
}

static void undo()
{
    const auto last = Undo::take();
    if (!last)
        return;
    QList<FileJob::Task> tasks;
    const bool back = last->first == Undo::Move || last->first == Undo::Bin;
    for (auto s = last->second.crbegin(); s != last->second.crend(); ++s) {
        if (last->first == Undo::Rename) { // "from" is the name that it had
            if (const QString name = QString::fromUtf8(s->from); name.toUtf8() == s->from)
                Renaming::rename(s->to, name, true);
            else
                FileOps::setName(s->to, s->from);
            continue;
        }
        if (back) // Its folder can be gone as well.
            QDir().mkpath(QFile::decodeName(s->from.left(s->from.lastIndexOf('/'))));
        tasks << FileJob::Task{s->to, back ? s->from : QByteArray()};
    }
    // New things go to the Recycle Bin, because somebody may have worked with them since.
    work(back ? FileJob::Move : FileJob::Bin, tasks);
    if (last->first == Undo::Bin) {
        QList<QByteArray> files;
        for (const FileJob::Task &t : std::as_const(tasks))
            files << t.from;
        Bins::forget(files);
    }
}

// Whether something was started. "with": files that were dropped on it
static bool run(const QByteArray &file, const QByteArrayList &with)
{
    const QString type = FileType::of(file).name();
    Runnable r = Runnable::of(file, type);
    if (r.kind == Runnable::No || (r.kind == Runnable::Guest && !Runnable::isRunner(MimeApps::usual(type))))
        return Apps::open(MimeApps::usual(type), {file});
    while (!r.allowed) {
        const int answer = RunQuestion(r).exec();
        if (answer == RunQuestion::Edit) {
            const App *editor = MimeApps::usual(type);
            return Apps::open(editor ? editor : MimeApps::usual(QStringLiteral("text/plain")), {r.file});
        }
        if (answer != QDialog::Accepted)
            return false;
        const Runnable now = Runnable::of(file, type); // Somebody can have changed it in the meantime. Then the question comes again.
        const bool same = now.isSame(r);
        r = now;
        if (same)
            r.allow();
    }
    if (r.start(with))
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
    QApplication::setQuitOnLastWindowClosed(false);
    AppScope::install();
    const QStringList words = QApplication::arguments().mid(1);
    const QString what = words.value(0);
    if (what == u"rename" && words.size() == 3)
        Renaming::rename(fileAt(words[1]), words[2]);
    else if (what == u"lost" && words.size() == 2)
        lost(fileAt(words[1]));
    else if (what == u"failed" && words.size() == 4)
        failed(words[1], words[2].toInt(), words[3]);
    else if (what == u"run" && words.size() > 1) {
        if (run(fileAt(words[1]), filesOf(words.mid(2)))) {
            QTimer::singleShot(500, &app, &QCoreApplication::quit); // It takes a moment until the new program has its group in systemd.
            return QApplication::exec();
        }
    } else if (what == u"new-shortcut" && words.size() > 1) {
        QGuiApplication::setDesktopFileName(QStringLiteral("labw10-files"));
        const QByteArray folder = fileAt(words[1]);
        Wizard w(folder);
        w.exec();
        const QByteArrayList made = w.made().isEmpty() ? QByteArrayList() : QByteArrayList{folder + '/' + w.made()};
        for (const QByteArray &file : made)
            Undo::add(Undo::New, {{{}, file}});
        tellShell(folder, made);
    } else if (what == u"shortcut" && words.size() == 2) {
        QGuiApplication::setDesktopFileName(QStringLiteral("labw10-files"));
        ShortcutWindow(fileAt(words[1])).exec();
    } else if (what == u"open-with" && words.size() > 1) {
        QGuiApplication::setDesktopFileName(QStringLiteral("labw10-open-with")); // It draws its own border.
        Frames::install(&app);
        QByteArrayList files;
        for (const QString &a : words.mid(1))
            files << fileAt(a);
        QApplication::setQuitOnLastWindowClosed(true);
        OpenWith w(files, FileType::of(files.first()));
        w.show();
        QApplication::exec();
        QTimer::singleShot(500, &app, &QCoreApplication::quit);
        return QApplication::exec();
    } else if ((what == u"copy" || what == u"move") && words.size() > 2) {
        bring(what == u"copy" ? FileJob::Copy : FileJob::Move, fileAt(words[1]), filesOf(words.mid(2)));
    } else if (what == u"bin" && words.size() > 1) { // without a question, as in Windows
        QList<FileJob::Task> tasks;
        for (const QByteArray &file : filesOf(words.mid(1)))
            tasks << FileJob::Task{file, {}};
        remember(Undo::Bin, work(FileJob::Bin, tasks));
    } else if (what == u"delete" && words.size() > 1) {
        deleteForGood(filesOf(words.mid(1)));
    } else if (what == u"empty-bin") {
        const QList<QByteArray> files = Bins::all();
        deleteForGood(files);
        Bins::forget(files);
    } else if (what == u"undo") {
        undo();
    } else {
        std::fprintf(stderr, "Usage: labw10-files rename <address> <name> | run <address> [<address>...] | lost <address> | failed <what> <error> <name> | open-with <address>... | new-shortcut <address> | shortcut <address> | copy|move <address> <address>... | bin|delete <address>... | empty-bin | undo\n");
        return 2;
    }
    return 0;
}

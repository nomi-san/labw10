// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-photos <file>...: Photo Viewer. Several files are shown one after another, and a single one together with its neighbours in the
// folder. A second start shows the file in the window that is already open.
// labw10-photos --snip <number>: one of the last snips, which the shell keeps in memory
#include "common/appscope.h"
#include "common/data.h"
#include "common/fileclip.h"
#include "common/fileops.h"
#include "common/frames.h"
#include "snips.h"
#include "window.h"

#include <QApplication>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QImageReader>
#include <QThread>
#include <cstdio>
#include <malloc.h>

int main(int argc, char **argv)
{
    mallopt(M_MMAP_THRESHOLD, 512 * 1024); // Large pictures go straight back to the system.
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("labw10-photos"));
    QGuiApplication::setDesktopFileName(QStringLiteral("labw10-photos"));
    const uint snip = argc == 3 && QByteArrayView(argv[1]) == "--snip" ? QByteArray(argv[2]).toUInt() : 0;
    QByteArrayList files; // as they were typed, because names need not be valid text
    for (int i = snip ? argc : 1; i < argc; ++i)
        if (const QByteArray word = argv[i]; word.startsWith("file:"))
            files << FileClip::fileOf(word);
        else
            files << FileOps::clean(word.startsWith('/') ? word : QFile::encodeName(QDir::currentPath()) + '/' + word);
    files.removeAll({});
    if (files.isEmpty() && !snip) {
        std::fputs("labw10-photos <file>...\nlabw10-photos --snip <number>\n", stderr);
        return 1;
    }

    // There is only one window, so a second start hands its pictures over. The first one can be about to begin or to end, so one try is
    // not always enough.
    const QString service = QStringLiteral("org.labw10.Photos"), path = QStringLiteral("/Photos");
    QDBusConnection bus = QDBusConnection::sessionBus();
    QElapsedTimer since;
    since.start();
    while (bus.isConnected() && !bus.registerService(service)) {
        QStringList addresses;
        for (const QByteArray &f : std::as_const(files))
            addresses << QString::fromLatin1(FileClip::addressOf(f));
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, service, snip ? QStringLiteral("OpenSnip") : QStringLiteral("Open"));
        m << (snip ? QVariant(snip) : QVariant(addresses));
        if (bus.call(m, QDBus::Block, 5000).type() != QDBusMessage::ErrorMessage)
            return 0;
        if (since.hasExpired(8000)) // It does not answer. Better a second window than none.
            break;
        QThread::msleep(50);
    }

    QApplication::setQuitOnLastWindowClosed(false); // see Window::closeEvent()
    QImageReader::setAllocationLimit(1024); // MB. The viewer has the same limit, with a text about it.
    AppScope::install();
    Labw10::setGreyText(true);
    QApplication::setFont(Labw10::uiFont());
    Frames::install(&app);
    Window w;
    bus.registerObject(path, &w, QDBusConnection::ExportScriptableSlots);
    snip ? w.openSnip(snip) : w.open(files);
    w.show();
    const int result = QApplication::exec();
    // The end takes a while if a large picture is still being read or packed. The next start must not wait for that.
    bus.unregisterObject(path);
    bus.unregisterService(service);
    Snips::finish();
    return result;
}

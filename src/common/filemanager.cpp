// SPDX-License-Identifier: GPL-2.0-or-later
#include "filemanager.h"
#include "apps.h"
#include "mimeapps.h"
#include "thumbs.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QProcess>
#include <QTimer>

namespace FileManager {

void open(const QByteArrayList &folders)
{
    if (const App *a = MimeApps::usual(QStringLiteral("inode/directory")))
        Apps::open(a, folders);
}

// The file manager offers this over D-Bus. On some systems it has to run for that, so this starts it once if there is no answer.
static void ask(const QString &what, const QByteArrayList &files, bool again)
{
    const auto name = QStringLiteral("org.freedesktop.FileManager1");
    QStringList addresses;
    for (const QByteArray &f : files)
        addresses << QString::fromLatin1(Thumbs::address(f));
    auto m = QDBusMessage::createMethodCall(name, QStringLiteral("/org/freedesktop/FileManager1"), name, what);
    m << addresses << QString();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), qApp);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, w, [w, what, files, again] {
        w->deleteLater();
        if (!w->isError())
            return;
        if (again && QProcess::startDetached(QStringLiteral("pcmanfm-qt"), {QStringLiteral("--daemon-mode")}))
            QTimer::singleShot(900, qApp, [what, files] { ask(what, files, false); });
        else if (what == u"ShowItems")
            open({files.first().left(qMax(qsizetype(1), files.first().lastIndexOf('/')))});
    });
}

void show(const QByteArrayList &files) { ask(QStringLiteral("ShowItems"), files, true); }
void properties(const QByteArrayList &files) { ask(QStringLiteral("ShowItemProperties"), files, true); }

} // namespace FileManager

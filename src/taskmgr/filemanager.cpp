// SPDX-License-Identifier: GPL-2.0-or-later
#include "filemanager.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>
#include <QUrl>

namespace FileManager {

// The file manager offers this over D-Bus. On some systems it has to run for that, so this starts it once if there is no answer.
static void ask(const QString &what, const QString &file, bool again)
{
    const auto name = QStringLiteral("org.freedesktop.FileManager1");
    auto m = QDBusMessage::createMethodCall(name, QStringLiteral("/org/freedesktop/FileManager1"), name, what);
    m << QStringList{QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded)} << QString();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), qApp);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, w, [w, what, file, again] {
        w->deleteLater();
        if (!w->isError())
            return;
        if (again && QProcess::startDetached(QStringLiteral("pcmanfm-qt"), {QStringLiteral("--daemon-mode")}))
            QTimer::singleShot(900, qApp, [what, file] { ask(what, file, false); });
        else if (what == u"ShowItems")
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).path()));
    });
}

void show(const QString &file) { ask(QStringLiteral("ShowItems"), file, true); }
void properties(const QString &file) { ask(QStringLiteral("ShowItemProperties"), file, true); }

} // namespace FileManager

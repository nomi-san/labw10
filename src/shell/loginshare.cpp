// SPDX-License-Identifier: GPL-2.0-or-later
#include "loginshare.h"
#include "common/backdrop.h"
#include "common/data.h"
#include "common/login.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QSettings>
#include <clocale>
#include <pwd.h>
#include <unistd.h>

static constexpr auto everybodyReads = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;

// Returns whether there is such a picture.
static bool copyPicture(const QString &from, const QString &to)
{
    QFile in(from);
    if (from.isEmpty() || !in.open(QIODevice::ReadOnly)) {
        QFile::remove(to);
        return false;
    }
    QSaveFile out(to);
    if (out.open(QIODevice::WriteOnly) && out.write(in.readAll()) == in.size() && out.commit())
        QFile::setPermissions(to, everybodyReads);
    return true;
}

void shareWithLogin()
{
    const passwd *me = getpwuid(getuid());
    const QString folder = me ? Labw10::loginFolder(QString::fromUtf8(me->pw_name)) : QString();
    if (folder.isEmpty() || !QFileInfo(folder).isWritable())
        return;
    QSettings &from = Labw10::settings();
    QSettings to(folder + QStringLiteral("/labw10.conf"), QSettings::IniFormat);
    to.clear();
    for (const char *key : {"accent", "font", "bluetooth/off", "clock/time", "effects/animations", "lock/pictureOnSignIn", "taskbar/screen",
                            "nightlight/on", "nightlight/since", "nightlight/scheduled", "nightlight/sunset", "nightlight/from", "nightlight/to", "nightlight/strength"})
        if (from.contains(QLatin1StringView(key)))
            to.setValue(QLatin1StringView(key), from.value(QLatin1StringView(key)));
    to.setValue(QStringLiteral("clock/language"), QString::fromLatin1(setlocale(LC_TIME, nullptr))); // can differ from that of the system
    from.beginGroup(QStringLiteral("screens"));
    for (const QString &screen : from.childKeys())
        to.setValue(QStringLiteral("screens/") + screen, from.value(screen));
    from.endGroup();
    // Everybody can read the installed picture, but not one of the user, or today's one from Spotlight.
    const QString picture = Backdrop::lockPicture();
    if (copyPicture(picture == Backdrop::ownLockPicture() ? QString() : picture, folder + QStringLiteral("/picture")))
        to.setValue(QStringLiteral("lock/wallpaper"), QString(folder + QStringLiteral("/picture")));
    to.sync();
    QFile::setPermissions(to.fileName(), everybodyReads);
    // Three times as large as it is shown is enough for every screen.
    QImageReader reader(QDir::homePath() + QStringLiteral("/.face"));
    reader.setAutoTransform(true);
    const QImage face = reader.read();
    const QString there = folder + QStringLiteral("/face");
    if (face.isNull() || !face.scaled(576, 576, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).save(there, "PNG"))
        QFile::remove(there);
    else
        QFile::setPermissions(there, everybodyReads);
}

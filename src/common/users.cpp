// SPDX-License-Identifier: GPL-2.0-or-later
#include "users.h"
#include "login.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <pwd.h>
#include <unistd.h>

QImage readPicture(const QString &file)
{
    if (!QFileInfo(file).isFile())
        return {};
    QImageReader r(file);
    r.setAutoTransform(true);
    return r.read();
}

static User make(const passwd *p, bool withFace, const QStringList &pictures)
{
    User u{QString::fromUtf8(p->pw_name), QString::fromUtf8(p->pw_gecos).section(u',', 0, 0), {}};
    if (u.fullName.isEmpty())
        u.fullName = u.name;
    for (const QString &f : pictures + QStringList{QStringLiteral("/var/lib/AccountsService/icons/") + u.name})
        if (withFace && u.face.isNull())
            u.face = readPicture(f);
    return u;
}

User User::current() { return of(getuid()); }

User User::of(uint id, bool withFace)
{
    const passwd *p = getpwuid(id);
    return p ? make(p, withFace, {id == getuid() ? QDir::homePath() + QStringLiteral("/.face") : Labw10::loginFolder(QString::fromUtf8(p->pw_name)) + QStringLiteral("/face")}) : User();
}

// The numbers from which on users are people and not services
static std::pair<uint, uint> people()
{
    uint from = 1000, to = 60000;
    QFile f(QStringLiteral("/etc/login.defs"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QByteArrayList words = line.simplified().split(' ');
            if (words.size() > 1 && words[0] == "UID_MIN")
                from = words[1].toUInt();
            else if (words.size() > 1 && words[0] == "UID_MAX")
                to = words[1].toUInt();
        }
    return {from, to};
}

QList<User> User::all()
{
    QList<User> l;
    const auto [from, to] = people();
    setpwent();
    while (const passwd *p = getpwent()) {
        const QByteArray shell(p->pw_shell);
        if (p->pw_uid >= from && p->pw_uid <= to && !shell.endsWith("/nologin") && !shell.endsWith("/false"))
            l << make(p, true, {Labw10::loginFolder(QString::fromUtf8(p->pw_name)) + QStringLiteral("/face")});
    }
    endpwent();
    return l;
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "folderwatch.h"

#include <QFile>
#include <QSocketNotifier>
#include <sys/inotify.h>
#include <unistd.h>

FolderWatch::FolderWatch(QObject *parent) : QObject(parent), m_fd(inotify_init1(IN_NONBLOCK | IN_CLOEXEC))
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(100);
    m_latest.setSingleShot(true);
    m_latest.setInterval(700); // while files keep coming
    const auto tell = [this] {
        m_soon.stop();
        m_latest.stop();
        Q_EMIT changed();
    };
    connect(&m_soon, &QTimer::timeout, this, tell);
    connect(&m_latest, &QTimer::timeout, this, tell);
    if (m_fd < 0)
        return;
    auto *n = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(n, &QSocketNotifier::activated, this, &FolderWatch::read);
}

FolderWatch::~FolderWatch()
{
    if (m_fd >= 0)
        close(m_fd);
}

bool FolderWatch::watch(const QStringList &folders)
{
    QList<int> now;
    for (const QString &f : folders) // one that is watched already gets the same number again
        now << inotify_add_watch(m_fd, QFile::encodeName(f).constData(),
                                 IN_CREATE | IN_DELETE | IN_MOVE | IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR);
    for (int w : std::exchange(m_watched, now))
        if (w >= 0 && !now.contains(w))
            inotify_rm_watch(m_fd, w);
    return !now.contains(-1);
}

void FolderWatch::read()
{
    alignas(inotify_event) char events[4096];
    bool any = false;
    for (ssize_t size; (size = ::read(m_fd, events, sizeof events)) > 0;)
        for (const char *p = events; p < events + size;) {
            const auto *e = reinterpret_cast<const inotify_event *>(p);
            p += sizeof *e + e->len;
            if (e->mask & IN_IGNORED) // only the end of a watch
                continue;
            any = true;
            if (e->mask & IN_MOVED_FROM)
                m_leaving = {e->cookie, e->wd, e->name};
            else if (e->mask & IN_MOVED_TO && e->cookie == m_leaving.cookie && e->wd == m_leaving.watch)
                Q_EMIT renamed(int(m_watched.indexOf(e->wd)), m_leaving.name, e->name);
        }
    if (!any)
        return;
    m_soon.start();
    if (!m_latest.isActive())
        m_latest.start();
}

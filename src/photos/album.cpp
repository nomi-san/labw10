// SPDX-License-Identifier: GPL-2.0-or-later
#include "album.h"

#include <QCollator>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QMimeDatabase>
#include <QPointer>
#include <QSet>
#include <QThreadPool>

#include <algorithm>
#include <dirent.h>
#include <unistd.h>

static QByteArray folderOf(const QByteArray &file) { return file.left(file.lastIndexOf('/') + 1); }

// The endings of all pictures that can be read here. Drawings and documents are none, although Qt can show some.
static const QSet<QByteArray> &endings()
{
    static const QSet<QByteArray> all = [] {
        QSet<QByteArray> found;
        const QMimeDatabase db;
        for (const QByteArray &type : QImageReader::supportedMimeTypes())
            if (!type.startsWith("image/svg") && type.startsWith("image/"))
                for (const QString &s : db.mimeTypeForName(QString::fromLatin1(type)).suffixes())
                    found << s.toLatin1().toLower();
        return found;
    }();
    return all;
}

static QByteArrayList picturesIn(const QByteArray &folder, const QByteArray &also)
{
    struct Name { QByteArray file; QCollatorSortKey key; };
    QCollator c;
    c.setCaseSensitivity(Qt::CaseInsensitive);
    c.setNumericMode(true);
    std::vector<Name> names;
    if (DIR *d = opendir(folder.constData())) {
        while (const dirent *e = readdir(d)) {
            const QByteArray name = e->d_name;
            const qsizetype dot = name.lastIndexOf('.');
            if (name == also || (dot > 0 && !name.startsWith('.') && e->d_type != DT_DIR && endings().contains(name.mid(dot + 1).toLower())))
                names.push_back({name, c.sortKey(QString::fromUtf8(name))});
        }
        closedir(d);
    }
    std::sort(names.begin(), names.end(), [](const Name &a, const Name &b) {
        const int order = a.key.compare(b.key);
        return order ? order < 0 : a.file < b.file;
    });
    QByteArrayList all;
    for (const Name &n : names)
        all << folder + n.file;
    return all;
}

Album::Album(QObject *parent) : QObject(parent)
{
    m_later.setSingleShot(true);
    m_later.setInterval(100);
    connect(&m_later, &QTimer::timeout, this, &Album::look);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_later, qOverload<>(&QTimer::start));
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this](const QString &file) {
        if (QFile::encodeName(file) == m_current && !access(m_current.constData(), F_OK)) {
            m_watch.addPath(file); // It can have been replaced.
            Q_EMIT written();
        }
        m_later.start();
    });
}

void Album::open(const QByteArrayList &files)
{
    m_chosen = files.size() > 1;
    m_files = m_chosen ? files : QByteArrayList();
    m_folder = folderOf(files.value(0));
    if (!m_watch.directories().isEmpty())
        m_watch.removePaths(m_watch.directories());
    QSet<QByteArray> folders;
    for (const QByteArray &f : files)
        folders << folderOf(f);
    for (const QByteArray &f : std::as_const(folders))
        if (m_watch.directories().size() < 20)
            m_watch.addPath(QFile::decodeName(f));
    setCurrent(files.value(0));
    look();
}

void Album::setCurrent(const QByteArray &file)
{
    if (!m_watch.files().isEmpty())
        m_watch.removePaths(m_watch.files());
    m_current = file;
    if (!file.isEmpty() && !access(file.constData(), R_OK))
        m_watch.addPath(QFile::decodeName(file));
}

QByteArray Album::at(int step) const
{
    const qsizetype n = m_files.indexOf(m_current), size = m_files.size();
    if (n < 0)
        return m_files.value(0);
    return size > 1 ? m_files[((n + step) % size + size) % size] : QByteArray();
}

// Reads the folder in the background.
void Album::look()
{
    const int run = ++m_look;
    QThreadPool::globalInstance()->start([me = QPointer(this), run, chosen = m_chosen, files = m_files, folder = m_folder, current = m_current]() mutable {
        if (chosen)
            files.removeIf([](const QByteArray &f) { return access(f.constData(), F_OK) != 0; });
        else
            files = picturesIn(folder, current.mid(current.lastIndexOf('/') + 1));
        QMetaObject::invokeMethod(qApp, [me, run, files] {
            if (me && me->m_look == run)
                me->take(files);
        });
    });
}

void Album::take(const QByteArrayList &files)
{
    const QByteArrayList before = m_files;
    if (!m_current.isEmpty() && !files.contains(m_current) && access(m_current.constData(), F_OK)) {
        // It keeps its place between the others until the window shows one of them.
        qsizetype place = files.size();
        for (qsizetype i = before.indexOf(m_current) + 1; i > 0 && i < before.size(); ++i)
            if (const qsizetype at = files.indexOf(before[i]); at >= 0) {
                place = at;
                break;
            }
        m_files = files;
        m_files.insert(place, m_current);
        Q_EMIT gone();
    }
    m_files = files;
    if (files != before)
        Q_EMIT changed();
}

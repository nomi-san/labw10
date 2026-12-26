// SPDX-License-Identifier: GPL-2.0-or-later
#include "store.h"
#include "common/data.h"

#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSettings>
#include <QTimer>

Store *Store::instance()
{
    static auto *s = new Store;
    return s;
}

QVariant Store::get(const QString &key, const QVariant &fallback) { return Labw10::settings().value(key, fallback); }

QStringList Store::list(const QString &key)
{
    QStringList l = get(key).toStringList();
    l.removeAll(QString()); // what an empty line in the file gives
    return l;
}

void Store::set(const QString &key, const QVariant &wanted)
{
    // QSettings would write an empty list as @Invalid().
    const QVariant value = wanted.typeId() == QMetaType::QStringList && wanted.toStringList().isEmpty() ? QVariant(QString()) : wanted;
    QSettings &s = Labw10::settings();
    if (s.value(key) == value)
        return;
    s.setValue(key, value);
    s.sync();
    Q_EMIT instance()->changed();
}

Store::Store()
{
    // Files are often replaced instead of changed, so the folder is watched as well.
    const QString file = Labw10::settings().fileName();
    auto *w = new QFileSystemWatcher({file, QFileInfo(file).path()}, this);
    auto *later = new QTimer(this);
    later->setSingleShot(true);
    later->setInterval(150);
    connect(w, &QFileSystemWatcher::fileChanged, later, qOverload<>(&QTimer::start));
    connect(w, &QFileSystemWatcher::directoryChanged, later, qOverload<>(&QTimer::start));
    connect(later, &QTimer::timeout, this, [this, w, file] {
        if (!w->files().contains(file) && QFileInfo::exists(file))
            w->addPath(file);
        Labw10::settings().sync();
        Q_EMIT changed();
    });
}

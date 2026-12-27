// SPDX-License-Identifier: GPL-2.0-or-later
// Tells when something in a folder is new, gone or different. QFileSystemWatcher does not notice when a file has been written, and
// does not know which new name belongs to which old one.
#pragma once
#include <QObject>
#include <QTimer>

class FolderWatch : public QObject
{
    Q_OBJECT
public:
    explicit FolderWatch(QObject *parent);
    ~FolderWatch();
    bool watch(const QStringList &folders); // instead of the ones before. False if one of them is not there.

Q_SIGNALS:
    void changed(); // once for many changes in a row
    void renamed(int folder, const QByteArray &from, const QByteArray &to); // comes before it. Folder: which one in the list.

private:
    void read();

    int m_fd;
    QList<int> m_watched;
    struct { uint cookie = 0; int watch = -1; QByteArray name; } m_leaving; // the first half of a new name
    QTimer m_soon, m_latest;
};

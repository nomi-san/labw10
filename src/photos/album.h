// SPDX-License-Identifier: GPL-2.0-or-later
// The pictures that one can go through: those in the same folder in the order of their names, or only the ones that were opened together
#pragma once
#include <QByteArrayList>
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

class Album : public QObject
{
    Q_OBJECT
public:
    explicit Album(QObject *parent);
    void open(const QByteArrayList &files); // whole paths. The first one is the current one.
    void setCurrent(const QByteArray &file);
    QByteArray current() const { return m_current; }
    // 1 is the next one and -1 the one before. After the last one comes the first one. Nothing if there is no other one.
    QByteArray at(int step) const;

Q_SIGNALS:
    void changed(); // There may be other pictures now.
    void written(); // the current one, by another program or by us
    void gone();    // The current one is no longer there. Its neighbours are still known now.

private:
    void look();
    void take(const QByteArrayList &files);
    QByteArrayList m_files;
    QByteArray m_folder, m_current;
    bool m_chosen = false; // They were opened together.
    int m_look = 0;
    QFileSystemWatcher m_watch;
    QTimer m_later;
};

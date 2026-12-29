// SPDX-License-Identifier: GPL-2.0-or-later
// The texts and pictures that were copied lately, for Win+V. They are only in memory. Pinned ones are also files, so that they are still
// there after signing out.
#pragma once
#include "copy.h"

#include <QImage>
#include <QObject>
#include <QThreadPool>

class ClipHistory : public QObject
{
    Q_OBJECT
public:
    static ClipHistory *instance();
    explicit ClipHistory(const QString &folder); // for the pinned ones

    static constexpr int most = 25;
    static constexpr qsizetype room = 50 << 20; // in bytes. What is pinned counts too, but is never dropped to make room.
    static constexpr QSize pictureSize{220, 60}; // Larger ones are shown smaller.

    struct Entry {
        quint64 number = 0; // the time when it was copied, in milliseconds since 1970
        Copy copy;
        bool pinned = false;
        QString text; // its first lines, or
        QImage picture; // as the panel shows it
        qsizetype size = 0;
    };
    const QList<Entry> &entries() const { return m_entries; } // the newest one first
    const Entry *find(quint64 number) const;

    bool isOn() const { return m_on; }
    void setOn(bool on); // Turning it off deletes everything but the files of pinned ones. These are there again when it is turned on.
    void add(const Copy &copy); // It is there a little later. Copied files are left out.
    void setPinned(quint64 number, bool on);
    void remove(quint64 number);
    void clear(); // all that are not pinned

Q_SIGNALS:
    void changed();

private:
    void insert(Entry entry);
    void inBackground(const std::function<QList<Entry>()> &make, const std::function<void(const QList<Entry> &)> &then);

    const QString m_folder;
    QList<Entry> m_entries;
    bool m_on = false;
    int m_run = 0; // counts how often it was turned on or off
    QThreadPool m_worker; // only one thread, so that everything stays in order
};

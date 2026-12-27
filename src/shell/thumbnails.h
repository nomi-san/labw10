// SPDX-License-Identifier: GPL-2.0-or-later
// The small pictures that photos on the desktop show instead of an icon.
#pragma once
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QTimer>

class QProcess;
struct DeskItem;

class Thumbnails : public QObject
{
    Q_OBJECT
public:
    explicit Thumbnails(QObject *parent);

    // At most that many pixels wide and high. If there is none yet it is fetched, and arrived() tells when it is there.
    QImage of(const DeskItem &item, int side);
    QSize fullSize(const QString &key) const { return m_known.value(key).full; } // of the photo itself
    void forgetOthers(const QList<DeskItem> &items);

Q_SIGNALS:
    void arrived(const QString &key);

private:
    struct Known {
        QByteArray file;
        QDateTime changed;           // the photo, when this was made
        QHash<int, QImage> pictures; // by size. Screens can need different ones.
        QList<int> asked;            // sizes, the latest one last
        QSize full;
    };
    struct Job { QString key; QByteArray file; QDateTime changed; int side; };
    struct Found { QImage picture; QSize full; bool failed = false; };
    static Found look(const Job &job);
    void lookFor(const QList<Job> &jobs, bool made);
    void make();

    QHash<QString, Known> m_known;
    QList<Job> m_asked, m_missing, m_making;
    QTimer m_soon, m_stuck;
    QProcess *m_maker;
    qsizetype m_done = 0;
};

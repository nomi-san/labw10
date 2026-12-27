// SPDX-License-Identifier: GPL-2.0-or-later
#include "thumbnails.h"
#include "common/thumbs.h"
#include "deskitems.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QThreadPool>

Thumbnails::Thumbnails(QObject *parent) : QObject(parent), m_maker(new QProcess(this))
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(0); // all icons of one picture together
    connect(&m_soon, &QTimer::timeout, this, [this] { lookFor(std::exchange(m_asked, {}), false); });
    m_stuck.setSingleShot(true);
    m_stuck.setInterval(30000);
    connect(&m_stuck, &QTimer::timeout, m_maker, &QProcess::kill);
    m_maker->setStandardErrorFile(QProcess::nullDevice());
    connect(m_maker, &QProcess::readyReadStandardOutput, this, [this] {
        while (m_maker->canReadLine() && m_done < m_making.size()) {
            m_maker->readLine();
            lookFor({m_making[m_done++]}, true);
            m_stuck.start();
        }
    });
    connect(m_maker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) // not installed
            m_making.clear();
    });
    connect(m_maker, &QProcess::finished, this, [this] {
        m_stuck.stop();
        // If it did not reach the end, the next photo has stopped it. That one is left out, and the others get another try.
        m_missing = m_making.mid(m_done + 1) + m_missing;
        m_making.clear();
        make();
    });
}

QImage Thumbnails::of(const DeskItem &item, int side)
{
    Known &k = m_known[item.key];
    if (k.changed != item.changed || k.file != item.file) {
        k.file = item.file;
        k.changed = item.changed;
        k.asked.clear();
    }
    if (!k.asked.contains(side)) {
        k.asked << side;
        m_asked << Job{item.key, item.file, item.changed, side};
        m_soon.start();
    }
    if (const auto it = k.pictures.constFind(side); it != k.pictures.cend())
        return *it;
    if (k.pictures.isEmpty())
        return {};
    const QImage other = *k.pictures.cbegin(); // until the right one is there
    return other.width() <= side && other.height() <= side ? other : other.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

void Thumbnails::forgetOthers(const QList<DeskItem> &items)
{
    QHash<QString, Known> now;
    for (const DeskItem &i : items)
        if (const auto it = m_known.constFind(i.key); it != m_known.cend())
            now.insert(i.key, *it);
    m_known = now;
}

Thumbnails::Found Thumbnails::look(const Job &job)
{
    const auto read = [&job](const QString &file) { // nothing if the photo has changed since
        const QImage i(file, "PNG");
        return i.text(Thumbs::timeKey).toLongLong() == job.changed.toMSecsSinceEpoch() / 1000 ? i : QImage();
    };
    for (int s = Thumbs::stored(job.side); s <= 512; s *= 2)
        if (const QImage i = read(Thumbs::nameOf(job.file, s)); !i.isNull()) {
            const bool large = i.width() > job.side || i.height() > job.side;
            return {large ? i.scaled(job.side, job.side, Qt::KeepAspectRatio, Qt::SmoothTransformation) : i,
                    {i.text(Thumbs::widthKey).toInt(), i.text(Thumbs::heightKey).toInt()}};
        }
    return {{}, {}, !read(Thumbs::failure(job.file)).isNull()};
}

void Thumbnails::lookFor(const QList<Job> &jobs, bool made)
{
    QThreadPool::globalInstance()->start([self = QPointer(this), jobs, made] {
        QList<Found> found;
        for (const Job &j : jobs)
            found << look(j);
        QMetaObject::invokeMethod(qApp, [self, jobs, found, made] {
            if (!self)
                return;
            for (qsizetype i = 0; i < jobs.size(); ++i) {
                const auto k = self->m_known.find(jobs[i].key);
                if (k == self->m_known.end() || k->changed != jobs[i].changed)
                    continue;
                if (!found[i].picture.isNull()) {
                    while (k->asked.size() > 3) // sizes that the mouse wheel has passed
                        k->asked.removeFirst();
                    k->pictures.removeIf([&k](const auto &p) { return !k->asked.contains(p.key()); });
                    k->pictures.insert(jobs[i].side, found[i].picture);
                    k->full = found[i].full;
                    Q_EMIT self->arrived(jobs[i].key);
                } else if (!made && !found[i].failed) {
                    self->m_missing << jobs[i];
                } else if (!k->pictures.isEmpty()) { // the photo has been replaced by something that is none
                    k->pictures.clear();
                    Q_EMIT self->arrived(jobs[i].key);
                }
            }
            self->make();
        });
    });
}

void Thumbnails::make()
{
    if (m_missing.isEmpty() || m_maker->state() != QProcess::NotRunning)
        return;
    const int side = Thumbs::stored(m_missing.constFirst().side);
    QStringList all{QString::number(side)};
    for (qsizetype i = 0; i < m_missing.size() && m_making.size() < 50;)
        if (Thumbs::stored(m_missing[i].side) == side) {
            m_making << m_missing.takeAt(i);
            all << QString::fromLatin1(m_making.constLast().file.toPercentEncoding("/"));
        } else {
            ++i;
        }
    m_done = 0;
    m_stuck.start();
    const QString beside = QCoreApplication::applicationDirPath() + QStringLiteral("/../libexec/labw10-thumbnailer");
    m_maker->start(QFileInfo::exists(beside) ? beside : QStringLiteral(LABW10_LIBEXEC "/labw10-thumbnailer"), all);
}

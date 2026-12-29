// SPDX-License-Identifier: GPL-2.0-or-later
#include "cliphistory.h"

#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

using Entry = ClipHistory::Entry;

// Three lines fit into the panel. Blank ones and blanks at the beginning would only waste them.
static QString firstLines(const QByteArray &text)
{
    QStringList lines;
    const QString start = QString::fromUtf8(text.left(4000)).remove(QChar(0));
    for (qsizetype from = 0; from < start.size() && lines.size() < 3;) {
        const qsizetype end = start.indexOf(u'\n', from);
        if (const QString line = start.mid(from, end < 0 ? -1 : end - from).simplified(); !line.isEmpty())
            lines << line;
        from = end < 0 ? start.size() : end + 1;
    }
    return lines.join(u'\n');
}

static QImage small(const Copy::Kind &kind, double scale)
{
    QImage p = QImage::fromData(kind.data.get(), kind.type.mid(6).constData()); // Without its name, Qt loads the code for all kinds.
    if (p.isNull())
        return p;
    QSizeF shown = p.size();
    if (shown.width() > ClipHistory::pictureSize.width() || shown.height() > ClipHistory::pictureSize.height())
        shown = shown.scaled(ClipHistory::pictureSize, Qt::KeepAspectRatio).expandedTo({1, 1});
    if (const QSize real = (shown * scale).toSize(); real.width() < p.width() || real.height() < p.height())
        p = p.scaled(real, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    p.setDevicePixelRatio(p.width() / shown.width());
    return p;
}

// Waits until all of it is there.
static Entry entryOf(const Copy &copy, double scale)
{
    Entry e{.copy = copy};
    for (const Copy::Kind &k : copy.kinds)
        e.size += k.data.get().size();
    if (const QByteArray text = copy.get(Copy::text); !text.isEmpty())
        e.text = firstLines(text);
    else if (const Copy::Kind *p = copy.picture())
        e.picture = small(*p, scale);
    if (copy.get(Copy::text).isEmpty() && e.picture.isNull())
        e.copy = {};
    return e;
}

static bool isSame(const Copy &a, const Copy &b)
{
    return a.kinds.size() == b.kinds.size() && std::all_of(a.kinds.begin(), a.kinds.end(), [&b](const Copy::Kind &k) {
        const Copy::Kind *other = b.find(k.type);
        return other && other->data.get() == k.data.get();
    });
}

// --- the files of the pinned ones, such as 1798570800123.txt and 1798570800123.html ---

static QString endingOf(const QByteArray &type) { return type == Copy::text ? QStringLiteral("txt") : type == Copy::html ? QStringLiteral("html") : QString::fromLatin1(type.mid(6)); }
static QByteArray typeOf(const QString &ending) { return ending == u"txt" ? Copy::text : ending == u"html" ? Copy::html : "image/" + ending.toLatin1(); }

static void save(const QString &folder, const Entry &e)
{
    QDir().mkpath(folder);
    QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    for (const Copy::Kind &k : e.copy.kinds) {
        QSaveFile f(folder + u'/' + QString::number(e.number) + u'.' + endingOf(k.type));
        if (!f.open(QFile::WriteOnly) || !f.setPermissions(QFile::ReadOwner | QFile::WriteOwner) || f.write(k.data.get()) < 0 || !f.commit())
            qWarning("cannot save a pinned entry of the clipboard: %s", qPrintable(f.errorString()));
    }
}

static void removeFiles(const QString &folder, quint64 number)
{
    for (const QFileInfo &f : QDir(folder).entryInfoList({QString::number(number) + QStringLiteral(".*")}, QDir::Files))
        QFile::remove(f.filePath());
}

static QList<Entry> load(const QString &folder, double scale)
{
    QList<Entry> all;
    for (const QFileInfo &info : QDir(folder).entryInfoList(QDir::Files, QDir::Name | QDir::Reversed)) {
        QFile f(info.filePath());
        const quint64 number = info.completeBaseName().toULongLong();
        if (!number || !f.open(QFile::ReadOnly))
            continue;
        if (all.isEmpty() || all.constLast().number != number)
            all << Entry{.number = number};
        all.last().copy.kinds << Copy::Kind{typeOf(info.suffix()), Copy::ready(f.readAll())};
    }
    for (Entry &e : all) {
        const quint64 number = e.number;
        e = entryOf(e.copy, scale);
        e.number = number;
        e.pinned = true;
    }
    all.removeIf([](const Entry &e) { return e.copy.kinds.isEmpty(); });
    return all;
}

// ---

ClipHistory *ClipHistory::instance()
{
    static auto *h = new ClipHistory(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/labw10/clipboard"));
    return h;
}

ClipHistory::ClipHistory(const QString &folder) : m_folder(folder) { m_worker.setMaxThreadCount(1); }

const Entry *ClipHistory::find(quint64 number) const
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(), [number](const Entry &e) { return e.number == number; });
    return it == m_entries.end() ? nullptr : &*it;
}

void ClipHistory::inBackground(const std::function<QList<Entry>()> &make, const std::function<void(const QList<Entry> &)> &then)
{
    m_worker.start([this, run = m_run, make, then] {
        QMetaObject::invokeMethod(this, [this, run, then, made = make()] {
            if (run == m_run)
                then(made);
        });
    });
}

void ClipHistory::setOn(bool on)
{
    if (std::exchange(m_on, on) == on)
        return;
    ++m_run;
    m_entries.clear();
    if (on)
        inBackground([folder = m_folder, scale = qGuiApp->devicePixelRatio()] { return load(folder, scale); }, [this](const QList<Entry> &pinned) {
            m_entries = pinned;
            Q_EMIT changed();
        });
    Q_EMIT changed();
}

void ClipHistory::add(const Copy &copy)
{
    if (m_on && !copy.files && !copy.kinds.isEmpty())
        inBackground([copy, scale = qGuiApp->devicePixelRatio()] { return QList{entryOf(copy, scale)}; }, [this](const QList<Entry> &made) { insert(made.constFirst()); });
}

void ClipHistory::insert(Entry entry)
{
    if (entry.copy.kinds.isEmpty() || (!m_entries.isEmpty() && isSame(m_entries.constFirst().copy, entry.copy)))
        return;
    // A snip that was marked or cropped comes on top with its new state.
    if (const uint snip = entry.copy.snip)
        if (const auto old = std::find_if(m_entries.begin(), m_entries.end(), [snip](const Entry &e) { return e.copy.snip == snip; }); old != m_entries.end()) {
            entry.pinned = old->pinned;
            const QSignalBlocker quiet(this);
            remove(old->number);
        }
    entry.number = quint64(QDateTime::currentMSecsSinceEpoch());
    if (!m_entries.isEmpty())
        entry.number = qMax(entry.number, m_entries.constFirst().number + 1);
    m_entries.prepend(entry);
    if (entry.pinned)
        m_worker.start([folder = m_folder, entry] { save(folder, entry); });

    qsizetype size = 0;
    for (const Entry &e : std::as_const(m_entries))
        size += e.size;
    for (qsizetype i = m_entries.size() - 1; i > 0 && (m_entries.size() > most || size > room); --i)
        if (!m_entries[i].pinned)
            size -= m_entries.takeAt(i).size;
    Q_EMIT changed();
}

void ClipHistory::setPinned(quint64 number, bool on)
{
    const Entry *found = find(number);
    if (!found || found->pinned == on)
        return;
    Entry &e = m_entries[found - m_entries.constData()];
    e.pinned = on;
    m_worker.start([folder = m_folder, e] { e.pinned ? save(folder, e) : removeFiles(folder, e.number); });
    Q_EMIT changed();
}

void ClipHistory::remove(quint64 number)
{
    const Entry *e = find(number);
    if (!e)
        return;
    if (e->pinned)
        m_worker.start([folder = m_folder, number] { removeFiles(folder, number); });
    m_entries.removeAt(e - m_entries.constData());
    Q_EMIT changed();
}

void ClipHistory::clear()
{
    if (m_entries.removeIf([](const Entry &e) { return !e.pinned; }))
        Q_EMIT changed();
}

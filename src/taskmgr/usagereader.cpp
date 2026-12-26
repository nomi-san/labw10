// SPDX-License-Identifier: GPL-2.0-or-later
#include "usagereader.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QTimer>

#include <ctime>
#include <memory>
#include <thread>

UsageReader *UsageReader::instance()
{
    static auto *u = new UsageReader;
    return u;
}

// The words that Windows uses for the parts of a graphics card
QString UsageReader::engineName(const QString &raw)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("gfx"), tr("3D")}, {QStringLiteral("render"), tr("3D")}, {QStringLiteral("rcs"), tr("3D")}, {QStringLiteral("gpu"), tr("3D")},
        {QStringLiteral("compute"), tr("Compute")}, {QStringLiteral("ccs"), tr("Compute")}, {QStringLiteral("dma"), tr("Copy")}, {QStringLiteral("copy"), tr("Copy")}, {QStringLiteral("bcs"), tr("Copy")},
        {QStringLiteral("dec"), tr("Video Decode")}, {QStringLiteral("video"), tr("Video Decode")}, {QStringLiteral("vcs"), tr("Video Decode")}, {QStringLiteral("enc"), tr("Video Encode")},
        {QStringLiteral("enc_1"), tr("Video Encode 1")}, {QStringLiteral("jpeg"), tr("JPEG Decode")}, {QStringLiteral("video-enhance"), tr("Video Processing")}, {QStringLiteral("vecs"), tr("Video Processing")}, {QStringLiteral("vpe"), tr("Video Processing")},
    };
    return names.value(raw, raw);
}

// GPU 0, GPU 1 and so on, in the order of the kernel
static int numberOf(const QString &address)
{
    static const QStringList cards = [] {
        QStringList l;
        for (const QString &c : QDir(QStringLiteral("/sys/class/drm")).entryList({QStringLiteral("card?"), QStringLiteral("card??")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
            l << QFileInfo(QFileInfo(QStringLiteral("/sys/class/drm/%1/device").arg(c)).canonicalFilePath()).fileName();
        return l;
    }();
    return qMax(0, int(cards.indexOf(address)));
}

// Without the helper, only for one's own programs. A program that hangs on a dead network drive can hold this up for good, so a
// thread does it, and the window goes on without the numbers.
void UsageReader::readOwn(std::function<void()> then)
{
    if (std::exchange(m_ownBusy, true))
        return then();
    const auto finish = [then = std::move(then), done = std::make_shared<bool>(false)] {
        if (!std::exchange(*done, true))
            then();
    };
    QTimer::singleShot(2000, this, finish);
    std::thread([this, finish] {
        m_own.scan();
        timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        QMetaObject::invokeMethod(this, [this, finish, time = quint64(t.tv_sec) * 1000000 + quint64(t.tv_nsec) / 1000] {
            take(time, m_own.usage(), m_own.graphics());
            m_ownBusy = false;
            finish();
        }, Qt::QueuedConnection);
    }).detach();
}

void UsageReader::read(std::function<void()> then)
{
    if (m_waitForHelper > 0) { // it could not be used, so this is tried again only now and then
        --m_waitForHelper;
        return readOwn(std::move(then));
    }
    const auto name = QStringLiteral("org.labw10.TaskManager1");
    const auto m = QDBusMessage::createMethodCall(name, QStringLiteral("/org/labw10/TaskManager1"), name, QStringLiteral("Read"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 4000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then = std::move(then)] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().size() != 4) {
            qInfo("The numbers of other users' programs are missing: %s", qPrintable(r.errorMessage()));
            m_helper = m_network = false;
            m_time = 0;
            m_waitForHelper = 60;
            return read(then);
        }
        if (!m_helper)
            m_time = 0; // the numbers so far were counted differently
        m_helper = true;
        m_network = r.arguments().at(1).toBool();
        std::vector<Usage> usage;
        const auto u = r.arguments().at(2).value<QDBusArgument>();
        u.beginArray();
        while (!u.atEnd()) {
            uint pid;
            qulonglong v[5];
            u.beginStructure();
            u >> pid >> v[0] >> v[1] >> v[2] >> v[3] >> v[4];
            u.endStructure();
            usage.push_back({int(pid), v[0], v[1], v[2], v[3], v[4]});
        }
        u.endArray();
        std::vector<GraphicsUse> graphics;
        const auto g = r.arguments().at(3).value<QDBusArgument>();
        g.beginArray();
        while (!g.atEnd()) {
            uint pid;
            QString device, what;
            qulonglong v;
            g.beginStructure();
            g >> pid >> device >> what >> v;
            g.endStructure();
            graphics.push_back({int(pid), device.toStdString(), what.toStdString(), v});
        }
        g.endArray();
        take(r.arguments().at(0).toULongLong(), usage, graphics);
        then();
    });
}

void UsageReader::take(quint64 time, const std::vector<Usage> &usage, const std::vector<GraphicsUse> &graphics)
{
    if (time == m_time)
        return; // asked again too soon
    const double seconds = m_time && time > m_time ? double(time - m_time) / 1e6 : 0;
    m_time = time;
    QHash<quint64, Before> before;
    QHash<quint64, Rates> rates;
    QHash<int, quint64> ids;
    const auto grown = [](quint64 now, quint64 then) { return now > then ? double(now - then) : 0; };
    for (const Usage &u : usage) {
        const quint64 id = quint64(u.start) << 22 ^ quint64(u.pid);
        ids.insert(u.pid, id);
        Before b;
        b.disk = u.read + u.written;
        b.network = u.received + u.sent;
        Rates r;
        if (const auto old = m_before.constFind(id); seconds > 0) { // everything that a new program did was since the last time
            r.disk = grown(b.disk, old == m_before.constEnd() ? 0 : old->disk) / seconds;
            r.network = 8 * grown(b.network, old == m_before.constEnd() ? 0 : old->network) / seconds;
        }
        before.insert(id, b);
        rates.insert(id, r);
    }

    m_engines.clear();
    m_memory.clear();
    QHash<std::pair<int, QString>, double> totals; // of cycles, for drivers that count these instead of time
    for (const GraphicsUse &g : graphics) {
        const quint64 id = ids.value(g.pid);
        const QString what = QString::fromStdString(g.what), device = QString::fromStdString(g.device);
        if (!what.startsWith(u"total-cycles-"))
            continue;
        const QString key = device + u' ' + what;
        const auto old = m_before.constFind(id);
        if (old != m_before.constEnd() && old->graphics.contains(key))
            totals.insert({g.pid, device + u' ' + what.mid(6)}, grown(g.value, old->graphics.value(key)));
        before[id].graphics.insert(key, g.value);
    }
    for (const GraphicsUse &g : graphics) {
        const quint64 id = ids.value(g.pid);
        const QString what = QString::fromStdString(g.what), device = QString::fromStdString(g.device), key = device + u' ' + what;
        Rates &r = rates[id];
        if (what.startsWith(u"memory-")) {
            // VRAM belongs to the card. Everything else is ordinary memory.
            if (what == u"memory-cpu")
                continue;
            const bool onCard = what.contains(u"vram") || what.contains(u"local0");
            (onCard ? r.dedicated : r.shared) += g.value;
            (onCard ? m_memory[device].first : m_memory[device].second) += g.value;
            continue;
        }
        if (what.startsWith(u"total-cycles-"))
            continue;
        const auto old = m_before.constFind(id);
        const quint64 then = old == m_before.constEnd() ? g.value : old->graphics.value(key, g.value);
        const double total = totals.value({g.pid, key});
        const double percent = seconds <= 0 ? 0 : qMin(100.0, what.startsWith(u"cycles-") ? (total > 0 ? 100 * grown(g.value, then) / total : 0) : 100 * grown(g.value, then) / (seconds * 1e9));
        before[id].graphics.insert(key, g.value);
        const QString engine = what.section(u'-', 1);
        double &sum = m_engines[device][engine];
        sum = qMin(100.0, sum + percent);
        if (percent > r.graphics) {
            r.graphics = percent;
            r.engine = tr("GPU %1 - %2").arg(numberOf(device)).arg(engineName(engine));
        }
    }
    m_graphics |= !m_engines.isEmpty();
    m_before = std::move(before);
    m_rates = std::move(rates);
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "machine.h"
#include "usagereader.h"
#include "wifi.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

#include <arpa/inet.h>
#include <ctime>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

static QByteArray textOf(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}
static quint64 numberOf(const QString &file) { return textOf(file).toULongLong(); }

double History::highest() const
{
    double m = 0;
    for (double v : m_values)
        m = qMax(m, v);
    return m;
}

double Card::use() const
{
    double m = 0;
    for (const History &h : engines)
        m = qMax(m, h.last());
    return m;
}

Machine *Machine::instance()
{
    static auto *m = new Machine;
    return m;
}

// The answer of a program that reads something for us, as KEY=value
static void properties(QObject *parent, const QString &device, std::function<void(QHash<QString, QString>)> then)
{
    auto *p = new QProcess(parent);
    QObject::connect(p, &QProcess::finished, p, [p, then] {
        QHash<QString, QString> all;
        for (const QByteArray &line : p->readAllStandardOutput().split('\n'))
            if (const qsizetype eq = line.indexOf('='); eq > 0)
                all.insert(QString::fromUtf8(line.left(eq)), QString::fromUtf8(line.mid(eq + 1)));
        p->deleteLater();
        then(all);
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [p] { p->deleteLater(); });
    p->start(QStringLiteral("udevadm"), {QStringLiteral("info"), QStringLiteral("-q"), QStringLiteral("property"), QStringLiteral("-p"), device});
}

Machine::Machine()
{
    // What does not change while the computer runs
    QSet<QString> sockets, cores, caches;
    static const QRegularExpression number(QStringLiteral("^cpu\\d+$"));
    const QString all = QStringLiteral("/sys/devices/system/cpu/");
    for (const QString &c : QDir(all).entryList({QStringLiteral("cpu*")}, QDir::Dirs)) {
        if (!number.match(c).hasMatch())
            continue;
        const QString dir = all + c, package = QString::fromLatin1(textOf(dir + QStringLiteral("/topology/physical_package_id")));
        sockets << package;
        cores << package + u' ' + QString::fromLatin1(textOf(dir + QStringLiteral("/topology/core_id")));
        for (const QString &i : QDir(dir + QStringLiteral("/cache")).entryList({QStringLiteral("index*")}, QDir::Dirs)) {
            const QString cache = dir + QStringLiteral("/cache/") + i;
            const int level = textOf(cache + QStringLiteral("/level")).toInt();
            const QString key = QStringLiteral("%1 %2 %3").arg(level).arg(QString::fromLatin1(textOf(cache + QStringLiteral("/type"))), QString::fromLatin1(textOf(cache + QStringLiteral("/shared_cpu_list"))));
            if (level < 1 || level > 3 || caches.contains(key))
                continue;
            caches << key;
            const QByteArray size = textOf(cache + QStringLiteral("/size")); // such as 512K
            m_processor.cache[level] += size.chopped(1).toULongLong() * (size.endsWith('M') ? 1048576 : 1024);
        }
    }
    m_processor.sockets = int(sockets.size());
    m_processor.cores = int(cores.size());
    const QString info = QString::fromUtf8(textOf(QStringLiteral("/proc/cpuinfo")));
    const auto value = [&info](const QString &name) { return QRegularExpression(u'^' + name + QStringLiteral("\\s*: (.*)$"), QRegularExpression::MultilineOption).match(info).captured(1); };
    m_processor.name = value(QStringLiteral("model name")).simplified();
    const QStringList flags = value(QStringLiteral("flags")).split(u' ');
    m_processor.virtualization = flags.contains(QStringLiteral("svm")) || flags.contains(QStringLiteral("vmx"));
    m_processor.virtualMachine = flags.contains(QStringLiteral("hypervisor"));
    // AMD and Intel put it in different places, and older ones only into the name
    const double nominal = double(numberOf(all + QStringLiteral("cpu0/acpi_cppc/nominal_freq"))) / 1000, base = double(numberOf(all + QStringLiteral("cpu0/cpufreq/base_frequency"))) / 1e6;
    m_processor.baseSpeed = base > 0 ? base : nominal > 0 ? nominal : QRegularExpression(QStringLiteral("@ ([\\d.]+)GHz")).match(m_processor.name).captured(1).toDouble();
    askFirmware();
}

void Machine::askFirmware()
{
    properties(this, QStringLiteral("/sys/devices/virtual/dmi/id"), [this](const QHash<QString, QString> &p) {
        m_memory.slots_ = p.value(QStringLiteral("MEMORY_ARRAY_NUM_DEVICES")).toInt();
        for (int i = 0; i < 64; ++i) {
            const QString k = QStringLiteral("MEMORY_DEVICE_%1_").arg(i);
            const quint64 size = p.value(k + QStringLiteral("SIZE")).toULongLong();
            if (!size)
                continue;
            m_memory.installed += size;
            ++m_memory.slotsUsed;
            const QString speed = p.value(k + QStringLiteral("CONFIGURED_SPEED_MTS"), p.value(k + QStringLiteral("SPEED_MTS")));
            if (m_memory.speed.isEmpty() && !speed.isEmpty())
                m_memory.speed = tr("%1 MT/s").arg(speed);
            if (m_memory.form.isEmpty())
                m_memory.form = p.value(k + QStringLiteral("FORM_FACTOR"));
        }
        if (m_memory.installed < m_memory.total) { // some virtual machines give nonsense
            m_memory.installed = 0;
            m_memory.slotsUsed = 0;
        }
    });
}

void Machine::askDisks()
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] {
        const QJsonArray all = QJsonDocument::fromJson(p->readAllStandardOutput()).object().value(QStringLiteral("blockdevices")).toArray();
        p->deleteLater();
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject();
            for (Disk &d : m_disks) {
                if (d.name != o.value(QStringLiteral("name")).toString())
                    continue;
                d.model = o.value(QStringLiteral("model")).toString().trimmed();
                d.size = quint64(o.value(QStringLiteral("size")).toDouble());
                const QString way = o.value(QStringLiteral("tran")).toString();
                d.type = way == u"usb" ? tr("USB") : d.name.startsWith(u"mmcblk") ? tr("SD") : o.value(QStringLiteral("rota")).toBool() ? tr("HDD") : tr("SSD");
                d.formatted = 0;
                d.system = d.swap = false;
                std::function<void(const QJsonObject &)> look = [&](const QJsonObject &part) { // also what lies inside, such as an encrypted part
                    const QJsonArray inside = part.value(QStringLiteral("children")).toArray();
                    const QString format = part.value(QStringLiteral("fstype")).toString();
                    if (inside.isEmpty() && !format.isEmpty() && format != u"swap")
                        d.formatted += quint64(part.value(QStringLiteral("size")).toDouble());
                    for (const QJsonValue &m : part.value(QStringLiteral("mountpoints")).toArray()) {
                        d.system |= m.toString() == u"/";
                        d.swap |= m.toString() == u"[SWAP]";
                    }
                    for (const QJsonValue &c : inside)
                        look(c.toObject());
                };
                look(o);
            }
        }
    });
    connect(p, &QProcess::errorOccurred, p, [p] { p->deleteLater(); });
    p->start(QStringLiteral("lsblk"), {QStringLiteral("-bJ"), QStringLiteral("-o"), QStringLiteral("NAME,SIZE,FSTYPE,MOUNTPOINTS,MODEL,ROTA,TRAN")});
}

void Machine::askAdapter(const QString &connection)
{
    m_adapters.insert(connection, QString());
    properties(this, QStringLiteral("/sys/class/net/") + connection, [this, connection](const QHash<QString, QString> &p) {
        QString maker = p.value(QStringLiteral("ID_VENDOR_FROM_DATABASE"), p.value(QStringLiteral("ID_VENDOR"))), model = p.value(QStringLiteral("ID_MODEL_FROM_DATABASE"), p.value(QStringLiteral("ID_MODEL")));
        maker.remove(QRegularExpression(QStringLiteral(",? (Corporation|Inc\\.|Co\\., Ltd\\.|Ltd\\.)$")));
        m_adapters.insert(connection, model.startsWith(maker) ? model : (maker + u' ' + model).trimmed());
    });
}

void Machine::refresh()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const quint64 now = quint64(t.tv_sec) * 1000000 + quint64(t.tv_nsec) / 1000;
    const double seconds = m_time ? double(now - m_time) / 1e6 : 0;
    if (m_time && seconds < 0.05)
        return;
    m_time = now;
    ++m_rounds;
    readProcessor();
    readMemory();
    readDisks(seconds);
    readConnections(seconds);
    readCards();
}

void Machine::readProcessor()
{
    Processor &p = m_processor;
    QList<Counts> ticks;
    for (const QByteArray &line : textOf(QStringLiteral("/proc/stat")).split('\n')) {
        if (!line.startsWith("cpu"))
            break;
        const auto v = line.simplified().split(' ');
        Counts c;
        for (int i = 1; i <= 8 && i < v.size(); ++i)
            c.a[0] += v[i].toULongLong();
        c.a[1] = v.value(4).toULongLong() + v.value(5).toULongLong();                                // idle
        c.a[2] = v.value(3).toULongLong() + v.value(6).toULongLong() + v.value(7).toULongLong();     // kernel
        ticks << c;
    }
    p.each.resize(ticks.size() - 1);
    p.eachKernel.resize(ticks.size() - 1);
    if (m_ticks.size() == ticks.size()) {
        for (qsizetype i = 0; i < ticks.size(); ++i) {
            const double all = double(ticks[i].a[0] - m_ticks[i].a[0]);
            const double use = all > 0 ? qBound(0.0, 100 - 100 * double(ticks[i].a[1] - m_ticks[i].a[1]) / all, 100.0) : 0, kernel = all > 0 ? qBound(0.0, 100 * double(ticks[i].a[2] - m_ticks[i].a[2]) / all, 100.0) : 0;
            (i ? p.each[i - 1] : p.use).add(use);
            (i ? p.eachKernel[i - 1] : p.kernel).add(kernel);
        }
    }
    m_ticks = ticks;

    double speed = 0;
    int counted = 0;
    for (qsizetype i = 0; i < p.each.size(); ++i)
        if (const quint64 khz = numberOf(QStringLiteral("/sys/devices/system/cpu/cpu%1/cpufreq/scaling_cur_freq").arg(i))) {
            speed += double(khz) / 1e6;
            ++counted;
        }
    if (!counted) { // in a virtual machine
        for (const QByteArray &line : textOf(QStringLiteral("/proc/cpuinfo")).split('\n'))
            if (line.startsWith("cpu MHz")) {
                speed += line.mid(line.indexOf(':') + 1).trimmed().toDouble() / 1000;
                ++counted;
            }
    }
    p.speed = counted ? speed / counted : 0;
    p.files = textOf(QStringLiteral("/proc/sys/fs/file-nr")).simplified().split(' ').first().toULongLong();
    p.upTime = quint64(textOf(QStringLiteral("/proc/uptime")).split(' ').first().toDouble());
}

void Machine::readMemory()
{
    const QByteArray text = '\n' + textOf(QStringLiteral("/proc/meminfo"));
    const auto value = [&text](const char *name) {
        const qsizetype at = text.indexOf('\n' + QByteArray(name) + ':');
        return at < 0 ? 0 : text.mid(at + qsizetype(strlen(name)) + 2, 40).simplified().split(' ').first().toULongLong() * 1024;
    };
    Memory &m = m_memory;
    m.total = value("MemTotal");
    m.available = value("MemAvailable");
    m.free = value("MemFree");
    m.changed = value("Dirty") + value("Writeback");
    m.cached = value("Cached") + value("Buffers") + value("SReclaimable") - value("Shmem");
    m.committed = value("Committed_AS");
    m.commitLimit = value("CommitLimit");
    m.compressed = value("Zswap");
    for (const QString &z : QDir(QStringLiteral("/sys/block")).entryList({QStringLiteral("zram*")}, QDir::Dirs))
        m.compressed += textOf(QStringLiteral("/sys/block/%1/mm_stat").arg(z)).simplified().split(' ').value(2).toULongLong();
    m.use.add(double(m.used()));
}

void Machine::readDisks(double seconds)
{
    static const QRegularExpression real(QStringLiteral("^(sd[a-z]+|vd[a-z]+|xvd[a-z]+|hd[a-z]+|nvme\\d+n\\d+|mmcblk\\d+)$"));
    QStringList names;
    for (const QString &name : QDir(QStringLiteral("/sys/block")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (real.match(name).hasMatch() && numberOf(QStringLiteral("/sys/block/%1/size").arg(name)))
            names << name;
    m_disks.removeIf([&names](const Disk &d) { return !names.contains(d.name); });
    for (int i = 0; i < names.size(); ++i) {
        auto it = std::find_if(m_disks.begin(), m_disks.end(), [&](const Disk &d) { return d.name == names[i]; });
        if (it == m_disks.end())
            it = m_disks.insert(i, Disk{});
        it->name = names[i];
        it->number = i;
    }
    // Partitions are mounted and formatted now and then
    if (const QString joined = names.join(u' '); std::exchange(m_diskNames, joined) != joined || m_rounds % 30 == 0)
        askDisks();
    for (Disk &d : m_disks) {
        const auto v = textOf(QStringLiteral("/sys/block/%1/stat").arg(d.name)).simplified().split(' ');
        if (v.size() < 11)
            continue;
        // accesses, sectors and ms for reading and writing, and the ms in which the disk had something to do
        const Counts now{{v[2].toULongLong() * 512, v[6].toULongLong() * 512, v[9].toULongLong(), v[0].toULongLong() + v[4].toULongLong(), v[3].toULongLong() + v[7].toULongLong()}}, old = m_before.value(u'd' + d.name, now);
        if (seconds > 0) {
            d.read.add(double(now.a[0] - old.a[0]) / seconds);
            d.written.add(double(now.a[1] - old.a[1]) / seconds);
            d.active.add(qMin(100.0, double(now.a[2] - old.a[2]) / seconds / 10));
            d.response = now.a[3] > old.a[3] ? double(now.a[4] - old.a[4]) / double(now.a[3] - old.a[3]) : 0;
        }
        m_before.insert(u'd' + d.name, now);
    }
}

void Machine::readConnections(double seconds)
{
    // The connection with the default route, the one with the smallest metric first
    QString primary;
    uint best = ~0u;
    for (const QByteArray &line : textOf(QStringLiteral("/proc/net/route")).split('\n').mid(1)) {
        const auto f = line.simplified().split(' ');
        if (f.size() > 7 && f[1] == "00000000" && f[7] == "00000000" && f[6].toUInt() < best) {
            best = f[6].toUInt();
            primary = QString::fromLatin1(f[0]);
        }
    }
    m_primary = primary;

    QStringList names;
    for (const QString &name : QDir(QStringLiteral("/sys/class/net")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString dir = QStringLiteral("/sys/class/net/%1/").arg(name);
        const QByteArray state = textOf(dir + QStringLiteral("operstate"));
        // Real adapters that are connected, and tunnels such as a VPN. Not the ones that containers and virtual machines make.
        if (name != u"lo" && state != "down" && state != "dormant" && state != "lowerlayerdown" && (QFile::exists(dir + QStringLiteral("device")) || textOf(dir + QStringLiteral("type")).toInt() != 1))
            names << name;
    }
    m_connections.removeIf([&names](const Connection &c) { return !names.contains(c.name); });
    for (int i = 0; i < names.size(); ++i) {
        if (std::none_of(m_connections.begin(), m_connections.end(), [&](const Connection &c) { return c.name == names[i]; })) {
            Connection c;
            c.name = names[i];
            const QString dir = QStringLiteral("/sys/class/net/%1/").arg(c.name);
            c.kind = !QFile::exists(dir + QStringLiteral("device")) ? Connection::Tunnel : QFile::exists(dir + QStringLiteral("wireless")) || QFile::exists(dir + QStringLiteral("phy80211")) ? Connection::WiFi : Connection::Ethernet;
            m_connections.insert(i, c);
        }
    }

    QHash<QString, QStringList> addresses[2];
    ifaddrs *list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (const ifaddrs *a = list; a; a = a->ifa_next) {
            char text[INET6_ADDRSTRLEN];
            if (!a->ifa_addr)
                continue;
            if (a->ifa_addr->sa_family == AF_INET && inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in *>(a->ifa_addr)->sin_addr, text, sizeof text))
                addresses[0][QString::fromLatin1(a->ifa_name)] << QString::fromLatin1(text);
            else if (a->ifa_addr->sa_family == AF_INET6 && inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6 *>(a->ifa_addr)->sin6_addr, text, sizeof text))
                addresses[1][QString::fromLatin1(a->ifa_name)] << QString::fromLatin1(text);
        }
        freeifaddrs(list);
    }
    for (Connection &c : m_connections) {
        const QString dir = QStringLiteral("/sys/class/net/%1/").arg(c.name);
        const Counts now{{numberOf(dir + QStringLiteral("statistics/rx_bytes")), numberOf(dir + QStringLiteral("statistics/tx_bytes"))}}, old = m_before.value(u'n' + c.name, now);
        if (seconds > 0) {
            c.received.add(8 * double(now.a[0] - old.a[0]) / seconds);
            c.sent.add(8 * double(now.a[1] - old.a[1]) / seconds);
        }
        m_before.insert(u'n' + c.name, now);
        c.addresses4 = addresses[0].value(c.name);
        c.addresses6 = addresses[1].value(c.name);
        // the address for the internet comes before the one for the local network
        std::stable_sort(c.addresses6.begin(), c.addresses6.end(), [](const QString &a, const QString &b) { return !a.startsWith(u"fe80") && b.startsWith(u"fe80"); });
        if (c.kind == Connection::WiFi) {
            const WiFi w = readWiFi(int(if_nametoindex(c.name.toUtf8().constData())));
            c.network = w.network;
            c.standard = w.standard;
            c.signal = w.signal;
            c.speed = w.speed;
        } else {
            c.speed = qMax(0, textOf(dir + QStringLiteral("speed")).toInt()) * 1e6;
        }
        if (c.kind != Connection::Tunnel && !m_adapters.contains(c.name))
            askAdapter(c.name);
        c.adapter = m_adapters.value(c.name);
    }
}

// The name that AMD sells a card under, or the one in the list of PCI devices
static QString nameOfCard(const QString &dir, const QHash<QString, QString> &known)
{
    const QByteArray device = textOf(dir + QStringLiteral("device")).mid(2).toUpper(), revision = textOf(dir + QStringLiteral("revision")).mid(2).toUpper();
    if (textOf(dir + QStringLiteral("vendor")) == "0x1002") {
        for (const QByteArray &line : textOf(QStringLiteral("/usr/share/libdrm/amdgpu.ids")).split('\n')) {
            const auto f = line.split(',');
            if (f.size() == 3 && f[0].trimmed() == device && f[1].trimmed() == revision)
                return QString::fromUtf8(f[2].trimmed());
        }
    }
    QString model = known.value(QStringLiteral("ID_MODEL_FROM_DATABASE"));
    if (const auto inside = QRegularExpression(QStringLiteral("\\[(.+)\\]")).match(model); inside.hasMatch())
        model = inside.captured(1).section(QStringLiteral(" / "), 0, 0);
    const QString maker = known.value(QStringLiteral("ID_VENDOR_FROM_DATABASE"));
    const QString brand = maker.contains(u"AMD") ? QStringLiteral("AMD") : maker.section(u' ', 0, 0);
    return model.startsWith(brand) ? model : (brand + u' ' + model).trimmed();
}

void Machine::readCards()
{
    const auto &engines = UsageReader::instance()->engines();
    const QString root = QStringLiteral("/sys/class/drm/");
    static const QStringList cards = QDir(root).entryList({QStringLiteral("card?"), QStringLiteral("card??")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (int i = 0; i < cards.size(); ++i) {
        const QString dir = root + cards[i] + QStringLiteral("/device/"), address = QFileInfo(QFileInfo(root + cards[i] + QStringLiteral("/device")).canonicalFilePath()).fileName();
        auto it = std::find_if(m_cards.begin(), m_cards.end(), [&](const Card &c) { return c.address == address; });
        if (it == m_cards.end()) {
            if (!engines.contains(address)) // nothing uses it, or the driver keeps quiet about it
                continue;
            Card c;
            c.address = address;
            c.number = i;
            c.driver = QFileInfo(QFileInfo(dir + QStringLiteral("driver")).canonicalFilePath()).fileName();
            if (c.driver == u"amdgpu") // it names an engine only once a program has used it
                for (const char *e : {"gfx", "compute", "dma", "dec", "enc"})
                    c.engines.insert(QLatin1StringView(e), {});
            it = m_cards.insert(std::find_if(m_cards.begin(), m_cards.end(), [&](const Card &o) { return o.number > i; }), c);
            properties(this, QFileInfo(root + cards[i] + QStringLiteral("/device")).canonicalFilePath(), [this, dir, address](const QHash<QString, QString> &p) {
                for (Card &c : m_cards)
                    if (c.address == address)
                        c.name = nameOfCard(dir, p);
            });
        }
        const auto now = engines.value(address);
        for (auto e = now.begin(); e != now.end(); ++e)
            if (!it->engines.contains(e.key()))
                it->engines.insert(e.key(), {});
        for (auto e = it->engines.begin(); e != it->engines.end(); ++e)
            e->add(now.value(e.key()));
        it->dedicatedTotal = numberOf(dir + QStringLiteral("mem_info_vram_total"));
        it->sharedTotal = numberOf(dir + QStringLiteral("mem_info_gtt_total"));
        quint64 dedicated = numberOf(dir + QStringLiteral("mem_info_vram_used")), shared = numberOf(dir + QStringLiteral("mem_info_gtt_used"));
        if (!it->sharedTotal) { // other makers do not add it up
            const auto sum = UsageReader::instance()->cardMemory(address);
            dedicated = sum.first;
            shared = sum.second;
            it->sharedTotal = m_memory.total / 2;
        }
        it->dedicated.add(double(dedicated));
        it->shared.add(double(shared));
        for (const QString &h : QDir(dir + QStringLiteral("hwmon")).entryList({QStringLiteral("hwmon*")}, QDir::Dirs))
            it->temperature = textOf(dir + QStringLiteral("hwmon/%1/temp1_input").arg(h)).toInt() / 1000;
    }
}

double Machine::diskActive() const
{
    double most = 0;
    for (const Disk &d : m_disks)
        most = qMax(most, d.active.last());
    return most;
}

double Machine::networkUse() const
{
    for (const Connection &c : m_connections)
        if (c.name == m_primary && c.speed > 0)
            return qMin(100.0, 100 * qMax(c.received.last(), c.sent.last()) / c.speed);
    return 0;
}

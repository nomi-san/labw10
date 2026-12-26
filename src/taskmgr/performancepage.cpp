// SPDX-License-Identifier: GPL-2.0-or-later
#include "performancepage.h"
#include "machine.h"
#include "processes.h"
#include "state.h"
#include "ui.h"
#include "usagereader.h"

#include <QActionGroup>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSysInfo>
#include <QToolTip>
#include <cmath>

static constexpr int listWidth = 211, titleHeight = 43, sideRoom = 19, rightRoom = 24, titleBase = 41, bottomRoom = 19;

// ---- numbers as Windows writes them ----

static QString shortNumber(double v) { return v == 0 ? QStringLiteral("0") : QString::number(v, 'f', v < 99.95 ? 1 : 0); }

static int unitOf(double v, double base, int least)
{
    int u = 0;
    while (v >= base * 0.9995 && u < 4) {
        v /= base;
        ++u;
    }
    return qMax(u, least);
}
static QString bytes(double v, int unit = -1)
{
    static const char *const units[] = {"B", "KB", "MB", "GB", "TB"};
    const int u = unit >= 0 ? unit : unitOf(v, 1024, 1);
    return shortNumber(v / std::pow(1024, u)) + u' ' + QLatin1StringView(units[u]);
}
static QString bits(double v, int unit = -1)
{
    static const char *const units[] = {"bps", "Kbps", "Mbps", "Gbps", "Tbps"};
    const int u = unit >= 0 ? unit : unitOf(v, 1000, 1);
    return shortNumber(v / std::pow(1000, u)) + u' ' + QLatin1StringView(units[u]);
}
// 19.7/55.8 GB
static QString bytesOf(double part, double whole)
{
    const int u = unitOf(whole, 1024, 1);
    return shortNumber(part / std::pow(1024, u)) + u'/' + bytes(whole, u);
}
static QString percent(double v) { return QStringLiteral("%1%").arg(qRound(v)); }

struct Scale {
    double most, mark;
    const char *text, *markText;
};
// The steps of Windows, each with a marked line inside the graph
static const Scale networkScales[] = {
    {100e3, 0, "100 Kbps", ""}, {500e3, 450e3, "500 Kbps", "450 Kbps"}, {1e6, 800e3, "1 Mbps", "800 Kbps"}, {11e6, 7.7e6, "11 Mbps", "7.7 Mbps"}, {54e6, 32e6, "54 Mbps", "32 Mbps"},
    {100e6, 50e6, "100 Mbps", "50 Mbps"}, {500e6, 200e6, "500 Mbps", "200 Mbps"}, {1e9, 300e6, "1 Gbps", "300 Mbps"}, {10e9, 2e9, "10 Gbps", "2 Gbps"}, {100e9, 10e9, "100 Gbps", "10 Gbps"},
};
static constexpr double K = 1024, M = K * 1024, G = M * 1024;
static const Scale diskScales[] = {
    {100 * K, 0, "100 KB/s", ""}, {500 * K, 450 * K, "500 KB/s", "450 KB/s"}, {M, 800 * K, "1 MB/s", "800 KB/s"}, {10 * M, 7 * M, "10 MB/s", "7 MB/s"}, {100 * M, 60 * M, "100 MB/s", "60 MB/s"},
    {250 * M, 125 * M, "250 MB/s", "125 MB/s"}, {500 * M, 200 * M, "500 MB/s", "200 MB/s"}, {G, 300 * M, "1 GB/s", "300 MB/s"}, {10 * G, 2 * G, "10 GB/s", "2 GB/s"}, {100 * G, 10 * G, "100 GB/s", "10 GB/s"},
};
template<size_t N> static const Scale &scaleFor(const Scale (&all)[N], double highest)
{
    for (const Scale &s : all)
        if (highest <= s.most)
            return s;
    return all[N - 1];
}

// How long the graphs reach back
static QString span()
{
    switch (Processes::instance()->speed()) {
    case Processes::High: return ResourceView::tr("30 seconds");
    case Processes::Low: return ResourceView::tr("4 minutes");
    case Processes::Paused: return ResourceView::tr("Paused");
    default: return ResourceView::tr("60 seconds");
    }
}

static const Disk *diskOf(const QString &key)
{
    for (const Disk &d : Machine::instance()->disks())
        if (key == QStringLiteral("disk ") + d.name)
            return &d;
    return nullptr;
}
static const Connection *connectionOf(const QString &key)
{
    for (const Connection &c : Machine::instance()->connections())
        if (key == QStringLiteral("net ") + c.name)
            return &c;
    return nullptr;
}

static QString titleOf(const Connection &c) { return c.kind == Connection::WiFi ? ResourceView::tr("Wi-Fi") : c.kind == Connection::Tunnel ? ResourceView::tr("VPN") : ResourceView::tr("Ethernet"); }

static Graph::Line lineOf(const History &h, const QColor &color, const QColor &fill, bool dashed = false) { return {h.values(), color, fill, dashed}; }

// ---- the list ----

ResourceList::ResourceList(QWidget *parent) : QAbstractScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
}

int ResourceList::heightOf(const Entry &e) const { return m_graphs ? 71 : 36 + 15 * int(e.lines.size()); }

int ResourceList::fullHeight() const
{
    int h = 14;
    for (const Entry &e : m_entries)
        h += heightOf(e);
    return h;
}

void ResourceList::setEntries(const QList<Entry> &entries)
{
    m_entries = entries;
    resizeEvent(nullptr);
    viewport()->update();
}

void ResourceList::setGraphs(bool on)
{
    m_graphs = on;
    resizeEvent(nullptr);
    viewport()->update();
}

void ResourceList::setAlone(bool on)
{
    m_alone = on;
    viewport()->update();
}

void ResourceList::resizeEvent(QResizeEvent *)
{
    verticalScrollBar()->setRange(0, qMax(0, fullHeight() - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(51);
}

void ResourceList::choose(const QString &key)
{
    m_key = key;
    int y = 7;
    for (const Entry &e : m_entries) {
        if (e.key == key) {
            QScrollBar *b = verticalScrollBar();
            if (y < b->value())
                b->setValue(y - 7);
            else if (y + heightOf(e) > b->value() + viewport()->height())
                b->setValue(y + heightOf(e) - viewport()->height());
        }
        y += heightOf(e);
    }
    viewport()->update();
}

int ResourceList::at(int y) const
{
    int top = 7 - verticalScrollBar()->value();
    for (int i = 0; i < m_entries.size(); ++i) {
        const int h = heightOf(m_entries[i]);
        if (y >= top && y < top + h)
            return i;
        top += h;
    }
    return -1;
}

void ResourceList::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), Qt::white);
    if (!m_alone)
        p.fillRect(0, 0, 1, viewport()->height(), Ui::edge);
    int y = 7 - verticalScrollBar()->value();
    for (int i = 0; i < m_entries.size(); ++i) {
        const Entry &e = m_entries[i];
        const QRect r(4, y, viewport()->width() - 7, heightOf(e));
        y += r.height();
        if (r.bottom() < 0 || r.top() > viewport()->height())
            continue;
        if (e.key == m_key)
            p.fillRect(r, hasFocus() ? Ui::chosen : QColor(0xd9d9d9));
        else if (i == m_touched)
            p.fillRect(r, Ui::touched);
        int x = r.x() + 36;
        if (m_graphs) {
            e.graph.paint(p, QRect(r.x() + 10, r.y() + 13, 60, 45), *e.colors);
            x = r.x() + 80;
        } else {
            p.setRenderHint(QPainter::Antialiasing);
            const QRectF circle(r.x() + 11.5, r.y() + 10.5, 13, 13);
            const auto light = [&e](double part) { const QColor c = e.colors->edge; return QColor::fromRgbF(float(1 - part * (1 - c.redF())), float(1 - part * (1 - c.greenF())), float(1 - part * (1 - c.blueF()))); };
            QLinearGradient g(circle.topLeft(), circle.bottomLeft());
            g.setColorAt(0, light(0));
            g.setColorAt(1, light(0.19));
            p.setPen(QPen(e.colors->edge, 1.15));
            p.setBrush(g);
            p.drawEllipse(circle);
            p.setRenderHint(QPainter::Antialiasing, false);
        }
        const int room = r.right() - x - 4;
        p.setPen(Qt::black);
        p.setFont(Ui::font(16));
        Ui::text(p, QRectF(x, r.y() + 5, room, 21), Qt::AlignLeft, e.title);
        p.setFont(Ui::font(12));
        int line = r.y() + 26;
        for (const auto &parts : e.lines) {
            double at = x + 1;
            for (const Part &part : parts) {
                p.setPen(part.grey ? Ui::label : QColor(Qt::black));
                Ui::text(p, QRectF(at, line, x + room - at, 15), Qt::AlignLeft, part.text);
                at += QFontMetricsF(p.font()).horizontalAdvance(part.text);
            }
            line += 15;
        }
    }
}

bool ResourceList::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::MouseMove || e->type() == QEvent::Leave) {
        const int now = e->type() == QEvent::Leave ? -1 : at(static_cast<QMouseEvent *>(e)->position().toPoint().y());
        if (std::exchange(m_touched, now) != now)
            viewport()->update();
    }
    return QAbstractScrollArea::viewportEvent(e);
}

void ResourceList::mousePressEvent(QMouseEvent *e)
{
    if (const int i = at(e->position().toPoint().y()); i >= 0)
        Q_EMIT chosen(m_entries[i].key);
    e->ignore(); // the window can be moved with it, if there is only the list
}

void ResourceList::contextMenuEvent(QContextMenuEvent *e) { Q_EMIT menuWanted(e->globalPos()); }

void ResourceList::keyPressEvent(QKeyEvent *e)
{
    int now = 0;
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].key == m_key)
            now = i;
    const int last = int(m_entries.size()) - 1;
    const int next = e->key() == Qt::Key_Down ? now + 1 : e->key() == Qt::Key_Up ? now - 1 : e->key() == Qt::Key_Home ? 0 : e->key() == Qt::Key_End ? last : -1;
    if (next >= 0 && next <= last)
        Q_EMIT chosen(m_entries[next].key);
    else if (e->key() != Qt::Key_Down && e->key() != Qt::Key_Up)
        QAbstractScrollArea::keyPressEvent(e);
}

// ---- graphs and numbers ----

ResourceView::ResourceView(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
}

void ResourceView::show(const QString &key)
{
    m_key = key;
    setMinimumSize(least());
    update();
}

void ResourceView::setGraphOnly(bool on)
{
    m_graphOnly = on;
    setMinimumSize(on ? QSize(160, 120) : least());
    update();
}

int ResourceView::numbersHeight() const { return numbersHeight(sheet()); }

QSize ResourceView::least() const { return {sideRoom + 402 + rightRoom, m_key.startsWith(u"gpu") ? 560 : m_key == u"cpu" ? 330 : 380}; }

const Card *ResourceView::card() const
{
    for (const Card &c : Machine::instance()->cards())
        if (m_key == QStringLiteral("gpu ") + c.address)
            return &c;
    return nullptr;
}

// The version of Mesa, which is most of the driver on Linux. It is part of the name of a file.
static QString mesaVersion()
{
    static const QString version = [] {
        static const QRegularExpression name(QStringLiteral("^libgallium-([\\d.]+)"));
        for (const QString &dir : {QStringLiteral("/usr/lib"), QStringLiteral("/usr/lib64"), QStringLiteral("/usr/lib/x86_64-linux-gnu"), QStringLiteral("/usr/lib/aarch64-linux-gnu")})
            for (const QString &f : QDir(dir).entryList({QStringLiteral("libgallium-*.so")}, QDir::Files))
                if (const auto m = name.match(f); m.hasMatch())
                    return QStringLiteral("Mesa ") + m.captured(1);
        return QString();
    }();
    return version;
}

ResourceView::Sheet ResourceView::sheet() const
{
    Sheet s;
    const Machine &m = *Machine::instance();
    if (m_key == u"cpu") {
        const Processor &c = m.processor();
        s.title = tr("CPU");
        s.name = c.name;
        int threads = Processes::instance()->kernelThreads();
        for (const Process &p : Processes::instance()->all())
            threads += p.threads;
        const quint64 t = c.upTime;
        QList<Figure> first{{tr("Utilization"), percent(c.use.last()), {}}};
        if (c.speed > 0)
            first << Figure{tr("Speed"), tr("%1 GHz").arg(c.speed, 0, 'f', 2), {}};
        s.figures = {first,
                     {{tr("Processes"), QString::number(Processes::instance()->all().size() + Processes::instance()->kernelThreads()), {}}, {tr("Threads"), QString::number(threads), {}}, {tr("Handles"), QString::number(c.files), {}}},
                     {{tr("Up time"), QStringLiteral("%1:%2:%3:%4").arg(t / 86400).arg(t / 3600 % 24, 2, 10, QLatin1Char('0')).arg(t / 60 % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0')), {}}}};
        if (c.baseSpeed > 0)
            s.facts << std::pair(tr("Base speed:"), tr("%1 GHz").arg(c.baseSpeed, 0, 'f', 2));
        s.facts << std::pair(tr("Sockets:"), QString::number(c.sockets)) << std::pair(tr("Cores:"), QString::number(c.cores)) << std::pair(tr("Logical processors:"), QString::number(c.each.size()));
        if (c.virtualMachine)
            s.facts << std::pair(tr("Virtual machine:"), tr("Yes"));
        else
            s.facts << std::pair(tr("Virtualization:"), c.virtualization ? tr("Enabled") : tr("Disabled"));
        for (int level = 1; level <= 3; ++level)
            if (c.cache[level])
                s.facts << std::pair(tr("L%1 cache:").arg(level), bytes(double(c.cache[level])));
    } else if (m_key == u"memory") {
        const Memory &c = m.memory();
        s.title = tr("Memory");
        s.name = bytes(double(c.installed ? c.installed : c.total));
        const bool squeezed = c.compressed > 1048576;
        s.figures = {{{squeezed ? tr("In use (Compressed)") : tr("In use"), bytes(double(c.used())) + (squeezed ? QStringLiteral(" (%1)").arg(bytes(double(c.compressed))) : QString()), {}}, {tr("Available"), bytes(double(c.available)), {}}},
                     {{tr("Committed"), bytesOf(double(c.committed), double(c.commitLimit)), {}}, {tr("Cached"), bytes(double(c.cached)), {}}}};
        if (!c.speed.isEmpty())
            s.facts << std::pair(tr("Speed:"), c.speed);
        if (c.slotsUsed)
            s.facts << std::pair(tr("Slots used:"), c.slots_ ? tr("%1 of %2").arg(c.slotsUsed).arg(c.slots_) : QString::number(c.slotsUsed));
        if (!c.form.isEmpty())
            s.facts << std::pair(tr("Form factor:"), c.form);
        if (c.installed > c.total)
            s.facts << std::pair(tr("Hardware reserved:"), bytes(double(c.installed - c.total)));
    } else if (const Disk *d = diskOf(m_key)) {
        s.title = tr("Disk %1 (%2)").arg(d->number).arg(d->name);
        s.name = d->model;
        s.figures = {{{tr("Active time"), percent(d->active.last()), {}}, {tr("Average response time"), tr("%1 ms").arg(shortNumber(d->response)), {}}},
                     {{tr("Read speed"), bytes(d->read.last()) + QStringLiteral("/s"), Ui::diskGraph.edge}, {tr("Write speed"), bytes(d->written.last()) + QStringLiteral("/s"), Ui::diskGraph.second, true}}};
        const auto yes = [](bool b) { return b ? tr("Yes") : tr("No"); };
        s.facts = {{tr("Capacity:"), bytes(double(d->size))}, {tr("Formatted:"), bytes(double(d->formatted))}, {tr("System disk:"), yes(d->system)}, {tr("Page file:"), yes(d->swap)}, {tr("Type:"), d->type}};
    } else if (const Connection *n = connectionOf(m_key)) {
        s.title = titleOf(*n);
        s.name = n->adapter.isEmpty() ? n->name : n->adapter;
        s.figures = {{{tr("Send"), bits(n->sent.last()), Ui::networkGraph.second, true}}, {{tr("Receive"), bits(n->received.last()), Ui::networkGraph.edge}}};
        s.facts << std::pair(tr("Adapter name:"), n->name);
        if (!n->network.isEmpty())
            s.facts << std::pair(tr("SSID:"), n->network);
        s.facts << std::pair(tr("Connection type:"), n->kind == Connection::WiFi && !n->standard.isEmpty() ? n->standard : titleOf(*n));
        if (!n->addresses4.isEmpty())
            s.facts << std::pair(tr("IPv4 address:"), n->addresses4.first());
        if (!n->addresses6.isEmpty())
            s.facts << std::pair(tr("IPv6 address:"), n->addresses6.first());
        if (n->signal >= 0)
            s.facts << std::pair(tr("Signal strength:"), QStringLiteral("%1%").arg(n->signal));
    } else if (const Card *g = card()) {
        s.title = tr("GPU");
        s.name = g->name;
        const double dedicated = g->dedicated.last(), shared = g->shared.last();
        s.figures = {{{tr("Utilization"), percent(g->use()), {}}}, {{tr("GPU Memory"), bytesOf(dedicated + shared, double(g->dedicatedTotal + g->sharedTotal)), {}}}, {{QString(), QString(), {}}}};
        QList<Figure> right;
        if (g->dedicatedTotal)
            right << Figure{tr("Dedicated GPU memory"), bytesOf(dedicated, double(g->dedicatedTotal)), {}};
        right << Figure{tr("Shared GPU memory"), bytesOf(shared, double(g->sharedTotal)), {}};
        if (g->temperature)
            right << Figure{tr("GPU Temperature"), tr("%1 °C").arg(g->temperature), {}};
        for (qsizetype i = 0; i < right.size(); ++i)
            s.figures[i] << right[i];
        s.facts = {{tr("Driver:"), g->driver}};
        if (!mesaVersion().isEmpty())
            s.facts << std::pair(tr("Driver version:"), mesaVersion());
        s.facts << std::pair(tr("Kernel version:"), QSysInfo::kernelVersion().section(u'-', 0, 0));
        static const QRegularExpression pci(QStringLiteral("^[0-9a-f]+:([0-9a-f]+):([0-9a-f]+)\\.([0-9a-f]+)$"));
        if (const auto a = pci.match(g->address); a.hasMatch())
            s.facts << std::pair(tr("Physical location:"), tr("PCI bus %1, device %2, function %3").arg(a.captured(1).toInt(nullptr, 16)).arg(a.captured(2).toInt(nullptr, 16)).arg(a.captured(3).toInt(nullptr, 16)));
    }
    return s;
}

QString ResourceView::asText() const
{
    const Sheet s = sheet();
    QString t = s.title + QStringLiteral("\n\n\t") + s.name + QStringLiteral("\n\n");
    for (const auto &[label, value] : s.facts)
        t += u'\t' + label + u'\t' + value + u'\n';
    t += u'\n';
    for (const auto &row : s.figures)
        for (const Figure &f : row)
            if (!f.label.isEmpty())
                t += u'\t' + f.label + u'\t' + f.value + u'\n';
    return t;
}

void ResourceView::drawTitles(QPainter &p, int x, int right, int y, const QString &left, const QString &more) const
{
    p.setPen(Ui::label);
    p.setFont(Ui::font(11));
    Ui::text(p, QRectF(x, y, right - x, 13), Qt::AlignLeft, left);
    Ui::text(p, QRectF(x, y, right - x, 13), Qt::AlignRight, more);
}
void ResourceView::drawTime(QPainter &p, int x, int right, int y) const { drawTitles(p, x, right, y, span(), QStringLiteral("0")); }

void ResourceView::drawProcessor(QPainter &p, const QRect &a) const
{
    const Processor &c = Machine::instance()->processor();
    const bool kernel = state().value(QStringLiteral("performance/kernel")).toBool(), each = state().value(QStringLiteral("performance/each")).toBool() && c.each.size() > 1;
    const GraphColors &k = Ui::processorGraph;
    Graph g;
    g.round = Machine::instance()->rounds();
    const auto lines = [&](const History &use, const History &inKernel) {
        QList<Graph::Line> l{lineOf(use, k.line, k.fill)};
        if (kernel)
            l << lineOf(inKernel, k.second, QColor(0x33, 0x86, 0xb5, 33));
        return l;
    };
    if (!each) {
        drawTitles(p, a.x(), a.right() + 1, a.y(), tr("% Utilization"), QStringLiteral("100%"));
        g.lines = lines(c.use, c.kernel);
        g.paint(p, QRect(a.x(), a.y() + 16, a.width(), a.height() - 16 - 15), k);
        drawTime(p, a.x(), a.right() + 1, a.bottom() - 12);
        return;
    }
    drawTitles(p, a.x() + 2, a.right() - 1, a.y(), tr("% Utilization over %1").arg(span()), QStringLiteral("100%"));
    const int n = int(c.each.size());
    int columns = int(std::ceil(std::sqrt(n)));
    for (int i = columns; i <= n; ++i)
        if (n % i == 0 && i * i <= 4 * n) {
            columns = i;
            break;
        }
    const int rows = (n + columns - 1) / columns;
    const QRect grid(a.x(), a.y() + 14, a.width(), a.height() - 14 - 13);
    for (int i = 0; i < n; ++i) {
        const int x = i % columns, y = i / columns;
        const QRect cell(QPoint(grid.x() + grid.width() * x / columns, grid.y() + grid.height() * y / rows), QPoint(grid.x() + grid.width() * (x + 1) / columns - 1, grid.y() + grid.height() * (y + 1) / rows - 1));
        g.lines = lines(c.each[i], c.eachKernel[i]);
        g.paint(p, cell.adjusted(2, 2, -2, -2), k);
    }
}

void ResourceView::drawMemory(QPainter &p, const QRect &a)
{
    const Memory &m = Machine::instance()->memory();
    const GraphColors &k = Ui::memoryGraph;
    const int right = a.right() + 1, bar = a.bottom() + 1 - 14 - 52;
    drawTitles(p, a.x(), right, a.y(), tr("Memory usage"), bytes(double(m.total)));
    Graph g;
    g.round = Machine::instance()->rounds();
    g.most = double(m.total);
    g.lines = {lineOf(m.use, k.line, k.fill)};
    g.paint(p, QRect(a.x(), a.y() + 16, a.width(), bar - 18 - 6 - 15 - a.y() - 16), k);
    drawTime(p, a.x(), right, bar - 18 - 6 - 13);

    drawTitles(p, a.x(), right, bar - 18, tr("Memory composition"), QString());
    p.fillRect(QRect(a.x(), bar, a.width(), 52), k.edge);
    const QRect in(a.x() + 1, bar + 1, a.width() - 2, 50);
    p.fillRect(in, Qt::white);
    const auto mb = [](quint64 v) { return QString::number(v / 1048576); };
    const quint64 used = m.used(), changed = qMin(m.changed, m.available), standby = m.available > m.free + changed ? m.available - m.free - changed : 0;
    m_tips.clear();
    int x = in.x();
    const auto part = [&](quint64 size, const QColor &color, const QString &tip, bool last = false) {
        const int w = last ? in.right() + 1 - x : int(double(size) / double(m.total) * in.width());
        const QRect r(x, in.y(), w, in.height());
        p.fillRect(r, color);
        if (x > in.x())
            p.fillRect(QRect(x, in.y(), 1, in.height()), QColor(0xceb0d7));
        m_tips << std::pair(r, tip);
        x += w;
    };
    part(used, QColor(0xf4f2f4), tr("In use (%1 MB)\nMemory used by processes, drivers, or the operating system").arg(mb(used)) + (m.compressed > 1048576 ? tr("\n\nIn use compressed (%1 MB)").arg(mb(m.compressed)) : QString()));
    part(changed, QColor(0xeee6f1), tr("Modified (%1 MB)\nMemory whose contents must be written to disk before it can be used for another purpose").arg(mb(changed)));
    part(standby, Qt::white, tr("Standby (%1 MB)\nMemory that contains cached data and code that is not actively in use").arg(mb(standby)));
    part(m.free, Qt::white, tr("Free (%1 MB)\nMemory that is not currently in use, and that will be repurposed first when processes, drivers, or the operating system need more memory").arg(mb(m.free)), true);
}

void ResourceView::drawDisk(QPainter &p, const QRect &a) const
{
    const Disk *d = diskOf(m_key);
    if (!d)
        return;
    const GraphColors &k = Ui::diskGraph;
    const int right = a.right() + 1, second = a.bottom() + 1 - 15 - 67;
    Graph g;
    g.round = Machine::instance()->rounds();
    g.lines = {lineOf(d->active, k.line, k.fill)};
    drawTitles(p, a.x(), right, a.y(), tr("Active time"), QStringLiteral("100%"));
    g.paint(p, QRect(a.x(), a.y() + 16, a.width(), second - 16 - 6 - 15 - a.y() - 16), k);
    drawTime(p, a.x(), right, second - 16 - 6 - 13);

    const Scale &s = scaleFor(diskScales, qMax(d->read.highest(), d->written.highest()));
    drawTitles(p, a.x(), right, second - 16, tr("Disk transfer rate"), QLatin1StringView(s.text));
    g.lines = {lineOf(d->written, k.second, k.fill, true), lineOf(d->read, k.line, k.fill)};
    g.most = s.most;
    g.mark = s.mark;
    g.markText = QLatin1StringView(s.markText);
    g.paint(p, QRect(a.x(), second, a.width(), 67), k);
    drawTime(p, a.x(), right, a.bottom() - 12);
}

void ResourceView::drawConnection(QPainter &p, const QRect &a) const
{
    const Connection *n = connectionOf(m_key);
    if (!n)
        return;
    const GraphColors &k = Ui::networkGraph;
    const Scale &s = scaleFor(networkScales, qMax(n->received.highest(), n->sent.highest()));
    drawTitles(p, a.x(), a.right() + 1, a.y(), tr("Throughput"), QLatin1StringView(s.text));
    Graph g;
    g.round = Machine::instance()->rounds();
    g.lines = {lineOf(n->sent, k.second, k.fill, true), lineOf(n->received, k.line, k.fill)};
    g.most = s.most;
    g.mark = s.mark;
    g.markText = QLatin1StringView(s.markText);
    g.paint(p, QRect(a.x(), a.y() + 16, a.width(), a.height() - 16 - 15), k);
    drawTime(p, a.x(), a.right() + 1, a.bottom() - 12);
}

QStringList ResourceView::enginesOf(const Card &c) const
{
    QStringList l = state().value(QStringLiteral("performance/engines-") + c.address).toStringList();
    for (const char *wanted : {"gfx", "render", "rcs", "dma", "copy", "bcs", "enc", "vecs", "video-enhance", "dec", "video", "vcs", "compute", "ccs"})
        if (l.size() < 4 && c.engines.contains(QLatin1StringView(wanted)) && !l.contains(QLatin1StringView(wanted)))
            l << QLatin1StringView(wanted);
    l.removeIf([&c](const QString &e) { return !c.engines.contains(e); });
    return state().value(QStringLiteral("performance/singleEngine")).toBool() ? l.mid(0, 1) : l.mid(0, 4);
}

void ResourceView::drawCard(QPainter &p, const QRect &a)
{
    const Card *c = card();
    if (!c)
        return;
    const GraphColors &k = Ui::processorGraph;
    Graph g;
    g.round = Machine::instance()->rounds();
    int bottom = a.bottom() + 1 - 5;
    const auto memory = [&](const QString &title, const History &h, quint64 total) {
        const QRect r(a.x() + 2, bottom - 2 - 67, a.width() - 4, 67);
        g.lines = {lineOf(h, k.line, k.fill)};
        g.most = double(qMax(total, quint64(1)));
        g.paint(p, r, k);
        drawTitles(p, r.x(), r.right() + 1, r.y() - 16, title, bytes(double(total)));
        bottom = r.y() - 16 - 2;
    };
    memory(tr("Shared GPU memory usage"), c->shared, c->sharedTotal);
    if (c->dedicatedTotal)
        memory(tr("Dedicated GPU memory usage"), c->dedicated, c->dedicatedTotal);
    bottom -= 5;

    const QStringList shown = enginesOf(*c);
    const int n = int(shown.size()), columns = n > 1 ? 2 : 1, rows = qMax(1, (n + 1) / 2);
    m_selectors.clear();
    for (int i = 0; i < n; ++i) {
        const int x = i % columns, y = i / columns;
        const QRect cell(QPoint(a.x() + a.width() * x / columns, a.y() + (bottom - a.y()) * y / rows), QPoint(a.x() + a.width() * (x + 1) / columns - 1, a.y() + (bottom - a.y()) * (y + 1) / rows - 1));
        const QString title = UsageReader::engineName(shown[i]);
        p.setFont(Ui::font(12));
        const QRect name(cell.x() + 2, cell.y() + 2, 15 + Ui::widthOf(p.font(), title) + 4, 17);
        m_selectors << name;
        if (i == m_touched)
            p.fillRect(name, Ui::touched);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(0x606060), 1));
        const QPointF arrow(name.x() + 6.5, name.y() + 9.5);
        p.drawPolyline(QPolygonF({arrow + QPointF(-3, -1.5), arrow + QPointF(0, 1.5), arrow + QPointF(3, -1.5)}));
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(Qt::black);
        Ui::text(p, QRectF(name.x() + 15, name.y(), name.width(), 17), Qt::AlignLeft, title);
        p.setPen(Ui::label);
        p.setFont(Ui::font(11));
        Ui::text(p, QRectF(cell.x(), name.y(), cell.width() - 2, 17), Qt::AlignRight, percent(c->engines[shown[i]].last()));
        g.lines = {lineOf(c->engines[shown[i]], k.line, k.fill)};
        g.most = 100;
        g.paint(p, QRect(QPoint(cell.x() + 4, cell.y() + 24), QPoint(cell.right() - 4, cell.bottom() - 4)), k);
    }
}

void ResourceView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    const Sheet s = sheet();
    m_tips.clear();
    m_selectors.clear();

    p.setPen(Qt::black);
    p.setFont(Ui::font(28)); // 29 in the theme of Windows, and 21 instead of 20 below, but that is how wide the letters are there
    const int left = sideRoom - m_graphOnly, wide = Ui::widthOf(p.font(), s.title);
    p.drawText(QPointF(left - 2, titleBase), s.title);
    p.setFont(Ui::font(16));
    Ui::text(p, QRectF(left + wide + 13, titleBase - Ui::ascent(16), width() - rightRoom - left - wide - 13, 21), Qt::AlignRight, s.name);

    const int top = height() - bottomRoom - (m_graphOnly ? 0 : numbersHeight(s));
    const QRect area(QPoint(left, 10 + titleHeight), QPoint(width() - rightRoom - 1, top - 11));
    if (m_key == u"cpu")
        drawProcessor(p, area);
    else if (m_key == u"memory")
        drawMemory(p, area);
    else if (m_key.startsWith(u"disk"))
        drawDisk(p, area);
    else if (m_key.startsWith(u"net"))
        drawConnection(p, area);
    else
        drawCard(p, area);
    if (m_graphOnly)
        return;

    const bool inColumns = m_key.startsWith(u"gpu");
    const QFont small = Ui::font(12), large = Ui::font(20);
    const auto widthOf = [&](const Figure &f) { return qMax(Ui::widthOf(small, f.label), Ui::widthOf(large, f.value)); };
    int first = 0; // the width of the first column, where the rows line up
    if (inColumns)
        for (const auto &row : s.figures)
            first = qMax(first, widthOf(row.first()));
    int y = top, end = 0;
    for (const auto &row : s.figures) {
        int x = sideRoom;
        for (const Figure &f : row) {
            if (f.mark.isValid()) {
                for (int i = 3; i < 43; i += f.dashed ? 6 : 40)
                    p.fillRect(QRect(x, y + i, 2, f.dashed ? 3 : 40), f.mark);
                x += 8;
            }
            const int w = inColumns && x == sideRoom ? first : widthOf(f);
            p.setPen(Ui::label);
            p.setFont(small);
            Ui::text(p, QRectF(x, y, w + 4, 15), Qt::AlignLeft, f.label);
            p.setPen(Qt::black);
            p.setFont(large);
            Ui::text(p, QRectF(x, y + 16, w + 4, 28), Qt::AlignLeft, f.value);
            end = qMax(end, x + w);
            x += w + 20;
        }
        y += 51;
    }
    p.setFont(small);
    int labels = 0;
    for (const auto &[label, value] : s.facts)
        labels = qMax(labels, Ui::widthOf(small, label));
    y = top;
    for (const auto &[label, value] : s.facts) {
        p.setPen(Ui::label);
        Ui::text(p, QRectF(end + 12, y, labels + 4, 15), Qt::AlignLeft, label);
        p.setPen(Qt::black);
        const int x = end + 12 + labels + 14;
        if (label == tr("Signal strength:"))
            p.drawPixmap(x, y, Labw10::symbol(QStringLiteral("wifi-%1").arg(Labw10::wifiBars(value.chopped(1).toInt())), 16, Qt::black, devicePixelRatioF()));
        else
            Ui::text(p, QRectF(x, y, width() - x - 4, 15), Qt::AlignLeft, value);
        y += 18;
    }
}

bool ResourceView::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        const auto *h = static_cast<QHelpEvent *>(e);
        QString text;
        for (const auto &[r, tip] : std::as_const(m_tips))
            if (r.contains(h->pos()))
                text = tip;
        QToolTip::showText(h->globalPos(), text, this);
        return true;
    }
    return QWidget::event(e);
}

void ResourceView::mouseMoveEvent(QMouseEvent *e)
{
    int now = -1;
    for (int i = 0; i < m_selectors.size(); ++i)
        if (m_selectors[i].contains(e->position().toPoint()))
            now = i;
    if (std::exchange(m_touched, now) != now)
        update();
    e->ignore(); // the page moves the window with it, if there is only the graph
}

void ResourceView::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        for (int i = 0; i < m_selectors.size(); ++i)
            if (m_selectors[i].contains(e->position().toPoint()))
                return engineMenu(i, mapToGlobal(m_selectors[i].bottomLeft() + QPoint(0, 1)));
    e->ignore();
}

void ResourceView::engineMenu(int place, const QPoint &at)
{
    const Card *c = card();
    if (!c)
        return;
    const QStringList now = enginesOf(*c);
    QMenu m(this);
    for (auto e = c->engines.begin(); e != c->engines.end(); ++e) {
        QAction *a = m.addAction(UsageReader::engineName(e.key()));
        a->setData(e.key());
        a->setCheckable(true);
        a->setChecked(e.key() == now.value(place));
    }
    const QAction *a = m.exec(at);
    if (!a)
        return;
    QStringList l = now;
    if (const qsizetype other = l.indexOf(a->data().toString()); other >= 0) // the two change places
        l[other] = l[place];
    l[place] = a->data().toString();
    state().setValue(QStringLiteral("performance/engines-") + m_key.mid(4), l);
    update();
}

void ResourceView::contextMenuEvent(QContextMenuEvent *e) { Q_EMIT menuWanted(e->globalPos()); }

void ResourceView::makeMenu(QMenu *menu)
{
    const auto choice = [this](QMenu *m, const QString &text, const QString &key, bool value) {
        QAction *a = m->addAction(text, this, [this, key, value] {
            state().setValue(key, value);
            update();
        });
        a->setCheckable(true);
        a->setChecked(state().value(key).toBool() == value);
        return a;
    };
    if (m_key == u"cpu") {
        auto *kind = menu->addMenu(tr("C&hange graph to"));
        choice(kind, tr("&Overall utilization"), QStringLiteral("performance/each"), false);
        choice(kind, tr("&Logical processors"), QStringLiteral("performance/each"), true);
        const auto key = QStringLiteral("performance/kernel");
        QAction *a = menu->addAction(tr("Show &kernel times"), this, [this, key](bool on) {
            state().setValue(key, on);
            update();
        });
        a->setCheckable(true);
        a->setChecked(state().value(key).toBool());
        menu->addSeparator();
    } else if (m_key.startsWith(u"gpu")) {
        auto *kind = menu->addMenu(tr("C&hange graph to"));
        choice(kind, tr("&Single engine"), QStringLiteral("performance/singleEngine"), true);
        choice(kind, tr("Multiple &engines"), QStringLiteral("performance/singleEngine"), false);
        menu->addSeparator();
    }
}

// ---- the page ----

PerformancePage::PerformancePage(QWidget *parent) : Page(parent), m_list(new ResourceList(this)), m_scroll(new QScrollArea(this)), m_view(new ResourceView)
{
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setWidget(m_view);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    setFocusProxy(m_list);
    m_list->setGraphs(state().value(QStringLiteral("performance/listGraphs")).toBool());
    connect(m_list, &ResourceList::chosen, this, &PerformancePage::choose);
    connect(m_list, &ResourceList::menuWanted, this, [this](const QPoint &at) { menu(at, true); });
    connect(m_view, &ResourceView::menuWanted, this, [this](const QPoint &at) { menu(at, false); });
    connect(m_view, &ResourceView::doubleClicked, this, [this] { Q_EMIT compactWanted(m_compact ? Full : GraphOnly); });
    connect(m_list, &ResourceList::doubleClicked, this, [this] { Q_EMIT compactWanted(m_compact ? Full : ListOnly); });
    connect(Processes::instance(), &Processes::changed, this, [this] { if (isVisible()) fill(); });
    auto *copy = new QShortcut(QKeySequence::Copy, this);
    copy->setContext(Qt::WidgetWithChildrenShortcut);
    connect(copy, &QShortcut::activated, this, &PerformancePage::copy);
    choose(state().value(QStringLiteral("performance/shown"), QStringLiteral("cpu")).toString());
}

void PerformancePage::copy() { QGuiApplication::clipboard()->setText(m_view->asText()); }

void PerformancePage::fill()
{
    const Machine &m = *Machine::instance();
    using Entry = ResourceList::Entry;
    QList<Entry> l;
    const auto graph = [&m](QList<Graph::Line> lines, double most) {
        Graph g;
        g.lines = std::move(lines);
        g.most = most;
        g.round = m.rounds();
        return g;
    };
    const auto &cpu = Ui::processorGraph, &memory = Ui::memoryGraph, &disk = Ui::diskGraph, &net = Ui::networkGraph;
    l << Entry{QStringLiteral("cpu"), tr("CPU"), {{{percent(m.processor().use.last()) + (m.processor().speed > 0 ? tr("  %1 GHz").arg(m.processor().speed, 0, 'f', 2) : QString())}}}, &cpu, graph({lineOf(m.processor().use, cpu.line, cpu.fill)}, 100)};
    l << Entry{QStringLiteral("memory"), tr("Memory"), {{{bytesOf(double(m.memory().used()), double(m.memory().total)) + QStringLiteral(" (%1)").arg(percent(100 * double(m.memory().used()) / double(qMax(quint64(1), m.memory().total))))}}}, &memory,
               graph({lineOf(m.memory().use, memory.line, memory.fill)}, double(m.memory().total))};
    for (const Disk &d : m.disks())
        l << Entry{QStringLiteral("disk ") + d.name, tr("Disk %1 (%2)").arg(d.number).arg(d.name), {{{d.type}}, {{percent(d.active.last())}}}, &disk, graph({lineOf(d.active, disk.line, disk.fill)}, 100)};
    for (const Connection &c : m.connections()) {
        const int unit = unitOf(qMax(c.sent.last(), c.received.last()), 1000, 1);
        const QString sent = shortNumber(c.sent.last() / std::pow(1000, unit));
        l << Entry{QStringLiteral("net ") + c.name, titleOf(c), {{{c.network.isEmpty() ? c.name : c.network}}, {{tr("S: "), true}, {sent + u' '}, {tr("R: "), true}, {bits(c.received.last(), unit)}}}, &net,
                   graph({lineOf(c.sent, net.second, net.fill, true), lineOf(c.received, net.line, net.fill)}, scaleFor(networkScales, qMax(c.received.highest(), c.sent.highest())).most)};
    }
    for (const Card &c : m.cards()) {
        History most; // of all engines, for the small graph
        const qsizetype n = c.engines.isEmpty() ? 0 : c.engines.first().values().size();
        for (qsizetype i = 0; i < n; ++i) {
            double v = 0;
            for (const History &h : c.engines)
                v = qMax(v, h.values().value(h.values().size() - n + i));
            most.add(v);
        }
        l << Entry{QStringLiteral("gpu ") + c.address, tr("GPU %1").arg(c.number), {{{c.name}}, {{percent(c.use()) + (c.temperature ? tr("  (%1 °C)").arg(c.temperature) : QString())}}}, &cpu, graph({lineOf(most, cpu.line, cpu.fill)}, 100)};
    }
    m_list->setEntries(l);
    if (std::none_of(l.begin(), l.end(), [this](const Entry &e) { return e.key == m_key; }) && m.rounds() > 3)
        choose(QStringLiteral("cpu")); // a disk that was removed, for example
    m_view->setMinimumSize(m_compact == GraphOnly ? QSize(160, 120) : m_view->least());
    m_view->update();
}

void PerformancePage::choose(const QString &key)
{
    if (std::exchange(m_key, key) != key)
        state().setValue(QStringLiteral("performance/shown"), key);
    m_list->choose(key);
    m_view->show(key);
}

void PerformancePage::menu(const QPoint &at, bool ofList)
{
    QMenu m(this);
    if (ofList) {
        QAction *a = m.addAction(tr("Summary vie&w"), this, [this] { Q_EMIT compactWanted(m_compact ? Full : ListOnly); });
        a->setCheckable(true);
        a->setChecked(m_compact);
        const bool graphs = state().value(QStringLiteral("performance/listGraphs")).toBool();
        m.addAction(graphs ? tr("&Hide graphs") : tr("&Show graphs"), this, [this, graphs] {
            state().setValue(QStringLiteral("performance/listGraphs"), !graphs);
            m_list->setGraphs(!graphs);
        });
    } else {
        m_view->makeMenu(&m);
        QAction *a = m.addAction(tr("Graph summary vie&w"), this, [this] { Q_EMIT compactWanted(m_compact ? Full : GraphOnly); });
        a->setCheckable(true);
        a->setChecked(m_compact);
        auto *view = m.addMenu(tr("&View"));
        const Machine &all = *Machine::instance();
        QList<std::pair<QString, QString>> kinds{{QStringLiteral("cpu"), tr("C&PU")}, {QStringLiteral("memory"), tr("&Memory")}};
        if (!all.disks().isEmpty())
            kinds << std::pair(QStringLiteral("disk ") + all.disks().first().name, tr("&Disk"));
        if (!all.connections().isEmpty())
            kinds << std::pair(QStringLiteral("net ") + all.connections().first().name, tr("&Network"));
        if (!all.cards().isEmpty())
            kinds << std::pair(QStringLiteral("gpu ") + all.cards().first().address, tr("&GPU"));
        for (const auto &[key, text] : std::as_const(kinds)) {
            QAction *v = view->addAction(text, this, [this, key = key] { choose(key); });
            v->setCheckable(true);
            v->setChecked(key.section(u' ', 0, 0) == m_key.section(u' ', 0, 0));
        }
    }
    m.addSeparator();
    m.addAction(tr("&Copy") + QStringLiteral("\tCtrl+C"), this, &PerformancePage::copy);
    m.exec(at);
}

void PerformancePage::setCompact(Compact c)
{
    m_compact = c;
    m_list->setAlone(c);
    m_view->setGraphOnly(c == GraphOnly);
    layOut();
    fill();
}

QSize PerformancePage::sizeOf(Compact c, const QSize &page) const
{
    return c == ListOnly ? QSize(listWidth, m_list->fullHeight()) : (page - QSize(listWidth + 8, m_view->numbersHeight())).expandedTo(m_view->least() - QSize(0, m_view->numbersHeight()));
}

void PerformancePage::layOut()
{
    m_list->setVisible(m_compact != GraphOnly);
    m_scroll->setVisible(m_compact != ListOnly);
    if (m_compact == Full) {
        m_list->setGeometry(0, 0, listWidth, height());
        m_scroll->setGeometry(listWidth + 8, 0, width() - listWidth - 8, height());
    } else {
        m_list->setGeometry(rect());
        m_scroll->setGeometry(rect());
    }
    update();
}

void PerformancePage::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    if (m_compact)
        return;
    // The line between list and graphs fades out at both ends.
    const int end = height() - 4;
    QLinearGradient g(0, 17, 0, end);
    for (const auto &[at, color] : {std::pair(0.0, QColor(Qt::white)), std::pair(0.02, QColor(0xd9d9d9)), std::pair(0.98, QColor(0xd9d9d9)), std::pair(1.0, QColor(Qt::white))})
        g.setColorAt(at, color);
    p.fillRect(QRect(listWidth, 17, 1, end - 17), g);
}

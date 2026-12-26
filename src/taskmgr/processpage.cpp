// SPDX-License-Identifier: GPL-2.0-or-later
#include "processpage.h"
#include "common/toplevels.h"
#include "ending.h"
#include "filemanager.h"
#include "machine.h"
#include "state.h"
#include "ui.h"
#include "units.h"
#include "usagereader.h"

#include <QActionGroup>
#include <QCollator>
#include <QDesktopServices>
#include <QFile>
#include <QLocale>
#include <QMenu>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>
#include <cmath>
#include <cstring>

struct ColumnInfo {
    const char *id, *title, *hint;
    int width;
    bool number;
};
static const ColumnInfo allColumns[] = {
    {"name", QT_TRANSLATE_NOOP("ProcessPage", "Name"), "", 234, false},
    {"type", QT_TRANSLATE_NOOP("ProcessPage", "Type"), "", 120, false},
    {"status", QT_TRANSLATE_NOOP("ProcessPage", "Status"), "", 120, false},
    {"pid", QT_TRANSLATE_NOOP("ProcessPage", "PID"), "", 60, false},
    {"process", QT_TRANSLATE_NOOP("ProcessPage", "Process name"), "", 150, false},
    {"command", QT_TRANSLATE_NOOP("ProcessPage", "Command line"), "", 200, false},
    {"cpu", QT_TRANSLATE_NOOP("ProcessPage", "CPU"), QT_TRANSLATE_NOOP("ProcessPage", "Total processor utilization across all cores"), 73, true},
    {"memory", QT_TRANSLATE_NOOP("ProcessPage", "Memory"), QT_TRANSLATE_NOOP("ProcessPage", "Physical memory in use by active processes"), 73, true},
    {"disk", QT_TRANSLATE_NOOP("ProcessPage", "Disk"), QT_TRANSLATE_NOOP("ProcessPage", "Total utilization across all physical drives"), 73, true},
    {"network", QT_TRANSLATE_NOOP("ProcessPage", "Network"), QT_TRANSLATE_NOOP("ProcessPage", "Network utilization on the current primary network"), 73, true},
    {"gpu", QT_TRANSLATE_NOOP("ProcessPage", "GPU"), QT_TRANSLATE_NOOP("ProcessPage", "Highest utilization across all GPU engines"), 73, true},
    {"engine", QT_TRANSLATE_NOOP("ProcessPage", "GPU engine"), "", 200, false},
};

static const ColumnInfo &info(const QString &id)
{
    for (const auto &c : allColumns)
        if (id == QLatin1StringView(c.id))
            return c;
    return allColumns[0];
}

// How dark the colour behind a number is, as measured on Windows
static int heatOf(double value, std::initializer_list<double> limits)
{
    int level = value > 0 ? 2 : 1;
    for (double l : limits)
        level += value >= l;
    return level;
}

ProcessPage::ProcessPage(QWidget *parent) : Page(parent), m_list(new RowList(this))
{
    const QSettings &s = state();
    m_shown = s.value(QStringLiteral("processes/columns"), QStringList{QStringLiteral("name"), QStringLiteral("status"), QStringLiteral("cpu"), QStringLiteral("memory"), QStringLiteral("disk"), QStringLiteral("network"), QStringLiteral("gpu"), QStringLiteral("engine")}).toStringList();
    m_sort = s.value(QStringLiteral("processes/sort"), QStringLiteral("name")).toString();
    m_descending = s.value(QStringLiteral("processes/descending"), false).toBool();
    m_groups = s.value(QStringLiteral("processes/groups"), true).toBool();
    const QStringList percent = s.value(QStringLiteral("processes/percent")).toStringList();
    m_inPercent = QSet<QString>(percent.begin(), percent.end());
    setFocusProxy(m_list);
    makeColumns();

    connect(m_list, &RowList::chosenChanged, this, &Page::actionsChanged);
    connect(m_list, &RowList::columnClicked, this, &ProcessPage::sortBy);
    connect(m_list, &RowList::columnResized, this, [this](int c) { state().setValue(QStringLiteral("processes/width-") + m_visible[c], m_list->columns()[c].width); });
    connect(m_list, &RowList::menuWanted, this, &ProcessPage::rowMenu);
    connect(m_list, &RowList::columnMenuWanted, this, [this](int, const QPoint &at) { columnMenu(at); });
    connect(m_list, &RowList::activated, this, [this] {
        if (const Chosen c = chosen(); c.window)
            c.window->activate();
    });
    connect(Processes::instance(), &Processes::changed, this, [this] { if (isVisible()) fill(); });
    connect(Units::instance(), &Units::changed, this, [this] { if (isVisible()) fill(); });
}

void ProcessPage::makeColumns()
{
    QList<RowList::Column> columns;
    m_visible.clear();
    for (const QString &id : std::as_const(m_shown)) {
        if (!m_graphics && (id == u"gpu" || id == u"engine"))
            continue;
        m_visible << id;
        const ColumnInfo &i = info(id);
        columns << RowList::Column{id, tr(i.title), state().value(QStringLiteral("processes/width-") + id, i.width).toInt(), i.number, {}, i.hint[0] ? tr(i.hint) : QString()};
    }
    m_list->setColumns(columns);
    m_list->setSorted(int(m_visible.indexOf(m_sort)), m_descending);
}

void ProcessPage::sortBy(int column)
{
    const QString id = m_visible[column];
    m_descending = id == m_sort ? !m_descending : info(id).number; // the largest numbers first
    m_sort = id;
    state().setValue(QStringLiteral("processes/sort"), m_sort);
    state().setValue(QStringLiteral("processes/descending"), m_descending);
    m_list->setSorted(column, m_descending);
    fill();
}

static QString number(double v, int decimals)
{
    static const QLocale l(QLocale::English);
    // Windows writes a plain 0 for nothing.
    return v < 0.5 * std::pow(10, -decimals) ? QStringLiteral("0") : l.toString(v, 'f', decimals);
}

ProcessPage::Figures ProcessPage::figuresOf(const Process &p) const
{
    const UsageReader::Rates r = UsageReader::instance()->of(p.id());
    return {p.cpu, p.memory, r.disk, r.network, r.graphics, r.engine, p.owner == Processes::me() || UsageReader::instance()->complete()};
}

QStringList ProcessPage::texts(const Figures &f, const Program *g, const Process *p, QList<int> *heat) const
{
    QStringList out;
    for (const QString &c : m_visible) {
        QString t;
        int h = 1;
        if (c == u"name")
            continue;
        if (c == u"type")
            t = p && g->processes.size() > 1 ? QString() : g->kind == Program::Application ? tr("App") : g->kind == Program::Background ? tr("Background process") : tr("System process");
        else if (c == u"status")
            t = p && p->stopped() ? tr("Suspended") : QString();
        else if (c == u"pid")
            t = p ? QString::number(p->pid) : QString();
        else if (c == u"process")
            t = p ? p->name : QString();
        else if (c == u"command")
            t = p ? p->command : QString();
        else if (c == u"cpu") {
            t = number(f.cpu, 1) + u'%';
            h = heatOf(f.cpu < 0.05 ? 0 : f.cpu, {10, 20, 35, 60, 80, 95});
        } else if (c == u"memory") {
            const double share = 100.0 * double(f.memory) / double(Processes::allMemory());
            t = m_inPercent.contains(c) ? number(share, 1) + u'%' : tr("%1 MB").arg(number(double(f.memory) / 1048576, 1));
            h = heatOf(share, {3, 11, 25, 40, 60, 80});
        } else if (c == u"disk") {
            const double all = m_total.disk, share = all > 0 ? Machine::instance()->diskActive() * f.disk / all : 0, mb = f.disk / 1048576;
            t = m_inPercent.contains(c) ? number(share, 1) + u'%' : tr("%1 MB/s").arg(number(mb, 1));
            h = heatOf(mb, {10, 40, 100, 250, 500, 1000});
            if (!f.all)
                t.clear(); // no number is better than a wrong one
        } else if (c == u"network") {
            const double all = m_total.network, share = all > 0 ? Machine::instance()->networkUse() * f.network / all : 0, mbit = f.network / 1e6;
            t = m_inPercent.contains(c) ? number(share, 1) + u'%' : tr("%1 Mbps").arg(number(mbit, 1));
            h = heatOf(mbit, {10, 40, 100, 250, 500, 1000});
            if (!UsageReader::instance()->knowsNetwork())
                t.clear();
        } else if (c == u"gpu") {
            t = number(f.graphics, 1) + u'%';
            h = heatOf(f.graphics < 0.05 ? 0 : f.graphics, {10, 20, 35, 60, 80, 95});
            if (!f.all)
                t.clear();
        } else if (c == u"engine")
            t = f.engine;
        out << t;
        *heat << h;
    }
    return out;
}

int ProcessPage::compare(const RowList::Row &a, const RowList::Row &b) const
{
    static const QCollator order = [] {
        QCollator c;
        c.setCaseSensitivity(Qt::CaseInsensitive);
        c.setNumericMode(true);
        return c;
    }();
    int r = 0;
    if (info(m_sort).number) {
        const Figures x = m_figures.value(a.id), y = m_figures.value(b.id);
        const auto value = [this](const Figures &f) { return m_sort == u"cpu" ? f.cpu : m_sort == u"memory" ? double(f.memory) : m_sort == u"disk" ? f.disk : m_sort == u"network" ? f.network : f.graphics; };
        r = (value(x) > value(y)) - (value(x) < value(y));
    } else if (const qsizetype i = m_visible.indexOf(m_sort); i > 0)
        r = order.compare(a.text.value(i - 1), b.text.value(i - 1));
    if (!r && m_sort != u"name")
        return order.compare(a.name, b.name); // the same in both directions
    if (m_sort == u"name")
        r = order.compare(a.name, b.name);
    if (!r)
        return a.id < b.id ? -1 : 1;
    return m_descending ? -r : r;
}

void ProcessPage::fill()
{
    const QHash<int, Process> &all = Processes::instance()->all();
    if (std::exchange(m_graphics, UsageReader::instance()->knowsGraphics()) != m_graphics)
        makeColumns();
    m_programs = Programs::all();
    m_figures.clear();
    m_total = {};
    for (const Process &p : all) {
        const Figures f = figuresOf(p);
        m_total.disk += f.disk;
        m_total.network += f.network;
    }
    std::vector<RowList::Group> groups(m_groups ? 3 : 1);
    int counts[3] = {};
    for (const Program &g : m_programs) {
        RowList::Row row;
        row.id = g.id();
        row.name = g.name;
        row.icon = g.icon;
        Figures sum;
        if (g.processes.isEmpty())
            sum.cpu = Processes::instance()->kernelCpu();
        sum.all = !g.processes.isEmpty() || UsageReader::instance()->complete();
        const bool several = g.processes.size() > 1;
        double most = 0;
        for (int pid : g.processes) {
            const Process &p = *all.constFind(pid);
            const Figures f = figuresOf(p);
            sum.cpu += f.cpu;
            sum.memory += f.memory;
            sum.disk += f.disk;
            sum.network += f.network;
            sum.graphics += f.graphics;
            sum.all &= f.all;
            if (f.graphics > most) {
                most = f.graphics;
                sum.engine = f.engine;
            }
            QList<Toplevel *> windows;
            for (Toplevel *w : g.windows)
                if (w->pid == pid)
                    windows << w;
            if (several) {
                RowList::Row c;
                c.id = p.id();
                c.name = windows.isEmpty() ? Programs::nameOf(p) : windows.takeFirst()->title;
                c.icon = windows.isEmpty() && g.kind != Program::Application ? Programs::iconOf(p) : g.icon;
                c.text = texts(f, &g, &p, &c.heat);
                m_figures.insert(c.id, f);
                row.children.push_back(std::move(c));
            }
            for (Toplevel *w : std::as_const(windows)) { // the only process, or more than one window
                RowList::Row c;
                c.id = Program::windowBit | quint64(quintptr(w));
                c.name = w->title;
                c.icon = g.icon;
                c.plain = true;
                row.children.push_back(std::move(c));
            }
        }
        if (several)
            row.name += QStringLiteral(" (%1)").arg(g.processes.size());
        row.text = texts(sum, &g, several || g.processes.isEmpty() ? nullptr : &*all.constFind(g.processes.first()), &row.heat);
        m_figures.insert(row.id, sum);
        std::sort(row.children.begin(), row.children.end(), [this](const auto &a, const auto &b) { return compare(a, b) < 0; });
        groups[m_groups ? size_t(g.kind) : 0].rows.push_back(std::move(row));
        ++counts[g.kind];
    }
    for (auto &g : groups)
        std::sort(g.rows.begin(), g.rows.end(), [this](const auto &a, const auto &b) { return compare(a, b) < 0; });
    if (m_groups) {
        groups[0].title = tr("Apps (%1)").arg(counts[0]);
        groups[1].title = tr("Background processes (%1)").arg(counts[1]);
        groups[2].title = tr("System processes (%1)").arg(counts[2]);
        std::erase_if(groups, [](const auto &g) { return g.rows.empty(); });
    }
    m_list->setGroups(std::move(groups));

    quint64 used = 0;
    if (QFile f(QStringLiteral("/proc/meminfo")); f.open(QIODevice::ReadOnly)) {
        const QByteArray text = f.readAll();
        const auto value = [&text](const char *name) { return text.mid(text.indexOf(name) + qsizetype(strlen(name))).trimmed().split(' ').first().toULongLong(); };
        used = value("MemTotal:") - value("MemAvailable:");
    }
    double graphics = 0;
    for (const auto &card : UsageReader::instance()->engines())
        for (double percent : card)
            graphics = qMax(graphics, percent);
    QStringList sums;
    for (const QString &c : m_visible.mid(1)) {
        const double v = c == u"cpu" ? Processes::instance()->cpu() : c == u"memory" ? 102400.0 * double(used) / double(Processes::allMemory())
            : c == u"disk" ? Machine::instance()->diskActive() : c == u"network" ? Machine::instance()->networkUse() : graphics;
        sums << (info(c).number ? QStringLiteral("%1%").arg(qRound(v)) : QString());
    }
    m_list->setSums(sums);
}

ProcessPage::Chosen ProcessPage::chosen() const
{
    Chosen c;
    const quint64 id = m_list->chosen();
    if (!id)
        return c;
    for (const Program &g : m_programs) {
        if (g.id() == id) {
            c.program = &g;
            return c;
        }
        for (Toplevel *w : g.windows)
            if (id == (Program::windowBit | quint64(quintptr(w)))) {
                c.program = &g;
                c.window = w;
                c.pid = w->pid;
                return c;
            }
        for (int pid : g.processes)
            if (const auto p = Processes::instance()->all().constFind(pid); p != Processes::instance()->all().constEnd() && p->id() == id) {
                c.program = &g;
                c.pid = pid;
                return c;
            }
    }
    return c;
}

QList<Page::Action> ProcessPage::actions() const
{
    const Chosen c = chosen();
    auto *me = const_cast<ProcessPage *>(this);
    if (c.program && c.program->isShell)
        return {{tr("R&estart"), true, [me] { me->endTask(); }}};
    return {{tr("&End task"), c.program && !c.program->processes.isEmpty(), [me] { me->endTask(); }}};
}

void ProcessPage::endTask()
{
    const Chosen c = chosen();
    if (!c.program || c.program->processes.isEmpty())
        return;
    if (c.window)
        return c.window->close();
    Ending::end(window(), c.pid ? QList<int>{c.pid} : c.program->processes, c.pid ? Programs::nameOf(Processes::instance()->all().value(c.pid)) : c.program->name,
                c.program->kind == Program::System && !c.program->isShell);
}

QMenu *ProcessPage::valuesMenu(QMenu *parent)
{
    auto *values = parent->addMenu(tr("Resource &values"));
    for (const auto &[id, title] : {std::pair(QStringLiteral("memory"), tr("&Memory")), std::pair(QStringLiteral("disk"), tr("Dis&k")), std::pair(QStringLiteral("network"), tr("&Network"))}) {
        auto *kind = values->addMenu(title);
        auto *one = new QActionGroup(kind);
        for (bool percent : {true, false}) {
            QAction *a = kind->addAction(percent ? tr("Percents") : tr("Values"), this, [this, id, percent] {
                if (percent)
                    m_inPercent.insert(id);
                else
                    m_inPercent.remove(id);
                state().setValue(QStringLiteral("processes/percent"), QStringList(m_inPercent.begin(), m_inPercent.end()));
                fill();
            });
            a->setCheckable(true);
            a->setChecked(percent == m_inPercent.contains(id));
            one->addAction(a);
        }
    }
    return values;
}

void ProcessPage::rowMenu(quint64 id, const QPoint &at)
{
    const Chosen c = chosen();
    if (!c.program)
        return;
    const auto &all = Processes::instance()->all();
    const Process main = all.value(c.pid ? c.pid : c.program->processes.value(0));
    QMenu m(this);
    const bool unfolds = !m_list->row(id)->children.empty();
    if (unfolds) {
        const bool open = m_list->isOpen(id);
        m.setDefaultAction(m.addAction(open ? tr("Colla&pse") : tr("Ex&pand"), this, [this, id, open] { m_list->setOpen(id, !open); }));
    }
    Toplevel *window = c.window ? c.window : c.program->windows.value(0);
    if (c.window) {
        m.setDefaultAction(m.addAction(tr("Switch &to"), window, &Toplevel::activate));
        m.addAction(tr("&Minimize"), window, &Toplevel::minimize)->setEnabled(!window->minimized);
        m.addAction(tr("Ma&ximize"), window, [window] { window->setMaximized(true); window->activate(); })->setEnabled(!window->maximized);
        m.addAction(tr("&End task"), this, &ProcessPage::endTask);
        m.exec(at);
        return;
    }
    if (unfolds)
        m.addAction(tr("Switch &to"), this, [window] { window->activate(); })->setEnabled(window);
    m.addAction(c.program->isShell ? tr("&Restart") : tr("&End task"), this, &ProcessPage::endTask)->setEnabled(!c.program->processes.isEmpty());
    valuesMenu(&m);
    m.addSeparator();
    m.addAction(tr("&Go to details"), this, [this, pid = main.pid] { Q_EMIT detailsWanted(pid); })->setEnabled(main.pid);
    m.addAction(tr("&Open file location"), this, [f = main.file] { FileManager::show(f); })->setEnabled(!main.file.isEmpty());
    m.addAction(tr("&Search online"), this, [n = main.pid ? main.name : QStringLiteral("kernel")] {
        QUrl u(QStringLiteral("https://www.bing.com/search"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("q"), n + QStringLiteral(" linux process"));
        u.setQuery(q);
        QDesktopServices::openUrl(u);
    });
    m.addAction(tr("Propert&ies"), this, [f = main.file] { FileManager::properties(f); })->setEnabled(!main.file.isEmpty());
    m.exec(at);
}

void ProcessPage::columnMenu(const QPoint &at)
{
    QMenu m(this);
    for (const ColumnInfo &c : allColumns) {
        const QString id = QLatin1StringView(c.id);
        if (id == u"name" || (!m_graphics && (id == u"gpu" || id == u"engine")))
            continue;
        QAction *a = m.addAction(tr(c.title));
        a->setCheckable(true);
        a->setChecked(m_shown.contains(id));
        connect(a, &QAction::toggled, this, [this, id](bool on) {
            QStringList now;
            for (const ColumnInfo &c : allColumns)
                if (const QString i = QLatin1StringView(c.id); i == id ? on : m_shown.contains(i))
                    now << i;
            m_shown = now;
            if (!m_shown.contains(m_sort)) {
                m_sort = QStringLiteral("name");
                m_descending = false;
            }
            state().setValue(QStringLiteral("processes/columns"), m_shown);
            makeColumns();
            fill();
        });
    }
    m.addSeparator();
    valuesMenu(&m);
    m.exec(at);
}

void ProcessPage::fillViewMenu(QMenu *menu)
{
    menu->addSeparator();
    QAction *g = menu->addAction(tr("&Group by type"), this, [this](bool on) {
        m_groups = on;
        state().setValue(QStringLiteral("processes/groups"), on);
        fill();
    });
    g->setCheckable(true);
    g->setChecked(m_groups);
    menu->addAction(tr("&Expand all"), this, [this] { m_list->setAllOpen(true); });
    menu->addAction(tr("&Collapse all"), this, [this] { m_list->setAllOpen(false); });
}

void ProcessPage::resizeEvent(QResizeEvent *) { m_list->setGeometry(0, 8, width(), height() - 8); }

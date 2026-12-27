// SPDX-License-Identifier: GPL-2.0-or-later
#include "detailspage.h"
#include "ask.h"
#include "checkdialog.h"
#include "common/filemanager.h"
#include "ending.h"
#include "processes.h"
#include "programs.h"
#include "scheduling.h"
#include "state.h"
#include "ui.h"
#include "usagereader.h"

#include <QFile>
#include <QLocale>
#include <QMenu>
#include <QSettings>

#include <pwd.h>
#include <unistd.h>

struct ColumnInfo {
    const char *id, *title;
    int width;
    Table::Kind kind;
    const char *hint;
};
// In the order of Windows, but only what Linux knows
static const ColumnInfo allColumns[] = {
    {"name", QT_TRANSLATE_NOOP("DetailsPage", "Name"), 145, Table::Text, ""},
    {"pid", QT_TRANSLATE_NOOP("DetailsPage", "PID"), 60, Table::Number, QT_TRANSLATE_NOOP("DetailsPage", "Process ID")},
    {"status", QT_TRANSLATE_NOOP("DetailsPage", "Status"), 70, Table::Text, QT_TRANSLATE_NOOP("DetailsPage", "Process execution status")},
    {"user", QT_TRANSLATE_NOOP("DetailsPage", "User name"), 80, Table::Text, ""},
    {"cpu", QT_TRANSLATE_NOOP("DetailsPage", "CPU"), 40, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Total processor utilization across all cores")},
    {"time", QT_TRANSLATE_NOOP("DetailsPage", "CPU time"), 70, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Total processor time used by a process since it started")},
    {"working", QT_TRANSLATE_NOOP("DetailsPage", "Working set (memory)"), 80, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Amount of physical memory currently in use by the process")},
    {"memory", QT_TRANSLATE_NOOP("DetailsPage", "Memory (private working set)"), 80, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Amount of physical memory in use by the process that cannot be used by other processes")},
    {"shared", QT_TRANSLATE_NOOP("DetailsPage", "Memory (shared working set)"), 80, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Amount of physical memory in use by the process that can be shared with other processes")},
    {"priority", QT_TRANSLATE_NOOP("DetailsPage", "Base priority"), 80, Table::Number, QT_TRANSLATE_NOOP("DetailsPage", "Ranking that determines the order in which threads of a process are scheduled")},
    {"threads", QT_TRANSLATE_NOOP("DetailsPage", "Threads"), 60, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Number of active threads")},
    {"path", QT_TRANSLATE_NOOP("DetailsPage", "Image path name"), 200, Table::Text, QT_TRANSLATE_NOOP("DetailsPage", "Path of the executable file")},
    {"command", QT_TRANSLATE_NOOP("DetailsPage", "Command line"), 200, Table::Text, QT_TRANSLATE_NOOP("DetailsPage", "Full command line specified to create the process")},
    {"gpu", QT_TRANSLATE_NOOP("DetailsPage", "GPU"), 40, Table::Amount, QT_TRANSLATE_NOOP("DetailsPage", "Highest utilization across all GPU engines")},
    {"engine", QT_TRANSLATE_NOOP("DetailsPage", "GPU engine"), 100, Table::Text, QT_TRANSLATE_NOOP("DetailsPage", "Most utilized GPU engine")},
    {"dedicated", QT_TRANSLATE_NOOP("DetailsPage", "Dedicated GPU memory"), 80, Table::Amount, ""},
    {"sharedgpu", QT_TRANSLATE_NOOP("DetailsPage", "Shared GPU memory"), 80, Table::Amount, ""},
};
static constexpr quint64 kernel = 1; // the row that stands for all threads of the kernel

static const ColumnInfo &info(const QString &id)
{
    for (const auto &c : allColumns)
        if (id == QLatin1StringView(c.id))
            return c;
    return allColumns[0];
}
static bool needsGraphics(const QString &id) { return id == u"gpu" || id == u"engine" || id == u"dedicated" || id == u"sharedgpu"; }

DetailsPage::DetailsPage(QWidget *parent) : Page(parent), m_table(new Table(this))
{
    m_shown = state().value(QStringLiteral("details/columns"), QStringList{QStringLiteral("name"), QStringLiteral("pid"), QStringLiteral("status"), QStringLiteral("user"), QStringLiteral("cpu"), QStringLiteral("memory"), QStringLiteral("command")}).toStringList();
    setFocusProxy(m_table);
    makeColumns();
    m_table->setSorted(state().value(QStringLiteral("details/sort"), QStringLiteral("name")).toString(), state().value(QStringLiteral("details/descending")).toBool());

    connect(m_table, &Table::chosenChanged, this, &Page::actionsChanged);
    connect(m_table, &Table::menuWanted, this, &DetailsPage::rowMenu);
    connect(m_table, &Table::columnMenuWanted, this, &DetailsPage::columnMenu);
    connect(m_table, &Table::sortedBy, this, [](const QString &id, bool descending) {
        state().setValue(QStringLiteral("details/sort"), id);
        state().setValue(QStringLiteral("details/descending"), descending);
    });
    connect(m_table, &Table::columnResized, this, [](const QString &id, int width) { state().setValue(QStringLiteral("details/width-") + id, width); });
    connect(m_table, &Table::columnsMoved, this, [this](const QStringList &ids) {
        m_shown = ids;
        state().setValue(QStringLiteral("details/columns"), ids);
    });
    connect(Processes::instance(), &Processes::changed, this, [this] { if (isSeen()) fill(); });
}

void DetailsPage::makeColumns()
{
    QList<Table::Column> columns;
    QString wide;
    for (const QString &id : std::as_const(m_shown)) {
        if (needsGraphics(id) && !m_graphics)
            continue;
        const ColumnInfo &c = info(id);
        columns << Table::Column{id, tr(c.title), state().value(QStringLiteral("details/width-") + id, c.width).toInt(), c.kind, c.hint[0] ? tr(c.hint) : QString(), id == u"name" ? 4 : 0};
    }
    for (const char *id : {"command", "path", "engine", "status", "user", "name"})
        if (wide.isEmpty() && m_shown.contains(QLatin1StringView(id)))
            wide = QLatin1StringView(id);
    m_table->setColumns(columns, wide);
}

static QString userName(uint id)
{
    static QHash<uint, QString> names;
    const auto known = names.constFind(id);
    if (known != names.constEnd())
        return *known;
    const passwd *p = getpwuid(id);
    return *names.insert(id, p ? QString::fromLocal8Bit(p->pw_name) : QString::number(id));
}

void DetailsPage::fill()
{
    if (std::exchange(m_graphics, UsageReader::instance()->knowsGraphics()) != m_graphics)
        makeColumns();
    static const QLocale english(QLocale::English);
    static const double ticks = double(sysconf(_SC_CLK_TCK));
    const auto size = [](quint64 bytes) { return tr("%1 K").arg(english.toString(bytes / 1024)); };
    const auto time = [](double seconds) { const auto s = quint64(seconds); return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0')); };
    const auto percent = [](double v) { return QStringLiteral("%1").arg(qRound(v), 2, 10, QLatin1Char('0')); };
    const QStringList columns = [this] {
        QStringList l;
        for (const QString &id : std::as_const(m_shown))
            if (!needsGraphics(id) || m_graphics)
                l << id;
        return l;
    }();

    const auto rowOf = [&](quint64 id, const QIcon &icon, const Process &p) {
        const UsageReader::Rates r = UsageReader::instance()->of(id);
        const bool known = UsageReader::instance()->complete() || p.owner == Processes::me();
        Table::Row row{id, icon, {}, {}};
        for (const QString &c : columns) {
            QString t;
            double v = 0;
            if (c == u"name")
                t = p.name;
            else if (c == u"pid")
                t = QString::number(p.pid), v = p.pid;
            else if (c == u"status")
                t = p.stopped() ? tr("Suspended") : p.state == 'Z' ? tr("Terminated") : tr("Running");
            else if (c == u"user")
                t = userName(p.owner);
            else if (c == u"cpu")
                t = percent(p.cpu), v = p.cpu;
            else if (c == u"time")
                v = double(p.ticks) / ticks, t = time(v);
            else if (c == u"working")
                t = size(p.memory + p.shared), v = double(p.memory + p.shared);
            else if (c == u"memory")
                t = size(p.memory), v = double(p.memory);
            else if (c == u"shared")
                t = size(p.shared), v = double(p.shared);
            else if (c == u"priority")
                t = Scheduling::nameOf(Scheduling::priorityOf(p.nice)), v = -p.nice;
            else if (c == u"threads")
                t = QString::number(p.threads), v = p.threads;
            else if (c == u"path")
                t = p.file;
            else if (c == u"command")
                t = p.command;
            else if (c == u"gpu")
                t = known ? percent(r.graphics) : QString(), v = r.graphics;
            else if (c == u"engine")
                t = r.engine;
            else if (c == u"dedicated")
                t = known ? size(r.dedicated) : QString(), v = double(r.dedicated);
            else if (c == u"sharedgpu")
                t = known ? size(r.shared) : QString(), v = double(r.shared);
            row.text << t;
            row.value << v;
        }
        return row;
    };

    const auto &all = Processes::instance()->all();
    std::vector<Table::Row> rows;
    rows.reserve(size_t(all.size()) + 1);
    for (const Program &g : Programs::all())
        for (int pid : g.processes)
            if (const auto p = all.constFind(pid); p != all.constEnd())
                rows.push_back(rowOf(p->id(), g.kind == Program::Application ? g.icon : Programs::iconOf(*p), *p));
    Process system;
    system.pid = 2; // the parent of all others
    system.name = tr("System");
    system.threads = Processes::instance()->kernelThreads();
    system.cpu = Processes::instance()->kernelCpu();
    system.ticks = Processes::instance()->kernelTicks();
    rows.push_back(rowOf(kernel, Programs::iconOf(system), system));
    m_table->setRows(std::move(rows));
}

QList<int> DetailsPage::chosen() const
{
    QList<int> pids;
    for (quint64 id : m_table->chosen())
        if (const Process *p = Processes::instance()->byId(id))
            pids << p->pid;
    return pids;
}

void DetailsPage::choose(const QList<int> &processes)
{
    fill();
    QList<quint64> ids;
    for (int pid : processes)
        if (const auto p = Processes::instance()->all().constFind(pid); p != Processes::instance()->all().constEnd())
            ids << p->id();
    m_table->choose(ids);
}

QList<Page::Action> DetailsPage::actions() const
{
    auto *me = const_cast<DetailsPage *>(this);
    return {{tr("&End task"), !chosen().isEmpty(), [me] { me->end(false); }}};
}

void DetailsPage::end(bool tree)
{
    const QList<int> pids = chosen();
    if (pids.isEmpty())
        return;
    const QList<int> all = tree ? Ending::tree(pids) : pids;
    bool warn = false;
    for (const Program &g : Programs::all())
        if (g.kind == Program::System && !g.isShell)
            for (int pid : g.processes)
                warn |= all.contains(pid);
    Ending::end(window(), all, pids.size() == 1 ? Processes::instance()->all().value(pids.first()).name : QString(), warn, tree ? Ending::Tree : Ending::Process);
}

void DetailsPage::rowMenu(const QPoint &at)
{
    const QList<int> pids = chosen();
    const bool some = !pids.isEmpty(), one = pids.size() == 1 && m_table->chosen().size() == 1;
    const Process p = Processes::instance()->all().value(one ? pids.first() : 0);
    QMenu m(this);
    m.addAction(tr("&End task"), this, [this] { end(false); })->setEnabled(some);
    m.addAction(tr("End process &tree"), this, [this] { end(true); })->setEnabled(some);
    m.addSeparator();
    auto *priority = m.addMenu(tr("Set &priority"));
    priority->setEnabled(one);
    static const char *const names[] = {QT_TR_NOOP("&High"), QT_TR_NOOP("&Above normal"), QT_TR_NOOP("&Normal"), QT_TR_NOOP("&Below normal"), QT_TR_NOOP("&Low")};
    for (int i = Scheduling::High; i <= Scheduling::Low; ++i) {
        QAction *a = priority->addAction(tr(names[i]), this, [this, p, i] { Scheduling::setPriority(window(), p.pid, p.name, Scheduling::Priority(i)); });
        a->setCheckable(true);
        a->setChecked(Scheduling::priorityOf(p.nice) == i);
    }
    m.addAction(tr("Set a&ffinity"), this, [this, p] { Scheduling::chooseProcessors(window(), p.pid, p.name); })->setEnabled(one);
    m.addSeparator();
    m.addAction(tr("&Open file location"), this, [p] { FileManager::show({QFile::encodeName(p.file)}); })->setEnabled(one && !p.file.isEmpty());
    m.addAction(tr("Search o&nline"), this, [p] { Ask::online((p.pid ? p.name : QStringLiteral("kernel")) + QStringLiteral(" linux process")); })->setEnabled(one || !some);
    m.addAction(tr("P&roperties"), this, [p] { FileManager::properties({QFile::encodeName(p.file)}); })->setEnabled(one && !p.file.isEmpty());
    m.addAction(tr("Go to &service(s)"), this, [this, p] { Q_EMIT servicesWanted(p.unit, p.ofUser); })->setEnabled(one && p.unit.endsWith(u".service"));
    m.exec(at);
}

void DetailsPage::columnMenu(const QString &id, const QPoint &at)
{
    QMenu m(this);
    m.addAction(tr("Hi&de column"), this, [this, id] {
        QStringList now = m_shown;
        now.removeAll(id);
        setShown(now);
    })->setEnabled(!id.isEmpty() && id != u"name");
    m.addAction(tr("&Select columns"), this, &DetailsPage::selectColumns);
    m.exec(at);
}

void DetailsPage::selectColumns()
{
    CheckDialog d(window(), tr("Select columns"), tr("Select the columns that will appear in the table."));
    QStringList offered;
    for (const ColumnInfo &c : allColumns)
        if (const QString id = QLatin1StringView(c.id); id != u"name" && (m_graphics || !needsGraphics(id))) {
            offered << id;
            d.add(tr(c.title), m_shown.contains(id));
        }
    if (d.exec() != QDialog::Accepted)
        return;
    const QList<int> ticked = d.checked();
    QStringList now = m_shown;
    for (int i = 0; i < offered.size(); ++i) {
        const QString id = offered[i];
        if (!ticked.contains(i)) {
            now.removeAll(id);
        } else if (!now.contains(id)) { // a new one goes before the first one that comes after it in the list
            qsizetype place = now.size();
            for (qsizetype k = 0; k < now.size(); ++k)
                if (offered.indexOf(now[k]) > i) {
                    place = k;
                    break;
                }
            now.insert(place, id);
        }
    }
    setShown(now);
}

void DetailsPage::setShown(const QStringList &ids)
{
    m_shown = ids;
    state().setValue(QStringLiteral("details/columns"), ids);
    QString sort = state().value(QStringLiteral("details/sort"), QStringLiteral("name")).toString();
    if (!ids.contains(sort))
        state().setValue(QStringLiteral("details/sort"), sort = QStringLiteral("name"));
    const QList<int> before = chosen();
    makeColumns();
    m_table->setSorted(sort, state().value(QStringLiteral("details/descending")).toBool());
    choose(before);
}

void DetailsPage::paintEvent(QPaintEvent *) { QPainter(this).fillRect(1, 7, width() - 1, 1, Ui::line); }
void DetailsPage::resizeEvent(QResizeEvent *) { m_table->setGeometry(1, 8, width() - 1, height() - 8); }

// SPDX-License-Identifier: GPL-2.0-or-later
#include "servicespage.h"
#include "ask.h"
#include "processes.h"
#include "state.h"
#include "ui.h"

#include <QFileInfo>
#include <QMenu>
#include <QPointer>
#include <QSettings>

#include <unistd.h>

static quint64 idOf(const QString &name, bool ofUser) { return quint64(qHash(name, 0)) << 1 | quint64(ofUser); }

ServicesPage::ServicesPage(QWidget *parent) : Page(parent), m_table(new Table(this))
{
    setFocusProxy(m_table);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    QList<Table::Column> columns{{QStringLiteral("name"), tr("Name"), 180, Table::Text, tr("Service name")}, {QStringLiteral("pid"), tr("PID"), 60, Table::Number, tr("Service process ID")},
                                 {QStringLiteral("description"), tr("Description"), 200, Table::Text, tr("Description of the service")}, {QStringLiteral("status"), tr("Status"), 80, Table::Text, tr("Service status")},
                                 {QStringLiteral("group"), tr("Group"), 80, Table::Text, tr("Service group")}};
    for (Table::Column &c : columns)
        c.width = state().value(QStringLiteral("services/width-") + c.id, c.width).toInt();
    m_table->setColumns(columns, QStringLiteral("description"));
    m_table->setSorted(state().value(QStringLiteral("services/sort"), QStringLiteral("name")).toString(), state().value(QStringLiteral("services/descending")).toBool());

    connect(m_table, &Table::menuWanted, this, &ServicesPage::rowMenu);
    connect(m_table, &Table::sortedBy, this, [](const QString &id, bool descending) {
        state().setValue(QStringLiteral("services/sort"), id);
        state().setValue(QStringLiteral("services/descending"), descending);
    });
    connect(m_table, &Table::columnResized, this, [](const QString &id, int width) { state().setValue(QStringLiteral("services/width-") + id, width); });
    connect(Processes::instance(), &Processes::changed, this, [this] { if (isVisible()) Units::instance()->refresh(); });
    connect(Units::instance(), &Units::changed, this, [this] { if (isVisible()) fill(); });
}

void ServicesPage::showEvent(QShowEvent *)
{
    Units::instance()->refreshFiles();
    fill();
}

void ServicesPage::fill()
{
    const auto &all = Processes::instance()->all();
    m_processes.clear();
    for (const Process &p : all)
        if (p.unit.endsWith(u".service")) {
            int &first = m_processes[idOf(p.unit, p.ofUser)];
            if (const auto f = all.constFind(first); f == all.constEnd() || p.start < f->start || (p.start == f->start && p.pid < first))
                first = p.pid;
        }
    static const QString me = QString::fromLocal8Bit(qgetenv("USER"));
    static const QIcon gear = QIcon::fromTheme(QStringLiteral("preferences-system-services"));
    const QString states[] = {tr("Stopped"), tr("Starting"), tr("Running"), tr("Finished"), tr("Stopping"), tr("Failed")};
    m_units.clear();
    std::vector<Table::Row> rows;
    for (const Unit &u : Units::instance()->services()) {
        const quint64 id = idOf(u.name, u.ofUser);
        const int pid = m_processes.value(id);
        m_units.insert(id, u);
        rows.push_back({id, gear, {u.name.chopped(8), pid ? QString::number(pid) : QString(), u.description, states[u.state], u.ofUser ? me : tr("System")}, {0, double(pid)}});
    }
    m_table->setRows(std::move(rows));
    if (m_units.contains(m_wanted)) {
        m_table->choose({m_wanted});
        m_wanted = 0;
    }
}

void ServicesPage::choose(const QString &name, bool ofUser)
{
    m_wanted = idOf(name, ofUser);
    fill();
}

// Without these the desktop closes at once, together with all programs.
static bool isVital(const Unit &u)
{
    static const QString login = QFileInfo(QFileInfo(QStringLiteral("/etc/systemd/system/display-manager.service")).symLinkTarget()).fileName();
    return !u.ofUser && (u.name == u"dbus.service" || u.name == u"dbus-broker.service" || u.name == u"systemd-logind.service" || u.name == login || u.name == QStringLiteral("user@%1.service").arg(getuid()));
}

void ServicesPage::run(Units::Action action, const Unit &u)
{
    const QString name = u.name.chopped(8);
    if (action != Units::Start && isVital(u)
        && !Ask::sure(window(), action == Units::Stop ? tr("Do you want to stop '%1'?").arg(name) : tr("Do you want to restart '%1'?").arg(name),
                      tr("The desktop needs this service. All programs will close, and you will lose any data that hasn't been saved. Are you sure you want to continue?"),
                      action == Units::Stop ? tr("Stop service") : tr("Restart service")))
        return;
    const QPointer<QWidget> w = window();
    Units::instance()->run(action, u, [w, action](const QString &problem) {
        if (w && !problem.isEmpty())
            Ask::failed(w, action == Units::Start ? tr("Unable to start service") : action == Units::Stop ? tr("Unable to stop service") : tr("Unable to restart service"), tr("The operation could not be completed.") + QStringLiteral("\n\n") + problem);
    });
}

void ServicesPage::rowMenu(const QPoint &at)
{
    const quint64 id = m_table->chosen().value(0);
    if (!m_units.contains(id))
        return;
    const Unit u = m_units.value(id);
    const int pid = m_processes.value(id);
    const bool on = u.state == Unit::Running || u.state == Unit::Finished;
    QMenu m(this);
    m.addAction(tr("&Start"), this, [this, u] { run(Units::Start, u); })->setEnabled(u.state == Unit::Stopped || u.state == Unit::Failed);
    m.addAction(tr("S&top"), this, [this, u] { run(Units::Stop, u); })->setEnabled(on || u.state == Unit::Starting);
    m.addAction(tr("&Restart"), this, [this, u] { run(Units::Restart, u); })->setEnabled(on);
    m.addSeparator();
    m.addAction(tr("Search &online"), this, [u] { Ask::online(u.name + QStringLiteral(" linux")); });
    m.addAction(tr("Go to &details"), this, [this, pid] { Q_EMIT detailsWanted(pid); })->setEnabled(pid);
    m.exec(at);
}

void ServicesPage::paintEvent(QPaintEvent *) { QPainter(this).fillRect(1, 7, width() - 1, 1, Ui::line); }
void ServicesPage::resizeEvent(QResizeEvent *) { m_table->setGeometry(1, 8, width() - 1, height() - 8); }

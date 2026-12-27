// SPDX-License-Identifier: GPL-2.0-or-later
#include "startuppage.h"
#include "ask.h"
#include "common/apps.h"
#include "common/filemanager.h"
#include "state.h"
#include "ui.h"

#include <QCollator>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QFileSystemWatcher>
#include <QMenu>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

struct ColumnInfo {
    const char *id, *title;
    int width;
    const char *hint;
};
static const ColumnInfo allColumns[] = {
    {"name", QT_TRANSLATE_NOOP("StartupPage", "Name"), 300, ""},
    {"status", QT_TRANSLATE_NOOP("StartupPage", "Status"), 100, ""},
    {"impact", QT_TRANSLATE_NOOP("StartupPage", "Startup impact"), 100, QT_TRANSLATE_NOOP("StartupPage", "Degree of impact from CPU and disk activity, measured during startup and updated with each sign-in")},
    {"disk", QT_TRANSLATE_NOOP("StartupPage", "Disk I/O at startup"), 120, QT_TRANSLATE_NOOP("StartupPage", "Disk activity, measured during startup and updated with each sign-in")},
    {"cpu", QT_TRANSLATE_NOOP("StartupPage", "CPU at startup"), 100, QT_TRANSLATE_NOOP("StartupPage", "CPU activity, measured during startup and updated with each sign-in")},
    {"command", QT_TRANSLATE_NOOP("StartupPage", "Command line"), 250, ""},
};

static quint64 idOf(const StartupItem &i) { return quint64(qHash(i.id, 0)) | 1; }

// The limits of Microsoft
enum Impact { None, NotMeasured, Low, Medium, High };
static Impact impactOf(const StartupItem &i)
{
    return !i.enabled ? None : i.cpu < 0 ? NotMeasured : i.cpu > 1000 || i.disk > 3 * 1048576 ? High : i.cpu < 300 && i.disk < 300 * 1024 ? Low : Medium;
}

StartupPage::StartupPage(QWidget *parent) : Page(parent), m_list(new RowList(this))
{
    m_shown = state().value(QStringLiteral("startup/columns"), QStringList{QStringLiteral("name"), QStringLiteral("status"), QStringLiteral("impact")}).toStringList();
    m_sort = state().value(QStringLiteral("startup/sort"), QStringLiteral("name")).toString();
    m_descending = state().value(QStringLiteral("startup/descending")).toBool();
    setFocusProxy(m_list);
    m_list->setHeaderHeight(29);
    m_list->setEmptyText(tr("There are no startup items to display"));
    makeColumns();
    connect(m_list, &RowList::chosenChanged, this, &Page::actionsChanged);
    connect(m_list, &RowList::menuWanted, this, [this](quint64, const QPoint &at) { rowMenu(at); });
    connect(m_list, &RowList::columnMenuWanted, this, [this](int, const QPoint &at) { columnMenu(at); });
    connect(m_list, &RowList::columnResized, this, [this](int c) { state().setValue(QStringLiteral("startup/width-") + m_shown[c], m_list->columns()[c].width); });
    connect(m_list, &RowList::columnClicked, this, [this](int c) {
        m_descending = m_shown[c] == m_sort ? !m_descending : m_shown[c] == u"impact" || m_shown[c] == u"cpu" || m_shown[c] == u"disk";
        m_sort = m_shown[c];
        state().setValue(QStringLiteral("startup/sort"), m_sort);
        state().setValue(QStringLiteral("startup/descending"), m_descending);
        m_list->setSorted(c, m_descending);
        fill();
    });
    auto *w = new QFileSystemWatcher(this);
    for (const QString &d : Autostart::folders())
        w->addPath(d);
    connect(w, &QFileSystemWatcher::directoryChanged, this, [this] { if (isSeen()) fill(); });
    askFirmware();
}

// systemd knows from the firmware how long the computer took before it loaded anything.
void StartupPage::askFirmware()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    m << QStringLiteral("org.freedesktop.systemd1.Manager");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const auto p = qdbus_cast<QVariantMap>(w->reply().arguments().value(0));
        const quint64 firmware = p.value(QStringLiteral("FirmwareTimestampMonotonic")).toULongLong(), loader = p.value(QStringLiteral("LoaderTimestampMonotonic")).toULongLong();
        if (firmware > loader)
            m_firmware = double(firmware - loader) / 1e6;
        update();
    });
}

void StartupPage::makeColumns()
{
    QList<RowList::Column> columns;
    for (const QString &id : std::as_const(m_shown))
        for (const ColumnInfo &c : allColumns)
            if (id == QLatin1StringView(c.id))
                columns << RowList::Column{id, tr(c.title), state().value(QStringLiteral("startup/width-") + id, c.width).toInt(), false, {}, c.hint[0] ? tr(c.hint) : QString()};
    m_list->setColumns(columns);
    m_list->setSorted(int(m_shown.indexOf(m_sort)), m_descending);
}

void StartupPage::fill()
{
    m_items = Autostart::items();
    m_items.removeIf([](const StartupItem &i) { return i.helper; });
    QCollator order;
    order.setCaseSensitivity(Qt::CaseInsensitive);
    order.setNumericMode(true);
    std::sort(m_items.begin(), m_items.end(), [&](const StartupItem &a, const StartupItem &b) {
        const auto by = [&](qint64 x, qint64 y) { return (x > y) - (x < y); };
        int r = m_sort == u"status" ? by(b.enabled, a.enabled) : m_sort == u"impact" ? by(impactOf(a), impactOf(b)) : m_sort == u"disk" ? by(a.disk, b.disk) : m_sort == u"cpu" ? by(a.cpu, b.cpu)
            : m_sort == u"command" ? order.compare(a.exec, b.exec) : order.compare(a.name, b.name);
        if (m_descending)
            r = -r;
        return r ? r < 0 : order.compare(a.name, b.name) < 0;
    });

    const QString impacts[] = {tr("None"), tr("Not measured"), tr("Low"), tr("Medium"), tr("High")};
    RowList::Group all;
    for (const StartupItem &i : std::as_const(m_items)) {
        RowList::Row r;
        r.id = idOf(i);
        r.name = i.name;
        r.icon = Apps::icon(i.icon);
        for (const QString &c : m_shown.mid(1)) {
            r.text << (c == u"status" ? i.enabled ? tr("Enabled") : tr("Disabled") : c == u"impact" ? impacts[impactOf(i)]
                       : c == u"disk" ? i.disk < 0 ? QString() : tr("%1 MB").arg(double(i.disk) / 1048576, 0, 'f', 1) : c == u"cpu" ? i.cpu < 0 ? QString() : tr("%1 ms").arg(i.cpu) : i.exec);
            r.heat << 0;
        }
        all.rows.push_back(std::move(r));
    }
    std::vector<RowList::Group> groups;
    if (!all.rows.empty())
        groups.push_back(std::move(all));
    m_list->setGroups(std::move(groups));
}

const StartupItem *StartupPage::chosen() const
{
    for (const StartupItem &i : m_items)
        if (idOf(i) == m_list->chosen())
            return &i;
    return nullptr;
}

QList<Page::Action> StartupPage::actions() const
{
    const StartupItem *i = chosen();
    auto *me = const_cast<StartupPage *>(this);
    return {{i && !i->enabled ? tr("E&nable") : tr("Disa&ble"), i != nullptr, [me] { me->toggle(); }}};
}

void StartupPage::toggle()
{
    const StartupItem *i = chosen();
    if (!i)
        return;
    Autostart::setEnabled(i->id, !i->enabled);
    fill();
    Q_EMIT actionsChanged();
}

// The program that an entry starts
static QString fileOf(const StartupItem &i)
{
    const QString program = QProcess::splitCommand(i.exec).value(0);
    return program.startsWith(u'/') ? program : QStandardPaths::findExecutable(program);
}

void StartupPage::rowMenu(const QPoint &at)
{
    const StartupItem *i = chosen();
    if (!i)
        return;
    const QString file = fileOf(*i);
    QMenu m(this);
    m.addAction(i->enabled ? tr("&Disable") : tr("&Enable"), this, &StartupPage::toggle);
    m.addSeparator();
    m.addAction(tr("&Open file location"), this, [file] { FileManager::show({QFile::encodeName(file)}); })->setEnabled(!file.isEmpty());
    m.addAction(tr("&Search online"), this, [name = i->name] { Ask::online(name + QStringLiteral(" linux")); });
    m.addAction(tr("P&roperties"), this, [file] { FileManager::properties({QFile::encodeName(file)}); })->setEnabled(!file.isEmpty());
    m.exec(at);
}

void StartupPage::columnMenu(const QPoint &at)
{
    QMenu m(this);
    for (const ColumnInfo &c : allColumns) {
        const QString id = QLatin1StringView(c.id);
        if (id == u"name")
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
            state().setValue(QStringLiteral("startup/columns"), m_shown);
            makeColumns();
            fill();
        });
    }
    m.exec(at);
}

void StartupPage::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (m_firmware <= 0)
        return;
    const QString time = tr("%1 seconds").arg(m_firmware, 0, 'f', 1), label = tr("Last BIOS time:");
    p.setFont(Ui::font(12));
    const int right = width() - 8, left = right - Ui::widthOf(p.font(), time);
    p.setPen(Qt::black);
    Ui::text(p, QRectF(left, 15, right - left + 2, 15), Qt::AlignLeft, time);
    p.setPen(Ui::columnTitle);
    Ui::text(p, QRectF(0, 15, left - 8, 15), Qt::AlignRight, label);
}

void StartupPage::resizeEvent(QResizeEvent *) { m_list->setGeometry(0, 50, width(), height() - 50); }

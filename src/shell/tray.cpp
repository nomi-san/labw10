// SPDX-License-Identifier: GPL-2.0-or-later
#include "tray.h"
#include "audio.h"
#include "battery.h"
#include "bluetooth.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "network.h"
#include "shell.h"

#include <dbusmenuimporter.h>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QHelpEvent>
#include <QPainter>
#include <QSettings>
#include <QtEndian>

static const auto itemInterface = QStringLiteral("org.kde.StatusNotifierItem");

TrayItem::TrayItem(const QString &s, const QString &p, QObject *parent) : QObject(parent), service(s), path(p)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    for (const char *sig : {"NewIcon", "NewStatus", "NewTitle", "NewToolTip", "NewAttentionIcon", "NewOverlayIcon", "NewIconThemePath", "NewMenu"})
        bus.connect(service, path, itemInterface, QLatin1StringView(sig), this, SLOT(refresh()));
    refresh();
    // Many GTK programs only have a menu. They leave out the method for a left click.
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(
                                              service, path, QStringLiteral("org.freedesktop.DBus.Introspectable"), QStringLiteral("Introspect"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusPendingReply<QString> r = *w;
        w->deleteLater();
        m_noActivate = !r.isError() && r.value().contains(itemInterface) && !r.value().contains(u"\"Activate\"");
    });
}

// Icons sent as pixels: a list of (width, height, big-endian ARGB)
static QIcon iconFrom(const QVariant &v)
{
    QIcon icon;
    const auto arg = v.value<QDBusArgument>();
    if (arg.currentSignature() != u"a(iiay)")
        return icon;
    arg.beginArray();
    while (!arg.atEnd()) {
        int w = 0, h = 0;
        QByteArray data;
        arg.beginStructure();
        arg >> w >> h >> data;
        arg.endStructure();
        if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || data.size() < qsizetype(w) * h * 4)
            continue;
        QImage img(w, h, QImage::Format_ARGB32);
        for (int y = 0; y < h; ++y)
            qFromBigEndian<quint32>(data.constData() + qsizetype(y) * w * 4, w, img.scanLine(y));
        icon.addPixmap(QPixmap::fromImage(img));
    }
    arg.endArray();
    return icon;
}

void TrayItem::refresh()
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    m << itemInterface;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusPendingReply<QVariantMap> r = *w;
        w->deleteLater();
        if (r.isError())
            return;
        const QVariantMap v = r.value();
        const auto str = [&](const char *k) { return v.value(QLatin1StringView(k)).toString(); };
        const QString status = str("Status");
        passive = status == u"Passive";
        attention = status == u"NeedsAttention";
        m_itemIsMenu = v.value(QStringLiteral("ItemIsMenu")).toBool();
        const auto pick = [&](const char *name, const char *pixels) {
            const QString n = str(name), dir = str("IconThemePath");
            if (!n.isEmpty()) {
                if (n.startsWith(u'/'))
                    return QIcon(n);
                if (!dir.isEmpty() && !QIcon::themeSearchPaths().contains(dir))
                    QIcon::setThemeSearchPaths(QIcon::themeSearchPaths() << dir);
                if (QIcon::hasThemeIcon(n))
                    return QIcon::fromTheme(n);
                for (const char *ext : {".png", ".svg", ".xpm"}) // some programs just give a folder of files
                    if (!dir.isEmpty())
                        if (const QIcon i(dir + u'/' + n + QLatin1StringView(ext)); !i.availableSizes().isEmpty())
                            return i;
            }
            const QIcon own = iconFrom(v.value(QLatin1StringView(pixels)));
            // Common names such as "mail-unread" are often there as a symbol of one colour only.
            const QString symbol = n + QStringLiteral("-symbolic");
            return own.isNull() && !n.isEmpty() && QIcon::hasThemeIcon(symbol) ? QIcon::fromTheme(symbol) : own;
        };
        QIcon i;
        if (attention)
            i = pick("AttentionIconName", "AttentionIconPixmap");
        if (i.isNull())
            i = pick("IconName", "IconPixmap");
        icon = i.isNull() ? QIcon::fromTheme(QStringLiteral("application-x-executable")) : i;
        tip = str("Title");
        if (const auto arg = v.value(QStringLiteral("ToolTip")).value<QDBusArgument>(); arg.currentSignature() == u"(sa(iiay)ss)") {
            QString name, title, text;
            arg.beginStructure();
            arg >> name;
            arg.beginArray();
            while (!arg.atEnd()) { int a, b; QByteArray d; arg.beginStructure(); arg >> a >> b >> d; arg.endStructure(); }
            arg.endArray();
            arg >> title >> text;
            arg.endStructure();
            if (!title.isEmpty())
                tip = text.isEmpty() ? title : title + u'\n' + text;
        }
        const QString menu = v.value(QStringLiteral("Menu")).value<QDBusObjectPath>().path();
        if (menu != m_menuPath) {
            m_menuPath = menu;
            delete m_menu;
        }
        ready = true;
        Q_EMIT changed();
    });
}

void TrayItem::call(const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(service, path, itemInterface, method);
    m.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(m);
}

void TrayItem::activate(const QPoint &p) { call(QStringLiteral("Activate"), {p.x(), p.y()}); }
void TrayItem::middleClick(const QPoint &p) { call(QStringLiteral("SecondaryActivate"), {p.x(), p.y()}); }
void TrayItem::scroll(int delta) { call(QStringLiteral("Scroll"), {delta, QStringLiteral("vertical")}); }

namespace {
class MenuImporter : public DBusMenuImporter
{
public:
    using DBusMenuImporter::DBusMenuImporter;

protected:
    QIcon iconForName(const QString &name) override { return QIcon::fromTheme(name); }
};
} // namespace

void TrayItem::showMenu(QWidget *w, int x, int y)
{
    if (m_menuPath.isEmpty() || m_menuPath == u"/NO_DBUSMENU") {
        const QPoint p = w->window()->mapToGlobal(QPoint(x, y));
        call(QStringLiteral("ContextMenu"), {p.x(), p.y()});
        return;
    }
    if (!m_menu)
        m_menu = new MenuImporter(service, m_menuPath, this);
    QMenu *menu = m_menu->menu();
    menu->ensurePolished();
    if (!menu->windowHandle())
        menu->winId();
    menu->windowHandle()->setTransientParent(w->window()->windowHandle());
    // open it once the program has sent its current entries
    connect(m_menu, &DBusMenuImporter::menuUpdated, this, [menu, w, x, y] { Look::popUpAbove(menu, w, x, y); }, Qt::SingleShotConnection);
    m_menu->updateMenu();
}

QMenu *TrayItem::menu() const { return m_menu ? m_menu->menu() : nullptr; }

// -------------------------------------------------------------------------------------------------

Tray *Tray::instance()
{
    static auto *t = new Tray;
    return t;
}

bool Tray::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_watcher = new QDBusServiceWatcher(this);
    m_watcher->setConnection(bus);
    m_watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &Tray::remove);
    const bool ok = bus.registerObject(QStringLiteral("/StatusNotifierWatcher"), this, QDBusConnection::ExportScriptableContents)
        && bus.registerService(QStringLiteral("org.kde.StatusNotifierWatcher"));
    Q_EMIT StatusNotifierHostRegistered();
    return ok;
}

QStringList Tray::registered() const
{
    QStringList l;
    for (const TrayItem *i : m_items)
        l << i->service + i->path;
    return l;
}

void Tray::RegisterStatusNotifierItem(const QString &arg)
{
    // Programs pass their bus name, or only an object path
    const bool isPath = arg.startsWith(u'/');
    const QString service = isPath && calledFromDBus() ? message().service() : arg;
    const QString path = isPath ? arg : QStringLiteral("/StatusNotifierItem");
    for (const TrayItem *i : std::as_const(m_items))
        if (i->service == service && i->path == path)
            return;
    auto *i = new TrayItem(service, path, this);
    m_items.append(i);
    m_watcher->addWatchedService(service);
    connect(i, &TrayItem::changed, this, &Tray::changed);
    Q_EMIT StatusNotifierItemRegistered(service + path);
}

void Tray::remove(const QString &service)
{
    m_watcher->removeWatchedService(service);
    for (qsizetype k = m_items.size() - 1; k >= 0; --k) {
        if (m_items[k]->service == service) {
            TrayItem *i = m_items.takeAt(k);
            Q_EMIT StatusNotifierItemUnregistered(i->service + i->path);
            i->deleteLater();
        }
    }
    Q_EMIT changed();
}

// -------------------------------------------------------------------------------------------------

static bool showAll() { return Labw10::settings().value(QStringLiteral("tray/showAll"), true).toBool(); }

QList<TrayItem *> TrayOverflow::hiddenItems()
{
    QList<TrayItem *> l;
    if (!showAll())
        for (TrayItem *i : Tray::instance()->items())
            if (i->ready && !i->passive && !i->attention)
                l << i;
    return l;
}

TrayArea::TrayArea(QWidget *bar) : QWidget(bar)
{
    setMouseTracking(true);
    connect(Tray::instance(), &Tray::changed, this, &TrayArea::rebuild);
    connect(Battery::instance(), &Battery::changed, this, &TrayArea::rebuild);
    connect(Bluetooth::instance(), &Bluetooth::changed, this, &TrayArea::rebuild);
    connect(Network::instance(), &Network::changed, this, qOverload<>(&QWidget::update));
    connect(Audio::instance(), &Audio::changed, this, qOverload<>(&QWidget::update));
    connect(Shell::instance(), &Shell::settingsChanged, this, &TrayArea::rebuild);
    connect(Shell::instance(), &Shell::openStateChanged, this, qOverload<>(&QWidget::update));
    rebuild();
}

void TrayArea::rebuild()
{
    m_cells.clear();
    if (!TrayOverflow::hiddenItems().isEmpty())
        m_cells.append(Cell{Chevron, nullptr});
    for (TrayItem *i : Tray::instance()->items())
        if (i->ready && !i->passive && (showAll() || i->attention))
            m_cells.append(Cell{Program, i});
    if (Bluetooth::instance()->available())
        m_cells.append(Cell{BluetoothIcon, nullptr});
    if (Battery::instance()->present())
        m_cells.append(Cell{BatteryIcon, nullptr});
    m_cells.append(Cell{NetworkIcon, nullptr});
    m_cells.append(Cell{VolumeIcon, nullptr});
    const QSize s(int(m_cells.size()) * Look::trayCell, Look::barHeight);
    if (s != size()) {
        resize(s);
        Q_EMIT resized();
    }
    update();
}

int TrayArea::at(int x) const
{
    const int i = x / Look::trayCell;
    return x >= 0 && i < m_cells.size() ? i : -1;
}

void TrayArea::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    const Shell *shell = Shell::instance();
    for (int i = 0; i < m_cells.size(); ++i) {
        const Cell &c = m_cells[i];
        const QRect r(i * Look::trayCell, 0, Look::trayCell, height());
        const bool open = (c.kind == VolumeIcon && shell->isOpen(Shell::Volume)) || (c.kind == NetworkIcon && shell->isOpen(Shell::NetworkList))
            || (c.kind == BluetoothIcon && shell->isOpen(Shell::BluetoothList)) || (c.kind == BatteryIcon && shell->isOpen(Shell::BatteryInfo)) || (c.kind == Chevron && shell->isOpen(Shell::Overflow));
        if (open || i == m_hover)
            p.fillRect(r, Look::over(Look::bar, open ? 0x30 : 0x20));
        const QPoint o(r.x() + 4, 12);
        switch (c.kind) {
        case Chevron: p.drawPixmap(r.x() + 6, 14, Labw10::symbol(QStringLiteral("chevron-up"), 12, Qt::white, dpr)); break;
        case Program: if (c.item) p.drawPixmap(o, Look::pixmap(c.item->icon, 16, dpr)); break;
        case BluetoothIcon: p.drawPixmap(o, Labw10::symbol(QStringLiteral("bluetooth"), 16, Bluetooth::instance()->enabled() ? QColor(Qt::white) : QColor(0x80, 0x80, 0x80), dpr)); break;
        case BatteryIcon: p.drawPixmap(r.x() + 2, 10, Labw10::symbol(Battery::instance()->symbol(), 20, Qt::white, dpr)); break;
        case NetworkIcon: p.drawPixmap(o, Look::shellIcon(Network::instance()->icon(), 16, dpr)); break;
        case VolumeIcon: p.drawPixmap(o, Look::shellIcon(Audio::instance()->icon(), 16, dpr)); break;
        }
    }
}

void TrayArea::mouseMoveEvent(QMouseEvent *e)
{
    const int i = at(int(e->position().x()));
    if (std::exchange(m_hover, i) != i)
        update();
}

void TrayArea::mousePressEvent(QMouseEvent *e)
{
    const int i = at(int(e->position().x()));
    if (i < 0)
        return;
    const Cell c = m_cells[i];
    const int x = mapTo(window(), QPoint(i * Look::trayCell, 0)).x();
    Shell *shell = Shell::instance();
    if (c.kind == Program) {
        Flyout::dismissAll();
        if (!c.item)
            return;
        if (e->button() == Qt::RightButton || (e->button() == Qt::LeftButton && c.item->menuOnly()))
            c.item->showMenu(this, x);
        else if (e->button() == Qt::MiddleButton)
            c.item->middleClick(e->globalPosition().toPoint());
        else
            c.item->activate(e->globalPosition().toPoint());
        return;
    }
    if (c.kind == VolumeIcon && e->button() == Qt::MiddleButton) {
        Audio::instance()->setMuted(!Audio::instance()->muted());
        return;
    }
    if (e->button() != Qt::LeftButton) {
        e->ignore(); // the taskbar's own menu
        return;
    }
    switch (c.kind) {
    case Chevron: shell->toggle(Shell::Overflow, screen(), x + Look::trayCell / 2); break;
    case BluetoothIcon: shell->toggle(Shell::BluetoothList, screen()); break;
    case BatteryIcon: shell->toggle(Shell::BatteryInfo, screen()); break;
    case NetworkIcon: shell->toggle(Shell::NetworkList, screen()); break;
    case VolumeIcon: shell->toggle(Shell::Volume, screen()); break;
    default: break;
    }
}

void TrayArea::wheelEvent(QWheelEvent *e)
{
    const int i = at(int(e->position().x()));
    const int d = e->angleDelta().y();
    if (i < 0 || !d)
        return;
    if (m_cells[i].kind == VolumeIcon)
        Audio::instance()->setPercent(Audio::instance()->percent() + (d > 0 ? 2 : -2));
    else if (m_cells[i].kind == Program && m_cells[i].item)
        m_cells[i].item->scroll(d);
}

bool TrayArea::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        const QPoint pointer = static_cast<QHelpEvent *>(e)->pos();
        const int i = at(pointer.x());
        QString t;
        if (i >= 0) {
            switch (m_cells[i].kind) {
            case Chevron: t = tr("Show hidden icons"); break;
            case Program: t = m_cells[i].item ? m_cells[i].item->tip : QString(); break;
            case BluetoothIcon: t = Bluetooth::instance()->enabled() ? tr("Bluetooth") : tr("Bluetooth: Off"); break;
            case BatteryIcon: t = QStringLiteral("%1% %2").arg(Battery::instance()->percent()).arg(Battery::instance()->summary()); break;
            case NetworkIcon: t = Network::instance()->summary(); break;
            case VolumeIcon: t = Audio::instance()->muted() ? tr("Speakers: Muted") : tr("Speakers: %1%").arg(Audio::instance()->percent()); break;
            }
        }
        Look::tip(this, pointer, QRect(i * Look::trayCell, 0, Look::trayCell, height()), t);
        return true;
    }
    return QWidget::event(e);
}

// -------------------------------------------------------------------------------------------------

static constexpr int cell = 40;

TrayOverflow::TrayOverflow()
{
    setMouseTracking(true);
    connect(Tray::instance(), &Tray::changed, this, [this] { updateGeometry(); update(); });
}

QSize TrayOverflow::sizeHint() const
{
    const int n = qMax(1, int(hiddenItems().size())), cols = qMin(n, 4);
    return {cols * cell, (n + cols - 1) / cols * cell};
}

void TrayOverflow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0x2b, 0x2b, 0x2b));
    const auto l = hiddenItems();
    for (int i = 0; i < l.size(); ++i) {
        const QRect r(i % 4 * cell, i / 4 * cell, cell, cell);
        if (r.contains(m_mouse))
            p.fillRect(r, QColor(0x41, 0x41, 0x41));
        p.drawPixmap(r.x() + 12, r.y() + 12, Look::pixmap(l[i]->icon, 16, devicePixelRatioF()));
    }
}

void TrayOverflow::mouseMoveEvent(QMouseEvent *e) { m_mouse = e->position().toPoint(); update(); }

bool TrayOverflow::event(QEvent *e)
{
    if (e->type() != QEvent::ToolTip)
        return QWidget::event(e);
    const QPoint pos = static_cast<QHelpEvent *>(e)->pos();
    const int column = pos.x() / cell, row = pos.y() / cell;
    const TrayItem *i = hiddenItems().value(row * 4 + column);
    Look::tip(this, pos, QRect(column * cell, row * cell, cell, cell), i ? i->tip : QString());
    return true;
}

void TrayOverflow::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    TrayItem *i = hiddenItems().value(pos.y() / cell * 4 + pos.x() / cell);
    if (!i)
        return;
    if (e->button() == Qt::RightButton || i->menuOnly()) {
        const QPoint corner = mapTo(window(), QPoint(pos.x() / cell * cell, 0));
        i->showMenu(this, corner.x(), corner.y());
        if (QMenu *m = i->menu()) // the popup goes away together with the menu
            connect(m, &QMenu::aboutToHide, this, [] { Flyout::dismissAll(); }, Qt::ConnectionType(Qt::SingleShotConnection | Qt::QueuedConnection));
    } else {
        i->activate(e->globalPosition().toPoint());
        Flyout::dismissAll();
    }
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "bluetooth.h"
#include "common/data.h"
#include "look.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QRandomGenerator>
#include <QWheelEvent>
#include <linux/rfkill.h>

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

static const auto bluez = QStringLiteral("org.bluez"), adapterInterface = QStringLiteral("org.bluez.Adapter1"), deviceInterface = QStringLiteral("org.bluez.Device1"),
                  properties = QStringLiteral("org.freedesktop.DBus.Properties"), manager = QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                  agentPath = QStringLiteral("/org/labw10/BluetoothAgent");

// BlueZ asks this object while two devices pair. Only pairing that was started here is accepted.
class BluetoothAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")
public:
    explicit BluetoothAgent(Bluetooth *b) : QObject(b), m_bluetooth(b) {}

public Q_SLOTS:
    Q_SCRIPTABLE void Release() {}
    Q_SCRIPTABLE void Cancel() { m_bluetooth->ask({}); }
    // Old devices want a PIN. Keyboards let the user type any, the others nearly always have 0000.
    Q_SCRIPTABLE QString RequestPinCode(const QDBusObjectPath &device)
    {
        if (!expected(device))
            return {};
        for (const BluetoothDevice &d : m_bluetooth->devices()) {
            if (d.path == device.path() && d.symbol == u"keyboard") {
                const QString pin = QString::number(QRandomGenerator::global()->bounded(100000, 1000000));
                m_bluetooth->ask({Bluetooth::Question::Type, device.path(), pin});
                return pin;
            }
        }
        return QStringLiteral("0000");
    }
    Q_SCRIPTABLE void DisplayPinCode(const QDBusObjectPath &device, const QString &code) { m_bluetooth->ask({Bluetooth::Question::Type, device.path(), code}); }
    Q_SCRIPTABLE void DisplayPasskey(const QDBusObjectPath &device, uint key, ushort) { m_bluetooth->ask({Bluetooth::Question::Type, device.path(), sixDigits(key)}); }
    Q_SCRIPTABLE void RequestConfirmation(const QDBusObjectPath &device, uint key)
    {
        if (!expected(device))
            return;
        setDelayedReply(true); // until the user has compared the codes
        m_bluetooth->m_pending = message();
        m_bluetooth->ask({Bluetooth::Question::Compare, device.path(), sixDigits(key)});
    }
    Q_SCRIPTABLE void RequestAuthorization(const QDBusObjectPath &device) { expected(device); }
    Q_SCRIPTABLE void AuthorizeService(const QDBusObjectPath &device, const QString &)
    {
        for (const BluetoothDevice &d : m_bluetooth->devices())
            if (d.path == device.path() && d.paired)
                return;
        expected(device);
    }

private:
    static QString sixDigits(uint key) { return QStringLiteral("%1").arg(key, 6, 10, QLatin1Char('0')); }
    bool expected(const QDBusObjectPath &device)
    {
        if (m_bluetooth->m_busy.contains(device.path()))
            return true;
        sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("not started on this computer"));
        return false;
    }
    Bluetooth *m_bluetooth;
};

Bluetooth *Bluetooth::instance()
{
    static auto *b = new Bluetooth;
    return b;
}

Bluetooth::Bluetooth()
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    // devices report their changes one by one
    m_later.setSingleShot(true);
    m_later.setInterval(150);
    connect(&m_later, &QTimer::timeout, this, &Bluetooth::fetch);
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.registerObject(agentPath, new BluetoothAgent(this), QDBusConnection::ExportScriptableSlots);
    auto *w = new QDBusServiceWatcher(bluez, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(w, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        m_searching = false;
        if (!now.isEmpty())
            registerAgent();
        fetch();
    });
    bus.connect(bluez, QString(), properties, QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
    // adapters and devices that come and go
    bus.connect(bluez, QStringLiteral("/"), manager, QStringLiteral("InterfacesAdded"), this, SLOT(refresh()));
    bus.connect(bluez, QStringLiteral("/"), manager, QStringLiteral("InterfacesRemoved"), this, SLOT(refresh()));
    if (bus.isConnected() && bus.interface()->isServiceRegistered(bluez))
        registerAgent();
    fetch();
}

void Bluetooth::call(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, int timeout,
                     std::function<void(const QDBusMessage &)> done)
{
    QDBusMessage m = QDBusMessage::createMethodCall(bluez, path, interface, method);
    m.setArguments(arguments);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, timeout), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, done] {
        w->deleteLater();
        if (done)
            done(w->reply());
    });
}

void Bluetooth::registerAgent()
{
    const auto agents = QStringLiteral("org.bluez.AgentManager1"), root = QStringLiteral("/org/bluez");
    const QVariant path = QVariant::fromValue(QDBusObjectPath(agentPath));
    call(root, agents, QStringLiteral("RegisterAgent"), {path, QStringLiteral("DisplayYesNo")}, 5000, [=, this](const QDBusMessage &) {
        call(root, agents, QStringLiteral("RequestDefaultAgent"), {path}, 5000, nullptr);
    });
}

static QString symbolFor(const QString &icon)
{
    if (icon.contains(u"head")) return QStringLiteral("headphones");
    if (icon.startsWith(u"audio") || icon.contains(u"multimedia")) return QStringLiteral("speaker");
    if (icon.contains(u"mouse") || icon.contains(u"tablet")) return QStringLiteral("mouse");
    if (icon.contains(u"keyboard")) return QStringLiteral("keyboard");
    if (icon.contains(u"gaming")) return QStringLiteral("gamepad");
    if (icon.contains(u"phone")) return QStringLiteral("phone");
    if (icon.contains(u"computer")) return QStringLiteral("computer");
    return QStringLiteral("bluetooth");
}

void Bluetooth::refresh() { m_later.start(); }

void Bluetooth::propertiesChanged(const QString &interface, const QVariantMap &values, const QStringList &)
{
    if (interface == adapterInterface && values.contains(QStringLiteral("Powered")))
        return fetch();
    if (interface == deviceInterface)
        for (const char *key : {"Connected", "Paired", "Name", "Alias", "Icon"})
            if (values.contains(QLatin1StringView(key)))
                return refresh();
}

// The system has a switch for every wireless device and remembers it over a restart. BlueZ does not, it starts each time with all
// adapters switched on.
static bool isBlocked()
{
    const QDir all(QStringLiteral("/sys/class/rfkill"));
    for (const QString &name : all.entryList({QStringLiteral("rfkill*")})) {
        const auto read = [&](const char *what) {
            QFile f(all.filePath(name) + u'/' + QLatin1StringView(what));
            return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
        };
        if (read("type") == "bluetooth" && read("soft") == "1")
            return true;
    }
    return false;
}

static void setBlocked(bool on, const QString &adapter)
{
    rfkill_event e = {};
    e.type = RFKILL_TYPE_BLUETOOTH;
    e.op = RFKILL_OP_CHANGE_ALL; // also undoes a key and airplane mode
    if (on) { // Only the switch of the adapter itself. Some laptops have another one that makes the adapter disappear.
        const QStringList own = QDir(QStringLiteral("/sys/class/bluetooth/") + adapter.section(u'/', -1)).entryList({QStringLiteral("rfkill*")});
        if (own.isEmpty())
            return;
        e.op = RFKILL_OP_CHANGE;
        e.idx = QStringView(own.first()).sliced(6).toUInt();
        e.soft = 1;
    }
    if (QFile f(QStringLiteral("/dev/rfkill")); !f.open(QIODevice::WriteOnly | QIODevice::Unbuffered) || f.write(reinterpret_cast<const char *>(&e), RFKILL_EVENT_SIZE_V1) < 0)
        qWarning("Bluetooth: /dev/rfkill: %s", qPrintable(f.errorString()));
}

void Bluetooth::fetch()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(bluez)) { // asking would start the service
        m_adapter.clear();
        m_devices.clear();
        m_powered = false;
        m_blocked = isBlocked();
        Q_EMIT changed();
        return;
    }
    call(QStringLiteral("/"), manager, QStringLiteral("GetManagedObjects"), {}, 5000, [this](const QDBusMessage &m) {
        const Objects objects = m.type() == QDBusMessage::ReplyMessage ? qdbus_cast<Objects>(m.arguments().value(0)) : Objects();
        m_adapter.clear();
        m_powered = false;
        for (auto it = objects.cbegin(); it != objects.cend() && m_adapter.isEmpty(); ++it) {
            if (const auto a = it->constFind(adapterInterface); a != it->cend()) {
                m_adapter = it.key().path();
                m_powered = a->value(QStringLiteral("Powered")).toBool();
            }
        }
        m_blocked = m_adapter.isEmpty() && isBlocked();
        m_devices.clear();
        for (auto it = objects.cbegin(); it != objects.cend() && m_powered; ++it) {
            const auto d = it->constFind(deviceInterface);
            if (d == it->cend() || !it.key().path().startsWith(m_adapter + u'/'))
                continue;
            BluetoothDevice n;
            n.path = it.key().path();
            n.paired = d->value(QStringLiteral("Paired")).toBool();
            n.connected = d->value(QStringLiteral("Connected")).toBool();
            n.name = d->value(QStringLiteral("Alias")).toString();
            // things without a name are of no use to the user
            if (!n.paired && !d->contains(QStringLiteral("Name")))
                continue;
            n.symbol = symbolFor(d->value(QStringLiteral("Icon")).toString());
            n.busy = m_busy.contains(n.path);
            if (n.connected)
                m_errors.remove(n.path); // it worked after all
            n.error = m_errors.value(n.path);
            m_devices.append(n);
        }
        std::stable_sort(m_devices.begin(), m_devices.end(), [](const BluetoothDevice &a, const BluetoothDevice &b) {
            return std::tuple(!a.paired, !a.connected, a.name.toLower()) < std::tuple(!b.paired, !b.connected, b.name.toLower());
        });
        if (!m_powered)
            m_searching = false;
        search(m_search);
        Q_EMIT changed();
    });
}

void Bluetooth::search(bool on)
{
    m_search = on;
    const bool now = on && enabled();
    if (now == m_searching || !available())
        return;
    m_searching = now;
    call(m_adapter, adapterInterface, now ? QStringLiteral("StartDiscovery") : QStringLiteral("StopDiscovery"), {}, 5000, nullptr);
}

void Bluetooth::finish(const QString &device, const QString &error)
{
    m_busy.remove(device);
    if (error.isEmpty())
        m_errors.remove(device);
    else
        m_errors.insert(device, error);
    if (m_question.device == device)
        m_question = {};
    fetch();
}

void Bluetooth::connectTo(const QString &device)
{
    if (m_busy.contains(device))
        return;
    m_busy.insert(device);
    m_errors.remove(device);
    const bool paired = std::any_of(m_devices.cbegin(), m_devices.cend(), [&](const BluetoothDevice &d) { return d.path == device && d.paired; });
    fetch();
    if (paired)
        return connectPaired(device);
    call(device, deviceInterface, QStringLiteral("Pair"), {}, 90000, [this, device](const QDBusMessage &m) {
        const QString error = m.type() == QDBusMessage::ErrorMessage ? m.errorName().section(u'.', -1) : QString();
        if (!error.isEmpty() && error != u"AlreadyExists")
            return finish(device, error.startsWith(u"Authentication") ? tr("Pairing did not work") : tr("Can't pair. Is the device ready?"));
        // lets the device connect by itself the next time it is switched on
        call(device, properties, QStringLiteral("Set"), {deviceInterface, QStringLiteral("Trusted"), QVariant::fromValue(QDBusVariant(true))}, 5000, nullptr);
        connectPaired(device);
    });
}

void Bluetooth::connectPaired(const QString &device)
{
    call(device, deviceInterface, QStringLiteral("Connect"), {}, 40000, [this, device](const QDBusMessage &m) {
        const bool failed = m.type() == QDBusMessage::ErrorMessage && !m.errorName().endsWith(u"AlreadyConnected");
        finish(device, failed ? tr("Can't connect. Is it switched on?") : QString());
    });
}

void Bluetooth::disconnectFrom(const QString &device)
{
    call(device, deviceInterface, QStringLiteral("Disconnect"), {}, 15000, [this, device](const QDBusMessage &) { finish(device); });
}

void Bluetooth::forget(const QString &device)
{
    call(m_adapter, adapterInterface, QStringLiteral("RemoveDevice"), {QVariant::fromValue(QDBusObjectPath(device))}, 15000, [this, device](const QDBusMessage &) { finish(device); });
}

void Bluetooth::answer(bool yes)
{
    if (m_question.kind == Question::Compare)
        QDBusConnection::systemBus().send(yes ? m_pending.createReply() : m_pending.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("the codes differ")));
    ask({});
}

void Bluetooth::setEnabled(bool on)
{
    if (!available())
        return;
    m_tries = on ? 10 : 0;
    if (!on)
        return setPowered(false);
    setBlocked(false, m_adapter);
    start();
}

// Right after the block is gone, the adapter may still be away or busy.
void Bluetooth::start()
{
    if (m_powered || !m_tries) {
        m_tries = 0;
        return;
    }
    --m_tries;
    if (!m_adapter.isEmpty())
        setPowered(true);
    QTimer::singleShot(500, this, &Bluetooth::start);
}

void Bluetooth::setPowered(bool on)
{
    call(m_adapter, properties, QStringLiteral("Set"), {adapterInterface, QStringLiteral("Powered"), QVariant::fromValue(QDBusVariant(on))}, 10000, [this, on](const QDBusMessage &m) {
        if (m.type() == QDBusMessage::ErrorMessage && !m_tries)
            qWarning("Bluetooth: %s", qPrintable(m.errorMessage()));
        if (!on && !m_tries) // not if it was switched on again meanwhile
            setBlocked(true, m_adapter);
        fetch();
    });
}

// -------------------------------------------------------------------------------------------------

static constexpr int rowHeight = 54, statusExtra = 14, openExtra = 48, least = 120, most = 440, footer = 76;
static QRect tileRect(int y) { return {4, y + 8, Look::switchWidth, Look::switchHeight}; }

BluetoothPanel::BluetoothPanel()
{
    setMouseTracking(true);
    connect(m_bar, &OverlayBar::moved, this, &BluetoothPanel::place);
    connect(m_bar, &OverlayBar::entered, this, [this] { m_mouse = {-1, -1}; update(); });
    connect(Bluetooth::instance(), &Bluetooth::changed, this, &BluetoothPanel::place);
    place();
}

void BluetoothPanel::reset()
{
    m_open.clear();
    m_bar->setValue(0);
    place();
}

QStringList BluetoothPanel::buttons(const Row &r) const
{
    const auto &q = Bluetooth::instance()->question();
    if (q.device == r.device.path && q.kind == Bluetooth::Question::Compare)
        return {tr("No"), tr("Yes")};
    if (r.device.busy)
        return {};
    if (!r.device.paired)
        return {tr("Pair")};
    return {r.device.connected ? tr("Disconnect") : tr("Connect"), tr("Remove")};
}

void BluetoothPanel::place()
{
    const auto &q = Bluetooth::instance()->question();
    if (q.kind != Bluetooth::Question::None)
        m_open = q.device; // a question must be seen
    m_rows.clear();
    int y = 6 - m_bar->value();
    for (const BluetoothDevice &d : Bluetooth::instance()->devices()) {
        const bool open = d.path == m_open, status = open || d.connected || d.busy || !d.error.isEmpty();
        if (!m_rows.isEmpty() && m_rows.last().device.paired && !d.paired)
            y += 13; // room for the line between known and new devices
        const Row r{d, {}};
        m_rows.append(r);
        m_rows.last().rect = QRect(0, y, width(), rowHeight + (status ? statusExtra : 0) + (open && !buttons(r).isEmpty() ? openExtra : 0));
        y += m_rows.last().rect.height();
    }
    m_total = y + m_bar->value();
    updateGeometry();
    update();
    m_bar->setNumbers(m_total + 6, {0, 0, width(), listHeight()});
}

int BluetoothPanel::listHeight() const { return qBound(least, m_total + 6, most); }
QSize BluetoothPanel::sizeHint() const { return {360, listHeight() + footer}; }
QRect BluetoothPanel::button(const Row &r, int i) const { return {width() - 12 - (i + 1) * 130 - i * 4, r.rect.bottom() - 42, 130, 32}; }

void BluetoothPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const qreal dpr = devicePixelRatioF();
    const Bluetooth *b = Bluetooth::instance();
    const auto &q = b->question();
    QFont name = Labw10::uiFont(), big = name;
    name.setPixelSize(14);
    big.setPixelSize(15);
    const QColor grey(0xa5, 0xa5, 0xa5);

    p.setClipRect(0, 0, width(), listHeight());
    if (m_rows.isEmpty()) {
        p.setFont(big);
        p.setPen(grey);
        Look::text(p, QRect(0, 0, width(), listHeight()), Qt::AlignHCenter,
                   !b->available() ? tr("This computer has no Bluetooth") : !b->enabled() ? tr("Bluetooth is off") : tr("Looking for devices..."));
    }
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows[i];
        const BluetoothDevice &d = r.device;
        const bool open = d.path == m_open, status = open || d.connected || d.busy || !d.error.isEmpty();
        if (i > 0 && m_rows[i - 1].device.paired && !d.paired)
            p.fillRect(12, r.rect.y() - 7, width() - 24, 1, Look::flyoutLine);
        if (open)
            p.fillRect(r.rect, Labw10::accent().darker(150));
        else if (r.rect.contains(m_mouse) && m_mouse.y() < listHeight())
            p.fillRect(r.rect, Look::over(Look::flyout, 0x20));
        const int top = r.rect.y();
        p.drawPixmap(14, top + (status ? 24 : 17), Labw10::symbol(d.symbol, 20, Qt::white, dpr));
        p.setFont(name);
        p.setPen(Qt::white);
        Look::text(p, QRect(48, top + (status ? 12 : 16), width() - 60, 20), Qt::AlignLeft, p.fontMetrics().elidedText(d.name, Qt::ElideRight, width() - 60));
        if (status) {
            const bool mine = q.device == d.path;
            const QString s = mine && q.kind == Bluetooth::Question::Compare ? tr("Does the device show %1?").arg(q.code)
                : mine && q.kind == Bluetooth::Question::Type               ? tr("Type %1 on it, then press Enter").arg(q.code)
                : d.busy                                                    ? (d.paired ? tr("Connecting...") : tr("Pairing..."))
                : !d.error.isEmpty()                                        ? d.error
                : d.connected                                               ? tr("Connected")
                : d.paired                                                  ? tr("Paired")
                                                                            : tr("Not paired");
            p.setFont(big);
            p.setPen(mine ? QColor(Qt::white) : open ? QColor(0xd0, 0xd0, 0xd0) : grey);
            Look::text(p, QRect(48, top + 33, width() - 60, 21), Qt::AlignLeft, p.fontMetrics().elidedText(s, Qt::ElideRight, width() - 60));
        }
        const QStringList names = open ? buttons(r) : QStringList();
        for (int k = 0; k < names.size(); ++k) {
            const QRect at = button(r, k);
            p.fillRect(at, QColor(255, 255, 255, at.contains(m_mouse) ? 0x55 : 0x33));
            p.setPen(Qt::white);
            p.setFont(big);
            Look::text(p, at, Qt::AlignHCenter, names[k]);
        }
    }
    p.setClipping(false);
    Look::switchTile(p, tileRect(listHeight()), QStringLiteral("bluetooth"), tr("Bluetooth"), b->available(), b->enabled(), m_mouse);
    QFont small = name;
    small.setPixelSize(12);
    Look::paragraph((p.setPen(grey), &p), small, QRect(104, listHeight() + 8, width() - 116, Look::switchHeight),
                    b->enabled() ? tr("To add a device, make it visible first. Often that means holding its Bluetooth button.") : QString(), 3, Qt::AlignVCenter);
}

void BluetoothPanel::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    Bluetooth *b = Bluetooth::instance();
    if (pos.y() >= listHeight()) {
        if (tileRect(listHeight()).contains(pos))
            b->setEnabled(!b->enabled());
        return;
    }
    for (const Row &row : std::as_const(m_rows)) {
        if (!row.rect.contains(pos))
            continue;
        const Row r = row;
        const QString path = r.device.path;
        if (path != m_open) {
            m_open = path;
            return place();
        }
        const qsizetype n = buttons(r).size();
        const int hit = n > 0 && button(r, 0).contains(pos) ? 0 : n > 1 && button(r, 1).contains(pos) ? 1 : -1;
        if (hit < 0)
            return;
        if (b->question().device == path && b->question().kind == Bluetooth::Question::Compare)
            b->answer(hit == 1);
        else if (hit == 1)
            b->forget(path);
        else if (r.device.connected)
            b->disconnectFrom(path);
        else
            b->connectTo(path);
        return;
    }
}

void BluetoothPanel::mouseMoveEvent(QMouseEvent *e) { m_mouse = e->position().toPoint(); update(); }

void BluetoothPanel::wheelEvent(QWheelEvent *e) { m_bar->wheel(e); }

#include "bluetooth.moc"

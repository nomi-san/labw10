// SPDX-License-Identifier: GPL-2.0-only
#include "network.h"
#include "apps.h"
#include "bluetooth.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"

#include <NetworkManagerQt/AccessPoint>
#include <NetworkManagerQt/ActiveConnection>
#include <NetworkManagerQt/Connection>
#include <NetworkManagerQt/ConnectionSettings>
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/Settings>
#include <NetworkManagerQt/WirelessDevice>
#include <NetworkManagerQt/WirelessSetting>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QLineEdit>
#include <QPainter>
#include <QUuid>
#include <QWheelEvent>

namespace NM = NetworkManager;

static bool limited()
{
    const auto c = NM::connectivity();
    return c == NM::NoConnectivity || c == NM::Portal || c == NM::Limited;
}

// A card that offers its own network (a hotspot) is not a way to connect.
static NM::WirelessDevice::Ptr station(const NM::Device::Ptr &d)
{
    auto w = d.objectCast<NM::WirelessDevice>();
    return w && w->mode() != NM::WirelessDevice::ApMode ? w : NM::WirelessDevice::Ptr();
}

static int bars(int strength) { return strength >= 80 ? 4 : strength >= 55 ? 3 : strength >= 30 ? 2 : strength >= 10 ? 1 : 0; }

Network *Network::instance()
{
    static auto *n = new Network;
    return n;
}

bool Network::available() { return !NM::version().isEmpty(); }

Network::Network()
{
    // NetworkManager reports a change in many small steps
    m_later.setSingleShot(true);
    m_later.setInterval(120);
    connect(&m_later, &QTimer::timeout, this, &Network::changed);
    const auto poke = [this] { m_later.start(); };
    const auto devices = [this] { watchDevices(); m_later.start(); };
    auto *n = NM::notifier();
    connect(n, &NM::Notifier::statusChanged, this, poke);
    connect(n, &NM::Notifier::connectivityChanged, this, poke);
    connect(n, &NM::Notifier::activeConnectionsChanged, this, poke);
    connect(n, &NM::Notifier::wirelessEnabledChanged, this, poke);
    connect(n, &NM::Notifier::deviceAdded, this, devices);
    connect(n, &NM::Notifier::deviceRemoved, this, devices);
    connect(n, &NM::Notifier::serviceAppeared, this, devices);
    connect(n, &NM::Notifier::serviceDisappeared, this, devices);
    watchDevices();
}

void Network::watchDevices()
{
    for (const NM::Device::Ptr &d : NM::networkInterfaces()) {
        disconnect(d.data(), nullptr, this, nullptr);
        connect(d.data(), &NM::Device::stateChanged, this, [this] { m_later.start(); });
        if (auto w = d.objectCast<NM::WirelessDevice>()) {
            disconnect(w.data(), nullptr, this, nullptr);
            connect(w.data(), &NM::Device::stateChanged, this, [this] { m_later.start(); });
            connect(w.data(), &NM::WirelessDevice::networkAppeared, this, [this] { m_later.start(); });
            connect(w.data(), &NM::WirelessDevice::networkDisappeared, this, [this] { m_later.start(); });
            connect(w.data(), &NM::WirelessDevice::activeAccessPointChanged, this, [this] { m_later.start(); });
        }
    }
}

QString Network::icon() const
{
    bool wired = false, wifi = false, networks = false;
    int strength = -1;
    for (const NM::Device::Ptr &d : NM::networkInterfaces()) {
        const bool up = d->state() == NM::Device::Activated;
        if (d->type() == NM::Device::Ethernet)
            wired |= up;
        if (auto w = station(d)) {
            wifi = true;
            networks |= !w->networks().isEmpty();
            if (up)
                strength = w->activeAccessPoint() ? w->activeAccessPoint()->signalStrength() : 0;
        }
    }
    if (wired)
        return limited() ? QStringLiteral("net-ethernet-limited") : QStringLiteral("net-ethernet");
    if (strength >= 0)
        return (limited() ? QStringLiteral("net-wifi-limited-%1") : QStringLiteral("net-wifi-%1")).arg(bars(strength));
    if (wifi)
        return !NM::isWirelessEnabled() ? QStringLiteral("net-airplane") : networks ? QStringLiteral("net-wifi-available") : QStringLiteral("net-wifi-off");
    return QStringLiteral("net-ethernet-off");
}

QString Network::summary() const
{
    const auto c = NM::primaryConnection();
    if (!c)
        return tr("Not connected");
    return c->id() + u'\n' + (limited() ? tr("No internet access") : tr("Internet access"));
}

// -------------------------------------------------------------------------------------------------

// A cable has a taller row with a line below it. With Wi-Fi the popup always has the same height.
static constexpr int cableHeight = 84, rowHeight = 54, statusExtra = 14, openExtra = 48, askExtra = 88, footer = 58, tileWidth = 85, tileHeight = 64, wifiHeight = 582;

// y is where the list ends
static QRect linkRect(int y) { return {12, y + 6, 260, 24}; }
enum Tile { WifiTile, BluetoothTile };
static QRect tileRect(int y, Tile t) { return {4 + t * (tileWidth + 4), y + footer, tileWidth, tileHeight}; }

NetworkPanel::NetworkPanel() : m_password(new QLineEdit(this))
{
    setMouseTracking(true);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setStyleSheet(QStringLiteral("QLineEdit { background: #000; color: #fff; border: 2px solid #8a8a8a; padding: 4px; } QLineEdit:focus { border-color: %1; }").arg(Labw10::accent().name()));
    m_password->hide();
    connect(m_password, &QLineEdit::returnPressed, this, [this] {
        for (const Row &r : std::as_const(m_rows))
            if (r.ssid == m_open && r.wifi)
                return connectTo(r, m_password->text());
    });
    connect(Network::instance(), &Network::changed, this, &NetworkPanel::refresh);
    connect(Bluetooth::instance(), &Bluetooth::changed, this, qOverload<>(&QWidget::update));
    refresh();
}

void NetworkPanel::reset()
{
    m_open.clear();
    m_asking = false;
    m_error.clear();
    m_scroll = 0;
    for (const NM::Device::Ptr &d : NM::networkInterfaces())
        if (auto w = d.objectCast<NM::WirelessDevice>())
            w->requestScan();
    refresh();
}

static QString stateText(NM::Device::State s)
{
    switch (s) {
    case NM::Device::Activated: return limited() ? QObject::tr("No internet") : QObject::tr("Connected");
    case NM::Device::NeedAuth: return QObject::tr("Password needed");
    case NM::Device::Preparing: case NM::Device::ConfiguringHardware: case NM::Device::ConfiguringIp: case NM::Device::CheckingIp:
    case NM::Device::WaitingForSecondaries: return QObject::tr("Connecting...");
    case NM::Device::Deactivating: return QObject::tr("Disconnecting...");
    case NM::Device::Unavailable: return QObject::tr("Cable unplugged");
    case NM::Device::Unmanaged: return QObject::tr("Not managed here");
    default: return QObject::tr("Not connected");
    }
}

void NetworkPanel::refresh()
{
    m_rows.clear();
    QHash<QString, QString> saved; // SSID -> connection
    for (const NM::Connection::Ptr &c : NM::listConnections())
        if (auto w = c->settings()->setting(NM::Setting::Wireless).dynamicCast<NM::WirelessSetting>(); w && w->mode() != NM::WirelessSetting::Ap)
            saved.insert(QString::fromUtf8(w->ssid()), c->path());

    QList<Row> wifi;
    for (const NM::Device::Ptr &d : NM::networkInterfaces()) {
        const bool up = d->state() == NM::Device::Activated;
        if (d->type() == NM::Device::Ethernet) {
            Row r;
            r.icon = up ? (limited() ? QStringLiteral("net-ethernet-limited") : QStringLiteral("net-ethernet")) : QStringLiteral("net-ethernet-off");
            r.name = d->activeConnection() ? d->activeConnection()->id() : d->interfaceName();
            r.status = stateText(d->state());
            r.ssid = d->interfaceName();
            r.device = d->uni();
            r.connected = up;
            m_rows.append(r);
        } else if (auto w = station(d)) {
            connect(w.data(), &NM::Device::stateChanged, this, &NetworkPanel::deviceChanged, Qt::UniqueConnection);
            const QString active = w->activeAccessPoint() ? w->activeAccessPoint()->ssid() : QString();
            for (const NM::WirelessNetwork::Ptr &n : w->networks()) {
                const NM::AccessPoint::Ptr ap = n->referenceAccessPoint();
                if (!ap || n->ssid().isEmpty())
                    continue;
                Row r;
                r.wifi = true;
                r.ssid = r.name = n->ssid();
                r.strength = n->signalStrength();
                r.secure = ap->capabilities().testFlag(NM::AccessPoint::Privacy) || ap->wpaFlags() || ap->rsnFlags();
                r.device = d->uni();
                r.accessPoint = ap->uni();
                r.saved = saved.value(r.ssid);
                const bool mine = r.ssid == active;
                r.connected = mine && up;
                r.busy = mine && !up;
                r.active = mine && d->activeConnection() ? d->activeConnection()->path() : QString();
                r.icon = QStringLiteral("net-wifi-%1").arg(bars(r.strength));
                r.status = mine ? stateText(d->state()) + (r.connected && r.secure && !limited() ? tr(", secured") : QString())
                                : r.secure ? tr("Secured") : tr("Open");
                wifi.append(r);
            }
        }
    }
    std::sort(wifi.begin(), wifi.end(), [](const Row &a, const Row &b) { return std::tuple(!(a.connected || a.busy), -bars(a.strength), a.name.toLower()) < std::tuple(!(b.connected || b.busy), -bars(b.strength), b.name.toLower()); });
    m_rows += wifi;
    place();
}

static bool hasWifi()
{
    for (const NM::Device::Ptr &d : NM::networkInterfaces())
        if (d->type() == NM::Device::Wifi)
            return true;
    return false;
}

void NetworkPanel::place()
{
    const bool cable = !m_rows.isEmpty() && !m_rows.first().wifi;
    int y = (cable ? 0 : 6) - m_scroll;
    bool ask = false;
    for (Row &r : m_rows) {
        const bool open = r.wifi && r.ssid == m_open;
        r.rect = QRect(0, y, width(), !r.wifi ? cableHeight : rowHeight + (open ? statusExtra + (m_asking ? askExtra : openExtra) : r.connected || r.busy ? statusExtra : 0));
        if (open && m_asking) {
            m_password->setGeometry(48, y + rowHeight + statusExtra - 4, width() - 60, 32);
            ask = r.rect.top() >= 0;
        }
        y += r.rect.height();
    }
    m_total = y + m_scroll;
    m_password->setEnabled(ask); // a hidden field must not collect what is typed
    if (m_password->isVisible() != ask)
        m_password->setVisible(ask);
    updateGeometry();
    update();
}

int NetworkPanel::listHeight() const { return hasWifi() ? wifiHeight - footer - tileHeight - 4 : qBound(cableHeight, m_total, 520); }
QSize NetworkPanel::sizeHint() const { return {360, listHeight() + footer + tileHeight + 4}; }

QRect NetworkPanel::button(const Row &r, int i) const { return {width() - 12 - (i + 1) * 130 - i * 4, r.rect.bottom() - 42, 130, 32}; }

void NetworkPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const qreal dpr = devicePixelRatioF();
    QFont big = Labw10::uiFont(), small = Labw10::uiFont();
    QFont name = big;
    big.setPixelSize(15);
    name.setPixelSize(14);
    small.setPixelSize(12);

    p.setClipRect(0, 0, width(), listHeight());
    if (!Network::available() || m_rows.isEmpty()) {
        p.setFont(big);
        p.setPen(QColor(0xc8, 0xc8, 0xc8));
        Look::text(p, QRect(0, 0, width(), listHeight()), Qt::AlignHCenter, Network::available() ? tr("No networks found") : tr("NetworkManager is not running"));
    }
    for (const Row &r : std::as_const(m_rows)) {
        const bool open = r.wifi && r.ssid == m_open, hover = r.rect.contains(m_mouse) && m_mouse.y() < listHeight();
        if (open)
            p.fillRect(r.rect, Labw10::accent().darker(150));
        else if (hover)
            p.fillRect(r.rect, Look::over(Look::flyout, 0x20));
        const int top = r.rect.y();
        const bool status = !r.wifi || r.connected || r.busy || open; // other networks show only their name
        if (!r.wifi) {
            p.drawPixmap(11, top + 16, Look::shellIcon(r.icon, 28, dpr));
        } else {
            p.drawPixmap(12, top + (status ? 21 : 16), Look::shellIcon(r.icon, 24, dpr));
            if (r.secure)
                p.drawPixmap(11, top + (status ? 17 : 12), Labw10::symbol(QStringLiteral("lock"), 10, Qt::white, dpr));
        }
        const int left = r.wifi ? 48 : 50, space = width() - left - 12;
        p.setFont(name);
        p.setPen(Qt::white);
        Look::text(p, QRect(left, top + (!r.wifi ? 16 : status ? 12 : 16), space, 20), Qt::AlignLeft, p.fontMetrics().elidedText(r.name, Qt::ElideRight, space));
        if (status) {
            p.setFont(big);
            p.setPen(QColor(0xa5, 0xa5, 0xa5));
            Look::text(p, QRect(left, top + (!r.wifi ? 36 : 33), space, 21), Qt::AlignLeft, p.fontMetrics().elidedText(open && !m_error.isEmpty() ? m_error : r.status, Qt::ElideRight, space));
        }
        if (!r.wifi && &r != &m_rows.last())
            p.fillRect(12, top + 78, width() - 24, 1, Look::flyoutLine);
        if (!open)
            continue;
        QStringList buttons;
        if (m_asking)
            buttons = {tr("Cancel"), tr("Next")};
        else
            buttons = {r.connected || r.busy ? tr("Disconnect") : tr("Connect")};
        for (int i = 0; i < buttons.size(); ++i) {
            const QRect b = button(r, i);
            p.fillRect(b, QColor(255, 255, 255, b.contains(m_mouse) ? 0x55 : 0x33));
            p.setPen(Qt::white);
            p.setFont(big);
            Look::text(p, b, Qt::AlignHCenter, buttons[i]);
        }
        if (!m_asking && !r.connected && !r.busy && r.saved.isEmpty()) {
            const QRect box(48, r.rect.bottom() - 35, 18, 18);
            p.fillRect(box, m_auto ? Labw10::accent() : QColor(Qt::transparent));
            p.setPen(QPen(m_auto ? Labw10::accent() : QColor(0xc0, 0xc0, 0xc0), 2));
            p.drawRect(box.adjusted(1, 1, -1, -1));
            if (m_auto)
                p.drawPixmap(box.x() + 3, box.y() + 3, Labw10::symbol(QStringLiteral("check"), 12, Qt::white, dpr));
            p.setPen(Qt::white);
            p.setFont(small);
            Look::text(p, QRect(74, box.y() - 2, 130, 22), Qt::AlignLeft, tr("Connect automatically"));
        }
    }
    p.setClipping(false);

    const int y = listHeight();
    const QRect link = linkRect(y);
    p.setFont(big);
    p.setPen(link.contains(m_mouse) ? Look::dim : Look::link);
    Look::text(p, link, Qt::AlignLeft, tr("Network settings"));
    p.setFont(small);
    p.setPen(QColor(0xa5, 0xa5, 0xa5));
    Look::text(p, QRect(12, y + 31, width() - 24, 15), Qt::AlignLeft, tr("Change settings, such as adding a connection."));
    // Switches. They are blue when on, and pale when the computer has no such device.
    const auto tile = [&](Tile which, const char *symbol, const QString &name, bool available, bool on) {
        const QRect t = tileRect(y, which);
        const QColor back = available && on ? Labw10::accent() : QColor(0x4c, 0x4c, 0x4c), ink = available ? QColor(Qt::white) : QColor(0x8c, 0x8c, 0x8c);
        p.fillRect(t, available && t.contains(m_mouse) ? Look::over(back, 0x19) : back);
        p.drawPixmap(t.x() + 4, t.y() + 8, Labw10::symbol(QLatin1StringView(symbol), 16, ink, dpr));
        p.setPen(ink);
        Look::text(p, QRect(t.x() + 4, t.y() + 45, t.width() - 8, 15), Qt::AlignLeft, name);
    };
    tile(WifiTile, "wifi-4", tr("Wi-Fi"), hasWifi(), NM::isWirelessEnabled());
    tile(BluetoothTile, "bluetooth", tr("Bluetooth"), Bluetooth::instance()->available(), Bluetooth::instance()->enabled());
}

void NetworkPanel::deviceChanged(int state)
{
    if (state == NM::Device::Activated)
        m_new.clear();
    if (state != NM::Device::Failed || m_new.isEmpty())
        return;
    // Forget the profile, or the next attempt would use the same wrong password without asking.
    if (const NM::Connection::Ptr c = NM::findConnection(std::exchange(m_new, {})))
        c->remove();
    // NetworkManager reports a wrong password in several ways, even as "network not found". The network was
    // in range a moment ago, so ask again for a password that was just typed.
    m_error = m_typed ? tr("Can't connect. Check the password.") : tr("Can't connect to this network");
    m_asking = m_typed;
    m_password->clear();
    refresh();
    if (m_asking)
        m_password->setFocus();
}

void NetworkPanel::connectTo(const Row &r, const QString &password)
{
    m_error.clear();
    const auto watch = [this](const QDBusPendingCall &call, bool created) {
        auto *w = new QDBusPendingCallWatcher(call, this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, created] {
            if (created && !w->isError())
                m_new = w->reply().arguments().value(0).value<QDBusObjectPath>().path();
            if (w->isError()) {
                m_error = tr("Can't connect to this network");
                qWarning("connecting failed: %s", qPrintable(w->error().message()));
            }
            w->deleteLater();
            refresh();
        });
    };
    if (!r.saved.isEmpty() && password.isEmpty()) {
        watch(NM::activateConnection(r.saved, r.device, r.accessPoint), false);
    } else if (r.secure && password.isEmpty()) {
        m_asking = true;
        m_password->clear();
        place();
        m_password->setFocus();
        return;
    } else {
        // Enough for home and guest networks. NetworkManager fills in the rest from the access point.
        NMVariantMapMap s;
        s[QStringLiteral("connection")] = {{QStringLiteral("id"), r.ssid}, {QStringLiteral("uuid"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                           {QStringLiteral("type"), QStringLiteral("802-11-wireless")}, {QStringLiteral("autoconnect"), m_auto}};
        s[QStringLiteral("802-11-wireless")] = {{QStringLiteral("ssid"), r.ssid.toUtf8()}};
        if (r.secure) {
            const auto ap = NM::WirelessDevice(r.device).findAccessPoint(r.accessPoint);
            const bool wpa3Only = ap && (ap->rsnFlags() & NM::AccessPoint::KeyMgmtSAE) && !(ap->rsnFlags() & NM::AccessPoint::KeyMgmtPsk);
            s[QStringLiteral("802-11-wireless-security")] = {{QStringLiteral("key-mgmt"), wpa3Only ? QStringLiteral("sae") : QStringLiteral("wpa-psk")},
                                                             {QStringLiteral("psk"), password}};
        }
        if (!r.saved.isEmpty()) // a new password replaces the old profile
            if (const NM::Connection::Ptr old = NM::findConnection(r.saved))
                old->remove();
        m_typed = r.secure;
        watch(NM::addAndActivateConnection(s, r.device, r.accessPoint), true);
    }
    m_asking = false;
    m_password->clear();
    place();
}

void NetworkPanel::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    const int y = listHeight();
    if (pos.y() >= y) {
        if (linkRect(y).contains(pos)) {
            Flyout::dismissAll();
            Apps::run(QStringLiteral("nmtui"), true);
        } else if (hasWifi() && tileRect(y, WifiTile).contains(pos)) {
            NM::setWirelessEnabled(!NM::isWirelessEnabled());
        } else if (tileRect(y, BluetoothTile).contains(pos)) {
            Bluetooth::instance()->setEnabled(!Bluetooth::instance()->enabled());
        }
        return;
    }
    for (const Row &row : std::as_const(m_rows)) {
        if (!row.rect.contains(pos) || !row.wifi)
            continue;
        const Row r = row;
        if (r.ssid != m_open) {
            m_open = r.ssid;
            m_asking = false;
            m_error.clear();
        } else if (m_asking) {
            if (button(r, 0).contains(pos))
                m_asking = false;
            else if (button(r, 1).contains(pos) && !m_password->text().isEmpty())
                return connectTo(r, m_password->text());
        } else if (button(r, 0).contains(pos)) {
            if (r.connected || r.busy)
                NM::deactivateConnection(r.active);
            else
                return connectTo(r);
        } else if (pos.y() > r.rect.y() + rowHeight + statusExtra && pos.x() < 208) {
            m_auto = !m_auto;
        }
        return place();
    }
}

void NetworkPanel::mouseMoveEvent(QMouseEvent *e) { m_mouse = e->position().toPoint(); update(); }

void NetworkPanel::wheelEvent(QWheelEvent *e)
{
    m_scroll = qBound(0, m_scroll - e->angleDelta().y() / 2, qMax(0, m_total - listHeight()));
    place();
}

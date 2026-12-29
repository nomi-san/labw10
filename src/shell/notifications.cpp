// SPDX-License-Identifier: GPL-2.0-or-later
#include "notifications.h"
#include "bluetooth.h"
#include "common/apps.h"
#include "common/backlight.h"
#include "common/battery.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/frames.h"
#include "common/nightlight.h"
#include "common/users.h"
#include "common/warmscreens.h"
#include "flyout.h"
#include "look.h"
#include "shell.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QScopeGuard>
#include <QScreen>
#include <QTextDocumentFragment>
#include <QUrl>
#include <QWindow>
#include <algorithm>
#include <utility>

Notifications *Notifications::instance()
{
    static auto *n = new Notifications;
    return n;
}

bool Notifications::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    return bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), this, QDBusConnection::ExportScriptableContents)
        && bus.registerService(QStringLiteral("org.freedesktop.Notifications"));
}

QStringList Notifications::GetCapabilities() const
{
    return {QStringLiteral("body"), QStringLiteral("actions"), QStringLiteral("icon-static"), QStringLiteral("persistence")};
}

QString Notifications::GetServerInformation(QString &vendor, QString &version, QString &spec_version) const
{
    vendor = QStringLiteral("labw10");
    version = QStringLiteral("0.1");
    spec_version = QStringLiteral("1.2");
    return QStringLiteral("labw10-shell");
}

// Raw pixels as the specification defines them: width, height, stride, alpha, bits, channels, data
static QImage imageFrom(const QVariant &v)
{
    if (v.typeId() == QMetaType::QImage) // from the shell itself
        return v.value<QImage>();
    const auto arg = v.value<QDBusArgument>();
    if (arg.currentSignature() != u"(iiibiiay)")
        return {};
    int w = 0, h = 0, stride = 0, bits = 0, channels = 0;
    bool alpha = false;
    QByteArray data;
    arg.beginStructure();
    arg >> w >> h >> stride >> alpha >> bits >> channels >> data;
    arg.endStructure();
    if (bits != 8 || (channels != 3 && channels != 4) || w <= 0 || h <= 0 || w > 4096 || h > 4096 || stride < w * channels
        || data.size() < qsizetype(stride) * (h - 1) + w * channels)
        return {};
    return QImage(reinterpret_cast<const uchar *>(data.constData()), w, h, stride, channels == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888).copy();
}

static QString plain(const QString &s)
{
    return s.contains(u'<') || s.contains(u'&') ? QTextDocumentFragment::fromHtml(QString(s).replace(u'\n', QStringLiteral("<br>"))).toPlainText() : s;
}

uint Notifications::Notify(const QString &app_name, uint replaces_id, const QString &app_icon, const QString &summary, const QString &body,
                           const QStringList &actions, const QVariantMap &hints, int expire_timeout)
{
    Note n;
    n.id = find(replaces_id) ? replaces_id : 0;
    n.app = app_name;
    n.icon = app_icon;
    n.title = plain(summary);
    n.body = plain(body);
    n.actions = actions.mid(0, actions.size() / 2 * 2);
    n.urgency = hints.value(QStringLiteral("urgency"), 1).toInt();
    n.transient = hints.value(QStringLiteral("transient")).toBool();
    n.desktopEntry = hints.value(QStringLiteral("desktop-entry")).toString();
    for (const char *key : {"image-data", "image_data", "icon_data"})
        if (n.image.isNull() && hints.contains(QLatin1StringView(key)))
            n.image = imageFrom(hints.value(QLatin1StringView(key)));
    if (n.image.isNull())
        if (const QString path = hints.value(QStringLiteral("image-path")).toString(); !path.isEmpty())
            path.contains(u'/') ? void(n.image = readPicture(path.startsWith(u"file:") ? QUrl(path).toLocalFile() : path)) : void(n.icon = path);

    return post(n, n.urgency >= 2 ? 0 : expire_timeout > 0 ? expire_timeout : 5000); // urgent messages stay until they are dismissed
}

uint Notifications::post(Note n, int timeout)
{
    if (!n.id)
        n.id = m_next++;
    n.time = QDateTime::currentDateTime();
    m_notes.removeIf([&](const Note &o) { return o.id == n.id; });
    m_notes.prepend(n);
    if (m_notes.size() > 100)
        remove(m_notes.constLast().id, Expired);
    Q_EMIT arrived(n.id, timeout);
    Q_EMIT changed();
    return n.id;
}

void Notifications::setPicture(uint id, const QByteArray &picture)
{
    for (Note &n : m_notes)
        if (n.id == id) {
            n.picture = picture;
            Q_EMIT changed();
        }
}

const Note *Notifications::find(uint id) const
{
    for (const Note &n : m_notes)
        if (n.id == id)
            return &n;
    return nullptr;
}

void Notifications::remove(uint id, Reason reason)
{
    if (!m_notes.removeIf([id](const Note &n) { return n.id == id; }))
        return;
    Q_EMIT removed(id);
    Q_EMIT NotificationClosed(id, reason);
    Q_EMIT changed();
}

void Notifications::clear()
{
    while (!m_notes.isEmpty())
        remove(m_notes.first().id, Dismissed);
}

void Notifications::invoke(uint id, const QString &action)
{
    const Note *n = find(id);
    if (!n)
        return;
    if (n->click) {
        Q_EMIT opened(id);
        return std::function(n->click)(); // from a copy, because this may take the message away
    }
    if (n->actions.contains(action))
        Q_EMIT ActionInvoked(id, action);
    remove(id, Dismissed);
}

QIcon Notifications::iconOf(const Note &n) const
{
    if (!n.image.isNull())
        return QIcon(QPixmap::fromImage(n.image));
    if (n.icon.startsWith(u"file:"))
        return QIcon(QUrl(n.icon).toLocalFile());
    if (!n.icon.isEmpty() && (n.icon.startsWith(u'/') || QIcon::hasThemeIcon(n.icon)))
        return Look::appIcon(n.icon);
    if (const App *a = Apps::instance()->byAppId(n.desktopEntry.isEmpty() ? n.app : n.desktopEntry))
        return Look::appIcon(a->icon);
    return QIcon::fromTheme(QStringLiteral("dialog-information"));
}

// --- drawing shared by toasts and the list -------------------------------------------------------

static QFont px(int size, int weight = QFont::Normal)
{
    QFont f = Labw10::uiFont(9, weight);
    f.setPixelSize(size);
    return f;
}

static int textHeight(const Note &n, int width, int lines) { return Look::paragraph(nullptr, px(15, QFont::DemiBold), {0, 0, width, 999}, n.title, 2) + Look::paragraph(nullptr, px(15), {0, 0, width, 999}, n.body, lines); }

static QRect actionRect(const QRect &card, int i, int count)
{
    const int w = (card.width() - 32 - (count - 1) * 4) / count;
    return {card.x() + 16 + i * (w + 4), card.bottom() - 47, w, 32};
}

static QStringList buttonsOf(const Note &n)
{
    QStringList l;
    for (qsizetype i = 0; i + 1 < n.actions.size() && l.size() < 6; i += 2)
        if (n.actions[i] != u"default")
            l << n.actions[i] << n.actions[i + 1];
    return l;
}

// The large picture above the text. It is not enlarged. What is higher than Windows shows is cut off below.
static constexpr int pictureHeight = 180;

static QPixmap pictureOf(const Note &n)
{
    if (n.picture.isEmpty())
        return {};
    QPixmap pm;
    const QString key = QStringLiteral("labw10note/%1/%2").arg(n.id).arg(qHash(n.picture));
    if (!QPixmapCache::find(key, &pm)) {
        pm.loadFromData(n.picture, "PNG");
        pm.setDevicePixelRatio(qGuiApp->devicePixelRatio());
        QPixmapCache::insert(key, pm);
    }
    return pm;
}

static int pictureRoom(const Note &n) { return qMin(pictureHeight, int(pictureOf(n).deviceIndependentSize().height())); }

static void drawPicture(QPainter &p, const Note &n, const QRect &r)
{
    const QPixmap pm = pictureOf(n);
    if (pm.isNull())
        return;
    const double dpr = pm.devicePixelRatio(), wide = qMin<double>(r.width(), pm.width() / dpr);
    p.drawPixmap(QRectF(r.x() + qRound((r.width() - wide) / 2 * dpr) / dpr, r.y(), wide, r.height()), pm, QRectF(0, 0, wide * dpr, r.height() * dpr));
}

static void drawButtons(QPainter &p, const Note &n, const QRect &card, const QPoint &mouse)
{
    const QStringList b = buttonsOf(n);
    for (qsizetype i = 0; i < b.size(); i += 2) {
        const QRect r = actionRect(card, int(i / 2), int(b.size() / 2));
        p.fillRect(r, r.contains(mouse) ? QColor(0x5a, 0x5a, 0x5a) : QColor(0x48, 0x48, 0x48));
        p.setFont(px(14));
        p.setPen(Qt::white);
        Look::text(p, r.adjusted(4, -1, -4, 0), Qt::AlignHCenter, p.fontMetrics().elidedText(b[i + 1], Qt::ElideRight, r.width() - 8));
    }
}

// --- toasts --------------------------------------------------------------------------------------

using W = LayerShellQt::Window;
static constexpr int toastWidth = 364, toastGap = 12, toastSide = 16; // Side: between the message and the side of the screen

Toasts::Toasts(QObject *parent)
{
    connect(parent, &QObject::destroyed, this, &QObject::deleteLater);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    Look::panel(this, QStringLiteral("labw10-toasts"), W::LayerOverlay, W::Anchors(W::AnchorBottom | W::AnchorRight), 0);
    QEasingCurve curve(QEasingCurve::BezierSpline); // measured on Windows 10, the same as for the Action Center
    curve.addCubicBezierSegment({0.1, 0.9}, {0.2, 1}, {1, 1});
    m_slide.setEasingCurve(curve);
    m_slide.setDuration(550);
    m_slide.setStartValue(1.0);
    m_slide.setEndValue(0.0);
    connect(&m_slide, &QVariantAnimation::valueChanged, this, [this] {
        for (const Item &i : std::as_const(m_items))
            if (i.id == m_new)
                update(0, i.rect.y(), width(), i.rect.height());
    });
    m_tick.setInterval(100);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        bool gone = false;
        for (Item &i : m_items)
            if (i.left > 0 && (i.left -= 100) <= 0) {
                i.left = -1;
                gone = true;
                // A message that times out waits in the Action Center, unless it asked not to be kept.
                if (const Note *n = Notifications::instance()->find(i.id); n && n->transient)
                    QMetaObject::invokeMethod(this, [id = i.id] { Notifications::instance()->remove(id, Notifications::Expired); }, Qt::QueuedConnection);
            }
        if (gone) {
            m_items.removeIf([](const Item &i) { return i.left < 0; });
            refresh();
        }
    });
    auto *n = Notifications::instance();
    connect(n, &Notifications::arrived, this, [this](uint id, int timeout) {
        if (Shell::instance()->isOpen(Shell::NotificationList))
            return; // it shows up in the open list
        const auto there = std::find_if(m_items.begin(), m_items.end(), [id](const Item &i) { return i.id == id; });
        if (there != m_items.end()) { // only its text is new
            there->left = timeout;
        } else {
            m_items.append({id, timeout, {}});
            if (m_items.size() > 3)
                m_items.removeFirst();
            m_slide.stop();
            m_new = id;
            m_first = Effects::on(Effects::Popups);
        }
        refresh();
    });
    connect(n, &Notifications::removed, this, &Toasts::drop);
    connect(n, &Notifications::opened, this, &Toasts::drop);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](const QScreen *s) {
        if (s != screen())
            return;
        hide(); // it opens again on the main screen, which the shell chooses first
        if (!m_items.isEmpty())
            QMetaObject::invokeMethod(this, &Toasts::refresh, Qt::QueuedConnection);
    });
}

void Toasts::drop(uint id)
{
    if (m_items.removeIf([id](const Item &i) { return i.id == id; }))
        refresh();
}

void Toasts::refresh()
{
    if (m_items.isEmpty()) {
        m_tick.stop();
        hide();
        Look::dropPictures(this);
        return;
    }
    const bool top = Look::dock.edge == Look::Edge::Top, left = Look::dock.edge == Look::Edge::Left;
    QScreen *at = isVisible() ? screen() : Shell::instance()->mainScreen();
    Look::placePanel(this, at, {toastWidth + toastSide, Look::dock.beside(at->geometry()).height()});
    auto *ls = W::get(windowHandle());
    ls->setAnchors(W::Anchors(top ? W::AnchorTop : W::AnchorBottom) | (left ? W::AnchorLeft : W::AnchorRight));
    ls->setMargins(Look::dock.room());
    int all = 0;
    for (Item &i : m_items) {
        const Note *n = Notifications::instance()->find(i.id);
        const int h = n ? pictureRoom(*n) + qMax(84, 32 + textHeight(*n, toastWidth - 80 - 40, 4)) + (buttonsOf(*n).isEmpty() ? 0 : 48) : 0;
        i.rect = QRect(left ? toastSide : 0, all, toastWidth, h);
        all += h + toastGap;
    }
    QRegion shape;
    for (Item &i : m_items) {
        i.rect.translate(0, top ? toastGap : height() - all);
        shape += i.rect;
    }
    windowHandle()->setMask(shape);
    show();
    if (!shape.contains(m_mouse))
        m_tick.start();
    update();
}

void Toasts::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    Look::clear(p, e->rect());
    const double dpr = devicePixelRatioF(), way = Look::dock.edge == Look::Edge::Left ? -width() : width();
    const double ahead = m_first ? 1 : m_slide.state() == QAbstractAnimation::Running ? m_slide.currentValue().toDouble() : 0;
    for (const Item &i : std::as_const(m_items)) {
        const Note *n = Notifications::instance()->find(i.id);
        if (!n)
            continue;
        p.setTransform(i.id == m_new ? QTransform::fromTranslate(qRound(way * ahead * dpr) / dpr, 0) : QTransform());
        const QRect r = i.rect;
        p.fillRect(r, Look::flyout);
        const int top = r.y() + pictureRoom(*n);
        drawPicture(p, *n, {r.x() + 1, r.y() + 1, toastWidth - 2, top - r.y()});
        p.drawPixmap(r.x() + 16, top + 16, Look::pixmap(Notifications::instance()->iconOf(*n), 48, dpr));
        QRect text(r.x() + 80, top + 14, toastWidth - 80 - 40, r.height());
        p.setPen(Qt::white);
        const int used = Look::paragraph(&p, px(15, QFont::DemiBold), text, n->title, 2);
        p.setPen(QColor(0xb8, 0xb8, 0xb8));
        Look::paragraph(&p, px(15), text.translated(0, used), n->body, 4);
        const QRect x(r.right() - 32, r.y() + 1, 32, 32);
        if (r.contains(m_mouse))
            p.drawPixmap(x.x() + 10, x.y() + 10, Labw10::symbol(QStringLiteral("cancel"), 12, x.contains(m_mouse) ? Qt::white : QColor(0xa0, 0xa0, 0xa0), dpr));
        drawButtons(p, *n, r, m_mouse);
    }
    if (std::exchange(m_first, false)) { // The time runs from when the first picture is there.
        m_slide.start();
        Frames::after(windowHandle());
    }
}

void Toasts::mouseMoveEvent(QMouseEvent *e) { m_mouse = e->position().toPoint(); update(); }

void Toasts::enterEvent(QEnterEvent *e)
{
    m_mouse = e->position().toPoint();
    m_tick.stop();
}

void Toasts::leaveEvent(QEvent *)
{
    m_mouse = {-1, -1};
    if (!m_items.isEmpty())
        m_tick.start();
    update();
}

Toasts::Hit Toasts::at(const QPoint &pos) const
{
    for (const Item &i : std::as_const(m_items)) {
        if (!i.rect.contains(pos))
            continue;
        const Note *n = Notifications::instance()->find(i.id);
        if (!n || QRect(i.rect.right() - 32, i.rect.y(), 33, 33).contains(pos))
            return {i.id, {}};
        const QStringList b = buttonsOf(*n);
        for (qsizetype k = 0; k < b.size(); k += 2)
            if (actionRect(i.rect, int(k / 2), int(b.size() / 2)).contains(pos))
                return {i.id, b[k]};
        return {i.id, QStringLiteral("default")};
    }
    return {};
}

void Toasts::mousePressEvent(QMouseEvent *e) { m_pressed = e->button() == Qt::LeftButton ? at(e->position().toPoint()) : Hit(); }

// Not before the button is released: if the window goes away while it is down, labwc gives the next click to nobody.
void Toasts::mouseReleaseEvent(QMouseEvent *e)
{
    const auto [id, action] = at(e->position().toPoint());
    if (!id || std::exchange(m_pressed, {}) != Hit(id, action))
        return;
    auto *all = Notifications::instance();
    if (!action.isEmpty())
        return all->invoke(id, action);
    const Note *n = all->find(id);
    const bool keep = n && !n->transient;
    drop(id); // closes the pop-up; the message stays in the list
    if (!keep)
        all->remove(id, Notifications::Dismissed);
}

// --- Action Center -------------------------------------------------------------------------------

ActionCenter::ActionCenter()
{
    setMouseTracking(true);
    m_rest.setSingleShot(true);
    m_rest.setInterval(1000);
    connect(&m_rest, &QTimer::timeout, this, [this] { m_tell = true; update(); });
    connect(Notifications::instance(), &Notifications::changed, this, qOverload<>(&QWidget::update));
    connect(Backlight::instance(), &Backlight::changed, this, qOverload<>(&QWidget::update));
    connect(Battery::instance(), &Battery::changed, this, &ActionCenter::fillTiles);
    connect(Bluetooth::instance(), &Bluetooth::changed, this, &ActionCenter::fillTiles);
    connect(WarmScreens::instance(), &WarmScreens::changed, this, &ActionCenter::fillTiles);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &ActionCenter::fillTiles); // perhaps the first one that can be warmer
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &ActionCenter::fillTiles);
    fillTiles();
    connect(m_bar, &OverlayBar::moved, this, qOverload<>(&QWidget::update));
    connect(m_bar, &OverlayBar::entered, this, [this] { m_mouse = {-1, -1}; update(); });
}

static QString ago(const QDateTime &t)
{
    return t.date() == QDate::currentDate() ? t.toString(QStringLiteral("h:mm AP")) : QLocale().toString(t.date(), QStringLiteral("dddd"));
}

// Below the list there is room for one line with the link that clears it.
static constexpr int cardMargin = 16, clearRoom = 46, groupRoom = 60, collapsed = 3, sliderRoom = 52;
static constexpr QSize tileSize(88, 64);

void ActionCenter::fillTiles()
{
    const auto settings = [](const QString &page) {
        return [page] {
            Flyout::dismissAll();
            Shell::instance()->openSettings(page);
        };
    };
    const qsizetype before = m_tiles.size();
    m_tiles.clear();
    auto *blue = Bluetooth::instance();
    if (blue->available()) {
        QStringList names;
        for (const BluetoothDevice &d : blue->devices())
            if (d.connected)
                names << d.name;
        const QString name = !blue->enabled() ? tr("Bluetooth") : names.isEmpty() ? tr("Not connected") : names.size() == 1 ? names.first() : tr("%1 connected").arg(names.size());
        m_tiles.append({QStringLiteral("bluetooth"), name, true, blue->enabled(), [blue] { blue->setEnabled(!blue->enabled()); }, [this] { Shell::instance()->toggle(Shell::BluetoothList, screen()); }});
    }
    if (NightLight::available())
        m_tiles.append({QStringLiteral("night-light"), tr("Night light"), true, WarmScreens::instance()->isOn(), [] {
                            NightLight::setOn(!WarmScreens::instance()->isOn());
                            WarmScreens::instance()->refresh();
                        }, settings(QStringLiteral("nightlight"))});
    auto *battery = Battery::instance();
    if (battery->present())
        m_tiles.append({QStringLiteral("saver"), tr("Battery saver"), battery->onBattery(), battery->saving(), [battery] { battery->setSaving(!battery->saving()); }, settings(QStringLiteral("battery"))});
    if (!m_tiles.isEmpty())
        m_tiles.append({QStringLiteral("settings"), tr("All settings"), true, false, settings({}), {}});
    if (m_tiles.size() != before)
        m_height = -1; // the list has another height
    update();
}

int ActionCenter::bottom() const
{
    const int slider = Backlight::instance()->available() ? sliderRoom : 0;
    return height() - slider - (m_tiles.isEmpty() ? 0 : tileSize.height() + (slider ? 0 : cardMargin));
}
QRect ActionCenter::tileRect(qsizetype i) const { return {QPoint(cardMargin + int(i) * (tileSize.width() + 4), bottom()), tileSize}; }

int ActionCenter::tileAt(const QPoint &pos) const
{
    for (int i = 0; i < m_tiles.size(); ++i)
        if (tileRect(i).contains(pos))
            return i;
    return -1;
}

QRect ActionCenter::clearLink() const { return {width() - 17 - 130, bottom() - 34, 130, 18}; }
static Look::Slider brightness(const QWidget *w) { return {52, w->width() - 56, w->height() - sliderRoom / 2}; }

void ActionCenter::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    m_hits.clear();
    auto *store = Notifications::instance();
    const qreal dpr = devicePixelRatioF();
    const QColor grey(0xa9, 0xa9, 0xa9);
    if (Backlight::instance()->available()) {
        const Look::Slider s = brightness(this);
        p.drawPixmap(20, s.y - 8, Labw10::symbol(QStringLiteral("brightness-low"), 16, Qt::white, dpr));
        p.drawPixmap(width() - 40, s.y - 10, Labw10::symbol(QStringLiteral("brightness"), 20, Qt::white, dpr));
        s.paint(p, Backlight::instance()->percent(), s.state(m_drag, m_mouse));
    }
    for (qsizetype i = 0; i < m_tiles.size(); ++i)
        Look::switchTile(p, tileRect(i), m_tiles[i].symbol, m_tiles[i].name, m_tiles[i].enabled, m_tiles[i].on, m_mouse);
    const auto last = qScopeGuard([&] { // over everything else
        if (m_drag || m_tell)
            brightness(this).tell(p, Backlight::instance()->percent());
    });
    const auto numbers = [this](int total) { // of the scroll bar, once everything is drawn
        if (std::exchange(m_height, total) != total)
            QTimer::singleShot(0, this, [this] { m_bar->setNumbers(m_height, {0, 0, width(), bottom() - clearRoom}); });
    };
    if (store->notes().isEmpty()) {
        numbers(0);
        p.setFont(px(15));
        p.setPen(grey);
        Look::text(p, rect().adjusted(0, 0, 0, -height() / 4), Qt::AlignHCenter, tr("No new notifications"));
        return;
    }

    // Grouped by program, in the order of each program's newest message
    QStringList order;
    QHash<QString, QList<const Note *>> groups;
    for (const Note &n : store->notes()) {
        if (!groups.contains(n.app))
            order << n.app;
        groups[n.app] << &n;
    }
    p.setClipRect(0, 0, width(), bottom() - clearRoom);
    int y = -m_bar->value();
    for (const QString &app : std::as_const(order)) {
        // the program's icon and name, centred together
        const QList<const Note *> &notes = groups[app];
        const App *a = Apps::instance()->byAppId(notes.first()->desktopEntry.isEmpty() ? app : notes.first()->desktopEntry);
        const QString name = a ? a->name : app.isEmpty() ? tr("System") : app;
        p.setFont(px(14, QFont::DemiBold));
        p.setPen(Qt::white);
        const int nameWidth = p.fontMetrics().horizontalAdvance(name), left = (width() - 28 - nameWidth) / 2;
        p.drawPixmap(left, y + 31, Look::pixmap(a ? Look::appIcon(a->icon) : store->iconOf(*notes.first()), 16, dpr));
        Look::text(p, QRect(left + 28, y + 28, nameWidth, 20), Qt::AlignLeft, name);
        y += groupRoom;

        const bool all = m_expanded.contains(app);
        const qsizetype shown = all ? notes.size() : qMin(notes.size(), qsizetype(collapsed));
        for (qsizetype i = 0; i < shown; ++i) {
            const Note *n = notes[i];
            const int textWidth = width() - 2 * cardMargin - 32, top = pictureRoom(*n), h = top + 62 + textHeight(*n, textWidth, 6) + (buttonsOf(*n).isEmpty() ? 0 : 40);
            const QRect r(cardMargin, y, width() - 2 * cardMargin, h);
            const bool hover = r.contains(m_mouse);
            p.fillRect(r, hover ? Look::cardHover : Look::card);
            p.setOpacity(0.8);
            drawPicture(p, *n, {r.x(), r.y(), r.width(), top});
            p.setOpacity(1);
            const QRect text(r.x() + 16, r.y() + top + 20, textWidth, h);
            p.setPen(Qt::white);
            const int used = Look::paragraph(&p, px(15, QFont::DemiBold), text, n->title, 2);
            p.setPen(grey);
            const int more = Look::paragraph(&p, px(15), text.translated(0, used), n->body, 6);
            p.setFont(px(12));
            p.drawText(text.x(), text.y() + used + more + 18, ago(n->time));
            const QRect x(r.right() - 32, r.y(), 33, 33);
            if (hover)
                p.drawPixmap(x.x() + 10, x.y() + 10, Labw10::symbol(QStringLiteral("cancel"), 12, x.contains(m_mouse) ? Qt::white : QColor(0xa0, 0xa0, 0xa0), dpr));
            m_hits.append({x, n->id, {}, true, {}});
            drawButtons(p, *n, r, m_mouse);
            const QStringList b = buttonsOf(*n);
            for (qsizetype k = 0; k < b.size(); k += 2)
                m_hits.append({actionRect(r, int(k / 2), int(b.size() / 2)), n->id, b[k], false, {}});
            m_hits.append({r, n->id, QStringLiteral("default"), false, {}});
            y += h + 4;
        }
        y -= 4;
        if (notes.size() > collapsed) {
            const QString link = all ? tr("See less") : tr("See more (%1)").arg(notes.size() - collapsed);
            const QRect r(cardMargin, y + 9, width() - 2 * cardMargin, 23);
            p.setFont(px(12));
            p.setPen(r.contains(m_mouse) ? Look::dim : Look::link);
            Look::text(p, r, Qt::AlignHCenter, link);
            m_hits.append({r, 0, {}, false, app});
            y += 36;
        }
    }
    numbers(y + m_bar->value() + 16);
    p.setClipping(false);
    p.setFont(px(12));
    p.setPen(clearLink().contains(m_mouse) ? Look::dim : Look::link);
    Look::text(p, clearLink(), Qt::AlignRight, tr("Clear all notifications"));
}

void ActionCenter::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    m_tile = tileAt(pos);
    if (e->button() != Qt::LeftButton)
        return;
    if (pos.y() >= bottom()) {
        m_drag = Backlight::instance()->available() && m_tile < 0 && brightness(this).area().contains(pos);
        if (m_drag)
            Backlight::instance()->setPercent(brightness(this).percentAt(pos.x()));
        return;
    }
    if (pos.y() > bottom() - clearRoom) {
        if (clearLink().contains(pos))
            Notifications::instance()->clear();
        return;
    }
    for (const Hit &h : std::as_const(m_hits)) {
        if (h.rect.contains(pos)) {
            const Hit hit = h;
            if (!hit.group.isNull()) { // "See more" or "See less"
                if (!m_expanded.removeOne(hit.group))
                    m_expanded.append(hit.group);
                m_bar->setValue(0);
                update();
            } else if (hit.close)
                Notifications::instance()->remove(hit.id, Notifications::Dismissed);
            else
                Notifications::instance()->invoke(hit.id, hit.action);
            return;
        }
    }
}

void ActionCenter::mouseReleaseEvent(QMouseEvent *e)
{
    m_drag = m_tell = false;
    restOnThumb();
    const int i = std::exchange(m_tile, -1);
    if (i < 0 || i != tileAt(e->position().toPoint()))
        return;
    const Tile t = m_tiles[i]; // it can be another one afterwards
    if (e->button() == Qt::RightButton && t.more)
        t.more();
    else if (e->button() == Qt::LeftButton && t.enabled)
        t.click();
}

void ActionCenter::mouseMoveEvent(QMouseEvent *e)
{
    m_mouse = e->position().toPoint();
    if (m_drag)
        Backlight::instance()->setPercent(brightness(this).percentAt(m_mouse.x()));
    restOnThumb();
}

void ActionCenter::restOnThumb()
{
    const bool there = !m_drag && Backlight::instance()->available() && brightness(this).thumbAt(Backlight::instance()->percent()).contains(m_mouse);
    if (!there) {
        m_rest.stop();
        m_tell = false;
    } else if (!m_tell && !m_rest.isActive()) {
        m_rest.start();
    }
    update();
}

void ActionCenter::wheelEvent(QWheelEvent *e) { m_bar->wheel(e); }

// SPDX-License-Identifier: GPL-2.0-only
#include "notifications.h"
#include "apps.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "shell.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTextDocumentFragment>
#include <QTextLayout>
#include <QUrl>
#include <QWindow>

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
    n.id = replaces_id && find(replaces_id) ? replaces_id : m_next++;
    n.app = app_name;
    n.icon = app_icon;
    n.title = plain(summary);
    n.body = plain(body);
    n.actions = actions.mid(0, actions.size() / 2 * 2);
    n.time = QDateTime::currentDateTime();
    n.urgency = hints.value(QStringLiteral("urgency"), 1).toInt();
    n.transient = hints.value(QStringLiteral("transient")).toBool();
    n.desktopEntry = hints.value(QStringLiteral("desktop-entry")).toString();
    for (const char *key : {"image-data", "image_data", "icon_data"})
        if (n.image.isNull() && hints.contains(QLatin1StringView(key)))
            n.image = imageFrom(hints.value(QLatin1StringView(key)));
    if (n.image.isNull())
        if (const QString path = hints.value(QStringLiteral("image-path")).toString(); !path.isEmpty())
            path.contains(u'/') ? void(n.image = QImage(path.startsWith(u"file:") ? QUrl(path).toLocalFile() : path)) : void(n.icon = path);

    m_notes.removeIf([&](const Note &o) { return o.id == n.id; });
    m_notes.prepend(n);
    if (m_notes.size() > 100)
        m_notes.removeLast();
    // urgent messages stay until they are dismissed
    Q_EMIT arrived(n.id, n.urgency >= 2 ? 0 : expire_timeout > 0 ? expire_timeout : 5000);
    Q_EMIT changed();
    return n.id;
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

// Draws at most lines lines and returns the height used. A null painter only measures.
static int drawWrapped(QPainter *p, const QFont &font, const QRect &area, const QString &text, int lines)
{
    if (text.isEmpty())
        return 0;
    const QFontMetrics fm(font);
    QTextLayout layout(QString(text).replace(u'\n', QChar::LineSeparator), font);
    layout.beginLayout();
    int y = 0;
    for (int i = 0; i < lines; ++i) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(area.width());
        if (p) {
            QString part = text.mid(line.textStart(), i == lines - 1 ? -1 : line.textLength()).trimmed();
            if (i == lines - 1)
                part = fm.elidedText(part.replace(u'\n', u' '), Qt::ElideRight, area.width());
            p->setFont(font);
            p->drawText(QPoint(area.x(), area.y() + y + fm.ascent()), part);
        }
        y += fm.height() + 3;
    }
    layout.endLayout();
    return y;
}

static int textHeight(const Note &n, int width, int lines) { return drawWrapped(nullptr, px(15, QFont::DemiBold), {0, 0, width, 999}, n.title, 2) + drawWrapped(nullptr, px(15), {0, 0, width, 999}, n.body, lines); }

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

static void drawButtons(QPainter &p, const Note &n, const QRect &card, const QPoint &mouse)
{
    const QStringList b = buttonsOf(n);
    for (qsizetype i = 0; i < b.size(); i += 2) {
        const QRect r = actionRect(card, int(i / 2), int(b.size() / 2));
        p.fillRect(r, r.contains(mouse) ? QColor(0x5a, 0x5a, 0x5a) : QColor(0x48, 0x48, 0x48));
        p.setFont(px(14));
        p.setPen(Qt::white);
        p.drawText(r.adjusted(4, -1, -4, 0), Qt::AlignCenter, p.fontMetrics().elidedText(b[i + 1], Qt::ElideRight, r.width() - 8));
    }
}

// --- toasts --------------------------------------------------------------------------------------

using W = LayerShellQt::Window;
static constexpr int toastWidth = 364, toastGap = 12;

Toasts::Toasts(QObject *parent)
{
    connect(parent, &QObject::destroyed, this, &QObject::deleteLater);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    Look::panel(this, QStringLiteral("labw10-toasts"), W::LayerOverlay, W::Anchors(W::AnchorBottom | W::AnchorRight), 0)->setMargins({0, 0, 0, toastGap});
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
        m_items.removeIf([id](const Item &i) { return i.id == id; });
        m_items.append({id, timeout, {}});
        if (m_items.size() > 3)
            m_items.removeFirst();
        refresh();
    });
    connect(n, &Notifications::removed, this, &Toasts::drop);
}

void Toasts::drop(uint id)
{
    if (m_items.removeIf([id](const Item &i) { return i.id == id; }))
        refresh();
}

void Toasts::refresh()
{
    int y = 0;
    for (Item &i : m_items) {
        const Note *n = Notifications::instance()->find(i.id);
        const int h = n ? qMax(84, 32 + textHeight(*n, toastWidth - 80 - 40, 4)) + (buttonsOf(*n).isEmpty() ? 0 : 48) : 0;
        i.rect = QRect(0, y, toastWidth, h);
        y += h + toastGap;
    }
    if (m_items.isEmpty()) {
        m_tick.stop();
        hide();
        return;
    }
    setFixedSize(toastWidth + toastGap, y - toastGap);
    if (!isVisible()) {
        windowHandle()->setScreen(QGuiApplication::primaryScreen());
        show();
    }
    if (!underMouse())
        m_tick.start();
    update();
}

void Toasts::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    for (const Item &i : std::as_const(m_items)) {
        const Note *n = Notifications::instance()->find(i.id);
        if (!n)
            continue;
        const QRect r = i.rect;
        p.fillRect(r, Look::flyout);
        p.setPen(QColor(0x48, 0x48, 0x48));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r.adjusted(0, 0, -1, -1));
        p.drawPixmap(r.x() + 16, r.y() + 16, Look::pixmap(Notifications::instance()->iconOf(*n), 48, devicePixelRatioF()));
        QRect text(r.x() + 80, r.y() + 14, toastWidth - 80 - 40, r.height());
        p.setPen(Qt::white);
        const int used = drawWrapped(&p, px(15, QFont::DemiBold), text, n->title, 2);
        p.setPen(QColor(0xb8, 0xb8, 0xb8));
        drawWrapped(&p, px(15), text.translated(0, used), n->body, 4);
        const QRect x(r.right() - 32, r.y() + 1, 32, 32);
        if (r.contains(m_mouse))
            p.drawPixmap(x.x() + 10, x.y() + 10, Labw10::symbol(QStringLiteral("cancel"), 12, x.contains(m_mouse) ? Qt::white : QColor(0xa0, 0xa0, 0xa0), devicePixelRatioF()));
        drawButtons(p, *n, r, m_mouse);
    }
}

void Toasts::mouseMoveEvent(QMouseEvent *e) { m_mouse = e->position().toPoint(); update(); }

void Toasts::leaveEvent(QEvent *)
{
    m_mouse = {-1, -1};
    if (!m_items.isEmpty())
        m_tick.start();
    update();
}

void Toasts::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    for (const Item &i : std::as_const(m_items)) {
        if (!i.rect.contains(pos))
            continue;
        const uint id = i.id;
        const Note *n = Notifications::instance()->find(id);
        if (!n)
            return drop(id);
        if (QRect(i.rect.right() - 32, i.rect.y(), 33, 33).contains(pos)) {
            drop(id); // closes the pop-up; the message stays in the list
            if (n->transient)
                Notifications::instance()->remove(id, Notifications::Dismissed);
            return;
        }
        const QStringList b = buttonsOf(*n);
        for (qsizetype k = 0; k < b.size(); k += 2)
            if (actionRect(i.rect, int(k / 2), int(b.size() / 2)).contains(pos))
                return Notifications::instance()->invoke(id, b[k]);
        return Notifications::instance()->invoke(id, QStringLiteral("default"));
    }
}

// --- Action Center -------------------------------------------------------------------------------

ActionCenter::ActionCenter()
{
    setMouseTracking(true);
    connect(Notifications::instance(), &Notifications::changed, this, qOverload<>(&QWidget::update));
}

static QString ago(const QDateTime &t)
{
    return t.date() == QDate::currentDate() ? t.toString(QStringLiteral("h:mm AP")) : QLocale().toString(t.date(), QStringLiteral("dddd"));
}

void ActionCenter::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    p.fillRect(0, 0, 1, height(), QColor(0x48, 0x48, 0x48));
    m_hits.clear();
    auto *store = Notifications::instance();
    const qreal dpr = devicePixelRatioF();
    if (store->notes().isEmpty()) {
        p.setFont(px(15));
        p.setPen(QColor(0xc8, 0xc8, 0xc8));
        p.drawText(rect().adjusted(0, 0, 0, -height() / 4), Qt::AlignCenter, tr("No new notifications"));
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
    p.setClipRect(0, 0, width(), height() - 52);
    int y = 16 - m_scroll;
    for (const QString &app : std::as_const(order)) {
        const App *a = Apps::instance()->byAppId(groups[app].first()->desktopEntry.isEmpty() ? app : groups[app].first()->desktopEntry);
        p.drawPixmap(16, y + 8, Look::pixmap(a ? Look::appIcon(a->icon) : store->iconOf(*groups[app].first()), 16, dpr));
        p.setFont(px(14));
        p.setPen(Qt::white);
        p.drawText(QRect(42, y, width() - 90, 32), Qt::AlignVCenter | Qt::AlignLeft, a ? a->name : app.isEmpty() ? tr("System") : app);
        y += 36;
        for (const Note *n : std::as_const(groups[app])) {
            const int h = 34 + textHeight(*n, width() - 64, 6) + (buttonsOf(*n).isEmpty() ? 0 : 48);
            const QRect r(12, y, width() - 24, h);
            const bool hover = r.contains(m_mouse);
            p.fillRect(r, hover ? QColor(0x3d, 0x3d, 0x3d) : QColor(0x2e, 0x2e, 0x2e));
            const QRect text = r.adjusted(14, 10, -40, 0);
            p.setPen(Qt::white);
            const int used = drawWrapped(&p, px(15, QFont::DemiBold), text, n->title, 2);
            p.setPen(QColor(0xb8, 0xb8, 0xb8));
            const int more = drawWrapped(&p, px(15), text.translated(0, used), n->body, 6);
            p.setFont(px(12));
            p.setPen(Look::dim);
            p.drawText(text.x(), text.y() + used + more + 11, ago(n->time));
            const QRect x(r.right() - 32, r.y(), 33, 33);
            if (hover)
                p.drawPixmap(x.x() + 10, x.y() + 10, Labw10::symbol(QStringLiteral("cancel"), 12, x.contains(m_mouse) ? Qt::white : QColor(0xa0, 0xa0, 0xa0), dpr));
            m_hits.append({x, n->id, {}, true});
            drawButtons(p, *n, r, m_mouse);
            const QStringList b = buttonsOf(*n);
            for (qsizetype k = 0; k < b.size(); k += 2)
                m_hits.append({actionRect(r, int(k / 2), int(b.size() / 2)), n->id, b[k], false});
            m_hits.append({r, n->id, QStringLiteral("default"), false});
            y += h + 4;
        }
        y += 10;
    }
    m_height = y + m_scroll;
    p.setClipping(false);
    const QRect clear(width() - 196, height() - 42, 180, 28);
    p.setFont(px(14));
    p.setPen(clear.contains(m_mouse) ? Look::dim : Look::link);
    p.drawText(clear, Qt::AlignVCenter | Qt::AlignRight, tr("Clear all notifications"));
}

void ActionCenter::mousePressEvent(QMouseEvent *e)
{
    const QPoint pos = e->position().toPoint();
    if (pos.y() > height() - 52) {
        if (QRect(width() - 196, height() - 42, 180, 28).contains(pos))
            Notifications::instance()->clear();
        return;
    }
    for (const Hit &h : std::as_const(m_hits)) {
        if (h.rect.contains(pos)) {
            const Hit hit = h;
            if (hit.close)
                Notifications::instance()->remove(hit.id, Notifications::Dismissed);
            else
                Notifications::instance()->invoke(hit.id, hit.action);
            return;
        }
    }
}

void ActionCenter::mouseMoveEvent(QMouseEvent *e) { m_mouse = e->position().toPoint(); update(); }

void ActionCenter::wheelEvent(QWheelEvent *e)
{
    m_scroll = qBound(0, m_scroll - e->angleDelta().y() / 2, qMax(0, m_height - height() + 60));
    update();
}

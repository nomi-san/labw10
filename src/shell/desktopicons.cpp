// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktopicons.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/fileops.h"
#include "common/thumbs.h"
#include "deskactions.h"
#include "deskdrag.h"
#include "deskitems.h"
#include "deskview.h"
#include "renamefield.h"
#include "shell.h"
#include "start.h"
#include "thumbnails.h"

#include <QApplication>
#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#include <QWindow>
#include <QtMath>

static void refresh(const QList<DeskView *> &views, const QString &key)
{
    for (DeskView *v : views)
        v->refresh(key);
}

DesktopIcons *DesktopIcons::instance()
{
    static auto *d = new DesktopIcons;
    return d;
}

DesktopIcons::DesktopIcons() : QObject(qApp), m_actions(new DeskActions(this)), m_drag(new DeskDrag(this)), m_thumbnails(new Thumbnails(this))
{
    m_places.load(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/desktop.json"));
    m_save.setSingleShot(true);
    m_save.setInterval(400);
    connect(&m_save, &QTimer::timeout, this, [this] { m_places.save(); });
    m_saveSize.setSingleShot(true);
    m_saveSize.setInterval(700); // the mouse wheel changes it many times
    connect(&m_saveSize, &QTimer::timeout, this, [this] {
        Labw10::settings().setValue(QStringLiteral("desktop/iconSize"), m_size);
        Labw10::settings().sync();
    });
    m_renameSoon.setSingleShot(true);
    m_renameSoon.setInterval(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
    connect(&m_renameSoon, &QTimer::timeout, this, [this] {
        if (m_active && !QApplication::activePopupWidget())
            rename(m_current);
    });
    QTimer::singleShot(3000, this, [this] {
        m_places.settle();
        arrange();
    });
    applySettings();
    connect(DeskItems::instance(), &DeskItems::changed, this, [this] {
        m_thumbnails->forgetOthers(DeskItems::instance()->all());
        arrange();
    });
    connect(DeskItems::instance(), &DeskItems::renamed, this, [this](const QString &from, const QString &to) {
        m_places.rename(from, to);
        if (m_chosen.contains(from))
            m_chosen << to;
        for (QString *k : {&m_current, &m_anchor})
            if (*k == from)
                *k = to;
        const auto address = [](const QString &key) { return QString::fromLatin1(Thumbs::address(DeskItems::fileOf(key))); };
        TileArea::instance()->follow(address(from), address(to));
    });
    connect(Apps::instance(), &Apps::changed, this, [this] { // perhaps with new icons
        for (DeskView *v : std::as_const(m_views))
            v->rebuild();
    });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *w) {
        while (w && !isDesktop(w))
            w = w->transientParent(); // a menu of the desktop
        setActive(w);
    });
}

void DesktopIcons::add(DeskView *view) { m_views << view; }
void DesktopIcons::remove(DeskView *view) { m_views.removeOne(view); }

bool DesktopIcons::isDesktop(const QWindow *w)
{
    const QList<DeskView *> &all = instance()->m_views;
    return w && std::any_of(all.cbegin(), all.cend(), [w](const DeskView *v) { return v->windowHandle() == w; });
}

void DesktopIcons::applySettings()
{
    const QSettings &s = Labw10::settings();
    const int size = qBound(DeskGrid::smallest, s.value(QStringLiteral("desktop/iconSize"), 48).toInt(), DeskGrid::largest);
    const bool shadow = Effects::on(Effects::IconShadow);
    if (!m_saveSize.isActive() && std::exchange(m_size, size) != size | std::exchange(m_font, Labw10::fontName()) != Labw10::fontName() | std::exchange(m_shadow, shadow) != shadow)
        for (DeskView *v : std::as_const(m_views))
            v->rebuild();
    m_shown = s.value(QStringLiteral("desktop/icons"), true).toBool();
    m_auto = s.value(QStringLiteral("desktop/autoArrange"), false).toBool();
    m_align = s.value(QStringLiteral("desktop/align"), true).toBool();
    DeskItems::instance()->reload(); // the settings also name the own icons of the desktop
    arrange();
}

QList<DeskView *> DesktopIcons::viewsInOrder() const
{
    QList<DeskView *> views;
    for (DeskView *v : m_views)
        v->onScreen() == Shell::instance()->mainScreen() ? views.prepend(v) : views.append(v);
    return views;
}

QList<DeskPlaces::Room> DesktopIcons::roomsOf(const QList<DeskView *> &views)
{
    QList<DeskPlaces::Room> rooms;
    for (const DeskView *v : views)
        rooms << v->room();
    return rooms;
}

void DesktopIcons::arrange()
{
    const QList<DeskItem> &items = DeskItems::instance()->all();
    if (!DeskItems::instance()->isRead()) // nothing is known yet
        return;
    const QList<DeskView *> views = viewsInOrder();
    if (views.isEmpty())
        return;
    QStringList keys;
    for (const DeskItem &i : items)
        keys << i.key;
    if (m_landing)
        land(keys);
    const QList<DeskPlaces::Spot> spots = m_places.arrange(keys, roomsOf(views), DeskItems::instance()->isComplete(), m_auto ? DeskPlaces::Close : m_align ? DeskPlaces::Aligned : DeskPlaces::Free);
    QList<QList<DeskView::Placed>> placed(views.size());
    for (qsizetype i = 0; i < keys.size() && m_shown; ++i)
        if (spots[i].room >= 0)
            placed[spots[i].room].append({keys[i], spots[i].cell});
    const QSet<QString> there(keys.cbegin(), keys.cend());
    m_chosen &= there;
    for (QString *k : {&m_current, &m_anchor, &m_hot, &m_pressed})
        if (!there.contains(*k))
            k->clear();
    for (qsizetype v = 0; v < views.size(); ++v)
        views[v]->setIcons(placed[v]);
    if (m_places.isFresh())
        m_save.start();
    if (m_field && !there.contains(m_renamed)) // somebody else has deleted it
        m_field->close();
    if (const QString key = m_awaited; there.contains(key)) {
        m_awaited.clear();
        rename(key);
    }
    if (const QSet<QString> now = m_arrived & there; !now.isEmpty()) {
        m_arrived -= now;
        if (m_arrived.isEmpty())
            m_landing.reset();
        if (m_choose) {
            choose((m_chosen & m_brought) + now);
            m_brought = m_chosen;
            const QStringList all = inOrder();
            const auto first = std::find_if(all.cbegin(), all.cend(), [this](const QString &k) { return m_chosen.contains(k); });
            setCurrent(first == all.cend() ? *now.cbegin() : *first);
            m_anchor = m_current;
        }
    }
}

bool DesktopIcons::isChosen(const QString &key) const { return (m_active && !m_field && m_chosen.contains(key)) || (m_drag->target() == key && !key.isEmpty()); }
bool DesktopIcons::isRenamed(const QString &key) const { return m_field && m_renamed == key; }
bool DesktopIcons::isCut(const QString &key) const { return m_actions->isCut(key); }

void DesktopIcons::expect(const QPoint &at, bool dropped)
{
    m_landing = at.isNull() ? std::nullopt : std::optional(at);
    m_between = m_auto && dropped;
    m_first.reset();
    m_arrived.clear();
    m_brought.clear();
    m_choose = true;
}

void DesktopIcons::arrived(const QByteArrayList &names)
{
    if (names.isEmpty())
        m_landing.reset();
    for (const QByteArray &name : names)
        m_arrived << DeskItems::keyOf(name);
    arrange();
    if (!m_arrived.isEmpty())
        DeskItems::instance()->reload();
}

static QList<QPointF> cellsOf(const DeskView *view, const QStringList &without = {})
{
    QList<QPointF> all;
    for (const DeskView::Placed &p : view->placed())
        if (!without.contains(p.key))
            all << p.cell;
    return all;
}

// The place of the nth icon that goes between the one in this cell and the one before it
static QPointF inGap(const QPointF &cell, int n) { return cell + QPointF(0, -0.5 + n * 0.0001); }

// The first one that has no place yet goes to the nearest free one, and the others stand below it.
void DesktopIcons::land(const QStringList &keys)
{
    const DeskView *view = viewAt(*m_landing);
    QStringList fresh;
    for (const QString &k : keys)
        if (const DeskItem *i = DeskItems::instance()->find(k); i && i->isFile() && !m_places.knows(k))
            fresh << k;
    if (!view || fresh.isEmpty())
        return;
    const QList<DeskView *> views = viewsInOrder();
    const QList<DeskPlaces::Room> rooms = roomsOf(views);
    const int room = int(views.indexOf(view));
    if (const auto gap = m_between ? gapAt(*m_landing) : std::nullopt) {
        for (int n = 0; n < fresh.size(); ++n)
            m_places.put(fresh[n], {room, inGap(gap->second, n)}, rooms);
        return;
    }
    QList<QPointF> taken = cellsOf(view);
    if (!m_first)
        m_first = DeskPlaces::nearest(view->cellAt(*m_landing), rooms[room], taken, m_align);
    const QPointF last = rooms[room].last();
    const double x = m_first->x() - qFloor(m_first->x()), y = m_first->y() - qFloor(m_first->y()); // beside the grid, if they are not aligned to it
    const int high = qFloor(last.y() - y) + 1, all = (qFloor(last.x() - x) + 1) * high;
    int n = qFloor(m_first->x()) * high + qFloor(m_first->y()), full = 0;
    const auto here = [&] { return QPointF(n / high + x, n % high + y); };
    for (const QString &k : std::as_const(fresh)) {
        while (full < all && std::any_of(taken.cbegin(), taken.cend(), [&](const QPointF &t) { return DeskPlaces::overlap(t, here()); })) {
            n = (n + 1) % all;
            ++full;
        }
        if (full >= all)
            break;
        taken << here();
        m_places.put(k, {room, here()}, rooms);
    }
}

void DesktopIcons::welcome(const QString &key, const QPoint &at)
{
    const QList<DeskView *> views = viewsInOrder();
    for (qsizetype v = 0; v < views.size(); ++v)
        if (views[v]->onScreen()->geometry().contains(at))
            m_places.put(key, {int(v), DeskPlaces::nearest(views[v]->cellAt(at), views[v]->room(), cellsOf(views[v], {key}), m_align)}, roomsOf(views));
    m_awaited = key;
    DeskItems::instance()->find(key) ? arrange() : DeskItems::instance()->reload();
}

void DesktopIcons::rename(const QString &key)
{
    const DeskItem *i = DeskItems::instance()->find(key);
    DeskView *v = viewOf(key);
    if (!i || !v || !i->isFile())
        return;
    if (m_field)
        m_field->close();
    if (!m_chosen.contains(key))
        choose({key});
    setCurrent(key);
    m_anchor = key;
    m_renamed = key;
    m_field = new RenameField(v, i->name, i->kind == DeskItem::File ? FileOps::stem(i->name, false) : i->name.size(), v->nameArea(key));
    const auto again = [this] {
        for (const QString &k : std::as_const(m_chosen))
            refresh(m_views, k);
    };
    again();
    connect(m_field, &RenameField::ended, this, [this, key, again](const QString &name, int next) {
        m_field = nullptr;
        again();
        const QStringList all = inOrder();
        if (!name.isEmpty()) {
            QStringList keys = next ? QStringList() : chosen(); // The others get this name too, with numbers.
            keys.removeAll(key);
            m_actions->rename(QStringList{key} + keys, name);
        }
        if (const qsizetype at = all.indexOf(key); next && at >= 0) {
            choose({});
            for (qsizetype n = 1; n < all.size(); ++n)
                if (const QString &k = all[(at + n * next + n * all.size()) % all.size()]; DeskItems::instance()->find(k) && DeskItems::instance()->find(k)->isFile())
                    return rename(k);
        }
    });
}

void DesktopIcons::setSize(int size)
{
    if (std::exchange(m_size, size) == size)
        return;
    for (DeskView *v : std::as_const(m_views))
        v->rebuild();
    arrange();
    m_saveSize.start();
}

static void keep(const QString &key, bool on)
{
    Labw10::settings().setValue(key, on);
    Labw10::settings().sync();
}

void DesktopIcons::setShown(bool on)
{
    m_shown = on;
    keep(QStringLiteral("desktop/icons"), on);
    arrange();
}

void DesktopIcons::setAutoArranged(bool on)
{
    m_auto = on;
    keep(QStringLiteral("desktop/autoArrange"), on);
    arrange();
}

void DesktopIcons::setAligned(bool on)
{
    m_align = on;
    keep(QStringLiteral("desktop/align"), on);
    arrange();
}

// The rules of Windows, found out with sample files. Size and date begin with the largest and the newest one. Turned round, folders
// change to the other end too, except for the type. The own icons of the desktop always come first.
void DesktopIcons::sortBy(Order order)
{
    m_turned = m_order == order && !m_turned;
    m_order = order;
    const bool down = m_turned != (order == Size || order == Date), foldersFirst = order == Type || !down, nameDown = down && order != Size;
    QCollator names;
    names.setCaseSensitivity(Qt::CaseInsensitive);
    names.setNumericMode(true);
    const auto compare = [&](const DeskItem &a, const DeskItem &b) { // below 0: a comes first
        if (a.isFile() != b.isFile())
            return a.isFile() ? 1 : -1;
        const bool fa = a.kind == DeskItem::Folder, fb = b.kind == DeskItem::Folder;
        if (!a.isFile())
            return 0;
        if (fa != fb)
            return fa == foldersFirst ? -1 : 1;
        int way = 0;
        if (order == Size && !fa)
            way = a.size < b.size ? -1 : a.size > b.size;
        else if (order == Type)
            way = names.compare(a.type, b.type);
        else if (order == Date)
            way = a.changed < b.changed ? -1 : a.changed > b.changed;
        if (way)
            return down ? -way : way;
        way = names.compare(a.name, b.name);
        return nameDown ? -way : way;
    };
    QList<DeskItem> all = DeskItems::instance()->all();
    std::stable_sort(all.begin(), all.end(), [&compare](const DeskItem &a, const DeskItem &b) { return compare(a, b) < 0; });
    QStringList keys;
    for (const DeskItem &i : std::as_const(all))
        keys << i.key;
    if (const QList<DeskView *> views = viewsInOrder(); !views.isEmpty())
        m_places.sort(keys, roomsOf(views));
    arrange();
}

DeskView *DesktopIcons::viewOf(const QString &key) const
{
    for (DeskView *v : m_views)
        if (!v->areaOf(key).isNull())
            return v;
    return nullptr;
}

QPointF DesktopIcons::middleOf(const QString &key) const
{
    const DeskView *v = viewOf(key);
    return v ? QPointF(v->areaOf(key).topLeft()) + QPointF(v->cellSize().width() / 2, v->cellSize().height() / 2) : QPointF();
}

DeskView *DesktopIcons::viewAt(const QPoint &p) const
{
    const auto it = std::find_if(m_views.cbegin(), m_views.cend(), [&p](const DeskView *v) { return v->onScreen()->geometry().contains(p); });
    return it == m_views.cend() ? nullptr : *it;
}

QString DesktopIcons::iconAt(const QPoint &p) const
{
    const DeskView *v = viewAt(p);
    return v ? v->at(p) : QString();
}

// --- how they look ---

void DesktopIcons::repaint(const QSet<QString> &keys)
{
    for (const QString &k : keys)
        refresh(m_views, k);
}

void DesktopIcons::choose(const QSet<QString> &keys)
{
    const QSet<QString> before = std::exchange(m_chosen, keys);
    repaint((before - keys) + (keys - before));
}

// The current icon shows its complete name, so its size changes.
void DesktopIcons::setCurrent(const QString &key)
{
    if (m_current == key)
        return;
    refresh(m_views, m_current);
    const QString before = std::exchange(m_current, key);
    refresh(m_views, before);
    refresh(m_views, key);
}

void DesktopIcons::setActive(bool on)
{
    if (m_active == on)
        return;
    refresh(m_views, m_current); // with its present size
    m_active = on;
    m_activeFor.start();
    m_renameSoon.stop();
    for (const QString &k : std::as_const(m_chosen))
        refresh(m_views, k);
    refresh(m_views, m_current);
    if (!on)
        setFrame({});
}

void DesktopIcons::setHot(const QString &key)
{
    if (m_hot == key)
        return;
    const QString before = std::exchange(m_hot, key);
    refresh(m_views, before);
    refresh(m_views, key);
}

void DesktopIcons::setFrame(const QRect &r)
{
    const QRect before = std::exchange(m_frame, r);
    if (before != r)
        for (DeskView *v : std::as_const(m_views))
            v->moveFrame(before, r);
}

// --- the mouse ---

void DesktopIcons::press(const QPoint &at, Qt::MouseButton button, Qt::KeyboardModifiers keys)
{
    if (m_framing) // another button in between
        return;
    m_choose = false;
    const bool many = keys & (Qt::ControlModifier | Qt::ShiftModifier);
    if (std::exchange(m_keys, false))
        refresh(m_views, m_current);
    m_onRelease = Nothing;
    m_renameSoon.stop();
    m_pressed = iconAt(at);
    m_from = at;
    // A second click on the name of the chosen icon opens the field for it, but not if this click has just taken the focus from a window.
    m_onName = button == Qt::LeftButton && !keys && m_chosen == QSet<QString>{m_pressed} && m_active && m_activeFor.elapsed() > 100 && viewOf(m_pressed) && viewOf(m_pressed)->isOnName(m_pressed, at);
    if (m_pressed.isEmpty()) {
        m_framing = button == Qt::LeftButton;
        m_before = many ? m_chosen : QSet<QString>();
        choose(m_before);
        if (!many)
            setCurrent({});
        return;
    }
    if (button == Qt::LeftButton && keys & Qt::ShiftModifier) {
        const QSet<QString> range = between(m_anchor.isEmpty() ? m_pressed : m_anchor, m_pressed);
        choose(keys & Qt::ControlModifier ? m_chosen + range : range);
        setCurrent(m_pressed);
        return;
    }
    if (m_chosen.contains(m_pressed)) { // it may become a drag of all of them, so the rest waits
        if (button == Qt::LeftButton)
            m_onRelease = keys & Qt::ControlModifier ? LeaveOut : OnlyThis;
    } else {
        choose(many ? m_chosen + QSet<QString>{m_pressed} : QSet<QString>{m_pressed});
    }
    setCurrent(m_pressed);
    m_anchor = m_pressed;
}

void DesktopIcons::move(const QPoint &at, Qt::MouseButtons buttons, Qt::KeyboardModifiers keys)
{
    if (m_framing && !(buttons & Qt::LeftButton)) // let go where nobody has noticed it
        release(at, Qt::LeftButton);
    if (m_framing) {
        if (m_frame.isNull() && (at - m_from).manhattanLength() < 4)
            return;
        setHot({});
        drawFrame(at, keys);
    } else if (!buttons) {
        setHot(iconAt(at));
    } else if (!m_pressed.isEmpty() && (at - m_from).manhattanLength() >= 4) {
        m_pressed.clear();
        m_onRelease = Nothing;
        m_onName = false;
        setHot({});
        m_drag->begin(chosen(), m_from, buttons & Qt::LeftButton ? Qt::LeftButton : Qt::RightButton);
    }
}

void DesktopIcons::drawFrame(const QPoint &to, Qt::KeyboardModifiers keys)
{
    QRect all;
    for (const DeskView *v : std::as_const(m_views))
        all |= v->onScreen()->geometry();
    const QPoint end(qBound(all.left(), to.x(), all.right()), qBound(all.top(), to.y(), all.bottom()));
    const QRect r = QRect(QPoint(qMin(m_from.x(), end.x()), qMin(m_from.y(), end.y())), QPoint(qMax(m_from.x(), end.x()), qMax(m_from.y(), end.y())));
    QSet<QString> touched;
    for (const DeskView *v : std::as_const(m_views))
        for (const QString &k : v->touchedBy(r))
            touched << k;
    setFrame(r);
    choose(keys & Qt::ControlModifier ? (m_before - touched) + (touched - m_before) : m_before + touched);
}

// --- dragged icons ---

void DesktopIcons::shift(const QStringList &keys, const QPoint &from, const QPoint &to)
{
    QList<std::pair<QString, QPointF>> corners;
    for (const QString &k : keys)
        if (const DeskView *v = viewOf(k))
            corners.append({k, v->cornerOf(k) + to - from});
    put(corners, to);
}

void DesktopIcons::gather(const QStringList &keys, const QPoint &at)
{
    const DeskView *v = viewAt(at);
    if (!v)
        return;
    QList<std::pair<QString, QPointF>> corners;
    for (const QString &k : keys)
        corners.append({k, at + QPointF(-v->cellSize().width() / 2, v->cellSize().height() * (corners.size() - 0.25))});
    put(corners, at);
}

// Each goes to its cell if that is free, and otherwise to the nearest one that is. The icons that are there already stay.
void DesktopIcons::put(const QList<std::pair<QString, QPointF>> &corners, const QPoint &pointer)
{
    const QList<DeskView *> views = viewsInOrder();
    const QList<DeskPlaces::Room> rooms = roomsOf(views);
    QStringList keys;
    for (const auto &[key, corner] : corners)
        keys << key;
    if (const auto gap = m_auto ? gapAt(pointer) : std::nullopt) {
        for (int n = 0; n < keys.size(); ++n)
            m_places.put(keys[n], {int(views.indexOf(gap->first)), inGap(gap->second, n)}, rooms);
        return arrange();
    }
    QList<QList<QPointF>> taken;
    for (const DeskView *v : views)
        taken << cellsOf(v, keys);
    struct Wish { QString key; int room; QPointF cell; };
    QList<Wish> wishes;
    for (const auto &[key, corner] : corners) {
        const auto on = [&views](const QPointF &p) { return std::find_if(views.cbegin(), views.cend(), [&p](const DeskView *v) { return v->onScreen()->geometry().contains(p.toPoint()); }) - views.cbegin(); };
        const DeskView *here = viewAt(pointer);
        if (!here)
            return;
        auto room = on(corner + QPointF(here->cellSize().width() / 2, here->cellSize().height() / 2)); // where its middle is
        if (room == views.size())
            room = views.indexOf(here);
        wishes.append({key, int(room), views[room]->cellOf(corner)});
    }
    for (const bool exactly : {true, false})
        wishes.removeIf([&](const Wish &w) {
            QPointF cell = m_align ? QPointF(w.cell.toPoint()) : w.cell;
            QList<QPointF> &full = taken[w.room];
            if (m_align && (!rooms[w.room].contains(cell) || std::any_of(full.cbegin(), full.cend(), [&cell](const QPointF &t) { return DeskPlaces::overlap(t, cell); }))) {
                if (exactly)
                    return false;
                cell = DeskPlaces::nearest(w.cell, rooms[w.room], full, true);
            }
            full << cell;
            m_places.put(w.key, {w.room, cell}, rooms);
            return true;
        });
    arrange();
}

// Before or after the nearest icon, and at the top left if there is none
std::optional<DesktopIcons::Gap> DesktopIcons::gapAt(const QPoint &p) const
{
    const DeskView *v = viewAt(p);
    if (!v)
        return {};
    Gap best{v, {}};
    double least = -1;
    for (const DeskView::Placed &i : v->placed()) {
        const QPointF way = p - v->cornerOf(i.key) - QPointF(v->cellSize().width() / 2, v->cellSize().height() / 2);
        if (const double far = QPointF::dotProduct(way, way); least < 0 || far < least) {
            least = far;
            best.second = i.cell + QPointF(0, way.y() > 0 ? 1 : 0);
        }
    }
    return best;
}

void DesktopIcons::showGap()
{
    const auto now = m_auto && m_drag->isPlacing() ? gapAt(m_drag->pointer()) : std::nullopt, before = std::exchange(m_gap, now);
    if (now == before)
        return;
    for (const auto &g : {before, now})
        if (g)
            for (DeskView *v : std::as_const(m_views))
                if (v == g->first)
                    v->refreshGap(g->second);
}

void DesktopIcons::release(const QPoint &at, Qt::MouseButton button)
{
    if (button == Qt::LeftButton && std::exchange(m_framing, false)) {
        setFrame({});
        setHot(iconAt(at));
        return;
    }
    const QString pressed = std::exchange(m_pressed, {});
    if (button == Qt::LeftButton && m_onRelease != Nothing && iconAt(at) == pressed)
        choose(m_onRelease == OnlyThis ? QSet<QString>{pressed} : m_chosen - QSet<QString>{pressed});
    m_onRelease = Nothing;
    if (button == Qt::LeftButton && std::exchange(m_onName, false) && iconAt(at) == pressed)
        m_renameSoon.start(); // unless it becomes a double click
}

void DesktopIcons::doubleClick(const QPoint &at, Qt::MouseButton button)
{
    const QString key = iconAt(at);
    if (button != Qt::LeftButton || key.isEmpty())
        return press(at, button, Qt::NoModifier);
    m_onRelease = Nothing;
    m_onName = false;
    m_renameSoon.stop();
    m_actions->open(m_chosen.contains(key) ? chosen() : QStringList{key});
}

void DesktopIcons::leave() { setHot({}); }

// All icons in the rectangle from one to the other
QSet<QString> DesktopIcons::between(const QString &a, const QString &b) const
{
    QSet<QString> all{a, b};
    const DeskView *v = viewOf(a);
    const QPointF p = middleOf(a), q = middleOf(b);
    if (!v || viewOf(b) != v)
        return all;
    const QRectF area = QRectF(QPointF(qMin(p.x(), q.x()), qMin(p.y(), q.y())), QPointF(qMax(p.x(), q.x()), qMax(p.y(), q.y()))).adjusted(-1, -1, 1, 1);
    for (const QString &k : inOrder())
        if (viewOf(k) == v && area.contains(middleOf(k)))
            all << k;
    return all;
}

// --- the keys ---

QStringList DesktopIcons::inOrder() const
{
    QList<std::tuple<qsizetype, int, double, QString>> all;
    for (const DeskView *v : m_views)
        for (const DeskView::Placed &p : v->placed())
            all.append({m_views.indexOf(v), qRound(p.cell.x()), p.cell.y(), p.key});
    std::sort(all.begin(), all.end());
    QStringList keys;
    for (const auto &a : std::as_const(all))
        keys << std::get<3>(a);
    return keys;
}

QStringList DesktopIcons::chosen() const
{
    QStringList all = inOrder();
    all.removeIf([this](const QString &k) { return !m_chosen.contains(k); });
    return all;
}

// The nearest one in the direction of an arrow key, not further to the side than it is ahead
QString DesktopIcons::nextOne(int key) const
{
    const QStringList all = inOrder();
    if (all.isEmpty() || m_current.isEmpty() || key == Qt::Key_Home)
        return all.value(0);
    if (key == Qt::Key_End)
        return all.constLast();
    const DeskView *v = viewOf(m_current);
    const QPointF from = middleOf(m_current);
    QString best;
    double least = 1e9;
    for (const QString &k : all) {
        const QPointF d = middleOf(k) - from;
        const double x = d.x() / v->cellSize().width(), y = d.y() / v->cellSize().height();
        const double ahead = key == Qt::Key_Right ? x : key == Qt::Key_Left ? -x : key == Qt::Key_Down ? y : -y;
        const double aside = qAbs(key == Qt::Key_Right || key == Qt::Key_Left ? y : x), far = ahead * ahead + aside * aside;
        if (ahead > 0.1 && aside <= ahead + 0.01 && far < least) {
            least = far;
            best = k;
        }
    }
    return best;
}

// The next icon whose name begins with what is typed. The same letter again goes on to the next one.
QString DesktopIcons::typed(const QString &letters)
{
    const bool on = m_typedAt.isValid() && m_typedAt.elapsed() < 1000;
    m_typed = on ? m_typed + letters : letters;
    m_typedAt.start();
    const bool same = m_typed.count(m_typed.at(0), Qt::CaseInsensitive) == m_typed.size();
    const QString wanted = same ? m_typed.left(1) : m_typed;
    const QStringList all = inOrder();
    const qsizetype from = qMax(qsizetype(0), all.indexOf(m_current)) + (same && all.contains(m_current) ? 1 : 0);
    for (qsizetype n = 0; n < all.size(); ++n) {
        const QString &k = all[(from + n) % all.size()];
        if (DeskItems::instance()->find(k)->name.startsWith(wanted, Qt::CaseInsensitive))
            return k;
    }
    return {};
}

bool DesktopIcons::key(QKeyEvent *e)
{
    const Qt::KeyboardModifiers held = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    const bool ctrl = held & Qt::ControlModifier, shift = held & Qt::ShiftModifier;
    m_renameSoon.stop();
    m_choose = false;
    const auto go = [&](const QString &to) {
        if (to.isEmpty())
            return;
        m_keys = true;
        refresh(m_views, m_current);
        if (shift)
            choose(between(m_anchor.isEmpty() ? to : m_anchor, to));
        else if (!ctrl)
            choose({to});
        if (!shift)
            m_anchor = to;
        setCurrent(to);
        refresh(m_views, to);
    };
    switch (e->key()) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Home:
    case Qt::Key_End:
        if (held & (Qt::AltModifier | Qt::MetaModifier))
            return false;
        go(nextOne(e->key()));
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (held == Qt::AltModifier)
            m_actions->properties(chosen());
        if (held)
            return held == Qt::AltModifier;
        m_actions->open(chosen());
        return true;
    case Qt::Key_Delete:
        if (held & ~Qt::ShiftModifier)
            break;
        if (!e->isAutoRepeat())
            m_actions->remove(chosen(), shift);
        return true;
    case Qt::Key_Escape:
        if (m_actions->forgetCut())
            return true;
        if (m_framing) {
            m_framing = false;
            setFrame({});
            choose(m_before);
        } else {
            choose({});
        }
        return true;
    case Qt::Key_F2:
        rename(m_chosen.contains(m_current) ? m_current : chosen().value(0));
        return true;
    case Qt::Key_F5:
        DeskItems::instance()->reload();
        return true;
    case Qt::Key_Space:
        if (m_current.isEmpty() || (m_typedAt.isValid() && m_typedAt.elapsed() < 1000 && !ctrl))
            break; // a part of the typed name
        choose(ctrl && m_chosen.contains(m_current) ? m_chosen - QSet<QString>{m_current} : m_chosen + QSet<QString>{m_current});
        return true;
    default:
        break;
    }
    if (e->matches(QKeySequence::SelectAll)) {
        const QStringList all = inOrder();
        choose({all.cbegin(), all.cend()});
        return true;
    }
    if (const bool cut = e->matches(QKeySequence::Cut); cut || e->matches(QKeySequence::Copy)) {
        m_actions->copy(chosen(), cut);
        return true;
    }
    if (e->matches(QKeySequence::Paste) || e->matches(QKeySequence::Undo) || (held == Qt::ControlModifier && e->key() == Qt::Key_D)) {
        if (!e->isAutoRepeat())
            e->key() == Qt::Key_D ? m_actions->remove(chosen()) : e->matches(QKeySequence::Paste) ? m_actions->paste() : m_actions->undo();
        return true;
    }
    if (e->text().isEmpty() || !e->text().at(0).isPrint() || held & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
        return false;
    if (const QString to = typed(e->text()); !to.isEmpty()) {
        m_keys = true;
        choose({to});
        m_anchor = to;
        setCurrent(to);
        refresh(m_views, to);
    }
    return true;
}

// --- what they say about themselves ---

QString DesktopIcons::noteAt(const QPoint &at) const
{
    const DeskItem *i = DeskItems::instance()->find(iconAt(at));
    if (!i)
        return {};
    switch (i->kind) {
    case DeskItem::Computer: return tr("Shows the disk drives and hardware connected to this computer.");
    case DeskItem::Bin: return tr("Contains the files and folders that you have deleted.");
    case DeskItem::Home: return {};
    case DeskItem::Starter: return i->note;
    default: break;
    }
    if (!i->target.isEmpty()) {
        const QFileInfo to(QFile::decodeName(i->target));
        return tr("Location: %1 (%2)").arg(to.fileName(), QDir::cleanPath(to.path()));
    }
    if (i->kind == DeskItem::Folder)
        return i->created.isValid() ? tr("Date created: %1").arg(Labw10::dateAndTime(i->created)) : tr("Date modified: %1").arg(Labw10::dateAndTime(i->changed));
    if (const QSize full = m_thumbnails->fullSize(i->key); i->picture && full.isValid() && !full.isEmpty())
        return tr("Item type: %1\nDimensions: %2 x %3\nSize: %4").arg(i->type).arg(full.width()).arg(full.height()).arg(Labw10::inBytes(i->size));
    return tr("Type: %1\nSize: %2\nDate modified: %3").arg(i->type, Labw10::inBytes(i->size), Labw10::dateAndTime(i->changed));
}

void DesktopIcons::contextMenu(DeskView *view, const QPoint &at) { m_actions->menu(view, at); }

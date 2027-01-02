// SPDX-License-Identifier: GPL-2.0-or-later
#include "start.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/fieldbutton.h"
#include "common/fileclip.h"
#include "common/filemanager.h"
#include "common/filetype.h"
#include "common/scroll.h"
#include "common/users.h"
#include "dragpicture.h"
#include "flyout.h"
#include "look.h"
#include "power.h"
#include "shell.h"
#include "tasklist.h"

#include <QApplication>
#include <QDate>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPropertyAnimation>
#include <QSaveFile>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <pwd.h>
#include <unistd.h>

static void go(const App *a)
{
    Flyout::dismissAll();
    Apps::launch(a);
}

// --- folders on Start ---

static bool isAddress(const QString &id) { return id.contains(QStringLiteral(":///")); }
static bool isSame(const QString &id, const QString &other) { return id.compare(other, isAddress(id) ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0; }
static QByteArray folderOf(const QString &id) { return id.startsWith(u"file://") ? QByteArray::fromPercentEncoding(id.mid(7).toLatin1()) : QByteArray(); }

static QString placeName(const QString &id)
{
    if (id == u"computer:///")
        return QObject::tr("This PC");
    if (id == u"trash:///")
        return QObject::tr("Recycle Bin");
    const QByteArray folder = folderOf(id);
    return folder == QFile::encodeName(QDir::homePath()) ? User::of(getuid(), false).fullName : FileType::nameOf(folder);
}

static QString placeIcon(const QString &id)
{
    return id == u"computer:///" ? QStringLiteral("computer") : id == u"trash:///" ? QStringLiteral("user-trash") : folderOf(id) == QFile::encodeName(QDir::homePath()) ? QStringLiteral("user-home") : QStringLiteral("folder");
}

static void goTo(const QString &id)
{
    Flyout::dismissAll();
    if (const QByteArray folder = folderOf(id); !folder.isEmpty())
        FileManager::open({folder});
    else
        Apps::start({QStringLiteral("pcmanfm-qt"), id});
}

// Entries shared by the right-click menus of the app list and the tiles
static void addAppEntries(QMenu *m, const App *a, qreal dpr)
{
    const QString id = a->id;
    const bool bar = TaskList::isPinned(id);
    m->addAction(Labw10::symbol(bar ? QStringLiteral("unpin") : QStringLiteral("pin"), 16, Qt::white, dpr),
                 bar ? QObject::tr("Unpin from taskbar") : QObject::tr("Pin to taskbar"), m, [id, bar] { TaskList::setPinned(id, !bar); });
    if (!a->actions.isEmpty())
        m->addSeparator();
    for (const App::Action &act : a->actions)
        m->addAction(act.icon.isEmpty() ? QIcon() : Look::appIcon(act.icon), Look::menuText(act.name), m, [a, act] { Flyout::dismissAll(); Apps::launchAction(a, act); });
}

static QAction *pinToStart(QMenu *m, const QString &id, qreal dpr)
{
    const bool on = TileArea::instance()->isPinned(id);
    return m->addAction(Labw10::symbol(on ? QStringLiteral("unpin") : QStringLiteral("pin"), 16, Qt::white, dpr),
                        on ? QObject::tr("Unpin from Start") : QObject::tr("Pin to Start"), m, [id, on] { TileArea::instance()->setPinned(id, !on); });
}

// A program, a folder or a place of the desktop goes to another place among the tiles, or to the desktop, where it becomes a shortcut.
static void drag(QWidget *from, const QString &id)
{
    const App *a = isAddress(id) ? nullptr : Apps::instance()->byId(id);
    const QByteArray file = a ? a->file : folderOf(id);
    QMimeData *data = file.isEmpty() ? new QMimeData : FileClip::data({{FileClip::addressOf(file)}, false}, true);
    data->setData(QString::fromLatin1(TileArea::format), id.toUtf8());
    auto *drag = new QDrag(from); // Qt deletes it.
    drag->setMimeData(data);
    const QImage tile = TileArea::instance()->pictureOf(id);
    const DragPicture picture({{tile, -QRectF(QPointF(), tile.deviceIndependentSize()).center()}}, tile.devicePixelRatio(), drag);
    drag->exec(Qt::CopyAction | Qt::LinkAction); // Wayland does not know shortcuts, and a drag without any other action would fail.
}

// A finger arrives as a mouse whose button is down. Two of them scroll, which a drag would end, so a finger drags nothing. It does not hover either.
// Only the kind of device tells: to Qt, every mouse on Wayland is a touchpad, and that has a finger as its pointer too.
static bool isFinger(const QMouseEvent *e) { return e->device()->type() == QInputDevice::DeviceType::TouchScreen; }

// --- app list ------------------------------------------------------------------------------------

static constexpr int rowHeight = 36;

AppList::AppList(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    connect(Apps::instance(), &Apps::changed, this, &AppList::reload);
    reload();
}

void AppList::reload()
{
    m_rows.clear();
    // Remember when each program was first seen, to list new ones on top for a week.
    QSettings seen(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/apps.ini"), QSettings::IniFormat);
    const bool first = seen.allKeys().isEmpty();
    const QDate today = QDate::currentDate();
    QList<std::pair<QDate, const App *>> fresh;
    for (const App *a : Apps::instance()->all()) {
        const QString key = QString(a->id).replace(u'/', u'-');
        if (!seen.contains(key))
            seen.setValue(key, first ? QString() : today.toString(Qt::ISODate));
        const QDate d = QDate::fromString(seen.value(key).toString(), Qt::ISODate);
        if (d.isValid() && d.daysTo(today) < 7)
            fresh.append({d, a});
    }
    std::stable_sort(fresh.begin(), fresh.end(), [](const auto &x, const auto &y) { return x.first > y.first; });
    const auto wants = [](const char *key, bool fallback) { return Labw10::settings().value(QLatin1StringView(key), fallback).toBool(); };
    if (!wants("start/recentlyAdded", true))
        fresh.clear();
    if (!fresh.isEmpty()) {
        m_rows.append(Row{tr("Recently added"), nullptr, false});
        for (qsizetype i = 0; i < qMin<qsizetype>(3, fresh.size()); ++i)
            m_rows.append(Row{{}, fresh[i].second, false});
    }
    if (wants("start/mostUsed", false)) {
        // Programs that are pinned are at hand anyway.
        QList<const App *> used = Apps::instance()->mostUsed(20);
        used.removeIf([](const App *a) { return !Apps::usedOften(a) || TaskList::isPinned(a->id) || (TileArea::instance() && TileArea::instance()->isPinned(a->id)); });
        if (!used.isEmpty())
            m_rows.append(Row{tr("Most used"), nullptr, false});
        for (const App *a : used.first(qMin<qsizetype>(6, used.size())))
            m_rows.append(Row{{}, a, false});
    }

    QString letter;
    for (const App *a : Apps::instance()->all()) {
        const QChar c = a->name.at(0).toUpper();
        const QString l = c.isLetter() ? QString(c.decomposition().isEmpty() ? c : c.decomposition().at(0)) : QStringLiteral("#");
        if (l != letter)
            m_rows.append(Row{letter = l, nullptr, false});
        m_rows.append(Row{{}, a, std::any_of(fresh.begin(), fresh.end(), [a](const auto &f) { return f.second == a; })});
    }
    updateGeometry();
    setMinimumHeight(sizeHint().height());
    update();
}

QSize AppList::sizeHint() const { return {260, int(m_rows.size()) * rowHeight + 20}; }

static QRect rowAt(int i, int width) { return {0, i * rowHeight + 10, width, rowHeight}; }

QList<QRect> AppList::parts() const
{
    QList<QRect> l;
    for (int i = 0; i < m_rows.size(); ++i)
        l << rowAt(i, width());
    return l;
}

void AppList::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setFont(Labw10::uiFont());
    const qreal dpr = devicePixelRatioF();
    for (int i = e->rect().top() / rowHeight; i < m_rows.size() && i * rowHeight <= e->rect().bottom(); ++i) {
        const Row &row = m_rows[i];
        const QRect r = rowAt(i, width());
        if (!row.app) {
            p.setPen(Qt::white);
            Look::text(p, r.adjusted(row.heading.size() == 1 ? 24 : 16, 0, 0, 0), Qt::AlignLeft, row.heading);
            continue;
        }
        if (i == m_hover)
            p.fillRect(r, Look::over(Look::flyout, i == m_down ? 0x38 : 0x20));
        p.drawPixmap(16, r.y() + 6, Look::pixmap(Look::appIcon(row.app->icon), 24, dpr));
        p.setPen(Qt::white);
        const QRect text = r.adjusted(48, row.isNew ? -8 : -1, -8, row.isNew ? -8 : -1);
        Look::text(p, text, Qt::AlignLeft, p.fontMetrics().elidedText(row.app->name, Qt::ElideRight, text.width()));
        if (row.isNew) {
            p.setPen(Look::underline);
            Look::text(p, text.translated(0, 16), Qt::AlignLeft, tr("New"));
        }
    }
}

void AppList::mouseMoveEvent(QMouseEvent *e)
{
    if (m_down >= 0 && e->buttons() & Qt::LeftButton && (e->position().toPoint() - m_press).manhattanLength() > QApplication::startDragDistance()) {
        const App *a = m_rows[std::exchange(m_down, -1)].app;
        m_hover = -1;
        update();
        return isFinger(e) ? void() : drag(this, a->id);
    }
    if (isFinger(e) && e->type() == QEvent::MouseMove)
        return;
    const int i = (int(e->position().y()) - 10) / rowHeight;
    const int h = i >= 0 && i < m_rows.size() && m_rows[i].app ? i : -1;
    if (std::exchange(m_hover, h) != h)
        update();
}

void AppList::mousePressEvent(QMouseEvent *e)
{
    m_press = e->position().toPoint();
    mouseMoveEvent(e);
    m_down = m_hover;
    update();
    if (e->button() == Qt::RightButton && m_hover >= 0) {
        const App *a = m_rows[m_hover].app;
        QMenu *m = Look::darkMenu(this);
        pinToStart(m, a->id, devicePixelRatioF());
        addAppEntries(m, a, devicePixelRatioF());
        m->popup(e->globalPosition().toPoint());
        m_down = -1;
    }
}

void AppList::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = std::exchange(m_down, -1);
    update();
    if (e->button() == Qt::LeftButton && i >= 0 && i == m_hover)
        go(m_rows[i].app);
}

// It scrolls, so what was pressed is no longer meant.
void AppList::moveEvent(QMoveEvent *)
{
    if (m_hover >= 0 || m_down >= 0)
        leaveEvent(nullptr);
}

// --- tiles ---------------------------------------------------------------------------------------

static TileArea *theTiles = nullptr;
TileArea *TileArea::instance() { return theTiles; }

static QString tilesFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/labw10/start.json"); }

static constexpr int headerHeight = 40, firstHeader = 49;

int TileArea::columns() { return Labw10::settings().value(QStringLiteral("start/moreTiles")).toBool() ? 8 : 6; }

TileArea::TileArea(QWidget *parent) : QWidget(parent)
{
    theTiles = this;
    setMouseTracking(true);
    setAcceptDrops(true);
    m_scroll.setInterval(16);
    connect(&m_scroll, &QTimer::timeout, this, &TileArea::scrollOn);
    load();
    connect(Apps::instance(), &Apps::changed, this, [this] { putBack(); m_hover = m_down = {}; place(); });
}

void TileArea::load()
{
    m_groups.clear();
    QFile f(tilesFile());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &g : QJsonDocument::fromJson(f.readAll()).array()) {
            Group group{g[u"name"].toString(), {}, {}, 0};
            for (const QJsonValue &t : g[u"tiles"].toArray())
                group.tiles.append({t[u"id"].toString(), t[u"size"].toString() == u"small", {}});
            m_groups.append(group);
        }
    } else { // first start: what the installer brought
        Group g{QStringLiteral("Everyday"), {}, {}, 0};
        for (const char *id : {"pcmanfm-qt", "qterminal", "featherpad"})
            if (Apps::instance()->byId(QLatin1StringView(id)))
                g.tiles.append({QLatin1StringView(id), false, {}});
        m_groups.append(g);
    }
    place();
}

void TileArea::save() const
{
    QJsonArray groups;
    for (const Group &g : m_groups) {
        QJsonArray tiles;
        for (const Tile &t : g.tiles)
            tiles.append(QJsonObject{{QStringLiteral("id"), t.id}, {QStringLiteral("size"), t.small ? QStringLiteral("small") : QStringLiteral("medium")}});
        groups.append(QJsonObject{{QStringLiteral("name"), g.name}, {QStringLiteral("tiles"), tiles}});
    }
    QDir().mkpath(QFileInfo(tilesFile()).path());
    QSaveFile f(tilesFile());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(groups).toJson());
        f.commit();
    }
}

void TileArea::place()
{
    const int across = columns();
    int y = 0;
    for (int g = 0; g < m_groups.size(); ++g) {
        Group &group = m_groups[g];
        const int h = g == 0 ? firstHeader : headerHeight;
        group.header = QRect(0, y, groupWidth(), h);
        y += h;
        QList<std::array<bool, 8>> used; // rows of cells
        const auto fits = [&](int c, int r, int n) {
            if (c + n > across)
                return false;
            while (used.size() < r + n)
                used.append(std::array<bool, 8>{});
            for (int i = 0; i < n * n; ++i)
                if (used[r + i / n][c + i % n])
                    return false;
            return true;
        };
        int rows = 0;
        for (Tile &t : group.tiles) {
            const int n = t.small ? 1 : 2;
            for (int k = 0;; ++k) {
                const int c = k % across, r = k / across;
                if (!fits(c, r, n))
                    continue;
                for (int i = 0; i < n * n; ++i)
                    used[r + i / n][c + i % n] = true;
                const int size = n * cell + (n - 1) * gap;
                t.rect = QRect(c * (cell + gap), y + r * (cell + gap), size, size);
                rows = qMax(rows, r + n);
                break;
            }
        }
        y += rows * (cell + gap) - (rows ? gap : 0);
        group.bottom = y;
    }
    setMinimumHeight(y + headerHeight);
    updateGeometry();
    update();
}

QSize TileArea::sizeHint() const { return {groupWidth(), minimumHeight()}; }

QList<QRect> TileArea::parts() const
{
    QList<QRect> l;
    for (const Group &g : m_groups) {
        l << g.header;
        for (const Tile &t : g.tiles)
            l << t.rect;
    }
    return l;
}

bool TileArea::isPinned(const QString &id) const { return find(id).group >= 0; }

TileArea::Spot TileArea::find(const QString &id) const
{
    for (int g = 0; g < m_groups.size(); ++g)
        for (int t = 0; t < m_groups[g].tiles.size(); ++t)
            if (isSame(m_groups[g].tiles[t].id, id))
                return {g, t};
    return {};
}

void TileArea::setPinned(const QString &id, bool on)
{
    if (on == isPinned(id))
        return;
    putBack();
    if (on) {
        if (m_groups.isEmpty())
            m_groups.append(Group{});
        m_groups.last().tiles.append({id, false, {}});
    } else {
        for (Group &g : m_groups)
            g.tiles.removeIf([&](const Tile &t) { return isSame(t.id, id); });
        m_groups.removeIf([](const Group &g) { return g.tiles.isEmpty(); });
    }
    m_hover = m_down = {};
    place();
    save();
}

void TileArea::follow(const QString &from, const QString &to)
{
    bool found = false;
    for (Group &g : m_groups)
        for (Tile &t : g.tiles)
            if (isSame(t.id, from)) {
                t.id = to;
                found = true;
            }
    if (!found)
        return;
    update();
    save();
}

TileArea::Spot TileArea::at(const QPoint &p) const
{
    for (int g = 0; g < m_groups.size(); ++g)
        for (int t = 0; t < m_groups[g].tiles.size(); ++t)
            if (m_groups[g].tiles[t].rect.contains(p))
                return {g, t};
    return {};
}

int TileArea::headerAt(const QPoint &p) const
{
    for (int g = 0; g < m_groups.size(); ++g)
        if (m_groups[g].header.contains(p))
            return g;
    return -1;
}

// A tile whose icon is mostly dark gets a light background, as on Windows.
static bool isDark(const QString &icon)
{
    static QHash<QString, bool> cache;
    if (auto it = cache.constFind(icon); it != cache.constEnd())
        return *it;
    const QImage i = Look::appIcon(icon).pixmap(QSize(32, 32), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
    qint64 sum = 0, n = 0;
    for (int y = 0; y < i.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(i.constScanLine(y));
        for (int x = 0; x < i.width(); ++x) {
            if (qAlpha(line[x]) > 128) {
                sum += qMax(qRed(line[x]), qMax(qGreen(line[x]), qBlue(line[x])));
                ++n;
            }
        }
    }
    return cache[icon] = n && sum / n < 60;
}

void TileArea::paintTile(QPainter &p, const Tile &t, const QRect &r, bool hover, bool down) const
{
    const bool place = isAddress(t.id);
    const App *a = place ? nullptr : Apps::instance()->byId(t.id);
    const QString icon = place ? placeIcon(t.id) : a ? a->icon : QString();
    const bool light = isDark(icon);
    const QRect box = down ? r.adjusted(2, 2, -2, -2) : r;
    p.fillRect(box, light ? Look::tileLight : Look::tile);
    const int size = t.small ? 24 : 32;
    p.drawPixmap(box.x() + (box.width() - size) / 2, box.y() + (box.height() - size) / 2 - (t.small ? 0 : 2),
                 Look::pixmap(Look::appIcon(icon), size, devicePixelRatioF()));
    if (!t.small) {
        p.setPen(light ? Qt::black : Qt::white);
        p.setFont(Labw10::uiFont());
        // up to two lines at the bottom
        const QString name = place ? placeName(t.id) : a ? a->name : t.id;
        Look::paragraph(&p, p.font(), box.adjusted(8, 0, -6, -6), name, name.contains(u' ') ? 2 : 1, Qt::AlignBottom);
    }
    if (hover) {
        p.setPen(QPen(QColor(0xff, 0xff, 0xff, 0x66), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(1, 1, -1, -1));
    }
}

QImage TileArea::pictureOf(const QString &id) const
{
    const Spot s = find(id);
    const Tile t = s.group < 0 ? Tile{id, false, {}} : m_groups[s.group].tiles[s.tile];
    const int size = t.small ? cell : 2 * cell + gap;
    QImage picture((QSizeF(size, size) * devicePixelRatioF()).toSize(), QImage::Format_ARGB32_Premultiplied);
    picture.setDevicePixelRatio(devicePixelRatioF());
    picture.fill(Qt::transparent);
    QPainter p(&picture);
    paintTile(p, t, QRect(0, 0, size, size), true, false);
    return picture;
}

void TileArea::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    for (int g = 0; g < m_groups.size(); ++g) {
        const Group &group = m_groups[g];
        const bool hovered = g == m_headerHover && m_drag.group < 0;
        if (!group.name.isEmpty() || hovered) {
            p.setFont(Labw10::uiFont());
            p.setPen(group.name.isEmpty() ? Look::dim : QColor(Qt::white));
            Look::text(p, QRect(group.header.x(), group.header.bottom() - 26, group.header.width(), 15), Qt::AlignLeft, group.name.isEmpty() ? tr("Name group") : group.name);
        }
        for (int t = 0; t < group.tiles.size(); ++t) {
            const Spot s{g, t};
            if (s == m_drag) { // its place is kept free while it is dragged
                p.fillRect(group.tiles[t].rect, Look::over(Look::flyout, 0x08));
                continue;
            }
            paintTile(p, group.tiles[t], group.tiles[t].rect, s == m_hover && m_drag.group < 0, s == m_down);
        }
    }
}

void TileArea::mousePressEvent(QMouseEvent *e)
{
    m_press = e->position().toPoint();
    const Spot s = at(m_press);
    if (e->button() == Qt::RightButton) {
        if (s.group >= 0)
            menu(s, e->globalPosition().toPoint());
        return;
    }
    m_down = s;
    update();
}

void TileArea::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint p = e->position().toPoint();
    if (m_down.group >= 0 && (p - m_press).manhattanLength() > QApplication::startDragDistance()) {
        const Spot s = std::exchange(m_down, Spot{});
        m_hover = {};
        update();
        return isFinger(e) ? void() : drag(this, m_groups[s.group].tiles[s.tile].id);
    }
    if (isFinger(e))
        return;
    const Spot s = at(p);
    const int header = headerAt(p);
    if (!(s == m_hover) || header != m_headerHover) {
        m_hover = s;
        m_headerHover = header;
        update();
    }
}

// --- dragged tiles ---

// One of the tiles, or a program from the list, which gets a new one here
void TileArea::dragEnterEvent(QDragEnterEvent *e)
{
    const QString id = QString::fromUtf8(e->mimeData()->data(QString::fromLatin1(format)));
    if (!e->source() || id.isEmpty())
        return;
    m_before = m_groups;
    m_drag = find(id);
    if (m_drag.group < 0) {
        if (m_groups.isEmpty())
            m_groups.append(Group{});
        m_groups.last().tiles.append({id, false, {}});
        m_drag = {int(m_groups.size()) - 1, int(m_groups.last().tiles.size()) - 1};
        place();
    }
    dragMoveEvent(e);
}

void TileArea::dragMoveEvent(QDragMoveEvent *e)
{
    if (m_drag.group < 0)
        return e->ignore();
    e->setDropAction(Qt::LinkAction);
    e->accept();
    if (DragPicture *p = DragPicture::current())
        p->say(DragPicture::Nothing);
    m_mouse = e->position().toPoint();
    dragTo(m_mouse);
    m_scroll.start();
}

void TileArea::dragLeaveEvent(QDragLeaveEvent *)
{
    if (DragPicture *p = DragPicture::current())
        p->leave();
    putBack();
}

void TileArea::dropEvent(QDropEvent *e)
{
    if (m_drag.group < 0)
        return e->ignore();
    e->setDropAction(Qt::LinkAction);
    e->accept();
    m_drag = {};
    m_groups.removeIf([](const Group &g) { return g.tiles.isEmpty(); });
    place();
    save();
}

// It has gone elsewhere, and so nothing changes here.
void TileArea::putBack()
{
    if (m_drag.group < 0)
        return;
    m_drag = {};
    m_groups = m_before;
    place();
}

// While something is dragged there is no wheel. Near the upper and the lower edge the tiles move by themselves.
void TileArea::scrollOn()
{
    constexpr int near = 36;
    auto *area = qobject_cast<QScrollArea *>(parentWidget()->parentWidget());
    const int y = mapTo(parentWidget(), m_mouse).y(), beyond = qMin(0, y - near) + qMax(0, y - parentWidget()->height() + near);
    if (m_drag.group < 0 || !area || !beyond)
        return m_scroll.stop();
    const int before = area->verticalScrollBar()->value();
    area->verticalScrollBar()->setValue(before + beyond / 4);
    if (const int way = area->verticalScrollBar()->value() - before) {
        m_mouse.ry() += way;
        dragTo(m_mouse);
    }
}

void TileArea::dragTo(const QPoint &p)
{
    // Below everything: start a new group
    const Tile moving = m_groups[m_drag.group].tiles[m_drag.tile];
    int target = -1;
    for (int g = 0; g < m_groups.size(); ++g)
        if (p.y() < m_groups[g].bottom + headerHeight / 2) {
            target = g;
            break;
        }
    if (target < 0) {
        if (m_drag.group == m_groups.size() - 1 && m_groups.last().tiles.size() == 1)
            return; // it already has its own group at the end
        m_groups[m_drag.group].tiles.removeAt(m_drag.tile);
        m_groups.append(Group{QString(), {moving}, {}, 0});
        m_drag = {int(m_groups.size()) - 1, 0};
        place();
        return;
    }
    // Take the place of the tile under the pointer, or go to the end of the group
    int index = int(m_groups[target].tiles.size());
    for (int t = 0; t < m_groups[target].tiles.size(); ++t) {
        if (m_groups[target].tiles[t].rect.adjusted(0, 0, gap, gap).contains(p)) {
            index = t;
            break;
        }
    }
    if (target == m_drag.group) {
        if (index == m_drag.tile)
            return;
        if (index == m_groups[target].tiles.size())
            --index;
        m_groups[target].tiles.move(m_drag.tile, index);
    } else {
        m_groups[m_drag.group].tiles.removeAt(m_drag.tile);
        m_groups[target].tiles.insert(index, moving);
    }
    m_drag = {target, index};
    place();
}

void TileArea::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const Spot s = std::exchange(m_down, Spot{});
    const QPoint p = e->position().toPoint();
    update();
    if (const QString id = s.group >= 0 && s == at(p) ? m_groups[s.group].tiles[s.tile].id : QString(); isAddress(id))
        goTo(id);
    else if (!id.isEmpty())
        go(Apps::instance()->byId(id));
    else if (const int header = headerAt(p); header >= 0 && header == headerAt(m_press))
        rename(header);
}

void TileArea::leaveEvent(QEvent *)
{
    m_hover = m_down = {};
    m_headerHover = -1;
    update();
}

void TileArea::moveEvent(QMoveEvent *)
{
    m_press = {-1, -1};
    if (m_hover.group >= 0 || m_down.group >= 0 || m_headerHover >= 0)
        leaveEvent(nullptr);
}

void TileArea::rename(int g)
{
    const QRect header = m_groups[g].header;
    m_renamed = g;
    m_edit = new QLineEdit(m_groups[g].name, this);
    m_edit->setGeometry(header.x(), header.bottom() - 35, header.width(), 32);
    m_edit->setFont(Look::fieldFont(12));
    m_edit->setTextMargins(0, 0, FieldButton::wide - 2, 2); // puts the text on the line where the name was, and keeps it away from the cross
    m_edit->setStyleSheet(QStringLiteral("background: white; color: black; border: 2px solid %1; padding-left: 4px; selection-background-color: %1; selection-color: white").arg(Labw10::accent().name()));
    auto *clear = new FieldButton(QStringLiteral("cancel"), tr("Clear"), m_edit);
    clear->place(m_edit->size());
    clear->setVisible(!m_edit->text().isEmpty());
    connect(clear, &QAbstractButton::clicked, m_edit, &QLineEdit::clear);
    connect(m_edit, &QLineEdit::textChanged, clear, [clear](const QString &t) { clear->setVisible(!t.isEmpty()); });
    connect(m_edit, &QLineEdit::returnPressed, this, [this] { endRename(true); });
    m_edit->show();
    m_edit->setFocus();
    qApp->installEventFilter(this);
}

void TileArea::endRename(bool keep)
{
    if (!m_edit)
        return;
    qApp->removeEventFilter(this);
    if (keep && m_renamed < m_groups.size()) {
        m_groups[m_renamed].name = m_edit->text().trimmed();
        save();
    }
    m_edit->hide();
    std::exchange(m_edit, nullptr)->deleteLater();
    update();
    Q_EMIT renameEnded();
}

// While a group is being renamed: Escape gives it back the old name, and a click anywhere else in the start menu keeps the new one.
bool TileArea::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::KeyPress && o == m_edit && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape) {
        endRename(false);
        return true;
    }
    if (e->type() == QEvent::ContextMenu && o == m_edit) {
        Look::textMenu(m_edit, this, static_cast<QContextMenuEvent *>(e)->globalPos());
        return true;
    }
    if (e->type() == QEvent::MouseButtonPress && o->isWidgetType()) {
        const auto *w = static_cast<QWidget *>(o);
        if (w->window() == window() && w != m_edit && !m_edit->isAncestorOf(w))
            endRename(true);
    }
    return false;
}

void TileArea::menu(const Spot &s, const QPoint &globalPos)
{
    const Tile tile = m_groups[s.group].tiles[s.tile];
    QMenu *m = Look::darkMenu(this);
    pinToStart(m, tile.id, devicePixelRatioF());
    QMenu *resize = Look::darkMenu(m);
    resize->setAttribute(Qt::WA_DeleteOnClose, false);
    resize->setTitle(tr("Resize"));
    for (bool small : {true, false}) {
        QAction *a = resize->addAction(small ? tr("Small") : tr("Medium"), this, [this, s, small, id = tile.id] {
            if (s.group < m_groups.size() && s.tile < m_groups[s.group].tiles.size() && m_groups[s.group].tiles[s.tile].id == id) {
                m_groups[s.group].tiles[s.tile].small = small;
                place();
                save();
            }
        });
        a->setCheckable(true);
        a->setChecked(small == tile.small);
    }
    m->addMenu(resize);
    if (const App *a = Apps::instance()->byId(tile.id))
        addAppEntries(m, a, devicePixelRatioF());
    m->popup(globalPos);
}

// --- rail ----------------------------------------------------------------------------------------

Rail::Rail(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    resize(narrow, 100);
    m_widen.setSingleShot(true);
    m_widen.setInterval(900);
    connect(&m_widen, &QTimer::timeout, this, [this] { setWide(true); });
    refresh();
}

void Rail::refresh()
{
    const passwd *pw = getpwuid(getuid());
    QString user = pw ? QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0) : QString();
    if (user.isEmpty() && pw)
        user = QString::fromLocal8Bit(pw->pw_name);

    using Paths = QStandardPaths;
    const auto openFolder = [](Paths::StandardLocation l) {
        return [l] {
            Flyout::dismissAll();
            QString dir = Paths::writableLocation(l);
            FileManager::open({QFile::encodeName(QDir(dir).exists() ? dir : QDir::homePath())});
        };
    };
    const auto popUp = [this](int button, const QList<std::tuple<QString, QString, std::function<void()>>> &entries) {
        QMenu *m = Look::darkMenu(this);
        for (const auto &[symbol, text, action] : entries)
            m->addAction(Labw10::symbol(symbol, 16, Qt::white, devicePixelRatioF()), text, m, [action] { Flyout::dismissAll(); action(); });
        const QRect r = rectOf(button);
        m->popup(mapToGlobal(QPoint(0, r.top() - m->sizeHint().height())));
    };
    m_buttons = {{QStringLiteral("user"), user, [popUp] {
        popUp(0, {{QStringLiteral("lock"), tr("Lock"), Power::lock}, {QStringLiteral("signout"), tr("Sign out"), Power::signOut}});
    }}};
    const QStringList wanted = Labw10::settings().value(QStringLiteral("start/folders"), QStringList{QStringLiteral("downloads"), QStringLiteral("explorer"), QStringLiteral("settings")}).toStringList();
    const std::tuple<const char *, const char *, QString, std::function<void()>> folders[] = {
        {"documents", "document", tr("Documents"), openFolder(Paths::DocumentsLocation)},
        {"downloads", "download", tr("Downloads"), openFolder(Paths::DownloadLocation)},
        {"music", "music", tr("Music"), openFolder(Paths::MusicLocation)},
        {"pictures", "picture", tr("Pictures"), openFolder(Paths::PicturesLocation)},
        {"videos", "video", tr("Videos"), openFolder(Paths::MoviesLocation)},
        {"personal", "personal-folder", tr("Personal folder"), openFolder(Paths::HomeLocation)},
        {"explorer", "explorer", tr("File manager"), openFolder(Paths::HomeLocation)},
        {"settings", "settings", tr("Settings"), [] { Flyout::dismissAll(); Shell::instance()->openSettings(); }},
    };
    for (const auto &[id, symbol, text, action] : folders)
        if (wanted.contains(QLatin1StringView(id), Qt::CaseInsensitive))
            m_buttons.append({QString::fromLatin1(symbol), text, action});
    m_buttons.append({QStringLiteral("power"), tr("Power"), [this, popUp] {
        QList<std::tuple<QString, QString, std::function<void()>>> e;
        if (Power::canSleep())
            e.append({QStringLiteral("sleep"), tr("Sleep"), Power::sleep});
        e.append({QStringLiteral("power"), tr("Shut down"), Power::shutDown});
        e.append({QStringLiteral("restart"), tr("Restart"), Power::restart});
        popUp(int(m_buttons.size()) - 1, e);
    }});
    update();
}

QRect Rail::rectOf(int i) const
{
    if (i < 0)
        return QRect(0, 4 + (Menu - i) * narrow, inner(), narrow);
    int place = int(m_buttons.size()) - i; // from the bottom
    for (int k = i + 1; k < m_buttons.size(); ++k)
        place -= !fits(k);
    return QRect(0, height() - place * narrow, inner(), narrow);
}

bool Rail::fits(int i) const
{
    const int room = (height() - 4 + first() * narrow) / narrow;
    return i <= 0 || int(m_buttons.size()) - i < room;
}

int Rail::at(const QPoint &p) const
{
    for (int i = first(); i < m_buttons.size(); ++i)
        if (fits(i) && rectOf(i).contains(p))
            return i;
    return None;
}

void Rail::setWide(bool on)
{
    m_widen.stop();
    if (m_wide == on)
        return;
    m_wide = on;
    raise();
    auto *a = new QPropertyAnimation(this, "size", this);
    a->setDuration(Effects::time(Effects::Popups, 120));
    a->setEndValue(QSize(on ? wide + shadow : narrow, height()));
    a->start(QAbstractAnimation::DeleteWhenStopped);
}

void Rail::collapse()
{
    m_widen.stop();
    m_wide = false;
    m_hover = None;
    resize(narrow, height());
}

void Rail::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(0, 0, inner(), height(), width() > narrow ? Look::rail : Look::flyout);
    if (width() > narrow) { // the open sidebar lies over the list and casts a shadow on it
        static constexpr uchar alpha[shadow] = {0x3a, 0x31, 0x21, 0x19, 0x19, 0x10, 0x08, 0x08, 0x08};
        for (int i = 0; i < shadow; ++i)
            p.fillRect(inner() + i, 0, 1, height(), QColor(0, 0, 0, alpha[i]));
    }
    const qreal dpr = devicePixelRatioF();
    for (int i = first(); i < m_buttons.size(); ++i) {
        if (!fits(i))
            continue;
        const QRect r = rectOf(i);
        if (i == m_hover)
            p.fillRect(r, Look::over(Look::flyout, 0x28));
        if (i == 0) { // the account picture: a light circle
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xe6, 0xe6, 0xe6));
            p.drawEllipse(15, r.y() + 14, 20, 20);
            p.setRenderHint(QPainter::Antialiasing, false);
            p.drawPixmap(19, r.y() + 18, Labw10::symbol(m_buttons[i].symbol, 12, QColor(0x33, 0x33, 0x33), dpr));
        } else {
            const bool chosen = i == (m_view == AllApps ? AppsButton : PinsButton);
            if (chosen)
                p.fillRect(0, r.y() + 12, 4, 24, Labw10::accent());
            const QString symbol = i == Menu ? QStringLiteral("menu") : i == PinsButton ? QStringLiteral("start") : i == AppsButton ? QStringLiteral("all-apps") : m_buttons[i].symbol;
            p.drawPixmap(17, r.y() + 16, Labw10::symbol(symbol, 16, chosen ? Look::underline : QColor(Qt::white), dpr));
        }
        if (width() > narrow) {
            p.setPen(Qt::white);
            QFont f = Labw10::uiFont(9, i == Menu ? QFont::Bold : QFont::Normal);
            f.setPixelSize(15);
            p.setFont(f);
            Look::text(p, r.adjusted(49, 0, -8, 0), Qt::AlignLeft, i == Menu ? tr("START") : i == PinsButton ? tr("Pinned tiles") : i == AppsButton ? tr("All apps") : m_buttons[i].text);
        }
    }
}

void Rail::mouseMoveEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    if (std::exchange(m_hover, i) != i)
        update();
}

void Rail::mousePressEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    if (i == Menu)
        setWide(!m_wide);
    else if (i == PinsButton || i == AppsButton)
        Q_EMIT viewChosen(i == PinsButton ? Pins : AllApps);
    else if (i >= 0) {
        m_widen.stop();
        m_buttons[i].action();
    }
}

void Rail::enterEvent(QEnterEvent *) { m_widen.start(); }
void Rail::leaveEvent(QEvent *) { m_hover = None; setWide(false); update(); }

// --- start menu ----------------------------------------------------------------------------------

StartMenu::StartMenu() : m_rail(new Rail(this)), m_apps(new AppList), m_list(new ThinScroll(m_apps, this, OverlayBar::start)), m_tiles(new ThinScroll(new TileArea, this, OverlayBar::start))
{
    setFocusPolicy(Qt::StrongFocus);
    m_rail->raise();
    connect(m_rail, &Rail::viewChosen, this, &StartMenu::show);
    connect(TileArea::instance(), &TileArea::renameEnded, this, qOverload<>(&QWidget::setFocus));
    connect(Shell::instance(), &Shell::settingsChanged, this, &StartMenu::refresh);
    refresh();
}

static bool withList() { return Labw10::settings().value(QStringLiteral("start/appList"), true).toBool(); }

QSize StartMenu::sizeHint() const
{
    const int height = Labw10::settings().value(QStringLiteral("start/height"), 605).toInt();
    return {Rail::narrow + (withList() ? 260 : 0) + 16 + TileArea::groupWidth() + 16, qMax(300, height)};
}

// In Windows only the narrow column of buttons keeps to the menu when it opens.
InParts::Parts StartMenu::parts() const
{
    Parts all{rect().adjusted(Rail::narrow, 0, 0, 0), Look::flyout, {}};
    const auto add = [&](const QScrollArea *in, const QList<QRect> &parts) {
        for (const QRect &r : parts)
            if (const QRect seen = r.translated(in->widget()->mapTo(this, QPoint())) & in->geometry(); in->isVisibleTo(this) && !seen.isEmpty())
                all.list << Part{seen, in->widget()};
    };
    add(m_list, m_apps->parts());
    add(m_tiles, TileArea::instance()->parts());
    return all;
}

void StartMenu::refresh()
{
    QVariantList now;
    for (const char *key : {"start/moreTiles", "start/appList", "start/recentlyAdded", "start/mostUsed", "start/folders", "start/height"})
        now << Labw10::settings().value(QLatin1StringView(key));
    if (std::exchange(m_options, now) == now)
        return;
    m_rail->refresh();
    m_apps->reload();
    TileArea::instance()->refresh();
    show(withList() ? Rail::Both : Rail::Pins);
    updateGeometry();
}

void StartMenu::show(Rail::View v)
{
    m_view = v;
    m_rail->setView(v);
    m_list->setVisible(v != Rail::Pins);
    m_tiles->setVisible(v != Rail::AllApps);
    m_list->setGeometry(Rail::narrow, 0, v == Rail::Both ? 260 : qMax(260, width() - Rail::narrow), height());
    m_tiles->setGeometry(Rail::narrow + (v == Rail::Both ? 260 : 0) + 16, 0, TileArea::groupWidth() + 12, height());
}

void StartMenu::reset()
{
    m_rail->collapse();
    if (Labw10::settings().value(QStringLiteral("start/mostUsed")).toBool())
        m_apps->reload(); // it may have changed since the last time
    show(withList() ? Rail::Both : Rail::Pins);
    m_list->verticalScrollBar()->setValue(0);
    m_tiles->verticalScrollBar()->setValue(0);
    setFocus();
}

void StartMenu::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
}

void StartMenu::resizeEvent(QResizeEvent *)
{
    m_rail->resize(m_rail->width(), height());
    show(m_view);
}

void StartMenu::keyPressEvent(QKeyEvent *e)
{
    if (!Shell::instance()->takeTyping(e))
        QWidget::keyPressEvent(e);
}

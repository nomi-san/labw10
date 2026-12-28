// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskview.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/effects.h"
#include "deskdrag.h"
#include "deskitems.h"
#include "desktopicons.h"
#include "look.h"
#include "shell.h"
#include "thumbnails.h"

#include <QFontMetricsF>
#include <QHelpEvent>
#include <QPainter>
#include <QScreen>
#include <QtMath>

DeskView::DeskView(QScreen *screen) : Wallpaper(screen)
{
    setMouseTracking(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setFocus();
    connect(DesktopIcons::instance()->thumbnails(), &Thumbnails::arrived, this, [this](const QString &key) {
        m_pictures.remove(key);
        refresh(key);
    });
    DesktopIcons::instance()->add(this);
}

DeskView::~DeskView() { DesktopIcons::instance()->remove(this); }

QPoint DeskView::toPixels(const QPoint &p) const { return pixels(QRect(p - onScreen()->geometry().topLeft(), QSize(1, 1))).topLeft(); }
QRect DeskView::everywhere(const QRect &r) const { return part(r).translated(onScreen()->geometry().topLeft()); }

DeskPlaces::Room DeskView::room() const
{
    const DeskGrid grid(DesktopIcons::instance()->size(), devicePixelRatioF());
    const QSize all = pixels(Shell::instance()->deskArea(onScreen())).size(), cells = QSize(all.width() / grid.cell.width(), all.height() / grid.cell.height()).expandedTo({1, 1});
    const QSizeF used(double(all.width()) / grid.cell.width(), double(all.height() - grid.top) / grid.cell.height());
    return {onScreen()->name(), cells, (used - cells).expandedTo({0, 0})};
}

QPoint DeskView::corner() const { return toPixels(Shell::instance()->deskArea(onScreen()).topLeft()) + QPoint(0, m_grid.top); }

void DeskView::setIcons(const QList<Placed> &icons)
{
    m_placed = icons;
    m_pictures.removeIf([](const auto &p) { return p.key().startsWith(u"file/"); }); // a photo can have been replaced
    layOut();
}

void DeskView::rebuild()
{
    m_pictures.clear();
    m_arrow = {};
    layOut();
}

void DeskView::layOut()
{
    for (const Icon &i : std::as_const(m_icons))
        paintAgain(part(painted(i, i.parts) | painted(i, i.whole)));
    m_icons.clear();
    m_grid = DeskGrid(DesktopIcons::instance()->size(), devicePixelRatioF());
    m_font = Labw10::uiFont();
    m_font.setStyleStrategy(QFont::PreferDefault); // smoothed with the colours of the pixels, as in Windows
    m_font.setPixelSize(qRound(12 * devicePixelRatioF()));
    m_font.setHintingPreference(QFont::PreferFullHinting); // nearest to the letters of Windows, and it does not depend on the screens then
    const QFontMetricsF metrics(m_font);
    const QPoint corner = this->corner();
    for (const Placed &p : std::as_const(m_placed)) {
        const DeskItem *item = DeskItems::instance()->find(p.key);
        if (!item)
            continue;
        const QPoint at(qRound(p.cell.x() * m_grid.cell.width()), qRound(p.cell.y() * m_grid.cell.height()));
        m_icons.append({p.key, corner + at, m_grid.parts(item->name, metrics, false), m_grid.parts(item->name, metrics, true)});
        paintAgain(part(painted(m_icons.constLast(), partsNow(m_icons.constLast()))));
    }
}

const DeskView::Icon *DeskView::find(const QString &key) const
{
    const auto it = std::find_if(m_icons.cbegin(), m_icons.cend(), [&key](const Icon &i) { return i.key == key; });
    return it == m_icons.cend() ? nullptr : &*it;
}

const DeskGrid::Parts &DeskView::partsNow(const Icon &i) const { return DesktopIcons::instance()->isCurrent(i.key) ? i.whole : i.parts; }

QRect DeskView::painted(const Icon &i, const DeskGrid::Parts &parts) const
{
    const int more = qCeil(4 * m_grid.scale);
    return parts.all().translated(i.corner).adjusted(-more, -more, more, more);
}

QString DeskView::at(const QPoint &pointer) const
{
    const QPoint p = toPixels(pointer);
    QString found;
    for (const Icon &i : m_icons)
        if (partsNow(i).contains(p - i.corner)) {
            if (DesktopIcons::instance()->isCurrent(i.key)) // it lies above the others
                return i.key;
            found = i.key;
        }
    return found;
}

QStringList DeskView::touchedBy(const QRect &frame) const
{
    QStringList all;
    const QRect f = pixels(frame.translated(-onScreen()->geometry().topLeft()));
    for (const Icon &i : m_icons)
        if (f.intersects(i.parts.all().translated(i.corner)))
            all << i.key;
    return all;
}

QRect DeskView::areaOf(const QString &key) const
{
    const Icon *i = find(key);
    return i ? everywhere(partsNow(*i).all().translated(i->corner)) : QRect();
}

QRect DeskView::nameArea(const QString &key) const
{
    const Icon *i = find(key);
    return i ? everywhere({i->corner + QPoint(0, i->parts.name.top() - qRound(m_grid.scale)), QSize(m_grid.cell.width(), m_grid.line)}) : QRect();
}

bool DeskView::isOnName(const QString &key, const QPoint &pointer) const
{
    const Icon *i = find(key);
    return i && partsNow(*i).name.contains(toPixels(pointer) - i->corner);
}

QPointF DeskView::cellOf(const QPointF &corner) const
{
    const QPointF p = (corner - onScreen()->geometry().topLeft()) * m_grid.scale - this->corner(), last = room().last();
    return {qBound(0.0, p.x() / m_grid.cell.width(), last.x()), qBound(0.0, p.y() / m_grid.cell.height(), last.y())};
}

// The middle of its picture comes to the pointer, or it goes to the cell that is there.
QPointF DeskView::cellAt(const QPoint &pointer) const
{
    const QPointF middle = QPointF(m_grid.width, m_grid.icon + 2 * m_grid.above) / 2 / m_grid.scale;
    if (!DesktopIcons::instance()->isAligned())
        return cellOf(pointer - middle);
    const QPoint p = toPixels(pointer) - corner();
    const QSize cells = room().cells;
    return QPointF(qBound(0, p.x() / m_grid.cell.width(), cells.width() - 1), qBound(0, p.y() / m_grid.cell.height(), cells.height() - 1));
}

QPointF DeskView::cornerOf(const QString &key) const
{
    const Icon *i = find(key);
    return i ? QPointF(i->corner) / m_grid.scale + onScreen()->geometry().topLeft() : QPointF();
}

QSizeF DeskView::cellSize() const { return QSizeF(m_grid.cell) / devicePixelRatioF(); }

void DeskView::refresh(const QString &key)
{
    if (const Icon *i = find(key))
        paintAgain(part(painted(*i, partsNow(*i))));
}

void DeskView::moveFrame(const QRect &from, const QRect &to)
{
    const QPoint corner = onScreen()->geometry().topLeft();
    const QRect a = from.translated(-corner), b = to.translated(-corner);
    const auto lines = [](const QRect &r) { return QRegion(r) - r.adjusted(2, 2, -2, -2); };
    paintAgain((QRegion(a).xored(b) | lines(a) | lines(b)) & rect());
}

bool DeskView::drawsElsewhere() const { return !DesktopIcons::instance()->frame().isNull() || DesktopIcons::instance()->gap(this); }

QRect DeskView::gapArea(const QPointF &cell) const
{
    const int line = qMax(1, int(m_grid.scale));
    return {corner() + QPoint(qRound(cell.x() * m_grid.cell.width()), qRound(cell.y() * m_grid.cell.height()) - 2 * line), QSize(m_grid.cell.width(), 6 * line)};
}

void DeskView::refreshGap(const QPointF &cell) { paintAgain(part(gapArea(cell))); }

DragPicture::Icon DeskView::drawn(const QString &key, const QPoint &pointer)
{
    const Icon *i = find(key);
    if (!i)
        return {};
    const QRect area = painted(*i, i->parts);
    QImage picture(area.size(), QImage::Format_ARGB32_Premultiplied);
    picture.fill(Qt::transparent);
    QPainter p(&picture);
    p.translate(-area.topLeft());
    paintIcon(p, *i, true);
    p.end();
    picture.setDevicePixelRatio(m_grid.scale);
    return {picture, QPointF(area.topLeft()) / m_grid.scale + onScreen()->geometry().topLeft() - pointer};
}

QList<QRect> DeskView::iconAreas() const
{
    QList<QRect> all;
    for (const Icon &i : m_icons)
        all << painted(i, partsNow(i));
    return all;
}

void DeskView::paintIcons(QPainter &p, const QRegion &dirty)
{
    const Icon *above = nullptr;
    for (const Icon &i : std::as_const(m_icons)) {
        if (!dirty.intersects(painted(i, partsNow(i))))
            continue;
        if (DesktopIcons::instance()->isCurrent(i.key))
            above = &i; // its complete name may cover the one below
        else
            paintIcon(p, i);
    }
    if (above)
        paintIcon(p, *above);

    if (const QRect all = DesktopIcons::instance()->frame(); !all.isNull()) {
        const QRect r = pixels(all.translated(-onScreen()->geometry().topLeft()));
        const int line = qMax(1, int(m_grid.scale));
        p.fillRect(r.adjusted(line, line, -line, -line), QColor(0x00, 0x66, 0xcc, 70));
        for (const QRect &edge : QRegion(r) - r.adjusted(line, line, -line, -line))
            p.fillRect(edge, QColor(0x00, 0x78, 0xd7));
    }
    if (const auto gap = DesktopIcons::instance()->gap(this)) { // where a dragged icon goes between the others
        const QRect r = gapArea(*gap);
        const int line = r.height() / 6;
        p.fillRect(r.adjusted(0, 2 * line, 0, -2 * line), Qt::white);
        for (const int n : {1, 2})
            for (const int x : {r.left(), r.right() + 1 - n * line})
                p.fillRect(x, r.top() + (n - 1) * line, n * line, (8 - 2 * n) * line, Qt::white);
    }
}

void DeskView::paintIcon(QPainter &p, const Icon &i, bool dragged)
{
    const DeskItem *item = DeskItems::instance()->find(i.key);
    if (!item)
        return;
    const DesktopIcons *desk = DesktopIcons::instance();
    const DeskGrid::Parts &parts = dragged ? i.parts : partsNow(i);
    const QRect all = parts.all().translated(i.corner);
    const int line = qMax(1, int(m_grid.scale));
    const QRect outer = all.adjusted(line, line, -line, -line), inner = outer.adjusted(line, line, -line, -line);
    if (const bool chosen = desk->isChosen(i.key), hot = desk->isHot(i.key); !dragged && (chosen || hot)) {
        const QColor fill = !chosen ? QColor(0x98, 0xcd, 0xf3, 48) : hot ? QColor(0x66, 0xae, 0xe7, 99) : QColor(0x9a, 0xc8, 0xef, 99);
        const QColor edge = !chosen ? QColor(0xda, 0xec, 0xfb, 100) : hot ? QColor(0xae, 0xd5, 0xf3, 137) : QColor(0xca, 0xe2, 0xf7, 137);
        for (const QRect &r : (QRegion(all) - outer) + inner)
            p.fillRect(r, fill);
        for (const QRect &r : QRegion(outer) - inner)
            p.fillRect(r, edge);
    }
    const QRect box = parts.picture.translated(i.corner);
    const QPixmap picture = pictureOf(*item);
    p.setOpacity(desk->isCut(i.key) && !dragged ? 0.5 : 1);
    p.drawPixmap(box.x() + (box.width() - picture.width()) / 2, box.y() + (box.height() - picture.height()) / 2, picture);
    if (item->shortcut)
        p.drawPixmap(box.x(), box.y() + box.height() - arrow().height(), arrow());
    p.setOpacity(1);
    if (!desk->isRenamed(i.key))
        paintName(p, parts.name.translated(i.corner), parts.lines, dragged);
    if (desk->isCurrent(i.key) && desk->withKeys() && !dragged) {
        p.save();
        p.setCompositionMode(QPainter::CompositionMode_Difference); // dots that can be seen on every picture
        for (const QRect &r : QRegion(outer) - inner)
            for (int y = r.top(); y <= r.bottom(); y += line)
                for (int x = r.left(); x <= r.right(); x += line)
                    if (((x - outer.x()) / line + (y - outer.y()) / line) % 2 == 0)
                        p.fillRect(x, y, line, line, Qt::white);
        p.restore();
    }
}

// Qt smooths letters with the colours of the pixels only on widgets and not in pictures. So this one is painted into a picture and
// never shown.
namespace {
class Letters : public QWidget
{
public:
    // White on black
    QImage draw(const QSize &size, const QFont &font, const QList<std::pair<QPoint, QString>> &lines)
    {
        m_font = font;
        m_lines = lines;
        resize(size);
        QImage out(size, QImage::Format_RGB32);
        out.fill(Qt::black);
        render(&out, {}, {}, {});
        return out;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const qreal scale = p.deviceTransform().m11();
        p.scale(1 / scale, 1 / scale);
        p.setFont(m_font);
        p.setPen(Qt::white);
        for (const auto &[at, text] : std::as_const(m_lines))
            p.drawText(at, text);
    }

private:
    QFont m_font;
    QList<std::pair<QPoint, QString>> m_lines;
};
} // namespace

// White letters with the shadow of Windows: every pixel that a letter touches darkens a patch of 4 x 5 pixels, each by 1/16.
// "letters" is white on black, smoothed with the colours of the pixels, and so says for each of them how much letter is there.
// Alone they are for a transparent picture, which knows only one strength for each pixel. The user can turn the shadow off.
static void drawLetters(QPainter &p, const QPoint &corner, const QImage &letters, qreal scale, bool alone)
{
    const int w = letters.width(), h = letters.height(), wide = qRound(4 * scale), high = qRound(5 * scale), before = qRound(scale);
    QList<int> sums((w + 1) * (h + 1)); // of the touched pixels above and to the left
    for (int y = 0; y < h; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(letters.constScanLine(y));
        for (int x = 0, row = 0; x < w; ++x) {
            row += qMax(qRed(line[x]), qMax(qGreen(line[x]), qBlue(line[x]))) > 8;
            sums[(y + 1) * (w + 1) + x + 1] = sums[y * (w + 1) + x + 1] + row;
        }
    }
    // How much stays of the picture behind, and the white that is added. FreeType draws thin strokes darker than Windows does.
    QImage stays(w, h, QImage::Format_RGB32), white(w, h, alone ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    const double each = Effects::on(Effects::IconShadow) ? 255 / (16 * scale * scale) : 0, more = 1 + 0.2 / (scale * scale);
    for (int y = 0; y < h; ++y) {
        const auto *in = reinterpret_cast<const QRgb *>(letters.constScanLine(y));
        auto *back = reinterpret_cast<QRgb *>(stays.scanLine(y)), *front = reinterpret_cast<QRgb *>(white.scanLine(y));
        const int top = qMax(0, y - high + before + 1), bottom = qMin(h, y + before + 1);
        for (int x = 0; x < w; ++x) {
            const int left = qMax(0, x - wide + before + 1), right = qMin(w, x + before + 1);
            const int n = sums[bottom * (w + 1) + right] - sums[top * (w + 1) + right] - sums[bottom * (w + 1) + left] + sums[top * (w + 1) + left];
            const int light = 255 - qMin(255, qRound(n * each));
            const int r = qMin(255, int(qRed(in[x]) * more)), g = qMin(255, int(qGreen(in[x]) * more)), b = qMin(255, int(qBlue(in[x]) * more));
            back[x] = qRgb(light * (255 - r) / 255, light * (255 - g) / 255, light * (255 - b) / 255);
            front[x] = alone ? qRgba(g, g, g, 255 - light * (255 - g) / 255) : qRgb(r, g, b);
        }
    }
    if (alone)
        return p.drawImage(corner, white);
    p.setCompositionMode(QPainter::CompositionMode_Multiply);
    p.drawImage(corner, stays);
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    p.drawImage(corner, white);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
}

void DeskView::paintName(QPainter &p, const QRect &r, const QStringList &lines, bool dragged) const
{
    const QFontMetricsF metrics(m_font);
    const int edge = m_grid.line / 2; // for the shadow
    QList<std::pair<QPoint, QString>> placed;
    for (int n = 0; n < lines.size(); ++n)
        placed.append({{edge + qRound((r.width() - metrics.horizontalAdvance(lines[n])) / 2), edge + m_grid.base + n * m_grid.line}, lines[n]});
    static auto *const letters = new Letters;
    drawLetters(p, r.topLeft() - QPoint(edge, edge), letters->draw(r.size() + QSize(2 * edge, 2 * edge), m_font, placed), m_grid.scale, dragged);
}

// A photo stands at the bottom of its place and has a soft shadow to the right and below, which needs a little room.
static QPixmap withShadow(const QImage &photo, int side)
{
    const bool large = side > 48;
    const int before = large ? 2 : 0, behind = large ? 4 : 3, w = photo.width(), h = photo.height();
    const QPoint at(before + (side - before - behind - w) / 2, side - behind - h);
    const QList<int> weights = large ? QList<int>{1, 2, 3, 2, 1} : QList<int>{1, 2, 1};
    const auto profile = [&](int begin, int length) { // how much of the blurred rectangle is at each place
        QList<double> part(side);
        const int first = begin + (large ? 1 : 2), last = begin + length, reach = int(weights.size()) / 2, sum = large ? 9 : 4;
        for (int i = 0; i < side; ++i)
            for (int k = -reach; k <= reach; ++k)
                part[i] += i + k >= first && i + k <= last ? double(weights[k + reach]) / sum : 0;
        return part;
    };
    const QList<double> across = profile(at.x(), w), down = profile(at.y(), h);
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (!QRect(at, photo.size()).contains(x, y)) // what is see-through stays so
                reinterpret_cast<QRgb *>(out.scanLine(y))[x] = qRgba(0, 0, 0, qRound(255 * 0.4 * across[x] * down[y]));
    QPainter(&out).drawImage(at, photo);
    return QPixmap::fromImage(out);
}

// The arrow of shortcuts. Windows has it in the lower left part of its picture, other icon themes fill all of it.
const QPixmap &DeskView::arrow()
{
    if (!m_arrow.isNull())
        return m_arrow;
    const QIcon icon = QIcon::fromTheme(QStringLiteral("emblem-symbolic-link"));
    const int s = m_grid.icon, side = s < 32 ? 16 : s < 64 ? 32 : s < 72 ? 36 : s < 96 ? 40 : s < 144 ? 48 : s < 192 ? 64 : 80;
    m_arrow = Apps::picture(icon, side, 1);
    const QImage i = m_arrow.toImage();
    bool full = false;
    for (int y = 0; y < i.height(); ++y)
        full |= qAlpha(i.pixel(i.width() * 3 / 4, y)) > 0;
    if (full)
        m_arrow = Apps::picture(icon, side * 13 / 32, 1);
    return m_arrow;
}

// Breeze has line drawings for lists in its small sizes, which can hardly be seen on a photo. Its large pictures look right when they
// are shrunk. The icons from Windows have the small sizes drawn for this, and never one of 22 px.
static QPixmap filled(const QIcon &icon, int size)
{
    const QList<QSize> sizes = icon.availableSizes();
    if (size >= 64 || !sizes.contains(QSize(22, 22)) || !sizes.contains(QSize(64, 64)))
        return Apps::picture(icon, size, 1);
    return icon.pixmap(QSize(64, 64), 1.0).scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QPixmap DeskView::pictureOf(const DeskItem &item)
{
    if (item.picture) {
        if (const auto it = m_pictures.constFind(item.key); it != m_pictures.cend())
            return *it;
        const int side = m_grid.icon;
        if (const QImage photo = DesktopIcons::instance()->thumbnails()->of(item, side - (side > 48 ? 6 : 3)); !photo.isNull())
            return *m_pictures.insert(item.key, withShadow(photo, side));
    }
    const QString name = item.icon;
    if (const auto it = m_pictures.constFind(name); it != m_pictures.cend())
        return *it;
    QIcon icon;
    if (item.kind == DeskItem::Starter) {
        icon = Apps::icon(name);
    } else {
        for (const QString &n : name.split(u';') + QStringList{QStringLiteral("unknown"), QStringLiteral("text-x-generic")})
            if (icon.isNull() && QIcon::hasThemeIcon(n))
                icon = QIcon::fromTheme(n);
    }
    return *m_pictures.insert(name, item.kind == DeskItem::Starter ? Apps::picture(icon, m_grid.icon, 1) : filled(icon, m_grid.icon));
}

bool DeskView::event(QEvent *e)
{
    if (e->type() == QEvent::Resize || e->type() == QEvent::DevicePixelRatioChange)
        QMetaObject::invokeMethod(this, [this] {
            rebuild();
            DesktopIcons::instance()->arrange();
        }, Qt::QueuedConnection);
    if (e->type() == QEvent::ToolTip) {
        const QPoint at = static_cast<QHelpEvent *>(e)->pos(), corner = onScreen()->geometry().topLeft();
        Look::tip(this, at, areaOf(this->at(at + corner)).translated(-corner), DesktopIcons::instance()->noteAt(at + corner), true);
        return true;
    }
    return Wallpaper::event(e);
}

static QPoint placeOf(const QMouseEvent *e, const QScreen *s) { return e->position().toPoint() + s->geometry().topLeft(); }

void DeskView::mousePressEvent(QMouseEvent *e) { DesktopIcons::instance()->press(placeOf(e, onScreen()), e->button(), e->modifiers()); }
void DeskView::mouseMoveEvent(QMouseEvent *e) { DesktopIcons::instance()->move(placeOf(e, onScreen()), e->buttons(), e->modifiers()); }
void DeskView::mouseDoubleClickEvent(QMouseEvent *e) { DesktopIcons::instance()->doubleClick(placeOf(e, onScreen()), e->button()); }
void DeskView::leaveEvent(QEvent *) { DesktopIcons::instance()->leave(); }

static QPoint placeOf(const QDropEvent *e, const QScreen *s) { return e->position().toPoint() + s->geometry().topLeft(); }

void DeskView::dragEnterEvent(QDragEnterEvent *e) { DesktopIcons::instance()->drag()->enter(e, placeOf(e, onScreen())); }
void DeskView::dragMoveEvent(QDragMoveEvent *e) { DesktopIcons::instance()->drag()->over(e, placeOf(e, onScreen())); }
void DeskView::dragLeaveEvent(QDragLeaveEvent *) { DesktopIcons::instance()->drag()->leave(); }
void DeskView::dropEvent(QDropEvent *e) { DesktopIcons::instance()->drag()->drop(e, placeOf(e, onScreen())); }

void DeskView::mouseReleaseEvent(QMouseEvent *e)
{
    const QPoint at = placeOf(e, onScreen());
    DesktopIcons::instance()->release(at, e->button());
    if (e->button() == Qt::RightButton) // as in Windows, only when the button is let go
        DesktopIcons::instance()->contextMenu(this, at);
}

void DeskView::contextMenuEvent(QContextMenuEvent *e)
{
    if (e->reason() == QContextMenuEvent::Keyboard)
        DesktopIcons::instance()->contextMenu(this, {});
}

void DeskView::wheelEvent(QWheelEvent *e)
{
    if (!(e->modifiers() & Qt::ControlModifier))
        return;
    m_wheel += e->angleDelta().y();
    if (qAbs(m_wheel) >= QWheelEvent::DefaultDeltasPerStep)
        DesktopIcons::instance()->changeSize(std::exchange(m_wheel, 0) > 0);
}

void DeskView::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_F10 && e->modifiers() == Qt::ShiftModifier) // The menu key itself comes as an event of its own.
        DesktopIcons::instance()->contextMenu(this, {});
    else if (!DesktopIcons::instance()->key(e))
        Wallpaper::keyPressEvent(e);
}

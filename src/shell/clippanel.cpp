// SPDX-License-Identifier: GPL-2.0-or-later
#include "clippanel.h"
#include "clipboard.h"
#include "cliphistory.h"
#include "common/data.h"
#include "common/effects.h"
#include "common/scroll.h"
#include "common/toplevels.h"
#include "flyout.h"
#include "look.h"
#include "pasting.h"
#include "shell.h"

#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTextLayout>
#include <QTimer>
#include <cmath>

// Measured on Windows 10. Everything counts from the corner of the panel, which has its shadow around it.
static constexpr int shadow = 13, wide = 294, high = 392;
static constexpr QRect list(1, 45, wide - 2, high - 46), cross(wide - 49, 1, 48, 31);
static constexpr int left = 17, entryWide = 260, entryHigh = 68, pitch = 76;
static constexpr QColor ground(0xe9, 0xe9, 0xe9), border(0xaa, 0xaa, 0xaa), soft(0, 0, 0, 153);

static QRect dotsOf(const QRect &row) { return {row.x() + 225, row.y() + 6, 32, 18}; }

// Two soft shadows, and one of them falls to the lower right. The numbers come from fitting them to the pixels of Windows.
static QPixmap shadowFor(qreal dpr)
{
    struct Soft { double strength, blur, x, y, more; };
    static constexpr Soft parts[] = {{.173, 2.72, 1.96, 2.9, -.36}, {.162, 5.86, -.06, -.16, 1.55}};
    const auto along = [dpr](int size, double from, const Soft &s) {
        QList<double> all(qRound((size + 2 * shadow) * dpr));
        for (qsizetype i = 0; i < all.size(); ++i) {
            const double at = (i + .5) / dpr - shadow - from;
            all[i] = (std::erf((at + s.more) / s.blur / M_SQRT2) - std::erf((at - size - s.more) / s.blur / M_SQRT2)) / 2;
        }
        return all;
    };
    const QList<double> x[] = {along(wide, parts[0].x, parts[0]), along(wide, parts[1].x, parts[1])};
    const QList<double> y[] = {along(high, parts[0].y, parts[0]), along(high, parts[1].y, parts[1])};
    QImage picture(int(x[0].size()), int(y[0].size()), QImage::Format_ARGB32_Premultiplied);
    for (int row = 0; row < picture.height(); ++row) {
        auto *line = reinterpret_cast<QRgb *>(picture.scanLine(row));
        for (int i = 0; i < picture.width(); ++i)
            line[i] = qRgba(0, 0, 0, qRound(255 * (1 - (1 - parts[0].strength * x[0][i] * y[0][row]) * (1 - parts[1].strength * x[1][i] * y[1][row]))));
    }
    picture.setDevicePixelRatio(dpr);
    return QPixmap::fromImage(picture);
}

static QStringList wrapped(const QFont &font, const QString &text, int width, int most)
{
    const QString all = QString(text).replace(u'\n', QChar::LineSeparator);
    QTextLayout layout(all, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    QStringList lines;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid() && lines.size() < most; line = layout.createLine()) {
        line.setLineWidth(width);
        lines << all.mid(line.textStart(), line.textLength()).remove(QChar::LineSeparator).trimmed();
    }
    layout.endLayout();
    return lines;
}

static void frame(QPainter &p, const QRect &r, const QColor &color)
{
    for (const QRect &side : {QRect(r.x(), r.y(), r.width(), 2), QRect(r.x(), r.bottom() - 1, r.width(), 2), QRect(r.x(), r.y() + 2, 2, r.height() - 4), QRect(r.right() - 1, r.y() + 2, 2, r.height() - 4)})
        p.fillRect(side, color);
}

// What is there instead of a list
struct Hint {
    QFont big = Look::fieldFont(21), small = Look::fieldFont(15);
    QStringList title, text;
    int below; // the title
    QRect button; // only while the history is turned off
    explicit Hint(bool on)
    {
        big.setBold(true);
        title = wrapped(big, on ? ClipPanel::tr("Your clipboard is empty") : ClipPanel::tr("Can't show history"), 260, 3);
        text = wrapped(small, on ? ClipPanel::tr("Let's make some history together by copying multiple items to it.")
                                 : ClipPanel::tr("See all your copied items in one place! Turn on clipboard history now."), 260, 5);
        below = 175 + 28 * int(title.size()) + 12;
        if (!on)
            button = {87, below + 20 * int(text.size()) + 24, 120, 33};
    }
};

static bool isList() { return ClipHistory::instance()->isOn() && !ClipHistory::instance()->entries().isEmpty(); }

ClipPanel::ClipPanel() : m_bar(new OverlayBar(OverlayBar::light, this))
{
    setContentsMargins(shadow, shadow, shadow, shadow);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    connect(m_bar, &OverlayBar::moved, this, [this] { point(m_mouse); });
    connect(m_bar, &OverlayBar::entered, this, [this] { point({-1, -1}); });
    connect(ClipHistory::instance(), &ClipHistory::changed, this, &ClipPanel::refresh);
}

QSize ClipPanel::sizeHint() const { return {wide + 2 * shadow, high + 2 * shadow}; }

QPoint ClipPanel::placeFor(const QRect &cursor, const QRect &room)
{
    const int right = room.x() + room.width() - wide, bottom = room.y() + room.height() - high;
    if (cursor.isNull())
        return {right - shadow, bottom - shadow};
    const int below = cursor.y() + cursor.height() + 2;
    return {qMax(room.x(), qMin(cursor.x() + 8, right)), qMax(room.y(), below <= bottom ? below : qMin(cursor.y() - 3 - high, bottom))};
}

void ClipPanel::reset()
{
    m_into = hasMenus() ? Toplevels::instance()->active() : nullptr;
    m_chosen = 0;
    m_row = 0;
    m_pressed = {};
    m_mouse = {-1, -1};
    refresh();
    m_bar->setValue(0);
    m_bar->uncover();
    setFocus();
}

void ClipPanel::refresh()
{
    const QList<ClipHistory::Entry> &all = ClipHistory::instance()->entries();
    // If the chosen one is gone, the one that has taken its place is chosen.
    if (const auto it = std::find_if(all.begin(), all.end(), [this](const ClipHistory::Entry &e) { return e.number == m_chosen; }); it != all.end())
        m_row = it - all.begin();
    else
        m_row = qBound(0, m_row, qMax(0, all.size() - 1));
    m_chosen = all.value(m_row).number;
    m_bar->setNumbers(isList() ? int(all.size()) * pitch : 0, list.translated(shadow, shadow));
    point(m_mouse);
    update();
}

QRect ClipPanel::rowOf(qsizetype i) const { return {left, list.y() + int(i) * pitch - m_bar->value(), entryWide, entryHigh}; }

ClipPanel::Spot ClipPanel::spotAt(const QPoint &p) const
{
    if (!isList())
        return {cross.contains(p) ? Cross : Hint(ClipHistory::instance()->isOn()).button.contains(p) ? TurnOn : Nothing};
    const qsizetype i = list.contains(p) ? (p.y() - list.y() + m_bar->value()) / pitch : -1;
    if (i < 0 || i >= ClipHistory::instance()->entries().size() || !rowOf(i).contains(p))
        return {};
    return {hasMenus() && dotsOf(rowOf(i)).contains(p) ? More : Item, ClipHistory::instance()->entries()[i].number};
}

void ClipPanel::point(const QPoint &p)
{
    m_mouse = p;
    m_hot = spotAt(p);
    update();
}

void ClipPanel::leave() { static_cast<Flyout *>(window())->dismiss(); }
bool ClipPanel::hasMenus() const { return !static_cast<const Flyout *>(window())->isGuest(); }

void ClipPanel::choose(qsizetype i)
{
    const QList<ClipHistory::Entry> &all = ClipHistory::instance()->entries();
    m_row = qBound(0, i, all.size() - 1);
    m_chosen = all[m_row].number;
    const int top = int(m_row) * pitch;
    m_bar->setValue(qBound(top + pitch - list.height(), m_bar->value(), top));
    update();
}

void ClipPanel::paste(quint64 number, bool plain)
{
    const ClipHistory::Entry *e = ClipHistory::instance()->find(number);
    if (!e)
        return;
    const Copy copy = plain ? e->copy.plain() : e->copy;
    if (!copy.isSame(Clipboard::instance()->last())) // The program may still offer it in more kinds than the history has.
        Clipboard::instance()->offer(copy);
    leave();
    // The window has the keyboard back at once, but X11 programs and the shortcuts of some others are only ready a little later.
    QTimer::singleShot(60, this, [into = m_into, copy] { Pasting::instance()->press(into, copy.get(Copy::text)); });
}

// As in Windows, it cannot be pasted after that.
void ClipPanel::remove(quint64 number)
{
    const ClipHistory::Entry *e = ClipHistory::instance()->find(number);
    if (!e)
        return;
    const Copy last = Clipboard::instance()->last();
    const bool there = e->copy.isSame(last) || e->copy.plain().isSame(last.plain());
    ClipHistory::instance()->remove(number);
    if (there)
        Clipboard::instance()->clear();
}

static void turnOn()
{
    Labw10::settings().setValue(QStringLiteral("clipboard/history"), true);
    Labw10::settings().sync();
    Shell::instance()->applyHistory();
}

void ClipPanel::menu(quint64 number, const QPoint &at)
{
    ClipHistory *h = ClipHistory::instance();
    const ClipHistory::Entry *e = h->find(number);
    if (!e || !hasMenus())
        return;
    choose(e - h->entries().constData());
    QMenu *m = Look::roomyMenu(this);
    const auto add = [m, this](const QString &name, const QString &title, const QString &tip, auto then) { m->addAction(name, this, then)->setToolTip(title + u'\n' + tip); };
    add(tr("Delete"), tr("Delete (Delete)"), tr("Permanently remove an item from your clipboard history."), [this, number] { remove(number); });
    if (e->pinned)
        add(tr("Unpin"), tr("Unpin (U)"), tr("Let an item get deleted when you clear your clipboard history or restart your PC."), [h, number] { h->setPinned(number, false); });
    else
        add(tr("Pin"), tr("Pin (P)"), tr("Keep an item even when you clear your clipboard history or restart your PC."), [h, number] { h->setPinned(number, true); });
    if (e->copy.has(Copy::html))
        add(tr("Paste as plain text"), tr("Paste as plain text (T)"), tr("Paste text without any formatting."), [this, number] { paste(number, true); });
    m->addSeparator();
    add(tr("Clear all"), tr("Clear all"), tr("Delete all items from your clipboard history except pinned items."), [h] {
        h->clear();
        Clipboard::instance()->clear();
    });
    m->installEventFilter(this);
    Look::popUpAt(m, this, at);
}

bool ClipPanel::eventFilter(QObject *o, QEvent *e)
{
    auto *m = qobject_cast<QMenu *>(o);
    if (!m || e->type() != QEvent::ToolTip)
        return false;
    const QPoint at = static_cast<QHelpEvent *>(e)->pos();
    if (QAction *a = m->actionAt(at); a && !a->isSeparator())
        Look::titledTip(m, at, m->actionGeometry(a), a->toolTip().section(u'\n', 0, 0), a->toolTip().section(u'\n', 1));
    return true;
}

// --- drawing ---

void ClipPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (Effects::on(Effects::MenuShadow)) {
        if (m_shadow.isNull() || m_shadow.devicePixelRatio() != devicePixelRatioF())
            m_shadow = shadowFor(devicePixelRatioF());
        p.drawPixmap(0, 0, m_shadow);
    }
    p.translate(shadow, shadow);
    p.fillRect(0, 0, wide, high, border);
    p.fillRect(1, 1, wide - 2, high - 2, ground);
    p.setFont(Look::fieldFont(15));
    p.setPen(soft);
    p.drawText(QPointF(left + .5, 27), tr("Clipboard"));
    if (isList())
        paintEntries(p);
    else
        paintHint(p);
}

void ClipPanel::paintEntries(QPainter &p)
{
    const QList<ClipHistory::Entry> &all = ClipHistory::instance()->entries();
    const QFont font = Look::fieldFont(12);
    const qreal dpr = devicePixelRatioF();
    p.setClipRect(list);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setFont(font);
    for (qsizetype i = m_bar->value() / pitch; i < all.size() && rowOf(i).y() < high; ++i) {
        const ClipHistory::Entry &e = all[i];
        const QRect r = rowOf(i);
        const bool hot = m_hot.number == e.number;
        p.fillRect(r, Qt::white);
        if (e.picture.isNull()) {
            p.setPen(Qt::black);
            int y = r.y() + 21;
            for (const QString &line : wrapped(font, e.text, 204, 3)) {
                p.drawText(QPointF(r.x() + 12.4, y), line);
                y += 16;
            }
        } else {
            p.drawImage(QRectF(r.topLeft() + QPoint(4, 4), e.picture.deviceIndependentSize()), e.picture);
        }
        if (e.number == m_chosen || hot)
            frame(p, r, e.number == m_chosen ? Labw10::accent() : QColor(0xa9, 0xa9, 0xa9));
        const QPoint middle = dotsOf(r).center();
        if (hasMenus())
            p.drawPixmap(middle.x() - 5, middle.y() - 5, Labw10::symbol(QStringLiteral("more"), 12, hot && m_hot.part == More ? QColor(Qt::black) : soft, dpr));
        if (e.pinned)
            p.drawPixmap(middle.x() - 5, r.bottom() - 23, Labw10::symbol(QStringLiteral("pinned"), 12, soft, dpr));
    }
}

void ClipPanel::paintHint(QPainter &p)
{
    const Hint h(ClipHistory::instance()->isOn());
    const qreal dpr = devicePixelRatioF();
    const auto centred = [&p](const QFont &f, const QStringList &lines, int y, int step) {
        p.setFont(f);
        for (const QString &line : lines) { // The blank at the end of a line counts too.
            p.drawText(QPointF((wide + 2 - QFontMetricsF(f).horizontalAdvance(&line == &lines.constLast() ? line : line + u' ')) / 2, y), line);
            y += step;
        }
    };
    p.drawPixmap(108, 71, Labw10::symbol(QStringLiteral("clipboard-smile"), 80, Labw10::accent(), dpr));
    p.setPen(Qt::black);
    centred(h.big, h.title, 198, 28);
    centred(h.small, h.text, h.below + 16, 20);

    const bool hotCross = m_hot.part == Cross, down = m_pressed.part != Nothing && m_pressed == m_hot;
    if (hotCross)
        p.fillRect(cross, down ? QColor(0xeb, 0x11, 0x23, 153) : QColor(0xeb, 0x11, 0x23));
    p.drawPixmap(cross.center() - QPoint(5, 5), Labw10::symbol(QStringLiteral("cancel"), 12, !hotCross ? soft : down ? QColor(Qt::black) : QColor(Qt::white), dpr));

    if (h.button.isNull())
        return;
    const bool hot = m_hot.part == TurnOn;
    p.fillRect(h.button, hot && down ? QColor(0, 0, 0, 51) : Labw10::accent());
    if (hot && !down)
        frame(p, h.button, QColor(0, 0, 0, 102));
    p.setPen(hot && down ? Qt::black : Qt::white);
    p.setFont(h.small);
    const QString name = tr("Turn on");
    p.drawText(QPointF(h.button.x() + (h.button.width() - QFontMetricsF(h.small).horizontalAdvance(name)) / 2, h.button.y() + 22), name);
}

// --- mouse and keyboard ---

void ClipPanel::mousePressEvent(QMouseEvent *e)
{
    point(e->position().toPoint() - QPoint(shadow, shadow));
    m_pressed = e->button() == Qt::LeftButton ? m_hot : Spot();
}

void ClipPanel::mouseMoveEvent(QMouseEvent *e) { point(e->position().toPoint() - QPoint(shadow, shadow)); }

void ClipPanel::mouseReleaseEvent(QMouseEvent *e)
{
    point(e->position().toPoint() - QPoint(shadow, shadow));
    const Spot pressed = std::exchange(m_pressed, {});
    if (pressed != m_hot)
        return;
    switch (pressed.part) {
    case Nothing: break;
    case Cross: leave(); break;
    case TurnOn: turnOn(); break;
    case Item: paste(pressed.number, false); break;
    case More: {
        const QList<ClipHistory::Entry> &all = ClipHistory::instance()->entries();
        for (qsizetype i = 0; i < all.size(); ++i)
            if (all[i].number == pressed.number)
                return menu(pressed.number, mapToGlobal(rowOf(i).topLeft() + QPoint(shadow + 156, shadow + 32)));
    }
    }
}

void ClipPanel::contextMenuEvent(QContextMenuEvent *e)
{
    if (e->reason() == QContextMenuEvent::Mouse)
        menu(spotAt(e->pos() - QPoint(shadow, shadow)).number, e->globalPos());
    else
        menu(m_chosen, mapToGlobal(rowOf(m_row).topLeft() + QPoint(shadow + 156, shadow + 32)));
}

void ClipPanel::wheelEvent(QWheelEvent *e)
{
    if (isList())
        m_bar->wheel(e);
}

void ClipPanel::enterEvent(QEnterEvent *e) { point(e->position().toPoint() - QPoint(shadow, shadow)); }
void ClipPanel::leaveEvent(QEvent *) { point({-1, -1}); }

void ClipPanel::keyPressEvent(QKeyEvent *e)
{
    const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
    if (!isList()) {
        if ((enter || e->key() == Qt::Key_Space) && !ClipHistory::instance()->isOn())
            return turnOn();
        return QWidget::keyPressEvent(e);
    }
    if (enter)
        return paste(m_chosen, false);
    switch (e->key()) {
    case Qt::Key_Up: return choose(m_row - 1);
    case Qt::Key_Down: return choose(m_row + 1);
    case Qt::Key_PageUp: return choose(m_row - 4);
    case Qt::Key_PageDown: return choose(m_row + 4);
    case Qt::Key_Home: return choose(0);
    case Qt::Key_End: return choose(ClipHistory::most * 1000);
    case Qt::Key_Delete: return remove(m_chosen);
    case Qt::Key_P: return ClipHistory::instance()->setPinned(m_chosen, true);
    case Qt::Key_U: return ClipHistory::instance()->setPinned(m_chosen, false);
    case Qt::Key_T:
        if (ClipHistory::instance()->find(m_chosen)->copy.has(Copy::html))
            paste(m_chosen, true);
        return;
    default: QWidget::keyPressEvent(e);
    }
}

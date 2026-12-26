// SPDX-License-Identifier: GPL-2.0-or-later
#include "rowlist.h"
#include "ui.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOption>
#include <QToolTip>

static constexpr int headerHeight = 43, rowHeight = 28, childHeight = 22, groupHeight = 38;

// The titles of the columns with the sums above them. Clicking sorts, dragging the right edge changes the width.
class RowHeader : public QWidget
{
public:
    explicit RowHeader(RowList *list) : QWidget(list), m_list(list)
    {
        setMouseTracking(true);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Qt::white);
        p.fillRect(0, headerHeight, width(), 1, Ui::line);
        for (int i = 0; i < m_list->m_columns.size(); ++i) {
            const auto &c = m_list->m_columns[i];
            const QRect r = rectOf(i);
            if (!r.intersects(rect()))
                continue;
            if (i == m_touched || i == m_pressed)
                p.fillRect(r.adjusted(0, 0, -1, 0), i == m_pressed ? QColor(0xcce8ff) : Ui::touched);
            QLinearGradient g(0, 2, 0, headerHeight);
            g.setColorAt(0, 0xe8e8e8);
            g.setColorAt(1, 0xbababa);
            p.fillRect(QRect(r.right(), 2, 1, headerHeight - 2), g);
            const bool sorted = i == m_list->m_sorted;
            p.setPen(Ui::columnTitle);
            p.setFont(Ui::font(12));
            const Qt::Alignment side = c.number ? Qt::AlignRight : Qt::AlignLeft;
            Ui::text(p, QRectF(r.x() + (c.number ? 7 : 4) + 2, headerHeight - 4 - 15, r.width() - (c.number ? 7 : 4) - 5 - 4, 15), side, c.title);
            if (!c.sum.isEmpty()) {
                p.setPen(Qt::black);
                p.setFont(Ui::font(16));
                Ui::text(p, QRectF(r.x() + 2, 0, r.width() - 5 - 4, 21), Qt::AlignRight, c.sum);
            }
            if (sorted) {
                const QPointF top = c.number ? QPointF(r.x() + 7 + 8.5, 4) : QPointF(r.x() + (r.width() - 5) / 2 - 1.5, 3.5);
                const int up = m_list->m_descending ? 4 : 0;
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(QPen(QColor(0x606060), 1.1));
                p.setBrush(Qt::NoBrush);
                p.drawPolyline(QPolygonF({top + QPointF(-4, 4 - up), top + QPointF(0, up), top + QPointF(4, 4 - up)}));
                p.setRenderHint(QPainter::Antialiasing, false);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int x = e->position().toPoint().x();
        if (m_resized >= 0) {
            const int w = qMax(20, x + m_grip - rectOf(m_resized).x());
            if (std::exchange(m_list->m_columns[m_resized].width, w) != w) {
                m_list->layOut();
                update();
            }
            return;
        }
        const int edge = edgeAt(x);
        setCursor(edge >= 0 ? Qt::SplitHCursor : Qt::ArrowCursor);
        touch(edge >= 0 ? -1 : columnAt(x));
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        const int x = e->position().toPoint().x();
        m_resized = edgeAt(x);
        if (m_resized >= 0)
            m_grip = rectOf(m_resized).right() + 1 - x;
        else
            m_pressed = columnAt(x);
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        const int resized = std::exchange(m_resized, -1), pressed = std::exchange(m_pressed, -1);
        update();
        if (resized >= 0)
            Q_EMIT m_list->columnResized(resized);
        else if (pressed >= 0 && pressed == columnAt(e->position().toPoint().x()) && rect().contains(e->position().toPoint()))
            Q_EMIT m_list->columnClicked(pressed);
    }
    void contextMenuEvent(QContextMenuEvent *e) override { Q_EMIT m_list->columnMenuWanted(columnAt(e->pos().x()), e->globalPos()); }
    void leaveEvent(QEvent *) override { touch(-1); }
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ToolTip) {
            const auto *h = static_cast<QHelpEvent *>(e);
            const int c = columnAt(h->pos().x());
            QToolTip::showText(h->globalPos(), c >= 0 ? m_list->m_columns[c].hint : QString(), this);
            return true;
        }
        return QWidget::event(e);
    }

private:
    QRect rectOf(int column) const
    {
        int x = -m_list->horizontalScrollBar()->value();
        for (int i = 0; i < column; ++i)
            x += m_list->m_columns[i].width;
        return {x, 0, m_list->m_columns[column].width, headerHeight};
    }
    int columnAt(int x) const
    {
        for (int i = 0; i < m_list->m_columns.size(); ++i)
            if (const QRect r = rectOf(i); x >= r.x() && x <= r.right())
                return i;
        return -1;
    }
    int edgeAt(int x) const
    {
        for (int i = int(m_list->m_columns.size()) - 1; i >= 0; --i)
            if (const int right = rectOf(i).right(); x >= right - 4 && x <= right + 2)
                return i;
        return -1;
    }
    void touch(int column)
    {
        if (std::exchange(m_touched, column) != column)
            update();
    }

    RowList *m_list;
    int m_touched = -1, m_pressed = -1, m_resized = -1, m_grip = 0;
};

RowList::RowList(QWidget *parent) : QAbstractScrollArea(parent), m_header(new RowHeader(this))
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    m_header->hide();
}

void RowList::setColumns(const QList<Column> &columns)
{
    m_columns = columns;
    m_header->setVisible(!columns.isEmpty());
    setViewportMargins(1, columns.isEmpty() ? 0 : headerHeight + 1, 0, 0);
    layOut();
    m_header->update();
}

void RowList::setSums(const QStringList &sums)
{
    for (int i = 1; i < m_columns.size(); ++i)
        m_columns[i].sum = sums.value(i - 1);
    m_header->update();
}

void RowList::setSorted(int column, bool descending)
{
    m_sorted = column;
    m_descending = descending;
    m_header->update();
}

void RowList::setGroups(std::vector<Group> groups)
{
    m_groups = std::move(groups);
    layOut();
    if (m_chosen && lineOf(m_chosen) < 0 && !row(m_chosen)) {
        m_chosen = 0;
        Q_EMIT chosenChanged();
    }
}

int RowList::nameWidth() const { return m_columns.isEmpty() ? viewport()->width() : m_columns.first().width; }

int RowList::contentWidth() const
{
    int w = 0;
    for (const Column &c : m_columns)
        w += c.width;
    return w;
}

void RowList::layOut()
{
    m_lines.clear();
    int y = 0;
    for (int g = 0; g < int(m_groups.size()); ++g) {
        if (!m_groups[g].title.isEmpty()) {
            m_lines.push_back({y, groupHeight, nullptr, nullptr, g});
            y += groupHeight;
        }
        for (const Row &r : m_groups[g].rows) {
            m_lines.push_back({y, rowHeight, &r, nullptr, g});
            y += rowHeight;
            if (!m_open.contains(r.id))
                continue;
            for (const Row &c : r.children) {
                m_lines.push_back({y, childHeight, &c, &r, g});
                y += childHeight;
            }
        }
    }
    m_height = y;
    const QSize room = viewport()->size();
    verticalScrollBar()->setRange(0, qMax(0, m_height - room.height()));
    verticalScrollBar()->setPageStep(room.height());
    verticalScrollBar()->setSingleStep(rowHeight);
    horizontalScrollBar()->setRange(0, qMax(0, contentWidth() - room.width()));
    horizontalScrollBar()->setPageStep(room.width());
    horizontalScrollBar()->setSingleStep(20);
    viewport()->update();
}

void RowList::resizeEvent(QResizeEvent *)
{
    m_header->setGeometry(1, 0, width() - 1, headerHeight + 1);
    layOut();
}

void RowList::scrollContentsBy(int, int)
{
    viewport()->update();
    m_header->update();
}

static const RowList::Row *lookUp(const std::vector<RowList::Row> &rows, quint64 id, const RowList::Row **parent)
{
    for (const auto &r : rows) {
        if (r.id == id)
            return &r;
        for (const auto &c : r.children) {
            if (c.id == id) {
                if (parent)
                    *parent = &r;
                return &c;
            }
        }
    }
    return nullptr;
}

const RowList::Row *RowList::row(quint64 id) const
{
    for (const Group &g : m_groups)
        if (const Row *r = id ? lookUp(g.rows, id, nullptr) : nullptr)
            return r;
    return nullptr;
}

const RowList::Row *RowList::parentOf(quint64 id) const
{
    const Row *parent = nullptr;
    for (const Group &g : m_groups)
        if (id && lookUp(g.rows, id, &parent))
            break;
    return parent;
}

qsizetype RowList::lineOf(quint64 id) const
{
    for (size_t i = 0; i < m_lines.size(); ++i)
        if (m_lines[i].row && m_lines[i].row->id == id)
            return qsizetype(i);
    return -1;
}

const RowList::Line *RowList::lineAt(const QPoint &pos) const
{
    const int y = pos.y() + verticalScrollBar()->value();
    for (const Line &l : m_lines)
        if (y >= l.y && y < l.y + l.height)
            return &l;
    return nullptr;
}

void RowList::choose(quint64 id, bool showIt)
{
    if (const Row *parent = parentOf(id); parent && !isOpen(parent->id))
        setOpen(parent->id, true);
    const bool changed = std::exchange(m_chosen, id) != id;
    if (showIt)
        show(lineOf(id));
    viewport()->update();
    if (changed)
        Q_EMIT chosenChanged();
}

void RowList::show(qsizetype line)
{
    if (line < 0)
        return;
    const Line &l = m_lines[size_t(line)];
    const int top = verticalScrollBar()->value(), room = viewport()->height();
    if (l.y < top)
        verticalScrollBar()->setValue(line == 1 && !m_lines[0].row ? 0 : l.y); // the first row brings the headline along
    else if (l.y + l.height > top + room)
        verticalScrollBar()->setValue(l.y + l.height - room);
}

void RowList::setOpen(quint64 id, bool open)
{
    const Row *r = row(id);
    if (!r || r->children.empty() || open == m_open.contains(id))
        return;
    if (open) {
        m_open.insert(id);
    } else {
        m_open.remove(id);
        if (const Row *p = parentOf(m_chosen); p && p->id == id)
            choose(id, false);
    }
    layOut();
}

void RowList::setAllOpen(bool open)
{
    m_open.clear();
    if (open)
        for (const Group &g : m_groups)
            for (const Row &r : g.rows)
                if (!r.children.empty())
                    m_open.insert(r.id);
    if (const Row *p = open ? nullptr : parentOf(m_chosen))
        choose(p->id, false);
    layOut();
}

void RowList::setTouched(quint64 id)
{
    if (std::exchange(m_touched, id) != id)
        viewport()->update();
}

void RowList::paintLine(QPainter &p, const Line &l, int left)
{
    const bool small = m_columns.isEmpty();
    const int y = l.y - verticalScrollBar()->value(), wide = small ? viewport()->width() : contentWidth();
    const Row *r = l.row;
    // A chosen row takes its children along.
    const bool chosen = r && (r->id == m_chosen || (l.parent && l.parent->id == m_chosen));
    const bool touched = r && !chosen && r->id == m_touched;
    p.fillRect(QRect(left, y, wide, l.height), chosen ? Ui::chosen : touched ? Ui::touched : QColor(Qt::white));

    int x = left + nameWidth();
    for (int i = 1; i < m_columns.size(); ++i) {
        const Column &c = m_columns[i];
        const QRect cell(x, y, c.width, l.height);
        x += c.width;
        if (c.number) {
            const QColor heat = Ui::heat(r && !r->plain ? r->heat.value(i - 1, 1) : 0);
            p.setOpacity(chosen ? 0.25 : touched ? 0.5 : 1);
            p.fillRect(cell, heat);
            p.setOpacity(1);
            const QColor line = chosen ? Ui::heatLineChosen : touched ? Ui::heatLineTouched : Ui::heatLine;
            p.fillRect(QRect(cell.right(), y, 1, l.height), line);
            if (!m_columns[i - 1].number)
                p.fillRect(QRect(cell.x() - 1, y, 1, l.height), line);
        }
        if (r) {
            p.setPen(Qt::black);
            p.setFont(Ui::font(12));
            Ui::text(p, QRectF(cell.adjusted(6, 2, -7, -3)), c.number ? Qt::AlignRight : Qt::AlignLeft, r->text.value(i - 1));
        }
    }

    if (!r) {
        p.setPen(Ui::headline);
        p.setFont(Ui::font(16));
        Ui::text(p, QRectF(left + 8 + 2, y + 10, nameWidth() - 12, 21), Qt::AlignLeft, m_groups[size_t(l.group)].title);
        return;
    }
    int at = left + (small ? 7 : l.parent ? 36 : 28);
    if (!small && !l.parent && !r->children.empty()) {
        QStyleOption o;
        o.initFrom(viewport());
        o.rect = QRect(left + 4, y + 5, 16, 16);
        o.state = QStyle::State_Enabled | QStyle::State_Children | QStyle::State_Item;
        o.state.setFlag(QStyle::State_Open, m_open.contains(r->id));
        style()->drawPrimitive(QStyle::PE_IndicatorBranch, &o, &p, viewport());
    }
    r->icon.paint(&p, QRect(at, y + (l.height - 16) / 2, 16, 16));
    p.setPen(Qt::black);
    p.setFont(Ui::font(12));
    at += 16 + 4 + 2;
    Ui::text(p, QRectF(at, y + 2, left + nameWidth() - at - 4, l.height - 5), Qt::AlignLeft, r->name);
}

void RowList::paintEvent(QPaintEvent *)
{
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), Qt::white);
    if (m_lines.empty() && !m_empty.isEmpty()) {
        p.setPen(Ui::label);
        p.setFont(Ui::font(12));
        Ui::text(p, QRectF(0, 8, viewport()->width(), 15), Qt::AlignHCenter, m_empty);
    }
    const int left = -horizontalScrollBar()->value(), top = verticalScrollBar()->value(), bottom = top + viewport()->height();
    for (const Line &l : m_lines)
        if (l.y + l.height > top && l.y < bottom)
            paintLine(p, l, left);
}

bool RowList::viewportEvent(QEvent *e)
{
    switch (e->type()) {
    case QEvent::MouseMove: {
        const Line *l = lineAt(static_cast<QMouseEvent *>(e)->position().toPoint());
        setTouched(l && l->row ? l->row->id : 0);
        break;
    }
    case QEvent::Leave: setTouched(0); break;
    case QEvent::ToolTip: { // the whole name, if there is no room for it
        const auto *h = static_cast<QHelpEvent *>(e);
        const Line *l = lineAt(h->pos());
        QString tip;
        if (l && l->row) {
            const int room = nameWidth() - (m_columns.isEmpty() ? 7 : l->parent ? 36 : 28) - 26, x = h->pos().x() + horizontalScrollBar()->value();
            if (x < nameWidth() && Ui::widthOf(Ui::font(12), l->row->name) > room)
                tip = l->row->name;
            for (int i = 1, at = nameWidth(); i < m_columns.size(); at += m_columns[i++].width)
                if (x >= at && x < at + m_columns[i].width && Ui::widthOf(Ui::font(12), l->row->text.value(i - 1)) > m_columns[i].width - 13)
                    tip = l->row->text.value(i - 1);
        }
        QToolTip::showText(h->globalPos(), tip, viewport());
        return true;
    }
    default: break;
    }
    return QAbstractScrollArea::viewportEvent(e);
}

void RowList::mousePressEvent(QMouseEvent *e)
{
    const Line *l = lineAt(e->position().toPoint());
    const Row *r = l ? l->row : nullptr;
    const int x = e->position().toPoint().x() + horizontalScrollBar()->value();
    if (r && !l->parent && !r->children.empty() && !m_columns.isEmpty() && e->button() == Qt::LeftButton && x < 24) {
        setOpen(r->id, !m_open.contains(r->id));
        return;
    }
    choose(r ? r->id : 0);
}

void RowList::mouseDoubleClickEvent(QMouseEvent *e)
{
    const Line *l = lineAt(e->position().toPoint());
    if (!l || !l->row || e->button() != Qt::LeftButton)
        return;
    if (!m_columns.isEmpty() && !l->parent && !l->row->children.empty())
        setOpen(l->row->id, !m_open.contains(l->row->id));
    else
        Q_EMIT activated(l->row->id);
}

void RowList::contextMenuEvent(QContextMenuEvent *e)
{
    if (e->reason() == QContextMenuEvent::Keyboard) {
        if (const qsizetype i = lineOf(m_chosen); i >= 0)
            Q_EMIT menuWanted(m_chosen, viewport()->mapToGlobal(QPoint(60, m_lines[size_t(i)].y + m_lines[size_t(i)].height - verticalScrollBar()->value())));
        return;
    }
    if (const Line *l = lineAt(viewport()->mapFromGlobal(e->globalPos())); l && l->row)
        Q_EMIT menuWanted(l->row->id, e->globalPos());
}

void RowList::keyPressEvent(QKeyEvent *e)
{
    const qsizetype now = lineOf(m_chosen), last = qsizetype(m_lines.size()) - 1;
    const auto go = [this, last](qsizetype from, int step) { // skips the headlines
        for (qsizetype i = from; i >= 0 && i <= last; i += step) {
            if (m_lines[size_t(i)].row) {
                choose(m_lines[size_t(i)].row->id);
                return;
            }
        }
    };
    const auto page = [this](qsizetype from, int way) {
        int left = viewport()->height();
        qsizetype i = from;
        while (i + way >= 0 && i + way < qsizetype(m_lines.size()) && (left -= m_lines[size_t(i)].height) > 0)
            i += way;
        return i;
    };
    const Row *r = row(m_chosen);
    switch (e->key()) {
    case Qt::Key_Down: go(now + 1, 1); return;
    case Qt::Key_Up: go(now < 0 ? last : now - 1, -1); return;
    case Qt::Key_Home: go(0, 1); return;
    case Qt::Key_End: go(last, -1); return;
    case Qt::Key_PageDown: go(page(qMax(now, qsizetype(0)), 1), 1); return;
    case Qt::Key_PageUp: go(page(qMax(now, qsizetype(0)), -1), -1); if (lineOf(m_chosen) < 0) go(0, 1); return;
    case Qt::Key_Right: case Qt::Key_Plus: if (r) setOpen(r->id, true); return;
    case Qt::Key_Left: case Qt::Key_Minus:
        if (const Row *p = parentOf(m_chosen))
            choose(p->id);
        else if (r)
            setOpen(r->id, false);
        return;
    case Qt::Key_Return: case Qt::Key_Enter:
        if (r && !r->children.empty() && !m_columns.isEmpty())
            setOpen(r->id, !m_open.contains(r->id));
        else if (r)
            Q_EMIT activated(r->id);
        return;
    default: break;
    }
    // Typing the beginning of a name goes there.
    const QString t = e->text();
    if (t.isEmpty() || !t.front().isPrint() || e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))
        return QAbstractScrollArea::keyPressEvent(e);
    if (!m_lastTyped.isValid() || m_lastTyped.hasExpired(1000))
        m_typed.clear();
    m_lastTyped.start();
    m_typed += t;
    const bool again = m_typed.count(m_typed.front(), Qt::CaseInsensitive) == m_typed.size(); // the same letter goes to the next one
    const QString want = again ? m_typed.left(1) : m_typed;
    const qsizetype n = qsizetype(m_lines.size());
    for (qsizetype k = 0; k < n; ++k) {
        const Row *c = m_lines[size_t((qMax(now, qsizetype(0)) + k + (again && now >= 0 ? 1 : 0)) % n)].row;
        if (c && c->name.startsWith(want, Qt::CaseInsensitive)) {
            choose(c->id);
            return;
        }
    }
}

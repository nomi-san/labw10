// SPDX-License-Identifier: GPL-2.0-or-later
#include "table.h"
#include "common/apps.h"
#include "ui.h"

#include <QAbstractTableModel>
#include <QCollator>
#include <QContextMenuEvent>
#include <QHeaderView>
#include <QHoverEvent>
#include <QScrollBar>
#include <QStyledItemDelegate>

static constexpr int headerHeight = 24, lineHeight = 19, side = 6, least = 60;
static const QColor headerLine(0xe5e5e5), columnLine(0xebf4fe), columnLineChosen(0xbddffe), headerTouched(0xd9ebf9), headerPressed(0xbcdcf4);

class TableModel : public QAbstractTableModel
{
public:
    using QAbstractTableModel::QAbstractTableModel;

    QList<Table::Column> columns;
    std::vector<Table::Row> rows;
    int sorted = 0;
    bool descending = false;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(rows.size()); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(columns.size()); }
    QVariant data(const QModelIndex &i, int role) const override { return role == Qt::DisplayRole ? QVariant(rows[size_t(i.row())].text.value(i.column())) : QVariant(); }
    QVariant headerData(int section, Qt::Orientation o, int role) const override
    {
        if (o != Qt::Horizontal || section >= columns.size())
            return {};
        return role == Qt::DisplayRole ? QVariant(columns[section].title) : role == Qt::ToolTipRole ? QVariant(columns[section].hint) : QVariant();
    }
    int columnOf(const QString &id) const
    {
        for (int i = 0; i < columns.size(); ++i)
            if (columns[i].id == id)
                return i;
        return -1;
    }

    void setColumns(const QList<Table::Column> &now)
    {
        beginResetModel();
        columns = now;
        rows.clear();
        endResetModel();
    }

    void set(std::vector<Table::Row> now)
    {
        QHash<quint64, size_t> place;
        place.reserve(qsizetype(now.size()));
        for (size_t i = 0; i < now.size(); ++i)
            place.insert(now[i].id, i);
        for (int last = int(rows.size()) - 1; last >= 0; --last) { // what is gone
            int first = last;
            while (first >= 0 && !place.contains(rows[size_t(first)].id))
                --first;
            if (++first > last)
                continue;
            beginRemoveRows({}, first, last);
            rows.erase(rows.begin() + first, rows.begin() + last + 1);
            endRemoveRows();
            last = first;
        }
        for (Table::Row &r : rows)
            r = std::move(now[place.take(r.id)]);
        if (!place.isEmpty()) {
            beginInsertRows({}, int(rows.size()), int(rows.size() + size_t(place.size())) - 1);
            for (Table::Row &r : now)
                if (place.remove(r.id))
                    rows.push_back(std::move(r));
            endInsertRows();
        }
        if (!rows.empty())
            Q_EMIT dataChanged(index(0, 0), index(int(rows.size()) - 1, int(columns.size()) - 1));
        arrange();
    }

    void arrange()
    {
        const auto before = [this](const Table::Row &a, const Table::Row &b) { return compare(a, b) < 0; };
        if (std::is_sorted(rows.begin(), rows.end(), before))
            return;
        Q_EMIT layoutAboutToBeChanged({}, VerticalSortHint);
        const QModelIndexList old = persistentIndexList();
        QList<quint64> ids;
        for (const QModelIndex &i : old)
            ids << rows[size_t(i.row())].id;
        std::sort(rows.begin(), rows.end(), before);
        QHash<quint64, int> place;
        for (size_t i = 0; i < rows.size(); ++i)
            place.insert(rows[i].id, int(i));
        QModelIndexList moved;
        for (qsizetype i = 0; i < old.size(); ++i)
            moved << index(place.value(ids[i]), old[i].column());
        changePersistentIndexList(old, moved);
        Q_EMIT layoutChanged({}, VerticalSortHint);
    }

private:
    int compare(const Table::Row &a, const Table::Row &b) const
    {
        static const QCollator order = [] {
            QCollator c;
            c.setCaseSensitivity(Qt::CaseInsensitive);
            c.setNumericMode(true);
            return c;
        }();
        int r = 0;
        if (sorted >= 0 && sorted < columns.size()) {
            if (columns[sorted].kind == Table::Text) {
                r = order.compare(a.text.value(sorted), b.text.value(sorted));
            } else {
                const double x = a.value.value(sorted), y = b.value.value(sorted);
                r = (x > y) - (x < y);
            }
            if (descending)
                r = -r;
        }
        if (!r && sorted)
            r = order.compare(a.text.value(0), b.text.value(0));
        return r ? r : a.id < b.id ? -1 : a.id > b.id;
    }
};

class TableHeader : public QHeaderView
{
public:
    explicit TableHeader(Table *table) : QHeaderView(Qt::Horizontal, table), m_table(table)
    {
        setSectionsMovable(true);
        viewport()->setAttribute(Qt::WA_Hover);
        setMinimumSectionSize(20);
        setContextMenuPolicy(Qt::CustomContextMenu);
    }
    QSize sizeHint() const override { return {0, headerHeight}; }

protected:
    void paintSection(QPainter *p, const QRect &r, int section) const override
    {
        const Table::Column &c = m_table->m_model->columns[section];
        p->save();
        p->fillRect(r, section == m_pressed ? headerPressed : section == m_touched ? headerTouched : QColor(Qt::white));
        p->fillRect(QRect(r.right(), r.y(), 1, r.height()), headerLine);
        p->setPen(Qt::black);
        p->setFont(Ui::font(12));
        Ui::text(*p, QRectF(r.x() + side + c.indent, r.y() + 4, r.width() - 2 * side - c.indent, 15), c.kind == Table::Amount ? Qt::AlignRight : Qt::AlignLeft, c.title);
        if (section == m_table->m_model->sorted) {
            const QPointF top(r.x() + r.width() / 2.0, r.y() + 0.5);
            const double up = m_table->m_model->descending ? 4 : 0;
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(QColor(0x5c5c5c), 1));
            p->drawPolyline(QPolygonF({top + QPointF(-4, 4 - up), top + QPointF(0, up), top + QPointF(4, 4 - up)}));
        }
        p->restore();
    }
    void paintEvent(QPaintEvent *e) override
    {
        QPainter(viewport()).fillRect(viewport()->rect(), Qt::white);
        if (count() && length() - offset() >= viewport()->width())
            return QHeaderView::paintEvent(e);
        // The room behind the last column would get the colours of the style.
        QPainter p(viewport());
        for (int i = 0; i < count(); ++i)
            paintSection(&p, QRect(sectionViewportPosition(i), 0, sectionSize(i), height()), i);
    }
    bool viewportEvent(QEvent *e) override
    {
        const auto at = [this](const QPointF &p) { return cursor().shape() == Qt::SplitHCursor ? -1 : logicalIndexAt(p.toPoint()); };
        const bool done = QHeaderView::viewportEvent(e);
        int touched = m_touched, pressed = m_pressed;
        switch (e->type()) {
        case QEvent::HoverEnter: case QEvent::HoverMove: touched = at(static_cast<QHoverEvent *>(e)->position()); break;
        case QEvent::HoverLeave: case QEvent::Leave: touched = -1; break;
        case QEvent::MouseButtonPress: if (static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton) pressed = at(static_cast<QMouseEvent *>(e)->position()); break;
        case QEvent::MouseButtonRelease: pressed = -1; break;
        default: break;
        }
        if (touched != m_touched || pressed != m_pressed) {
            m_touched = touched;
            m_pressed = pressed;
            viewport()->update();
        }
        return done;
    }

private:
    Table *m_table;
    int m_touched = -1, m_pressed = -1;
};

class RowHeight : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {20, lineHeight}; }
};

Table::Table(QWidget *parent) : QTreeView(parent), m_model(new TableModel(this))
{
    auto *header = new TableHeader(this);
    setHeader(header);
    header->setSectionsClickable(true); // only now, because setHeader() switches it off
    setModel(m_model);
    setItemDelegate(new RowHeight(this));
    setFrameShape(QFrame::NoFrame);
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setIndentation(0);
    setUniformRowHeights(true);
    setSelectionMode(ExtendedSelection);
    setEditTriggers(NoEditTriggers);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollMode(ScrollPerPixel);
    setTextElideMode(Qt::ElideRight);

    connect(header, &QHeaderView::sectionClicked, this, [this, header](int c) {
        TableModel &m = *m_model;
        m.descending = c == m.sorted ? !m.descending : m.columns[c].kind == Amount;
        m.sorted = c;
        m.arrange();
        header->viewport()->update();
        Q_EMIT sortedBy(m.columns[c].id, m.descending);
    });
    connect(header, &QHeaderView::sectionResized, this, [this](int c, int, int width) {
        if (!m_fitting)
            Q_EMIT columnResized(m_model->columns[c].id, width);
    });
    connect(header, &QHeaderView::sectionMoved, this, [this, header] {
        QStringList ids;
        for (int i = 0; i < header->count(); ++i)
            ids << m_model->columns[header->logicalIndex(i)].id;
        Q_EMIT columnsMoved(ids);
        viewport()->update();
    });
    connect(header, &QWidget::customContextMenuRequested, this, [this, header](const QPoint &at) {
        const int c = header->logicalIndexAt(at);
        Q_EMIT columnMenuWanted(c >= 0 ? m_model->columns[c].id : QString(), header->viewport()->mapToGlobal(at));
    });
}

void Table::setColumns(const QList<Column> &columns, const QString &wide)
{
    m_fitting = true;
    m_model->setColumns(columns);
    for (int i = 0; i < columns.size(); ++i)
        header()->resizeSection(i, columns[i].width);
    m_fitting = false;
    m_wide = wide;
    fit();
}

void Table::setSorted(const QString &id, bool descending)
{
    m_model->sorted = m_model->columnOf(id);
    m_model->descending = descending;
    m_model->arrange();
    header()->viewport()->update();
}

void Table::setRows(std::vector<Row> rows) { m_model->set(std::move(rows)); }

void Table::fit()
{
    const int wide = m_model->columnOf(m_wide);
    if (wide < 0)
        return;
    m_fitting = true;
    header()->resizeSection(wide, qMax(least, viewport()->width() - 1 - (header()->length() - header()->sectionSize(wide))));
    m_fitting = false;
}

void Table::resizeEvent(QResizeEvent *e)
{
    fit();
    QTreeView::resizeEvent(e);
}

QList<quint64> Table::chosen() const
{
    QList<quint64> ids;
    for (const QModelIndex &i : selectionModel()->selectedRows())
        ids << m_model->rows[size_t(i.row())].id;
    return ids;
}

void Table::choose(const QList<quint64> &ids)
{
    QItemSelection s;
    QModelIndex first;
    for (int i = 0; i < m_model->rowCount(); ++i)
        if (ids.contains(m_model->rows[size_t(i)].id)) {
            s.select(m_model->index(i, 0), m_model->index(i, m_model->columnCount() - 1));
            if (!first.isValid())
                first = m_model->index(i, 0);
        }
    selectionModel()->select(s, QItemSelectionModel::ClearAndSelect);
    if (!first.isValid())
        return;
    selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
    scrollTo(first, PositionAtCenter);
}

void Table::keyboardSearch(const QString &typed)
{
    const int found = m_typing.find(typed, currentIndex().row(), m_model->rowCount(), [this](int line) { return m_model->rows[size_t(line)].text.value(0); });
    if (found >= 0)
        setCurrentIndex(m_model->index(found, 0));
}

void Table::selectionChanged(const QItemSelection &now, const QItemSelection &before)
{
    QTreeView::selectionChanged(now, before);
    viewport()->update();
    Q_EMIT chosenChanged();
}

void Table::drawRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &index) const
{
    const int y = o.rect.y();
    const Row &r = m_model->rows[size_t(index.row())];
    const bool chosen = selectionModel()->isRowSelected(index.row(), {});
    p->fillRect(QRect(0, y, viewport()->width(), lineHeight), Qt::white);
    if (chosen || index.row() == m_touched)
        p->fillRect(QRect(header()->sectionViewportPosition(header()->logicalIndex(0)), y, header()->length(), lineHeight), chosen ? Ui::chosen : Ui::touched);
    p->setPen(Qt::black);
    p->setFont(Ui::font(12));
    for (int c = 0; c < m_model->columns.size(); ++c) {
        const int x = header()->sectionViewportPosition(c), w = header()->sectionSize(c);
        if (x + w <= 0 || x >= viewport()->width())
            continue;
        p->fillRect(QRect(x + w - 1, y, 1, lineHeight), chosen ? columnLineChosen : columnLine);
        const bool amount = m_model->columns[c].kind == Amount;
        QRectF box(x + side, y + 2, w - 2 * side - (amount ? 3 : 0), 15);
        if (!c) {
            p->drawPixmap(x + 4, y + 1, Apps::picture(r.icon, 16, p->device()->devicePixelRatio()));
            box.setLeft(x + 22);
        }
        if (box.width() > 0)
            Ui::text(*p, box, amount ? Qt::AlignRight : Qt::AlignLeft, r.text.value(c));
    }
}

void Table::paintEvent(QPaintEvent *e)
{
    QTreeView::paintEvent(e);
    // The lines between the columns go on below the last row.
    const int rows = m_model->rowCount(), top = rows ? visualRect(m_model->index(rows - 1, 0)).bottom() + 1 : 0;
    if (top >= viewport()->height())
        return;
    QPainter p(viewport());
    for (int c = 0; c < m_model->columns.size(); ++c)
        p.fillRect(QRect(header()->sectionViewportPosition(c) + header()->sectionSize(c) - 1, top, 1, viewport()->height() - top), columnLine);
}

bool Table::viewportEvent(QEvent *e)
{
    int now = m_touched;
    if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverMove)
        now = indexAt(static_cast<QHoverEvent *>(e)->position().toPoint()).row();
    else if (e->type() == QEvent::HoverLeave || e->type() == QEvent::Leave || e->type() == QEvent::Wheel)
        now = -1;
    if (std::exchange(m_touched, now) != now)
        viewport()->update();
    return QTreeView::viewportEvent(e);
}

void Table::contextMenuEvent(QContextMenuEvent *e)
{
    if (e->reason() == QContextMenuEvent::Keyboard) {
        if (!chosen().isEmpty())
            Q_EMIT menuWanted(viewport()->mapToGlobal(visualRect(currentIndex().siblingAtColumn(0)).bottomLeft() + QPoint(22, 0)));
    } else if (indexAt(e->pos()).isValid() && !chosen().isEmpty()) {
        Q_EMIT menuWanted(e->globalPos());
    }
}

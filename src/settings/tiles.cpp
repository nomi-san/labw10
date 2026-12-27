// SPDX-License-Identifier: GPL-2.0-or-later
#include "tiles.h"
#include "common/backdrop.h"
#include "common/ui.h"
#include "pictures.h"

#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>

Tiles::Tiles(const QString &name, QSize tile, QSize step, int columns) : m_tile(tile), m_step(step), m_columns(columns)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(name);
    setProperty("noRing", true); // the frame goes around one of the tiles
}

QSize Tiles::sizeHint() const
{
    const int rows = (count() + m_columns - 1) / m_columns;
    return {(m_columns - 1) * m_step.width() + m_tile.width(), rows ? (rows - 1) * m_step.height() + m_tile.height() : 0};
}

QRect Tiles::rectOf(int i) const { return {QPoint(i % m_columns * m_step.width(), i / m_columns * m_step.height()), m_tile}; }

int Tiles::at(const QPoint &p) const
{
    for (int i = 0; i < count(); ++i)
        if (rectOf(i).contains(p))
            return i;
    return -1;
}

void Tiles::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    for (int i = 0; i < count(); ++i) {
        paintTile(p, i, rectOf(i), i == m_hot);
        if (m_keys && i == m_focus) {
            p.setPen(QPen(Ui::ink(100), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.setBrush(Qt::NoBrush);
            p.drawRect(rectOf(i).adjusted(1, 1, -1, -1));
            p.setPen(Ui::theme().window);
            p.drawRect(rectOf(i).adjusted(2, 2, -3, -3));
        }
    }
}

void Tiles::mouseMoveEvent(QMouseEvent *e)
{
    if (const int i = at(e->position().toPoint()); i != m_hot) {
        m_hot = i;
        update();
    }
}

void Tiles::mousePressEvent(QMouseEvent *e)
{
    m_keys = false;
    if (e->button() == Qt::LeftButton)
        m_down = at(e->position().toPoint());
    update();
}

void Tiles::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    if (std::exchange(m_down, -1) == i && i >= 0) {
        m_focus = i;
        Q_EMIT picked(i);
    }
}

void Tiles::focusInEvent(QFocusEvent *e)
{
    m_keys = e->reason() == Qt::TabFocusReason || e->reason() == Qt::BacktabFocusReason;
    m_focus = qBound(0, m_focus, qMax(0, count() - 1));
    update();
}

void Tiles::keyPressEvent(QKeyEvent *e)
{
    int to = m_focus;
    switch (e->key()) {
    case Qt::Key_Left: --to; break;
    case Qt::Key_Right: ++to; break;
    case Qt::Key_Up: to -= m_columns; break;
    case Qt::Key_Down: to += m_columns; break;
    case Qt::Key_Home: to = 0; break;
    case Qt::Key_End: to = count() - 1; break;
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space:
        if (m_focus < count())
            Q_EMIT picked(m_focus);
        return;
    default: return e->ignore();
    }
    m_keys = true;
    if (to >= 0 && to < count())
        m_focus = to;
    update();
}

// -------------------------------------------------------------------------------------------------

ColorTiles::ColorTiles(const QString &name) : Tiles(name, {44, 45}, {46, 47}, 8)
{
    connect(this, &Tiles::picked, this, [this](int i) { Q_EMIT chosen(m_colors[i]); });
}

void ColorTiles::setColors(const QList<QColor> &colors, const QColor &current)
{
    m_colors = colors;
    m_current = current;
    updateGeometry();
    update();
}

void ColorTiles::paintTile(QPainter &p, int i, const QRect &r, bool hot)
{
    const bool own = m_colors[i].rgb() == m_current.rgb();
    p.fillRect(r.adjusted(0, 1, 0, 0), m_colors[i]);
    if (!own && !hot)
        return;
    p.setPen(QPen(Ui::ink(100), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r.adjusted(1, 1, -1, -1));
    if (own) {
        const QRect mark(r.right() - 21, r.y(), 22, 22);
        p.fillRect(mark, Ui::ink(100));
        p.drawPixmap(mark.x() + 4, mark.y() + 5, Labw10::symbol(QStringLiteral("check"), 13, Ui::theme().window, devicePixelRatioF()));
    }
}

// -------------------------------------------------------------------------------------------------

PictureTiles::PictureTiles(const QString &name) : Tiles(name, {76, 76}, {80, 80}, 5)
{
    connect(this, &Tiles::picked, this, [this](int i) { Q_EMIT chosen(m_files[i]); });
    connect(Pictures::instance(), &Pictures::arrived, this, qOverload<>(&QWidget::update));
}

void PictureTiles::setFiles(const QStringList &files)
{
    m_files = files;
    updateGeometry();
    update();
}

void PictureTiles::paintTile(QPainter &p, int i, const QRect &r, bool hot)
{
    QPixmap &small = m_small[m_files[i]];
    const qreal dpr = devicePixelRatioF();
    const QSize size = (QSizeF(r.size()) * dpr).toSize();
    if (small.size() != size) {
        small = Pictures::instance()->of({m_files[i], Backdrop::Fill, Ui::theme().side}, size, size);
        small.setDevicePixelRatio(dpr);
    }
    if (small.isNull())
        p.fillRect(r, Ui::theme().side);
    else
        p.drawPixmap(r.topLeft(), small);
    if (hot) {
        p.setPen(QPen(Ui::ink(40), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r.adjusted(1, 1, -1, -1));
    }
}

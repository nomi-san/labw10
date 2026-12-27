// SPDX-License-Identifier: GPL-2.0-or-later
// The background of one screen with its icons. DesktopIcons decides which ones these are and how they look now.
#pragma once
#include "desktop.h"
#include "deskgrid.h"
#include "deskplaces.h"
#include "dragpicture.h"

#include <QHash>

struct DeskItem;

class DeskView : public Wallpaper
{
    Q_OBJECT
public:
    explicit DeskView(QScreen *screen);
    ~DeskView();

    struct Placed { QString key; QPointF cell; bool operator==(const Placed &) const = default; };
    void setIcons(const QList<Placed> &icons);
    DeskPlaces::Room room() const;

    // Places are in the coordinates of all screens from here on.
    QString at(const QPoint &pointer) const;
    QStringList touchedBy(const QRect &frame) const;
    QRect areaOf(const QString &key) const; // the icon with its name
    QRect nameArea(const QString &key) const; // its cell from left to right, and the line above its name
    bool isOnName(const QString &key, const QPoint &pointer) const;
    QPointF cellAt(const QPoint &pointer) const; // where an icon goes that is put there
    QPointF cellOf(const QPointF &corner) const; // of an icon whose upper left corner is there, also between the cells
    QPointF cornerOf(const QString &key) const;
    DragPicture::Icon drawn(const QString &key, const QPoint &pointer); // without the background, to follow the pointer
    void refreshGap(const QPointF &cell); // the line above this cell
    const QList<Placed> &placed() const { return m_placed; }
    QSizeF cellSize() const;
    void refresh(const QString &key);       // it looks different now
    void moveFrame(const QRect &from, const QRect &to);
    void rebuild(); // another size, font or picture

protected:
    void paintIcons(QPainter &p, const QRegion &dirty) override;
    QList<QRect> iconAreas() const override;
    bool drawsElsewhere() const override;
    bool event(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

private:
    struct Icon {
        QString key;
        QPoint corner;
        DeskGrid::Parts parts, whole; // whole: with the complete name
    };
    const Icon *find(const QString &key) const;
    const DeskGrid::Parts &partsNow(const Icon &i) const;
    QRect painted(const Icon &i, const DeskGrid::Parts &parts) const; // with the shadow of the name, in pixels
    void layOut();
    QPoint corner() const; // of the first cell, in pixels
    void paintIcon(QPainter &p, const Icon &i, bool dragged = false);
    void paintName(QPainter &p, const QRect &r, const QStringList &lines, bool dragged) const;
    QRect gapArea(const QPointF &cell) const;
    QPixmap pictureOf(const DeskItem &item);
    const QPixmap &arrow();
    QPoint toPixels(const QPoint &everywhere) const;
    QRect everywhere(const QRect &pixels) const;

    DeskGrid m_grid;
    QFont m_font;
    QList<Placed> m_placed;
    QList<Icon> m_icons;
    QHash<QString, QPixmap> m_pictures; // by icon, or by key for photos
    QPixmap m_arrow;
    int m_wheel = 0;
};

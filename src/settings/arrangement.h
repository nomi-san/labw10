// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/screens.h"

#include <QWidget>

// The picture of all screens: click one to change its settings, drag it to rearrange them
class Arrangement : public QWidget
{
    Q_OBJECT
public:
    Arrangement();
    void show(const QList<ScreenInfo> &screens, const QString &chosen);
    void choose(const QString &name);
    void reset(); // back to where the screens really are
    bool isMoved() const;
    QHash<QString, QPoint> places() const;
    // The number of a screen, as in Windows. Screens with the same picture share a tile, such as "1|2".
    static QString numbers(const QList<ScreenInfo> &screens, const QString &name);

    QSize sizeHint() const override { return {565, 200}; }

Q_SIGNALS:
    void chosen(const QString &name);
    void moved();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    struct Tile { QString name, label; QRect at, real; bool on; QStringList copies = {}; };
    double scale() const;
    QRectF rectOf(const Tile &t) const;
    int tileAt(const QPointF &p) const;
    void drop(int i, int nearly);
    QList<Tile> m_tiles;
    QString m_chosen;
    int m_hover = -1, m_drag = -1;
    QPointF m_grab;
    bool m_dragged = false;
};

// Shows the number of each screen on it for a moment
void identifyScreens();

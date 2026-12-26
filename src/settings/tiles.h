// SPDX-License-Identifier: GPL-2.0-or-later
// Small fields next to each other, such as colours or pictures. They are chosen with the mouse, or with the arrow keys and Enter.
#pragma once
#include <QColor>
#include <QPixmap>
#include <QWidget>

class Tiles : public QWidget
{
    Q_OBJECT
public:
    QSize sizeHint() const override;

Q_SIGNALS:
    void picked(int index);

protected:
    Tiles(const QString &name, QSize tile, QSize step, int columns);
    virtual int count() const = 0;
    virtual void paintTile(QPainter &p, int index, const QRect &r, bool hot) = 0;
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_hot = -1; update(); }
    void keyPressEvent(QKeyEvent *) override;
    void focusInEvent(QFocusEvent *) override;
    void focusOutEvent(QFocusEvent *) override { m_keys = false; update(); }
    QRect rectOf(int index) const;

private:
    int at(const QPoint &p) const;
    QSize m_tile, m_step;
    int m_columns, m_hot = -1, m_focus = 0, m_down = -1;
    bool m_keys = false; // the frame of the keyboard can be seen
};

class ColorTiles : public Tiles
{
    Q_OBJECT
public:
    explicit ColorTiles(const QString &name);
    void setColors(const QList<QColor> &colors, const QColor &current);

Q_SIGNALS:
    void chosen(QColor color); // a copy, because the list may change while it is used

private:
    int count() const override { return int(m_colors.size()); }
    void paintTile(QPainter &p, int index, const QRect &r, bool hot) override;
    QList<QColor> m_colors;
    QColor m_current;
};

class PictureTiles : public Tiles
{
    Q_OBJECT
public:
    explicit PictureTiles(const QString &name);
    void setFiles(const QStringList &files);

Q_SIGNALS:
    void chosen(QString file);

private:
    int count() const override { return int(m_files.size()); }
    void paintTile(QPainter &p, int index, const QRect &r, bool hot) override;
    QStringList m_files;
    QHash<QString, QPixmap> m_small;
};

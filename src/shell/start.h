// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QTimer>
#include <QWidget>

struct App;
class QLineEdit;

// The list of installed programs under letter headings.
class AppList : public QWidget
{
    Q_OBJECT
public:
    explicit AppList(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_hover = m_down = -1; update(); }

private:
    void reload();
    struct Row { QString heading; const App *app = nullptr; bool isNew = false; };
    QList<Row> m_rows;
    int m_hover = -1, m_down = -1;
};

// The tiles. They flow into the first free place, so dragging only changes their order.
class TileArea : public QWidget
{
    Q_OBJECT
public:
    explicit TileArea(QWidget *parent = nullptr);
    QSize sizeHint() const override;

    static TileArea *instance();
    bool isPinned(const QString &id) const;
    void setPinned(const QString &id, bool on);

    static constexpr int cell = 48, gap = 4, columns = 6, groupWidth = columns * cell + (columns - 1) * gap;

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void hideEvent(QHideEvent *) override { drop(); }

private:
    struct Tile { QString id; bool small = false; QRect rect; };
    struct Group { QString name; QList<Tile> tiles; QRect header; int bottom = 0; };
    struct Spot { int group = -1, tile = -1; bool operator==(const Spot &) const = default; };

    void load();
    void save() const;
    void place();
    Spot at(const QPoint &p) const;
    void lift(const Spot &s);
    void dragTo(const QPoint &p);
    void drop();
    void rename(int group);
    void menu(const Spot &s, const QPoint &globalPos);
    void paintTile(QPainter &p, const Tile &t, const QRect &r, bool hover, bool down) const;

    QList<Group> m_groups;
    Spot m_hover, m_down, m_drag;
    QPoint m_press, m_mouse;
    int m_headerHover = -1;
    QLineEdit *m_edit = nullptr;
    QWidget *m_lifted = nullptr;
};

// The narrow column of buttons on the left. It widens to show their names.
class Rail : public QWidget
{
    Q_OBJECT
public:
    explicit Rail(QWidget *parent);
    void collapse();

    static constexpr int narrow = 48, wide = 256, shadow = 9; // the shadow is to the right of the open sidebar

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    struct Button { QString symbol, text; std::function<void()> action; };
    QRect rectOf(int i) const; // -1 is the button at the top
    int inner() const { return width() > narrow ? qMax(+narrow, width() - shadow) : width(); }
    int at(const QPoint &p) const;
    void setWide(bool on);
    QList<Button> m_buttons;
    int m_hover = -2;
    bool m_wide = false;
    QTimer m_widen;
};

class StartMenu : public QWidget
{
    Q_OBJECT
public:
    StartMenu();
    QSize sizeHint() const override;
    void reset();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    Rail *m_rail;
    class ThinScroll *m_list, *m_tiles;
};

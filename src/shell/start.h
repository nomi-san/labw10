// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "entrance.h"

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
    void reload();
    QSize sizeHint() const override;
    QList<QRect> parts() const; // its rows

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_hover = m_down = -1; update(); }
    void moveEvent(QMoveEvent *) override;

private:
    struct Row { QString heading; const App *app = nullptr; bool isNew = false; };
    QList<Row> m_rows;
    int m_hover = -1, m_down = -1;
    QPoint m_press;
};

// The tiles. They flow into the first free place, so dragging only changes their order. Each has the id of a program, or an address:
// file:///home/anna/Letters for a folder, computer:/// and trash:///.
class TileArea : public QWidget
{
    Q_OBJECT
public:
    explicit TileArea(QWidget *parent = nullptr);
    QSize sizeHint() const override;

    static TileArea *instance();
    static constexpr auto format = "application/x-labw10-start"; // the id of what is dragged from Start
    bool isPinned(const QString &id) const;
    void setPinned(const QString &id, bool on);
    void follow(const QString &from, const QString &to); // a folder that has got another address

    static constexpr int cell = 48, gap = 4;
    static int columns(); // 6, or 8 with "Show more tiles on Start"
    static int groupWidth() { return columns() * (cell + gap) - gap; }
    void refresh() { place(); }
    QList<QRect> parts() const; // the names of the groups, and the tiles
    QImage pictureOf(const QString &id) const; // the tile that it has, or would have

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void moveEvent(QMoveEvent *) override;
    void hideEvent(QHideEvent *) override { putBack(); endRename(true); }
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dragLeaveEvent(QDragLeaveEvent *) override;
    void dropEvent(QDropEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

Q_SIGNALS:
    void renameEnded();

private:
    struct Tile { QString id; bool small = false; QRect rect; };
    struct Group { QString name; QList<Tile> tiles; QRect header; int bottom = 0; };
    struct Spot { int group = -1, tile = -1; bool operator==(const Spot &) const = default; };

    void load();
    void save() const;
    void place();
    Spot at(const QPoint &p) const;
    Spot find(const QString &id) const;
    int headerAt(const QPoint &p) const; // the group with its name there, or -1
    void dragTo(const QPoint &p);
    void putBack();
    void scrollOn();
    void rename(int group);
    void endRename(bool keep);
    void menu(const Spot &s, const QPoint &globalPos);
    void paintTile(QPainter &p, const Tile &t, const QRect &r, bool hover, bool down) const;

    QList<Group> m_groups, m_before; // before: while a tile is dragged
    Spot m_hover, m_down, m_drag;
    QPoint m_press, m_mouse;
    int m_headerHover = -1, m_renamed = -1;
    QLineEdit *m_edit = nullptr; // the name of that group, while the user changes it
    QTimer m_scroll;
};

// The narrow column of buttons on the left. It widens to show their names.
class Rail : public QWidget
{
    Q_OBJECT
public:
    explicit Rail(QWidget *parent);
    void collapse();
    void refresh(); // after a change of the settings
    // Without the app list next to the tiles, two buttons at the top switch between them.
    enum View { Both, Pins, AllApps };
    void setView(View v) { m_view = v; update(); }

    static constexpr int narrow = 48, wide = 256, shadow = 9; // the shadow is to the right of the open sidebar

Q_SIGNALS:
    void viewChosen(Rail::View v);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    struct Button { QString symbol, text; std::function<void()> action; };
    enum { Menu = -1, PinsButton = -2, AppsButton = -3, None = -4 }; // the buttons at the top
    QRect rectOf(int i) const;
    int first() const { return m_view == Both ? Menu : AppsButton; }
    bool fits(int i) const; // folders that have no room in a low menu are left out
    int inner() const { return width() > narrow ? qMax(+narrow, width() - shadow) : width(); }
    int at(const QPoint &p) const;
    void setWide(bool on);
    QList<Button> m_buttons;
    int m_hover = None;
    View m_view = Both;
    bool m_wide = false;
    QTimer m_widen;
};

class StartMenu : public QWidget, public InParts
{
    Q_OBJECT
public:
    StartMenu();
    QSize sizeHint() const override;
    Parts parts() const override;
    void reset();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

private:
    void refresh();
    void show(Rail::View v);
    Rail::View m_view = Rail::Both;
    QVariantList m_options; // that the menu was built with
    Rail *m_rail;
    AppList *m_apps;
    class ThinScroll *m_list, *m_tiles;
};

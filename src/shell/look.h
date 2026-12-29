// SPDX-License-Identifier: GPL-2.0-or-later
// Sizes and colours of the Windows 10 shell, measured on Windows 10 22H2 at 100% scale, and small helpers.
#pragma once
#include "common/apps.h"

#include <LayerShellQt/window.h>
#include <QColor>
#include <QIcon>
#include <QMenu>
#include <QWidget>

class QLineEdit;
class QPainter;

namespace Look {

// Where the taskbar is, and how large its parts are along that edge. The user chooses the edge and small buttons.
enum class Edge { Bottom, Left, Top, Right };
struct Dock {
    Edge edge = Edge::Bottom;
    bool small = false, autoHide = false;
    int thick = 40; // its height, or its width at the left and right edge
    int start = 48, search = 288, task = 48, icon = 24, clock = 61, action = 48;
    bool operator==(const Dock &) const = default;

    bool upright() const { return edge == Edge::Left || edge == Edge::Right; }
    QSize size(int along) const { return upright() ? QSize(thick, along) : QSize(along, thick); }
    int along(const QPoint &p) const { return upright() ? p.y() : p.x(); }
    int along(const QSize &s) const { return upright() ? s.height() : s.width(); }
    QRect on(const QRect &screen) const; // the taskbar itself
    QRect beside(const QRect &screen) const; // the rest of the screen
    // The room that a panel has to leave for the taskbar. labwc sees to that, but not if the taskbar hides itself.
    QMargins room() const { return autoHide ? all() : QMargins(); }
    QMargins all() const { return {edge == Edge::Left ? thick : 0, edge == Edge::Top ? thick : 0, edge == Edge::Right ? thick : 0, edge == Edge::Bottom ? thick : 0}; }
};
inline Dock dock;
bool takeDock(); // reads it from the settings. Returns whether something is new.

constexpr int taskGap = 1, trayCell = 24, peekLength = 5;

// These change with the accent colour, or are made from it if "Start, taskbar, and action center" are to show it.
inline QColor bar, barActive, flyout, flyoutLine, rail, card, cardHover, tile, tileLight, underline, underlineGap, underlineMore, link, selection;
bool takeColors(); // reads them from the settings. Returns whether one is new.

inline const QColor searchPanel(0x1f, 0x1f, 0x1f), searchBox(0xf3, 0xf3, 0xf3), searchLine(0xc2, 0xc2, 0xc2), searchLineHot(0xb4, 0xb4, 0xb4), searchText(0x2b, 0x2b, 0x2b), dim(0x9f, 0x9f, 0x9f);

// White over a dark surface, the way Windows shows hover and press.
QColor over(const QColor &base, int alpha);

// For transparent windows, before anything is drawn: older versions of Qt can leave the last picture there.
void clear(QPainter &p, const QRect &r);

// Turns a widget into a panel. Call before the first show().
LayerShellQt::Window *panel(QWidget *w, const QString &scope, LayerShellQt::Window::Layer layer,
                            LayerShellQt::Window::Anchors anchors, int exclusiveZone = 0,
                            LayerShellQt::Window::KeyboardInteractivity keyboard = LayerShellQt::Window::KeyboardInteractivityNone);

// Puts a hidden panel on a screen and gives it a fixed size. Moving to another screen resets the size of the window, but
// not that of the widget, so the size has to be set again afterwards.
void placePanel(QWidget *w, QScreen *screen, const QSize &size);
// Qt keeps two pictures of a window, also while it is closed. This gives them back if it does not open again within two seconds.
void dropPictures(QWidget *closed);

// The dark right-click menu of the taskbar and the start menu. The list of a task button has no frame and more room.
QMenu *darkMenu(QWidget *parent, bool jumpList = false);
QMenu *lightMenu(QWidget *parent); // for the desktop
QMenu *roomyMenu(QWidget *parent); // for the clipboard. It is light too, and has more room, as in newer programs.
// A name for a menu entry. A menu takes a single & for the mark of a keyboard shortcut.
inline QString menuText(QString name) { return name.replace(u'&', QStringLiteral("&&")); }

// Opens the list of a task button beside its taskbar, with the middle at that place along the edge.
void popUp(QMenu *menu, QWidget *w, int along);
// Opens a right-click menu at the pointer, also over the taskbar: to the lower right, or above the pointer if there is no room.
void popUpAt(QMenu *menu, QWidget *w, const QPoint &pointer);
// Does what a click does there when no menu is open. For popups that close with a click beside them.
void clickBelow(const QPoint &at, Qt::MouseButton button, Qt::KeyboardModifiers keys);
// Opens the right-click menu of a text field, with what can be done there now. It lies over w.
void textMenu(QLineEdit *field, QWidget *w, const QPoint &pointer);

// Shows a tooltip while the pointer rests on a part of w. As in Windows, its lower left corner is at the pointer. Next to an
// upright taskbar it ends above that part, and on the desktop it is below the arrow of the pointer. Without a part it stays for ten
// seconds, whatever the user does.
void tip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &text, bool below = false);
void titledTip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &title, const QString &text); // for a roomyMenu(), above its entry

// One line of text, in the middle of r from top to bottom. Fonts differ in the room they keep above and below the
// letters, so this places the line the letters stand on, and the shell looks the same with every font.
// Windows draws the text of the taskbar, its clock and its right-click menu a little heavier than that of the popups, and black
// text on light fields lighter.
enum class Ink { Popup, Taskbar, Field };
void text(QPainter &p, const QRect &r, Qt::Alignment horizontal, const QString &text, Ink ink = Ink::Popup);

// One line of text in a popup, with its upper left corner there, as Ui::line().
void line(QPainter &p, const QPointF &corner, const QString &text);

// The font of light fields. Its letters keep their natural width.
QFont fieldFont(int px);

// Wrapped text with the line spacing of Segoe UI, cut off with "..." after so many lines. Returns the height used.
// Without a painter it only measures.
int paragraph(QPainter *p, const QFont &font, const QRect &area, const QString &text, int lines, Qt::Alignment vertical = Qt::AlignTop);

// The slider of the volume popup and the Action Center. y is the middle of the track.
struct Slider {
    int left, right, y;
    bool pale = false; // the line is lighter than the thumb, as that of the volume
    enum State { Rest, Hover, Held };
    static constexpr int thumb = 8;
    int percentAt(int x) const { return qBound(0, qRound(100.0 * (x - left - thumb / 2) / (right - left - thumb)), 100); }
    QRect area() const { return {left - 6, y - 22, right - left + 12, 44}; }
    QRect thumbAt(int percent) const { return {left + (right - left - thumb) * qBound(0, percent, 100) / 100, y - 12, thumb, 24}; }
    State state(bool held, const QPoint &mouse) const { return held ? Held : area().contains(mouse) ? Hover : Rest; }
    void paint(QPainter &p, int percent, State state) const;
    void tell(QPainter &p, int percent) const; // the value in a box above the thumb
};

// A switch such as "Wi-Fi": blue when on, and pale when it cannot be switched now, or the computer has no such device.
constexpr int switchWidth = 85, switchHeight = 64;
void switchTile(QPainter &p, const QRect &r, const QString &symbol, const QString &name, bool available, bool on, const QPoint &mouse);

inline QIcon appIcon(const QString &name) { return Apps::icon(name); }
// The shape of a picture, filled with one colour
QPixmap filled(QPixmap picture, const QColor &color);
// Icons that are symbols of one colour come out in white.
QPixmap pixmap(const QIcon &icon, int size, qreal dpr);

// Tray and notification icons extracted from Windows, such as "volume-2" or "net-ethernet".
QPixmap shellIcon(const QString &name, int size, qreal dpr);

} // namespace Look

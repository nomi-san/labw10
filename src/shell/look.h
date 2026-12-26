// SPDX-License-Identifier: GPL-2.0-or-later
// Sizes and colours of the Windows 10 shell, measured on Windows 10 22H2 at 100% scale, and small helpers.
#pragma once
#include <LayerShellQt/window.h>
#include <QColor>
#include <QIcon>
#include <QMenu>
#include <QWidget>

class QPainter;

namespace Look {

constexpr int barHeight = 40;
constexpr int startWidth = 48;
constexpr int searchWidth = 288;
constexpr int taskWidth = 48, taskGap = 1, taskIcon = 24;
constexpr int trayCell = 24;
constexpr int clockWidth = 61;
constexpr int actionWidth = 48;
constexpr int peekWidth = 5;

inline const QColor bar(0x10, 0x10, 0x10);
inline const QColor barActive(0x33, 0x33, 0x33);
inline const QColor flyout(0x1f, 0x1f, 0x1f);
inline const QColor flyoutLine(0x4c, 0x4c, 0x4c);
inline const QColor tile(0x35, 0x35, 0x35), tileLight(0x8f, 0x8f, 0x8f);
inline const QColor underline(0x76, 0xb9, 0xed), underlineMore(0x5e, 0x94, 0xbe);
inline const QColor searchBox(0xf3, 0xf3, 0xf3), searchLine(0xc2, 0xc2, 0xc2), searchText(0x2b, 0x2b, 0x2b), selection(0x00, 0x78, 0xd7);
inline const QColor link(0xa6, 0xd8, 0xff), dim(0x9f, 0x9f, 0x9f);

// White over a dark surface, the way Windows shows hover and press.
QColor over(const QColor &base, int alpha);

// Turns a widget into a panel. Call before the first show().
LayerShellQt::Window *panel(QWidget *w, const QString &scope, LayerShellQt::Window::Layer layer,
                            LayerShellQt::Window::Anchors anchors, int exclusiveZone = 0,
                            LayerShellQt::Window::KeyboardInteractivity keyboard = LayerShellQt::Window::KeyboardInteractivityNone);

// Puts a hidden panel on a screen and gives it a fixed size. Moving to another screen resets the size of the window, but
// not that of the widget, so the size has to be set again afterwards.
void placePanel(QWidget *w, QScreen *screen, const QSize &size);

// The dark right-click menu of the taskbar and the start menu. The list of a task button has no frame and more room.
QMenu *darkMenu(QWidget *parent, bool jumpList = false);
// A name for a menu entry. A menu takes a single & for the mark of a keyboard shortcut.
inline QString menuText(QString name) { return name.replace(u'&', QStringLiteral("&&")); }

// Opens a menu with its left edge at x and its bottom at y, inside the window of w.
void popUpAbove(QMenu *menu, QWidget *w, int x, int y = 0);

// Shows a tooltip while the pointer rests on a part of w. As in the taskbar of Windows, its lower left corner is at the pointer.
void tip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &text);

// One line of text, in the middle of r from top to bottom. Fonts differ in the room they keep above and below the
// letters, so this places the line the letters stand on, and the shell looks the same with every font.
// Windows draws the text of the taskbar, its clock and its right-click menu a little heavier than that of the popups.
enum class Ink { Popup, Taskbar };
void text(QPainter &p, const QRect &r, Qt::Alignment horizontal, const QString &text, Ink ink = Ink::Popup);

// Wrapped text with the line spacing of Segoe UI, cut off with "..." after so many lines. Returns the height used.
// Without a painter it only measures.
int paragraph(QPainter *p, const QFont &font, const QRect &area, const QString &text, int lines, Qt::Alignment vertical = Qt::AlignTop);

// The slider of the volume popup and the Action Center. y is the middle of the track.
struct Slider {
    int left, right, y;
    static constexpr int thumb = 8;
    int percentAt(int x) const { return qBound(0, qRound(100.0 * (x - left - thumb / 2) / (right - left - thumb)), 100); }
    QRect area() const { return {left - 6, y - 22, right - left + 12, 44}; }
    void paint(QPainter &p, int percent, bool hot) const;
};

// A switch such as "Wi-Fi": blue when on, and pale when the computer has no such device.
constexpr int switchWidth = 85, switchHeight = 64;
void switchTile(QPainter &p, const QRect &r, const QString &symbol, const QString &name, bool available, bool on, const QPoint &mouse);

QIcon appIcon(const QString &name);
// Icons that are symbols of one colour come out in white.
QPixmap pixmap(const QIcon &icon, int size, qreal dpr);

// Tray and notification icons extracted from Windows, such as "volume-2" or "net-ethernet".
QPixmap shellIcon(const QString &name, int size, qreal dpr);

} // namespace Look

// SPDX-License-Identifier: GPL-2.0-or-later
// Where the installed images are, the user's settings, and the colours shared by the shell and the style.
#pragma once
#include "accent.h"

#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QPalette>
#include <QPixmap>
#include <QString>

class QSettings;

namespace Labw10 {

// Folder with the theme images, symbols and wallpaper. LABW10_DATA overrides it, for tests.
QString dataPath(const QString &name = {});
// ~/Pictures/a.jpg with the home folder written out
QString expanded(const QString &path);
QString typed(QString text); // also with variables such as $HOME, as people type them

// ~/.config/labw10/labw10.conf. LABW10_SETTINGS overrides it, for the login screen and for tests.
QSettings &settings();

// The font named in the settings, which is Selawik unless the user picked another one, with Selawik and Open Sans
// for the letters it lacks. weight is a QFont::Weight.
QString fontName();
// The taskbar and its popups smooth the edges of text in grey. Programs use the colours of the screen's pixels as well.
// Windows does the same. The shell turns this on for all of its fonts.
void setGreyText(bool on);
QString lockTime(const QDateTime &now); // as on the taskbar, but without AM and PM, like the lock screen of Windows
QString dateAndTime(const QDateTime &when);
QString inBytes(qint64 bytes); // "808 KB"
QFont uiFont(qreal points = 9, int weight = QFont::Normal);
QPalette palette(); // for programs: the system colours of Windows 10 in its light theme

// A symbol such as "search" or "chevron-up" in the given colour, sharp at any screen scale.
QPixmap symbol(const QString &name, int size, const QColor &color, qreal dpr = 1);

// How many bars a Wi-Fi symbol shows for a strength in percent
inline int wifiBars(int strength) { return strength >= 80 ? 4 : strength >= 55 ? 3 : strength >= 30 ? 2 : strength >= 10 ? 1 : 0; }

} // namespace Labw10

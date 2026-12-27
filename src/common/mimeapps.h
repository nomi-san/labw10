// SPDX-License-Identifier: GPL-2.0-or-later
// Which programs can open a kind of file, and which one does it on a double click. The lists are those that all Linux desktops share
// (freedesktop.org, "Association between MIME types and applications"), so what is chosen here also counts in other programs.
#pragma once
#include <QList>
#include <QString>

struct App;

namespace MimeApps {

const App *usual(const QString &type);        // or null: nobody has chosen one, and none is made for it
QList<const App *> all(const QString &type);  // the usual one first, and those for more general types last
void setUsual(const QString &type, const App *app); // for this user
void add(const QString &type, const App *app);      // It can open this too, which nobody knew.

} // namespace MimeApps

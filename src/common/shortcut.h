// SPDX-License-Identifier: GPL-2.0-or-later
// Makes shortcuts. Those to files and folders are links, so that every program understands them. Those to programs, commands and
// addresses are .desktop files.
#pragma once
#include "fileops.h"

#include <QString>

struct App;

struct Shortcut {
    enum Kind { Nothing, File, Command, Address };
    Kind kind = Nothing;
    QByteArray file;  // that it leads to
    QString command;  // ready for Exec=, or the address
    QString name, icon; // that go well with it
    QString folder, comment;
    bool terminal = false;

    // What somebody has typed: a file, a command, the name of a program as Start shows it, or an address
    static Shortcut to(const QString &typed);
    static Shortcut to(const App *app);
    FileOps::Made make(const QByteArray &folder) const; // with this name. A number comes behind it if there is one already.
};

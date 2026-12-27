// SPDX-License-Identifier: GPL-2.0-or-later
// Files that run something when they are opened: programs, scripts, and .desktop files. Those that do not come from the system ask
// before they do it for the first time. What the user has allowed is written down outside of the file, so an archive cannot bring its
// own permission. A file that has changed asks again.
#pragma once
#include <QByteArrayList>
#include <QString>

struct App;

struct Runnable {
    enum Kind {
        No,      // a document
        Program,
        Script,
        Starter, // a .desktop file that starts a program
        Place,   // a .desktop file that opens an address
        Guest    // a program for another system, which Wine or Java can run
    };
    Kind kind = No;
    QByteArray file; // where links lead
    QString type;
    QString name, command, icon, folder; // of a .desktop file. For a place the command is its address.
    QString installed; // the id of that program if it is an installed one, or a copy of one
    bool terminal = false;
    QString missing; // the program that a script needs, if it is not there
    bool allowed = false; // to run without a question

    // Reads the file, which can take a moment on a slow drive.
    static Runnable of(const QByteArray &file, const QString &type);
    static bool isRunner(const App *app); // It runs the programs of another system, and does not just show what is in them.
    bool isStarter() const { return (kind == Starter || kind == Place) && !name.isEmpty(); } // It has a name of its own.
    bool isSame(const Runnable &other) const { return kind == other.kind && file == other.file && mark == other.mark; }

    void allow(); // from now on
    bool takesFiles() const; // They can be dropped on it.
    bool start(const QByteArrayList &files = {}) const; // whether that worked

    // Gives a file or a shortcut another name. It keeps its permission. Returns 0 or the error, which is EEXIST if the name is taken.
    static int setName(const QByteArray &file, const QString &type, const QString &name);

private:
    QByteArray mark;    // changes together with the file
    bool plain = false; // a script that does not say what it is written for
};

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QImage>
#include <QString>

// Reads a picture, but only from a normal file. On the login screen, these files belong to the users, and reading something else,
// such as a pipe, could take forever. For a file that is not there, Qt would load the code for all formats.
QImage readPicture(const QString &file);

struct User
{
    QString name, fullName;
    QImage face; // the user's own picture, if there is one

    static User current();
    static User of(uint id, bool withFace = true);
    static QList<User> all(); // everybody who can sign in on this computer
};

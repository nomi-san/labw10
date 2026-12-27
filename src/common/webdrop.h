// SPDX-License-Identifier: GPL-2.0-or-later
// What comes out of a browser when a link or a picture is dragged from a page. Each browser has its own way to give it.
#pragma once
#include <QString>

class QMimeData;

struct WebDrop {
    enum Kind { Nothing, Link, Picture };
    // This is quick, and does not make Firefox write the picture into a file while it is still dragged.
    static Kind of(const QMimeData *data);
    // Everything, when it is dropped. The page chooses all of this, so nothing here is to be trusted.
    static WebDrop read(const QMimeData *data);

    QString address, title;
    QString name;        // for the file of a picture
    QByteArray picture;  // its content
    QByteArray file;     // or a file that has it
};

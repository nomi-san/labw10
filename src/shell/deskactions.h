// SPDX-License-Identifier: GPL-2.0-or-later
// What can be done with the icons on the desktop, and the right-click menus that offer it. Which icons are chosen, and where they
// stand, is the business of DesktopIcons.
#pragma once
#include "common/fileops.h"

#include <QObject>
#include <QStringList>
#include <functional>

class DeskView;
class QMenu;
class QPoint;
struct DeskItem;

class DeskActions : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    void open(const QStringList &keys);
    void rename(const QStringList &keys, const QString &name); // several get numbers
    void link(const QStringList &keys); // makes shortcuts to them
    void properties(const QStringList &keys);
    void menu(DeskView *view, const QPoint &at); // without a place it opens at the chosen icon

private:
    using Making = std::function<FileOps::Made(const QByteArray &folder, const QString &name)>;
    void make(const QPoint &at, const QString &what, const QString &name, const Making &how); // what: "folder" or "file"
    void menuOfDesktop(QMenu *m, const QPoint &at);
    void menuOfIcons(QMenu *m, const QStringList &keys);
};

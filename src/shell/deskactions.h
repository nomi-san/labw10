// SPDX-License-Identifier: GPL-2.0-or-later
// What can be done with the icons on the desktop, and the right-click menus that offer it. Which icons are chosen, and where they
// stand, is the business of DesktopIcons.
#pragma once
#include <QObject>
#include <QStringList>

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
    void properties(const QStringList &keys);
    void menu(DeskView *view, const QPoint &at); // without a place it opens at the chosen icon

private:
    void menuOfDesktop(QMenu *m);
    void menuOfIcons(QMenu *m, const QStringList &keys);
};

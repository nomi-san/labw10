// SPDX-License-Identifier: GPL-2.0-or-later
// What can be done with the icons on the desktop, and the right-click menus that offer it. Which icons are chosen, and where they
// stand, is the business of DesktopIcons.
#pragma once
#include "common/fileclip.h"
#include "common/fileops.h"

#include <QObject>
#include <QPoint>
#include <QSet>
#include <QStringList>
#include <functional>

class DeskView;
class QMenu;
struct DeskItem;
struct Runnable;
struct WebDrop;

class DeskActions : public QObject
{
    Q_OBJECT
public:
    explicit DeskActions(QObject *parent);

    void open(const QStringList &keys);
    void rename(const QStringList &keys, const QString &name); // several get numbers
    void link(const QStringList &keys); // makes shortcuts to them
    void properties(const QStringList &keys);
    void copy(const QStringList &keys, bool cut); // to the clipboard
    void paste(const QPoint &at = {}, const QByteArray &folder = {}); // into the folder of the desktop if no other one is named
    void pasteLinks(const QPoint &at); // shortcuts to what is on the clipboard
    // Files come into a folder, or to this place of the desktop if none is named.
    struct Goal { QByteArray folder; QPoint at; bool dropped = false; };
    static void bring(const FileClip::Files &files, const Goal &to);
    static void bringLinks(const QByteArrayList &addresses, const Goal &to);
    static void bringFromWeb(const WebDrop &what, bool link, const Goal &to); // link: only a shortcut to the picture
    static void toBin(const QByteArrayList &addresses);
    static void openWith(const Runnable &program, const QByteArrayList &addresses); // asks first if it may not run yet
    void remove(const QStringList &keys, bool forGood = false); // Otherwise they go to the Recycle Bin.
    void undo();
    bool isCut(const QString &key) const { return m_cut.contains(key); }
    bool forgetCut(); // whether there was something
    void menu(DeskView *view, const QPoint &at); // without a place it opens at the chosen icon

private:
    using Making = std::function<FileOps::Made(const QByteArray &folder, const QString &name)>;
    void make(const QPoint &at, const QString &what, const QString &name, const Making &how); // what: "folder" or "file"
    void menuOfDesktop(QMenu *m, const QPoint &at);
    void menuOfIcons(QMenu *m, const QStringList &keys);
    void mark(const QSet<QString> &cut);
    QSet<QString> m_cut; // Their pictures are half strong until they are gone, or something else is on the clipboard.
};

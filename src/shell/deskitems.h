// SPDX-License-Identifier: GPL-2.0-or-later
// What lies on the desktop: This PC, the Recycle Bin, and everything in the folder for it.
#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QTimer>

class FolderWatch;

struct DeskItem {
    enum Kind { Computer, Bin, Home, Folder, Starter, File }; // starter: a .desktop file
    Kind kind = File;
    QString key;     // which icon it is, for its place and the selection
    QString name;    // as it is shown
    QByteArray file; // with its folder. Names can contain bytes that are no text, so this is what is used to open it.
    QString icon;    // a name in the icon theme, or a picture
    QString type;    // "Text Document"
    QString mime;    // and the name of that type for programs
    QByteArray target; // where a shortcut leads
    QString note;    // a starter can describe itself
    qint64 size = 0;
    QDateTime changed, created; // created: only of folders, if the drive knows it
    bool shortcut = false, picture = false, broken = false; // broken: a shortcut to nothing
    bool operator==(const DeskItem &) const = default;

    bool isFile() const { return kind >= Folder; }
    QString path() const; // of the file
    QByteArray meant() const; // the file, or where the shortcut leads
};

class DeskItems : public QObject
{
    Q_OBJECT
public:
    static DeskItems *instance();
    static QString folder();
    static QString keyOf(const QByteArray &name); // of a file there
    static QByteArray fileOf(const QString &key); // the other way round, with the folder

    // Sorted by name, the own icons of the desktop and then folders first
    const QList<DeskItem> &all() const { return m_all; }
    const DeskItem *find(const QString &key) const;
    bool isRead() const { return m_read; } // at least once
    bool isComplete() const { return m_complete; } // false while the folder cannot be read
    void reload();
    void showName(const QString &key, const QString &name); // until the folder is read again, which happens when it changes

Q_SIGNALS:
    void changed();
    void renamed(const QString &from, const QString &to); // keys

private:
    DeskItems();
    struct Wanted { bool computer, bin; QString home; }; // home: the name to show for it, or empty
    struct Found { QList<DeskItem> own, files; bool complete = false; };
    static Found read(const QByteArray &folder, const Wanted &wanted);

    QList<DeskItem> m_all;
    QHash<QString, qsizetype> m_index;
    FolderWatch *m_watch;
    QTimer m_later;
    bool m_read = false, m_complete = false, m_reading = false, m_again = false;
};

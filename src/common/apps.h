// SPDX-License-Identifier: GPL-2.0-or-later
// Installed programs, from their .desktop files.
#pragma once
#include <QByteArrayList>
#include <QHash>
#include <QIcon>
#include <QObject>
#include <QStringList>

struct App {
    struct Action { QString name, exec, icon; };
    QString id;      // file name without .desktop
    QString name, generic, comment, exec, icon, path, wmClass;
    QByteArray file; // its .desktop file, if that is not among the installed ones
    QStringList categories, keywords;
    QList<Action> actions;
    bool terminal = false, hidden = false; // hidden: not listed, but still used for window icons
    bool usable = false; // It is there and can be started. That is also true for some hidden ones, which open certain files.
    bool ofSystem = false; // its file belongs to root, so no program of the user can have changed it
};

class Apps : public QObject
{
    Q_OBJECT
public:
    static Apps *instance();

    const App *byId(const QString &id) const;
    // The program that a window belongs to, or null.
    const App *byAppId(const QString &appId) const;
    // Listed programs, sorted by name.
    const QList<const App *> &all() const { return m_sorted; }
    // Best matches first.
    QList<const App *> search(const QString &text, int max = 12) const;

    // What was started most often, filled up with the first programs of the list.
    QList<const App *> mostUsed(int max) const;

    // The icon that a .desktop file names, or the one for programs without an icon.
    static QIcon icon(const QString &name);
    // An icon as sharp as the screen can show it
    static QPixmap picture(const QIcon &icon, int size, qreal dpr, QIcon::Mode mode = QIcon::Normal);

    static bool launch(const App *app);
    // Opens files. The names are bytes, because they need not be valid text. A program that takes one at a time is started several times.
    static bool open(const App *app, const QByteArrayList &files);
    static bool usedOften(const App *app); // more than once
    void refresh(); // at once. It also happens by itself, a second after something has changed.
    static bool launchAction(const App *app, const App::Action &action);
    // Runs a command line written like Exec= in a .desktop file.
    static bool run(const QString &exec, bool terminal = false, const QString &dir = {}, const QString &id = {});
    // Starts a program with its arguments.
    static bool start(QStringList command, const QString &dir = {}, const QString &id = {});

Q_SIGNALS:
    void changed();
    void started(const QString &id, qint64 pid);

private:
    Apps();
    void reload();
    QHash<QString, App *> m_apps; // by lower-case id
    QList<const App *> m_sorted;
    mutable QHash<QString, const App *> m_match;
};

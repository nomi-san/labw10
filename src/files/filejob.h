// SPDX-License-Identifier: GPL-2.0-or-later
// Copies, moves and deletes files, and folders with everything in them. It has no window: it runs in a thread of its own, and somebody
// else answers its questions.
//
// No file gets lost. A new file gets its name only when it is complete, and only then it takes the place of another one. When files go to
// another drive, the originals are deleted last, after that drive has confirmed that everything is written.
#pragma once
#include <QByteArray>
#include <QHash>
#include <QList>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <sys/stat.h>

class FileJob
{
public:
    enum Kind { Copy, Move, Bin, Delete }; // Delete: for good
    struct Task {
        QByteArray from, to; // whole paths. What goes to the Recycle Bin has no "to" before.
    };
    // The way to another folder. Copies beside the originals get another name, "Notes - Copy.txt".
    static QList<Task> into(const QByteArray &folder, const QList<QByteArray> &files, Kind kind);

    struct Conflict { // two files with the same name
        enum Choice { Skip, Replace, Both }; // Both: the new one gets a number
        QByteArray from, to;
        struct stat source, target;
        Choice choice = Skip;
    };
    // What can go wrong besides the errors of the system. Unwritten: the drive could not take what was copied last.
    enum Error { Partly = 1000, IntoItself, SamePlace, FileThere, FolderThere, WrongKind, Unwritten };
    struct Trouble {
        int error;
        QByteArray file, to;
        struct stat stat;
        qint64 missing; // so much more space is needed
    };
    enum Answer { Again, Leave, Cancel, ForGood }; // Leave: goes on without it. ForGood: deletes it, because it cannot go to the bin.

    // They are called in the thread of the job, which waits for them. The first one gives every conflict its choice, or returns false to
    // cancel. It is called once before anything happens, and later only for files that have come in the meantime.
    std::function<bool(QList<Conflict> &)> conflicts;
    std::function<Answer(const Trouble &)> trouble;

    FileJob(Kind kind, const QList<Task> &tasks);
    ~FileJob();
    // Whether nothing was left out. Its thread needs a large stack, because folders can lie very deep in each other.
    bool run();
    static constexpr int stack = 256 << 20;

    // For other threads, at any time
    void cancel();
    void pause(bool on);
    struct State {
        qint64 items, allItems, bytes, allBytes; // done, and altogether
        bool counting;
        QByteArray name; // that it works on
    };
    State state() const;

    bool isCancelled() const { return m_cancelled; }
    const QList<Task> &made() const { return m_made; } // Afterwards: what has got a new place. Undo needs it.

private:
    struct Fd;
    using Folder = std::shared_ptr<Fd>; // an open one
    struct Place { // By its name in an open folder, so nobody can put a link in the way.
        Folder folder;
        QByteArray name, path;
        Place in(const Folder &f, const QByteArray &n) const { return {f, n, path + '/' + n}; }
    };
    struct Amount { std::atomic<qint64> items = 0, bytes = 0, room = 0; }; // room: what it takes on the drive, without holes
    struct Drive { Folder folder; bool careful; };
    struct Original { Place place; struct stat stat; };

    static int look(const Place &p, struct stat &s);
    static Folder enter(const Place &p);
    static int list(const Folder &folder, QList<QByteArray> &names);
    Place find(const QByteArray &path);

    void count(const Place &p, Amount &amount);
    void explore(const Place &from, const Place &to);
    void checkSpace();
    bool go(); // false when it is cancelled. Waits while it is paused.
    Answer ask(int error, const Place &from, const Place &to);

    // fresh: the folder is a new one, so nothing can be in the way. top: one of the tasks, not something in it.
    bool handle(const Place &from, const Place &to, bool fresh, bool top = false); // whether nothing was left out
    int attempt(const Place &from, Place to, bool fresh, bool top);
    int transfer(const Place &from, const Place &to, const struct stat &s, bool replace, bool fresh);
    int copyFolder(const Place &from, const Place &to, const struct stat &s, bool exists, bool fresh);
    int copyFile(const Place &from, const Place &to, const struct stat &s, bool replace);
    int copyData(int in, int out, const Place &to, const struct stat &s);
    int copyLink(const Place &from, const Place &to, const struct stat &s, bool replace);
    int remove(const Place &p, const struct stat &s);

    int written(const Place &to, qint64 bytes);
    int sync();
    void leave(const Place &p, const struct stat &s);
    void release();

    const Kind m_kind;
    const QList<Task> m_tasks;
    QList<Task> m_made;
    QList<Conflict> m_found;
    QHash<QByteArray, Conflict::Choice> m_choices; // by the path of the file that is there
    QHash<QByteArray, Folder> m_folders;           // of the tasks

    QList<Original> m_originals;  // Their copies have arrived.
    QHash<quint64, Drive> m_drives; // that something was written to since they last confirmed it
    QHash<quint64, bool> m_careful; // by drive
    qint64 m_unwritten = 0, m_portion = 16 << 20;
    mode_t m_mask;
    bool m_far = false;     // Its place cannot simply be changed, although the drive is the same.
    bool m_forGood = false; // in spite of the bin
    bool m_all = true;      // no original had to stay

    Amount m_ahead, m_done;
    std::atomic<bool> m_counting = true, m_cancelled = false, m_paused = false;
    mutable std::mutex m_lock; // for the name, and for waking up
    std::condition_variable m_wake;
    QByteArray m_name;
};

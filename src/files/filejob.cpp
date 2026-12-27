// SPDX-License-Identifier: GPL-2.0-or-later
#include "filejob.h"
#include "common/fileops.h"

#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QSet>
#include <QStorageInfo>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/xattr.h>
#include <unistd.h>

struct FileJob::Fd {
    int n;
    explicit Fd(int fd) : n(fd) {}
    ~Fd() { shut(); }
    int shut() { const int fd = std::exchange(n, -1); return fd >= 0 && close(fd) ? errno : 0; }
    Q_DISABLE_COPY(Fd)
};

static bool isSame(const struct stat &a, const struct stat &b) { return a.st_dev == b.st_dev && a.st_ino == b.st_ino; }
static bool isFolder(const struct stat &s) { return S_ISDIR(s.st_mode); }
static qint64 sizeOf(const struct stat &s) { return S_ISREG(s.st_mode) ? s.st_size : 0; }
static qint64 freeOn(const struct statfs &drive) { return qint64(drive.f_bavail) * (drive.f_frsize ? drive.f_frsize : drive.f_bsize); }
static QByteArray hiddenName() { return ".labw10-" + QByteArray::number(QRandomGenerator::global()->generate64(), 36); }

QList<FileJob::Task> FileJob::into(const QByteArray &folder, const QList<QByteArray> &files, Kind kind)
{
    QList<Task> tasks;
    QSet<QByteArray> taken;
    struct stat there, here, s;
    const bool known = !stat(folder.constData(), &there);
    const QByteArray start = folder.endsWith('/') ? folder : folder + '/';
    for (const QByteArray &file : files) {
        const QByteArray name = file.mid(file.lastIndexOf('/') + 1);
        QByteArray to = start + name;
        if (known && !stat(file.left(qMax(qsizetype(1), file.lastIndexOf('/'))).constData(), &here) && isSame(here, there)) {
            if (kind == Move) // It is there already.
                continue;
            const bool isDir = !lstat(file.constData(), &s) && isFolder(s);
            const QByteArray copy = FileOps::extended(name, QStringLiteral(" - Copy"), isDir);
            for (int n = 1; n == 1 || taken.contains(to) || !lstat(to.constData(), &s); ++n)
                to = start + FileOps::numbered(copy, n, isDir);
            taken << to;
        }
        tasks << Task{file, to};
    }
    return tasks;
}

FileJob::FileJob(Kind kind, const QList<Task> &tasks) : m_kind(kind), m_tasks(tasks), m_mask(umask(077)) { umask(m_mask); }
FileJob::~FileJob() = default;

// --- looking -------------------------------------------------------------------------------------

int FileJob::look(const Place &p, struct stat &s) { return !p.folder ? EBADF : fstatat(p.folder->n, p.name.constData(), &s, AT_SYMLINK_NOFOLLOW) ? errno : 0; }

FileJob::Folder FileJob::enter(const Place &p)
{
    errno = EBADF;
    const int fd = p.folder ? openat(p.folder->n, p.name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
    return fd < 0 ? nullptr : std::make_shared<Fd>(fd);
}

// All names at once, because the folder changes while things leave it
int FileJob::list(const Folder &folder, QList<QByteArray> &names)
{
    const int fd = openat(folder->n, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = fd < 0 ? nullptr : fdopendir(fd);
    if (!d) {
        const int error = errno;
        if (fd >= 0)
            close(fd);
        return error;
    }
    errno = 0;
    while (const dirent *e = readdir(d)) {
        if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, ".."))
            names << QByteArray(e->d_name);
        errno = 0;
    }
    const int error = errno;
    closedir(d);
    std::sort(names.begin(), names.end());
    return error;
}

FileJob::Place FileJob::find(const QByteArray &path)
{
    const qsizetype end = path.lastIndexOf('/');
    Folder &folder = m_folders[path.left(qMax(qsizetype(1), end))]; // often the same for all tasks
    if (!folder && !path.isEmpty())
        if (const int fd = open(path.left(qMax(qsizetype(1), end)).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC); fd >= 0)
            folder = std::make_shared<Fd>(fd);
    return {folder, path.mid(end + 1), path};
}

void FileJob::count(const Place &p, Amount &amount)
{
    struct stat s;
    if (m_cancelled || look(p, s))
        return;
    ++amount.items;
    amount.bytes += sizeOf(s);
    amount.room += qMin(sizeOf(s), qint64(s.st_blocks) * 512);
    if (!isFolder(s))
        return;
    QList<QByteArray> names;
    const Folder in = enter(p);
    if (in)
        list(in, names);
    for (const QByteArray &n : std::as_const(names))
        count(p.in(in, n), amount);
}

// How much there is to do, and which files are there already
void FileJob::explore(const Place &from, const Place &to)
{
    struct stat s, t, folder;
    if (m_cancelled || look(from, s)) // The error comes when it is its turn.
        return;
    const bool there = (m_kind == Copy || m_kind == Move) && !look(to, t);
    if (there && isFolder(s) && isFolder(t)) { // They will be joined.
        ++m_ahead.items;
        QList<QByteArray> names;
        const Folder in = enter(from), out = enter(to);
        if (in)
            list(in, names);
        for (const QByteArray &n : std::as_const(names))
            explore(from.in(in, n), to.in(out, n));
        return;
    }
    if (there && !isFolder(s) && !isFolder(t) && !isSame(s, t))
        m_found << Conflict{from.path, to.path, s, t};
    if (m_kind == Bin || (m_kind == Move && to.folder && !fstat(to.folder->n, &folder) && folder.st_dev == s.st_dev))
        ++m_ahead.items; // Only its place changes, however much is in it.
    else
        count(from, m_ahead);
}

void FileJob::checkSpace()
{
    struct statfs a, b;
    while (go() && (m_kind == Copy || m_kind == Move) && !m_tasks.isEmpty()) {
        const Place from = find(m_tasks.first().from), to = find(m_tasks.first().to);
        if (!from.folder || !to.folder || fstatfs(from.folder->n, &a) || fstatfs(to.folder->n, &b))
            return;
        if (a.f_type == b.f_type && (a.f_type == 0x9123683e || a.f_type == 0x58465342 || quint32(a.f_type) == 0xca451a4e)) // Btrfs, XFS and bcachefs can share the place.
            return;
        const qint64 missing = m_ahead.room - freeOn(b);
        if (missing <= 0 || !b.f_blocks)
            return;
        Trouble t{ENOSPC, from.path, to.path, {}, missing};
        look(from, t.stat);
        const Answer answer = trouble ? trouble(t) : Cancel;
        if (answer == Leave) // Perhaps some of it fits.
            return;
        if (answer != Again)
            cancel();
    }
}

// --- the way through the files -------------------------------------------------------------------

bool FileJob::run()
{
    if (rlimit l; !getrlimit(RLIMIT_NOFILE, &l) && l.rlim_cur < 65536) { // Folders stay open until everything in them is done.
        l.rlim_cur = qMin(l.rlim_max, rlim_t(65536));
        setrlimit(RLIMIT_NOFILE, &l);
    }
    for (const Task &t : m_tasks)
        explore(find(t.from), find(t.to));
    m_counting = false;
    if (!m_cancelled && !m_found.isEmpty()) {
        if (!conflicts || !conflicts(m_found))
            cancel();
        for (const Conflict &c : std::as_const(m_found))
            m_choices.insert(c.to, c.choice);
        m_found.clear();
    }
    checkSpace();
    bool all = true;
    for (const Task &t : m_tasks) {
        if (!go())
            break;
        m_far = false;
        all = handle(find(t.from), find(t.to), false, true) && all;
    }
    release();
    return all && m_all && !m_cancelled;
}

bool FileJob::go()
{
    if (m_paused) {
        std::unique_lock l(m_lock);
        m_wake.wait(l, [this] { return !m_paused || m_cancelled; });
    }
    return !m_cancelled;
}

void FileJob::cancel()
{
    std::lock_guard l(m_lock);
    m_cancelled = true;
    m_wake.notify_all();
}

void FileJob::pause(bool on)
{
    std::lock_guard l(m_lock);
    m_paused = on;
    m_wake.notify_all();
}

FileJob::State FileJob::state() const
{
    std::lock_guard l(m_lock);
    const qint64 items = m_ahead.items, bytes = m_ahead.bytes;
    return {qMin(m_done.items.load(), items), items, qMin(m_done.bytes.load(), bytes), bytes, m_counting, m_name};
}

FileJob::Answer FileJob::ask(int error, const Place &from, const Place &to)
{
    if (m_cancelled)
        return Cancel;
    Trouble t{error, from.path, to.path, {}, 0};
    look(from, t.stat);
    if (struct statfs drive; (error == ENOSPC || error == EDQUOT) && to.folder && !fstatfs(to.folder->n, &drive))
        t.missing = qMax(qint64(1), m_ahead.bytes - m_done.bytes - freeOn(drive));
    return trouble ? trouble(t) : Cancel;
}

bool FileJob::handle(const Place &from, const Place &to, bool fresh, bool top)
{
    for (int taken = 0; go();) {
        {
            std::lock_guard l(m_lock);
            m_name = from.name;
        }
        const qint64 items = m_done.items, bytes = m_done.bytes;
        const int error = attempt(from, to, fresh, top);
        if (!error || error == Partly || m_cancelled)
            return !error;
        m_done.items = items;
        m_done.bytes = bytes;
        if ((error == EEXIST || error == EAGAIN) && ++taken < 100) // Somebody was faster, so look at it again.
            continue;
        Answer answer = ask(error, from, to);
        if (answer == ForGood && m_forGood)
            answer = Leave;
        switch (answer) {
        case Again:
            break;
        case ForGood: {
            m_forGood = true;
            const bool all = handle(from, to, fresh, top);
            m_forGood = false;
            return all;
        }
        case Leave:
            count(from, m_done);
            return false;
        case Cancel:
            cancel();
        }
    }
    return false;
}

// Whether a folder lies in the other one, or is the same
static bool isWithin(int folder, const struct stat &other)
{
    struct stat s, last{};
    int at = openat(folder, ".", O_PATH | O_DIRECTORY | O_CLOEXEC);
    bool found = false;
    while (at >= 0 && !fstat(at, &s) && !isSame(s, last) && !(found = isSame(s, other))) { // Above the topmost folder is the same one again.
        last = s;
        const int above = openat(at, "..", O_PATH | O_DIRECTORY | O_CLOEXEC);
        close(at);
        at = above;
    }
    if (at >= 0)
        close(at);
    return found;
}

int FileJob::attempt(const Place &from, Place to, bool fresh, bool top)
{
    struct stat s, t, a, b;
    if (const int error = look(from, s))
        return error;
    if (m_kind == Delete || m_forGood)
        return remove(from, s);
    if (m_kind == Bin) {
        const FileOps::Made made = FileOps::toBin(from.path);
        if (!made.error) {
            m_made << Task{from.path, made.name};
            ++m_done.items;
        }
        return made.error;
    }
    if (!to.folder)
        return ENOENT;
    if (top && isFolder(s) && isWithin(to.folder->n, s))
        return IntoItself;
    const int error = look(to, t);
    if (error)
        return error == ENOENT ? transfer(from, to, s, false, fresh) : error;
    if (isSame(s, t)) {
        const bool here = !fstat(from.folder->n, &a) && !fstat(to.folder->n, &b) && isSame(a, b) && !QString::fromUtf8(from.name).compare(QString::fromUtf8(to.name), Qt::CaseInsensitive); // Some drives do not tell capital letters apart.
        if (isFolder(s) || s.st_nlink == 1 || here)
            return SamePlace;
        if (m_kind == Move && unlinkat(from.folder->n, from.name.constData(), 0)) // Two names of one file. One of them is enough.
            return errno;
        ++m_done.items;
        m_done.bytes += sizeOf(s);
        return 0;
    }
    if (isFolder(t))
        return isFolder(s) ? copyFolder(from, to, s, true, fresh) : FolderThere;
    if (isFolder(s))
        return FileThere;
    if (!m_choices.contains(to.path)) { // It has come just now.
        QList<Conflict> one{{from.path, to.path, s, t}};
        if (!conflicts || !conflicts(one)) {
            cancel();
            return Partly;
        }
        m_choices.insert(to.path, one.first().choice);
    }
    switch (m_choices.value(to.path)) {
    case Conflict::Skip:
        count(from, m_done);
        return Partly;
    case Conflict::Replace:
        return transfer(from, to, s, true, fresh);
    case Conflict::Both:
        break;
    }
    const QByteArray name = to.name, folder = to.path.left(to.path.lastIndexOf('/') + 1);
    for (int n = 2; !look(to, t); ++n)
        to.name = FileOps::numbered(name, n, false);
    to.path = folder + to.name;
    return transfer(from, to, s, false, fresh);
}

int FileJob::transfer(const Place &from, const Place &to, const struct stat &s, bool replace, bool fresh)
{
    const auto arrived = [&] {
        if (!fresh)
            m_made << Task{from.path, to.path};
        ++m_done.items;
    };
    if (m_kind == Move) {
        struct stat there;
        if (!m_far && !fstat(to.folder->n, &there) && there.st_dev == s.st_dev) {
            const int error = !replace ? FileOps::move(from.folder->n, from.name, to.folder->n, to.name) : renameat(from.folder->n, from.name.constData(), to.folder->n, to.name.constData()) ? errno : 0;
            if (!error)
                arrived();
            if (error != EXDEV)
                return error;
            m_far = true;
            --m_ahead.items;
            count(from, m_ahead);
        }
        if (faccessat(from.folder->n, ".", W_OK | X_OK, AT_EACCESS)) // The original could not be deleted afterwards.
            return errno;
    }
    if (isFolder(s))
        return copyFolder(from, to, s, false, fresh);
    int error = S_ISREG(s.st_mode) ? copyFile(from, to, s, replace) : S_ISLNK(s.st_mode) ? copyLink(from, to, s, replace) : WrongKind;
    if (error || (error = written(to, 0)))
        return error;
    arrived();
    if (m_kind == Move)
        leave(from, s);
    return 0;
}

// --- copying -------------------------------------------------------------------------------------

// Gives a copy what else belongs to the original. Not every drive knows all of it, so errors do not matter.
static void dress(int from, int to, const struct stat &s, mode_t mode)
{
    if (struct stat now; !fstat(to, &now))
        fchmod(to, mode | (now.st_mode & S_ISGID)); // It passes on the group of its folder.
    if (flistxattr(from, nullptr, 0) > 0) {
        QByteArray names(XATTR_LIST_MAX, 0);
        names.truncate(qMax(ssize_t(0), flistxattr(from, names.data(), names.size())));
        for (const QByteArray &name : names.split('\0')) {
            if (!name.startsWith("user."))
                continue;
            QByteArray value(XATTR_SIZE_MAX, Qt::Uninitialized);
            if (const ssize_t n = fgetxattr(from, name.constData(), value.data(), value.size()); n >= 0)
                fsetxattr(to, name.constData(), value.constData(), n, 0);
        }
    }
    const timespec times[] = {s.st_atim, s.st_mtim};
    futimens(to, times);
}

int FileJob::copyFolder(const Place &from, const Place &to, const struct stat &s, bool exists, bool fresh)
{
    const Folder in = enter(from);
    if (!in)
        return errno;
    QList<QByteArray> names;
    if (const int error = list(in, names))
        return error;
    if (m_kind == Move && !names.isEmpty() && faccessat(in->n, ".", W_OK | X_OK, AT_EACCESS))
        return errno;
    if (!exists && mkdirat(to.folder->n, to.name.constData(), 0700))
        return errno;
    const Folder out = enter(to);
    if (!out) {
        const int error = errno;
        if (!exists)
            unlinkat(to.folder->n, to.name.constData(), AT_REMOVEDIR);
        return error;
    }
    if (!exists && !fresh)
        m_made << Task{from.path, to.path};
    bool all = true;
    for (const QByteArray &n : std::as_const(names)) {
        if (m_cancelled)
            break;
        all = handle(from.in(in, n), to.in(out, n), fresh || !exists) && all;
    }
    if (!exists)
        dress(in->n, out->n, s, m_kind == Move ? s.st_mode & 0777 : (s.st_mode & 0777 & ~m_mask) | 0700);
    ++m_done.items;
    if (!all || m_cancelled)
        return Partly;
    if (m_kind == Move)
        leave(from, s);
    return 0;
}

int FileJob::copyFile(const Place &from, const Place &to, const struct stat &s, bool replace)
{
    Fd in(openat(from.folder->n, from.name.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat now;
    if (in.n < 0 || fstat(in.n, &now))
        return errno;
    if (!isSame(s, now)) // Somebody has just put another one there.
        return EAGAIN;
    struct statfs drive;
    if (now.st_size > 0xffffffff && !fstatfs(to.folder->n, &drive) && drive.f_type == 0x4d44) // more than FAT can take
        return EFBIG;
    const bool disc = !fstatfs(in.n, &drive) && drive.f_flags & ST_RDONLY; // Files on a CD are write-protected, but their copies should not be.

    // The new file has no name yet, so nothing is left of it if the computer stops. Some drives want one, which is hidden then.
    Fd out(openat(to.folder->n, ".", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600));
    QByteArray hidden;
    while (out.n < 0) {
        hidden = hiddenName();
        out.n = openat(to.folder->n, hidden.constData(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (out.n < 0 && errno != EEXIST)
            return errno;
    }
    const qint64 before = m_done.bytes;
    int error = copyData(in.n, out.n, to, now);
    if (!error) {
        dress(in.n, out.n, now, m_kind == Move ? now.st_mode & 0777 : (now.st_mode & 0777 & ~m_mask) | (disc ? 0200 : 0));
        error = replace && fdatasync(out.n) ? errno : 0;
    }

    // Now it is complete and gets its name.
    if (!error && hidden.isEmpty()) {
        const QByteArray file = "/proc/self/fd/" + QByteArray::number(out.n);
        do {
            const QByteArray name = replace ? hiddenName() : to.name;
            error = linkat(AT_FDCWD, file.constData(), to.folder->n, name.constData(), AT_SYMLINK_FOLLOW) ? errno : 0;
            if (!error && replace)
                hidden = name;
        } while (replace && error == EEXIST);
    }
    if (!hidden.isEmpty()) {
        if (const int late = out.shut(); !error) // Drives in the network may only tell it now.
            error = late;
        if (!error)
            error = !replace ? FileOps::move(to.folder->n, hidden, to.folder->n, to.name) : renameat(to.folder->n, hidden.constData(), to.folder->n, to.name.constData()) ? errno : 0;
        if (error)
            unlinkat(to.folder->n, hidden.constData(), 0);
    }
    if (!error)
        m_done.bytes = before + s.st_size;
    return error;
}

int FileJob::copyData(int in, int out, const Place &to, const struct stat &s)
{
    if (!ioctl(out, FICLONE, in)) // Both share the same place on the drive until one of them changes.
        return 0;
    std::unique_ptr<char[]> buffer;
    bool direct = s.st_size > 0; // The files in /proc say that they are empty.
    for (off_t at = 0;;) {
        off_t end = LLONG_MAX;
        if (s.st_size > 0) { // Holes stay holes. The drives of virtual machines have large ones.
            const off_t data = lseek(in, at, SEEK_DATA);
            if (data < 0 && errno == ENXIO) {
                const off_t size = lseek(in, 0, SEEK_END);
                return ftruncate(out, qMax(at, size)) ? errno : 0;
            }
            if (data >= 0) {
                m_done.bytes += data - at;
                at = data;
                const off_t hole = lseek(in, at, SEEK_HOLE);
                end = hole > at ? hole : LLONG_MAX;
            }
        }
        while (at < end) {
            if (!go())
                return ECANCELED;
            const size_t most = qMin(end - at, off_t(direct ? 8 << 20 : 1 << 20));
            ssize_t n = 0;
            if (direct) {
                off_t a = at, b = at;
                n = copy_file_range(in, &a, out, &b, most, 0);
                if (n <= 0) { // Not every drive can do that, so the rest goes the usual way.
                    direct = false;
                    continue;
                }
            } else {
                if (!buffer)
                    buffer.reset(new char[1 << 20]);
                n = pread(in, buffer.get(), most, at);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n < 0)
                    return errno;
                if (n == 0)
                    return ftruncate(out, at) ? errno : 0;
                for (ssize_t done = 0; done < n;) {
                    const ssize_t w = pwrite(out, buffer.get() + done, n - done, at + done);
                    if (w < 0 && errno != EINTR)
                        return errno;
                    done += qMax(ssize_t(0), w);
                }
            }
            at += n;
            m_done.bytes += n;
            if (const int error = written(to, n))
                return error;
        }
    }
}

int FileJob::copyLink(const Place &from, const Place &to, const struct stat &s, bool replace)
{
    QByteArray target(PATH_MAX, 0);
    const ssize_t n = readlinkat(from.folder->n, from.name.constData(), target.data(), target.size() - 1);
    if (n < 0)
        return errno;
    target.truncate(n);
    QByteArray name = to.name;
    do {
        if (replace)
            name = hiddenName();
        if (!symlinkat(target.constData(), to.folder->n, name.constData()))
            break;
        if (!replace || errno != EEXIST)
            return errno;
    } while (true);
    const timespec times[] = {s.st_atim, s.st_mtim};
    utimensat(to.folder->n, name.constData(), times, AT_SYMLINK_NOFOLLOW);
    if (!replace || !renameat(to.folder->n, name.constData(), to.folder->n, to.name.constData()))
        return 0;
    const int error = errno;
    unlinkat(to.folder->n, name.constData(), 0);
    return error;
}

// --- deleting ------------------------------------------------------------------------------------

int FileJob::remove(const Place &p, const struct stat &s)
{
    if (!isFolder(s)) {
        if (unlinkat(p.folder->n, p.name.constData(), 0))
            return errno;
        ++m_done.items;
        m_done.bytes += sizeOf(s);
        return 0;
    }
    struct statx x;
    if (!statx(p.folder->n, p.name.constData(), AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT, STATX_TYPE, &x) && x.stx_attributes & STATX_ATTR_MOUNT_ROOT)
        return EBUSY; // Here begins another drive.
    if (s.st_uid == geteuid() && (s.st_mode & 0700) != 0700) // One's own folder may be write-protected.
        if (const Fd f(openat(p.folder->n, p.name.constData(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)); f.n >= 0)
            chmod(("/proc/self/fd/" + QByteArray::number(f.n)).constData(), (s.st_mode & 07777) | 0700);
    const Folder in = enter(p);
    if (!in)
        return errno;
    QList<QByteArray> names;
    if (const int error = list(in, names))
        return error;
    bool all = true;
    for (const QByteArray &n : std::as_const(names)) {
        if (m_cancelled)
            break;
        all = handle(p.in(in, n), {}, false) && all;
    }
    if (!all || m_cancelled)
        return Partly;
    if (unlinkat(p.folder->n, p.name.constData(), AT_REMOVEDIR))
        return errno;
    ++m_done.items;
    return 0;
}

// --- until it is really on the drive -------------------------------------------------------------

// Drives that somebody can pull out, and those in the network
static bool isOutside(const QByteArray &path)
{
    const QStorageInfo drive(QFile::decodeName(path));
    static const QByteArrayList inside{"tmpfs", "ramfs", "overlay", "zfs", "bcachefs"};
    struct stat s;
    if (inside.contains(drive.fileSystemType()))
        return false;
    if (stat(drive.device().constData(), &s) || !S_ISBLK(s.st_mode))
        return true;
    char real[PATH_MAX];
    if (!realpath(("/sys/dev/block/" + QByteArray::number(major(s.st_rdev)) + ':' + QByteArray::number(minor(s.st_rdev))).constData(), real))
        return false;
    const QByteArray device(real), disk = QFile::exists(QFile::decodeName(device + "/partition")) ? device.left(device.lastIndexOf('/')) : device;
    QFile removable(QFile::decodeName(disk + "/removable")), type(QFile::decodeName(disk + "/device/type"));
    return device.contains("/usb") || (removable.open(QIODevice::ReadOnly) && removable.read(1) == "1") || (type.open(QIODevice::ReadOnly) && type.read(2) == "SD");
}

// An open folder on this drive, which can be asked whether everything is written. The nearest one that may be read.
static int folderOn(dev_t drive, QByteArray path)
{
    do {
        path.truncate(qMax(qsizetype(1), path.lastIndexOf('/')));
        struct stat s;
        const int fd = open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd >= 0 && !fstat(fd, &s) && s.st_dev == drive)
            return fd;
        if (fd >= 0)
            close(fd);
    } while (path.size() > 1);
    return -1;
}

// Such a drive has to confirm small portions. Otherwise the memory takes everything at once, and the progress says nothing.
int FileJob::written(const Place &to, qint64 bytes)
{
    struct stat s;
    if (fstat(to.folder->n, &s))
        return errno;
    m_unwritten += bytes;
    Drive &d = m_drives[s.st_dev];
    if (!d.folder) {
        if (!m_careful.contains(s.st_dev))
            m_careful.insert(s.st_dev, isOutside(to.path.left(qMax(qsizetype(1), to.path.lastIndexOf('/')))));
        d = {std::make_shared<Fd>(folderOn(s.st_dev, to.path)), m_careful.value(s.st_dev)};
    }
    if (!d.careful || m_unwritten < m_portion)
        return 0;
    QElapsedTimer t;
    t.start();
    m_unwritten = 0;
    const int error = syncfs(d.folder->n) ? errno : 0;
    m_portion = t.elapsed() < 500 ? qMin(m_portion * 2, qint64(256) << 20) : t.elapsed() > 2000 ? qMax(m_portion / 2, qint64(4) << 20) : m_portion;
    return error;
}

int FileJob::sync()
{
    int error = 0;
    for (const Drive &d : std::exchange(m_drives, {}))
        if ((d.careful || m_kind == Move) && syncfs(d.folder->n))
            error = errno;
    m_unwritten = 0;
    return error;
}

void FileJob::leave(const Place &p, const struct stat &s)
{
    m_originals << Original{p, s};
    if (m_originals.size() >= 1000 || m_unwritten > 1 << 30)
        release();
}

// Deletes the originals of everything that has arrived.
void FileJob::release()
{
    const Place last = m_tasks.isEmpty() ? Place() : find(m_tasks.first().to);
    if (sync()) {
        m_all = false;
        m_originals.clear();
        if (ask(Unwritten, last, last) == Cancel)
            cancel();
    }
    for (const Original &o : std::exchange(m_originals, {}))
        for (;;) {
            struct stat s;
            if (const int error = look(o.place, s)) {
                m_all = m_all && error == ENOENT;
                break;
            }
            // If it has changed in the meantime, it is not the same as the copy, so it stays.
            if (!isFolder(s) && (!isSame(s, o.stat) || s.st_size != o.stat.st_size || s.st_mtim.tv_sec != o.stat.st_mtim.tv_sec || s.st_mtim.tv_nsec != o.stat.st_mtim.tv_nsec)) {
                m_all = false;
                break;
            }
            if (!unlinkat(o.place.folder->n, o.place.name.constData(), isFolder(s) ? AT_REMOVEDIR : 0))
                break;
            if (isFolder(s) && (errno == ENOTEMPTY || errno == EEXIST)) { // Something is in there again.
                m_all = false;
                break;
            }
            const Answer answer = ask(errno, o.place, {});
            if (answer == Again)
                continue;
            m_all = false;
            if (answer == Cancel)
                cancel();
            break;
        }
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "scanner.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static ssize_t readAt(int dir, const char *name, char *to, size_t room)
{
    const int f = openat(dir, name, O_RDONLY | O_CLOEXEC);
    if (f < 0)
        return -1;
    size_t n = 0;
    for (ssize_t r; n < room - 1 && (r = read(f, to + n, room - 1 - n)) > 0;)
        n += size_t(r);
    close(f);
    to[n] = 0;
    return ssize_t(n);
}

// The number behind a word at the beginning of a line
static uint64_t valueOf(const char *text, const char *name)
{
    const char *at = strstr(text, name);
    return at ? strtoull(at + strlen(name), nullptr, 10) : 0;
}

int Scanner::ownerOf(uint64_t inode) const
{
    const auto it = m_owners.find(inode);
    return it == m_owners.end() ? 0 : it->second;
}

// Anybody can open any number of files, so there are limits for one process and for one round.
static constexpr int mostFiles = 65536, mostFilesInRound = 200000;
static constexpr size_t mostSockets = 16384, mostCards = 64;

// Goes through the open files of a process.
void Scanner::look(int dir, Known &k)
{
    k.sockets.clear();
    k.cards.clear();
    const int fd = openat(dir, "fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *files = fd < 0 ? nullptr : fdopendir(fd);
    if (!files)
        return;
    char target[64];
    int left = std::min(mostFiles, m_left);
    const dirent *e;
    while (left > 0 && (e = readdir(files))) {
        if (e->d_name[0] == '.')
            continue;
        --left;
        --m_left;
        const ssize_t n = readlinkat(dirfd(files), e->d_name, target, sizeof target - 1);
        if (n <= 0)
            continue;
        target[n] = 0;
        if (!strncmp(target, "socket:[", 8))
            k.sockets.push_back(strtoull(target + 8, nullptr, 10));
        else if (!strncmp(target, "/dev/dri/", 9) && k.cards.size() < mostCards)
            k.cards.push_back(atoi(e->d_name));
    }
    closedir(files);
    // The same one can be open many times.
    std::sort(k.sockets.begin(), k.sockets.end());
    k.sockets.erase(std::unique(k.sockets.begin(), k.sockets.end()), k.sockets.end());
    k.sockets.resize(std::min(k.sockets.size(), mostSockets));
    k.sockets.shrink_to_fit();
}

void Scanner::readGraphics(int pid, int dir, const Known &k)
{
    std::map<std::pair<std::string, std::string>, uint64_t> sums;
    char name[32], text[4096];
    for (int file : k.cards) {
        snprintf(name, sizeof name, "fdinfo/%d", file);
        if (readAt(dir, name, text, sizeof text) <= 0)
            continue;
        std::string device, client;
        std::vector<std::pair<std::string, uint64_t>> found;
        for (char *save, *line = strtok_r(text, "\n", &save); line; line = strtok_r(nullptr, "\n", &save)) {
            char *value = strchr(line, ':');
            if (strncmp(line, "drm-", 4) || !value)
                continue;
            *value++ = 0;
            while (*value == ' ' || *value == '\t')
                ++value;
            const char *key = line + 4;
            char *unit;
            uint64_t v = strtoull(value, &unit, 10);
            if (!strcmp(key, "pdev"))
                device = value;
            else if (!strcmp(key, "client-id"))
                client = value;
            else if ((!strncmp(key, "engine-", 7) && strncmp(key, "engine-capacity-", 16)) || !strncmp(key, "cycles-", 7) || !strncmp(key, "total-cycles-", 13))
                found.emplace_back(key, v);
            else if (!strncmp(key, "resident-", 9) || !strncmp(key, "memory-", 7)) {
                v *= strstr(unit, "KiB") ? 1024 : strstr(unit, "MiB") ? 1048576 : 1;
                const std::string what = std::string("memory-") + (strchr(key, '-') + 1);
                bool there = false; // some drivers give both, with the same meaning
                for (const auto &f : found)
                    there |= f.first == what;
                if (!there)
                    found.emplace_back(what, v);
            }
        }
        // A program can have the same connection open several times, and hand it to another program.
        if (client.empty() || !m_clients.emplace(std::pair(device, client), pid).second)
            continue;
        for (const auto &[what, v] : found) {
            uint64_t &s = sums[{device, what}];
            s = what.compare(0, 13, "total-cycles-") ? s + v : std::max(s, v);
        }
    }
    for (const auto &[key, v] : sums)
        m_graphics.push_back({pid, key.first, key.second, v});
}

void Scanner::scan()
{
    m_usage.clear();
    m_graphics.clear();
    m_owners.clear();
    m_clients.clear();
    m_left = mostFilesInRound;
    for (auto &k : m_known)
        k.second.seen = false;

    DIR *proc = opendir("/proc");
    char text[1024];
    while (const dirent *e = proc ? readdir(proc) : nullptr) {
        const int pid = atoi(e->d_name);
        if (pid <= 0)
            continue;
        const int dir = openat(dirfd(proc), e->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dir < 0)
            continue;
        const char *end = readAt(dir, "stat", text, sizeof text) > 0 ? strrchr(text, ')') : nullptr;
        uint64_t field[23] = {};
        if (end) {
            char *at = const_cast<char *>(end) + 3;
            for (int i = 4; i <= 22; ++i)
                field[i] = strtoull(at, &at, 10);
        }
        constexpr uint64_t kernelThread = 0x00200000;
        if (!end || field[9] & kernelThread) {
            close(dir);
            continue;
        }
        Known &k = m_known[pid];
        if (k.start != field[22]) {
            k = {};
            k.start = field[22];
            // It opens the graphics card for the desktop and keeps a copy of the connection.
            const char *open = strchr(text, '(');
            struct stat s;
            k.isLogin = open && !fstat(dir, &s) && s.st_uid == 0 && (!strncmp(open, "(systemd-logind)", 16) || !strncmp(open, "(seatd)", 7));
        }
        k.seen = true;

        Usage u{pid, k.start, 0, 0, 0, 0};
        if (readAt(dir, "io", text, sizeof text) > 0) {
            u.read = valueOf(text, "\nread_bytes: ");
            const uint64_t written = valueOf(text, "\nwrite_bytes: "), cancelled = valueOf(text, "cancelled_write_bytes: ");
            u.written = written > cancelled ? written - cancelled : 0;
        }
        m_usage.push_back(u);

        // Going through all open files takes the most time, so it is done only when their number has changed, and now and then.
        struct stat s;
        const long files = fstatat(dir, "fd", &s, 0) ? -1 : long(s.st_size);
        if (m_left > 0 && (files != k.files || ++k.age > 5 + pid % 5)) {
            look(dir, k);
            k.files = files;
            k.age = 0;
        }
        for (uint64_t inode : k.sockets)
            m_owners.emplace(inode, pid);
        if (!k.cards.empty() && !k.isLogin)
            readGraphics(pid, dir, k);
        close(dir);
    }
    if (proc)
        closedir(proc);
    std::erase_if(m_known, [](const auto &k) { return !k.second.seen; });
}

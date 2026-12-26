// SPDX-License-Identifier: GPL-2.0-or-later
// Reads what programs do with disks and graphics cards, and which sockets they have. A normal user gets this only for programs
// of his own, root gets it for all. Used by the helper, and by Task Manager itself if there is no helper. No Qt in here, because
// the helper runs as root and should stay small.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

struct Usage {
    int pid;
    uint64_t start;          // names the process together with the pid
    uint64_t read, written;  // bytes from and to disks, since the program started
    uint64_t received, sent; // bytes over the network, since the helper started
};

struct GraphicsUse {
    int pid;
    std::string device; // such as 0000:04:00.0
    std::string what;   // "engine-gfx" in ns, "cycles-rcs" and "total-cycles-rcs", "memory-vram" in bytes
    uint64_t value;
};

class Scanner
{
public:
    void scan();
    const std::vector<Usage> &usage() const { return m_usage; }
    const std::vector<GraphicsUse> &graphics() const { return m_graphics; }
    // The process that has a socket, by the number of its file, or 0
    int ownerOf(uint64_t inode) const;

private:
    struct Known {
        uint64_t start = 0;
        long files = -1;  // how many were open at the last look
        int age = 0;      // rounds since then
        bool seen = false, isLogin = false;
        std::vector<uint64_t> sockets;
        std::vector<int> cards; // open files that belong to graphics cards
    };
    void look(int dir, Known &k);
    void readGraphics(int pid, int dir, const Known &k);

    std::unordered_map<int, Known> m_known;
    int m_left = 0; // open files that may still be looked at in this round
    std::unordered_map<uint64_t, int> m_owners;
    std::map<std::pair<std::string, std::string>, int> m_clients; // connections to cards that were counted in this round
    std::vector<Usage> m_usage;
    std::vector<GraphicsUse> m_graphics;
};

// SPDX-License-Identifier: GPL-2.0-or-later
// Counts the bytes that go over the network, for every socket. Linux does not keep this per program, so a tiny program in the
// kernel adds up the length of every packet. It sees nothing of their contents, and it is gone when this process ends.
#pragma once
#include <cstdint>
#include <unordered_map>
#include <vector>

class NetCount
{
public:
    NetCount();
    ~NetCount();
    bool works() const { return m_works; }

    struct Socket {
        uint64_t cookie;         // the kernel's number for it, never used twice
        uint64_t inode;          // the number of its file, 0 if it is closed. Then this is the last time that it is reported.
        uint64_t received, sent; // bytes so far
    };
    std::vector<Socket> read();

private:
    void findSockets(int family, int protocol);
    int m_map = -1, m_links[2] = {-1, -1};
    bool m_works = false;
    std::unordered_map<uint64_t, uint64_t> m_inodes; // of open sockets, by cookie
};

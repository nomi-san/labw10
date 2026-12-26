// SPDX-License-Identifier: GPL-2.0-or-later
#include "netcount.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/bpf.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/sock_diag.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

static long bpf(bpf_cmd cmd, bpf_attr &a) { return syscall(__NR_bpf, cmd, &a, sizeof a); }

// The program for the kernel, written out by hand, so that building this needs no compiler for it:
//   if the packet goes over "lo", inside this computer, let it pass
//   counts[cookie of the socket].received or .sent += length of the packet
static int load(int map, bool sending)
{
    const auto op = [](uint8_t code, uint8_t to, uint8_t from, int16_t offset, int32_t number) {
        bpf_insn i{};
        i.code = code;
        i.dst_reg = to;
        i.src_reg = from;
        i.off = offset;
        i.imm = number;
        return i;
    };
    constexpr uint8_t copy = BPF_ALU64 | BPF_MOV | BPF_X, set = BPF_ALU64 | BPF_MOV | BPF_K, add = BPF_ALU64 | BPF_ADD | BPF_K, call = BPF_JMP | BPF_CALL,
                      load32 = BPF_LDX | BPF_MEM | BPF_W, store = BPF_STX | BPF_MEM | BPF_DW, storeNumber = BPF_ST | BPF_MEM | BPF_DW, address = BPF_LD | BPF_IMM | BPF_DW,
                      ifEqual = BPF_JMP | BPF_JEQ | BPF_K, jump = BPF_JMP | BPF_JA, addAtomic = BPF_STX | BPF_ATOMIC | BPF_DW;
    const int16_t field = sending ? 8 : 0;
    const bpf_insn code[] = {
        op(copy, 6, 1, 0, 0),                                       //  0 r6 = packet
        op(load32, 2, 6, offsetof(__sk_buff, ifindex), 0),          //  1
        op(ifEqual, 2, 0, 23, 1),                                   //  2 network device 1 is "lo": done
        op(call, 0, 0, 0, BPF_FUNC_get_socket_cookie),              //  3
        op(store, 10, 0, -8, 0),                                    //  4 the key
        op(load32, 7, 6, offsetof(__sk_buff, len), 0),              //  5 r7 = length
        op(address, 1, BPF_PSEUDO_MAP_FD, 0, map), op(0, 0, 0, 0, 0), // 6, 7
        op(copy, 2, 10, 0, 0),                                      //  8
        op(add, 2, 0, 0, -8),                                       //  9
        op(call, 0, 0, 0, BPF_FUNC_map_lookup_elem),                // 10
        op(ifEqual, 0, 0, 2, 0),                                    // 11 not known yet: 14
        op(addAtomic, 0, 7, field, BPF_ADD),                        // 12
        op(jump, 0, 0, 12, 0),                                      // 13 done
        op(storeNumber, 10, 0, -24, 0),                             // 14 the first packet of this socket
        op(storeNumber, 10, 0, -16, 0),                             // 15
        op(store, 10, 7, int16_t(-24 + field), 0),                  // 16
        op(address, 1, BPF_PSEUDO_MAP_FD, 0, map), op(0, 0, 0, 0, 0), // 17, 18
        op(copy, 2, 10, 0, 0),                                      // 19
        op(add, 2, 0, 0, -8),                                       // 20
        op(copy, 3, 10, 0, 0),                                      // 21
        op(add, 3, 0, 0, -24),                                      // 22
        op(set, 4, 0, 0, BPF_ANY),                                  // 23
        op(call, 0, 0, 0, BPF_FUNC_map_update_elem),                // 24
        op(set, 0, 0, 0, 0),                                        // 25
        op(set, 0, 0, 0, 1),                                        // 26 done: let the packet pass
        op(BPF_JMP | BPF_EXIT, 0, 0, 0, 0),                         // 27
    };
    bpf_attr a{};
    a.prog_type = BPF_PROG_TYPE_CGROUP_SKB;
    a.expected_attach_type = sending ? BPF_CGROUP_INET_EGRESS : BPF_CGROUP_INET_INGRESS;
    a.insns = reinterpret_cast<uint64_t>(code);
    a.insn_cnt = sizeof code / sizeof *code;
    a.license = reinterpret_cast<uint64_t>("GPL");
    strcpy(a.prog_name, "labw10_count");
    return int(bpf(BPF_PROG_LOAD, a));
}

NetCount::NetCount()
{
    bpf_attr a{};
    a.map_type = BPF_MAP_TYPE_LRU_HASH;
    a.key_size = sizeof(uint64_t);
    a.value_size = 2 * sizeof(uint64_t); // received, sent
    a.max_entries = 16384;
    m_map = int(bpf(BPF_MAP_CREATE, a));
    const int all = open("/sys/fs/cgroup", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    m_works = m_map >= 0 && all >= 0;
    for (int i = 0; i < 2 && m_works; ++i) {
        const int program = load(m_map, i);
        a = {};
        a.link_create.prog_fd = uint32_t(program);
        a.link_create.target_fd = uint32_t(all);
        a.link_create.attach_type = i ? BPF_CGROUP_INET_EGRESS : BPF_CGROUP_INET_INGRESS;
        m_links[i] = program < 0 ? -1 : int(bpf(BPF_LINK_CREATE, a));
        m_works = m_links[i] >= 0;
        if (program >= 0)
            close(program);
    }
    if (all >= 0)
        close(all);
}

NetCount::~NetCount()
{
    for (int f : {m_links[0], m_links[1], m_map})
        if (f >= 0)
            close(f);
}

// Asks the kernel for all sockets of one kind, with both of their numbers.
void NetCount::findSockets(int family, int protocol)
{
    const int s = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_SOCK_DIAG);
    if (s < 0)
        return;
    struct {
        nlmsghdr h;
        inet_diag_req_v2 r;
    } q{};
    q.h.nlmsg_len = sizeof q;
    q.h.nlmsg_type = SOCK_DIAG_BY_FAMILY;
    q.h.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    q.r.sdiag_family = uint8_t(family);
    q.r.sdiag_protocol = uint8_t(protocol);
    q.r.idiag_states = ~0u;
    alignas(nlmsghdr) static char answer[1 << 16];
    if (send(s, &q, sizeof q, 0) == sizeof q) {
        for (bool more = true; more;) {
            ssize_t n = recv(s, answer, sizeof answer, 0);
            if (n <= 0)
                break;
            for (auto *h = reinterpret_cast<nlmsghdr *>(answer); NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
                if (h->nlmsg_type == NLMSG_DONE || h->nlmsg_type == NLMSG_ERROR) {
                    more = false;
                    break;
                }
                const auto *m = static_cast<const inet_diag_msg *>(NLMSG_DATA(h));
                if (m->idiag_inode)
                    m_inodes[m->id.idiag_cookie[0] | uint64_t(m->id.idiag_cookie[1]) << 32] = m->idiag_inode;
            }
        }
    }
    close(s);
}

std::vector<NetCount::Socket> NetCount::read()
{
    std::vector<Socket> out;
    if (!m_works)
        return out;
    m_inodes.clear();
    for (int family : {AF_INET, AF_INET6})
        for (int protocol : {IPPROTO_TCP, IPPROTO_UDP})
            findSockets(family, protocol);
    uint64_t key = 0, next = 0;
    for (bool first = true;; first = false, key = next) {
        bpf_attr a{};
        a.map_fd = uint32_t(m_map);
        a.key = first ? 0 : reinterpret_cast<uint64_t>(&key);
        a.next_key = reinterpret_cast<uint64_t>(&next);
        if (bpf(BPF_MAP_GET_NEXT_KEY, a) < 0)
            break;
        uint64_t bytes[2] = {};
        a = {};
        a.map_fd = uint32_t(m_map);
        a.key = reinterpret_cast<uint64_t>(&next);
        a.value = reinterpret_cast<uint64_t>(bytes);
        if (bpf(BPF_MAP_LOOKUP_ELEM, a) < 0)
            continue;
        const auto it = m_inodes.find(next);
        out.push_back({next, it == m_inodes.end() ? 0 : it->second, bytes[0], bytes[1]});
    }
    for (const Socket &s : out) {
        if (s.inode)
            continue;
        bpf_attr a{};
        a.map_fd = uint32_t(m_map);
        a.key = reinterpret_cast<uint64_t>(&s.cookie);
        bpf(BPF_MAP_DELETE_ELEM, a);
    }
    return out;
}

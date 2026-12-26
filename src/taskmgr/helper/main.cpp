// SPDX-License-Identifier: GPL-2.0-or-later
// labw10-taskmgr-helper: tells Task Manager how much every program uses the disks, the network and the graphics card. Only root
// can read that for programs of other users and of the system. It has one method, Read, which takes nothing and gives numbers.
// systemd starts it when Task Manager asks for the first time, and locks it in, see labw10-taskmgr.service. It ends when the
// last program that asked is gone.
#include "../scanner.h"
#include "netcount.h"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <systemd/sd-bus.h>
#include <systemd/sd-event.h>

static const char *const name = "org.labw10.TaskManager1";
static const char *const action = "org.labw10.taskmanager.read";
static constexpr uint64_t permission = 60000000; // how long it lasts, in µs

static uint64_t now()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000 + uint64_t(t.tv_nsec) / 1000;
}

class Helper
{
public:
    std::vector<Usage> usage;
    const std::vector<GraphicsUse> &graphics() const { return m_scanner.graphics(); }
    bool countsNetwork() const { return m_net.works(); }
    uint64_t readAt = 0;
    std::map<std::string, uint64_t> allowed; // programs on the bus that polkit has agreed to, and when
    sd_bus_track *clients = nullptr;
    sd_event *loop = nullptr;

    void read()
    {
        if (readAt && now() - readAt < 200000) // nobody needs it more often
            return;
        m_scanner.scan();
        const auto sockets = m_net.read();
        readAt = now();
        usage = m_scanner.usage();

        std::unordered_map<int, uint64_t> starts;
        for (const Usage &u : usage)
            starts[u.pid] = u.start;
        std::unordered_map<uint64_t, Socket> open;
        for (const auto &s : sockets) {
            const auto old = m_sockets.find(s.cookie);
            Socket k = old == m_sockets.end() ? Socket{} : old->second;
            if (const int pid = s.inode ? m_scanner.ownerOf(s.inode) : 0) {
                k.pid = pid;
                k.start = starts[pid];
            }
            if (k.pid) { // otherwise its bytes wait until the program is known
                Total &t = m_totals[k.pid];
                if (t.start != k.start)
                    t = {k.start, 0, 0};
                t.received += s.received - k.received;
                t.sent += s.sent - k.sent;
                k.received = s.received;
                k.sent = s.sent;
            }
            if (s.inode)
                open.emplace(s.cookie, k);
        }
        m_sockets = std::move(open);
        std::erase_if(m_totals, [&](const auto &t) { const auto it = starts.find(t.first); return it == starts.end() || it->second != t.second.start; });
        for (Usage &u : usage) {
            if (const auto it = m_totals.find(u.pid); it != m_totals.end()) {
                u.received = it->second.received;
                u.sent = it->second.sent;
            }
        }
    }

private:
    struct Socket {
        uint64_t received = 0, sent = 0, start = 0;
        int pid = 0;
    };
    struct Total {
        uint64_t start, received, sent;
    };
    Scanner m_scanner;
    NetCount m_net;
    std::unordered_map<uint64_t, Socket> m_sockets;
    std::unordered_map<int, Total> m_totals;
};

static int answer(sd_bus_message *question, Helper &h)
{
    sd_bus_track_add_sender(h.clients, question);
    h.read();
    sd_bus_message *m = nullptr;
    int r = sd_bus_message_new_method_return(question, &m);
    if (r >= 0)
        r = sd_bus_message_append(m, "tb", h.readAt, int(h.countsNetwork()));
    if (r >= 0)
        r = sd_bus_message_open_container(m, 'a', "(uttttt)");
    for (const Usage &u : h.usage)
        if (r >= 0)
            r = sd_bus_message_append(m, "(uttttt)", uint32_t(u.pid), u.start, u.read, u.written, u.received, u.sent);
    if (r >= 0)
        r = sd_bus_message_close_container(m);
    if (r >= 0)
        r = sd_bus_message_open_container(m, 'a', "(usst)");
    for (const GraphicsUse &g : h.graphics())
        if (r >= 0)
            r = sd_bus_message_append(m, "(usst)", uint32_t(g.pid), g.device.c_str(), g.what.c_str(), g.value);
    if (r >= 0)
        r = sd_bus_message_close_container(m);
    if (r >= 0)
        r = sd_bus_send(nullptr, m, nullptr);
    sd_bus_message_unref(m);
    return r;
}

struct Asked {
    Helper *helper;
    sd_bus_message *question;
};

static int gotPermission(sd_bus_message *m, void *data, sd_bus_error *)
{
    const std::unique_ptr<Asked> a(static_cast<Asked *>(data));
    int yes = 0;
    if (!sd_bus_message_is_method_error(m, nullptr) && sd_bus_message_enter_container(m, 'r', "bba{ss}") > 0)
        sd_bus_message_read(m, "b", &yes);
    if (yes) {
        std::erase_if(a->helper->allowed, [](const auto &old) { return now() - old.second > permission; });
        a->helper->allowed[sd_bus_message_get_sender(a->question)] = now();
        answer(a->question, *a->helper);
    } else {
        sd_bus_reply_method_errorf(a->question, SD_BUS_ERROR_ACCESS_DENIED, "Only for the person who sits at this computer");
    }
    sd_bus_message_unref(a->question);
    return 0;
}

static int onRead(sd_bus_message *m, void *data, sd_bus_error *)
{
    auto &h = *static_cast<Helper *>(data);
    const char *who = sd_bus_message_get_sender(m);
    if (!who)
        return -EACCES;
    // These names are never given to another program. Polkit is asked again now and then, because somebody else may sit at the
    // computer in the meantime.
    if (const auto it = h.allowed.find(who); it != h.allowed.end() && now() - it->second < permission)
        return answer(m, h);
    auto *a = new Asked{&h, sd_bus_message_ref(m)};
    const int r = sd_bus_call_method_async(sd_bus_message_get_bus(m), nullptr, "org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
                                           "org.freedesktop.PolicyKit1.Authority", "CheckAuthorization", gotPermission, a, "(sa{sv})sa{ss}us", "system-bus-name", 1, "name", "s", who,
                                           action, 0, 0, "");
    if (r < 0) {
        sd_bus_message_unref(a->question);
        delete a;
        return r;
    }
    return 1;
}

// Also called at the start, when nobody has asked yet. An answer of 0 would mean that it wants to be called again right away.
static int onAllGone(sd_bus_track *, void *data)
{
    if (static_cast<Helper *>(data)->readAt)
        sd_event_exit(static_cast<Helper *>(data)->loop, 0);
    return 1;
}

// Nobody was allowed to read anything within a while after the start.
static int onIdle(sd_event_source *s, uint64_t, void *data)
{
    const auto *h = static_cast<Helper *>(data);
    return sd_bus_track_count(h->clients) ? 0 : sd_event_exit(sd_event_source_get_event(s), 0);
}

static const sd_bus_vtable table[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Read", "", "tba(uttttt)a(usst)", onRead, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END,
};

int main()
{
    Helper h;
    sd_bus *bus = nullptr;
    int r = sd_event_default(&h.loop);
    // A program can be made so that reading about it never ends. Then systemd ends the helper after a while.
    if (r >= 0)
        r = sd_event_set_watchdog(h.loop, 1);
    if (r >= 0)
        r = sd_bus_open_system(&bus);
    if (r >= 0)
        r = sd_bus_track_new(bus, &h.clients, onAllGone, &h);
    if (r >= 0)
        r = sd_bus_add_object_vtable(bus, nullptr, "/org/labw10/TaskManager1", name, table, &h);
    if (r >= 0)
        r = sd_bus_request_name(bus, name, 0);
    if (r >= 0)
        r = sd_bus_attach_event(bus, h.loop, SD_EVENT_PRIORITY_NORMAL);
    if (r >= 0)
        r = sd_event_add_time_relative(h.loop, nullptr, CLOCK_MONOTONIC, 10000000, 1000000, onIdle, &h);
    if (r >= 0)
        r = sd_event_loop(h.loop);
    if (r < 0)
        std::fprintf(stderr, "labw10-taskmgr-helper: %s\n", strerror(-r));
    if (!h.countsNetwork())
        std::fprintf(stderr, "labw10-taskmgr-helper: the kernel does not let it count network traffic\n");
    sd_bus_track_unref(h.clients);
    sd_bus_flush_close_unref(bus);
    sd_event_unref(h.loop);
    return r < 0;
}

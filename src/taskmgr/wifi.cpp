// SPDX-License-Identifier: GPL-2.0-or-later
#include "wifi.h"

#include <cstring>
#include <functional>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {

struct Attributes {
    const char *at;
    int left;
    // Calls back for every attribute with its number, contents and size.
    void each(const std::function<void(int, const char *, int)> &f) const
    {
        const char *p = at;
        for (int n = left; n >= int(sizeof(nlattr));) {
            const auto *a = reinterpret_cast<const nlattr *>(p);
            if (a->nla_len < sizeof(nlattr) || a->nla_len > n)
                break;
            f(a->nla_type & NLA_TYPE_MASK, p + NLA_HDRLEN, a->nla_len - int(NLA_HDRLEN));
            const int step = NLA_ALIGN(a->nla_len);
            p += step;
            n -= step;
        }
    }
};

// One question to a part of the kernel, with one attribute
bool ask(int s, int family, int command, int flags, int attribute, const void *value, int size, const std::function<void(Attributes)> &answer)
{
    alignas(nlmsghdr) char q[256] = {};
    auto *h = reinterpret_cast<nlmsghdr *>(q);
    h->nlmsg_type = quint16(family);
    h->nlmsg_flags = quint16(NLM_F_REQUEST | flags);
    auto *g = static_cast<genlmsghdr *>(NLMSG_DATA(h));
    g->cmd = quint8(command);
    g->version = 1;
    auto *a = reinterpret_cast<nlattr *>(q + NLMSG_SPACE(GENL_HDRLEN));
    a->nla_type = quint16(attribute);
    a->nla_len = quint16(NLA_HDRLEN + size);
    memcpy(reinterpret_cast<char *>(a) + NLA_HDRLEN, value, size_t(size));
    h->nlmsg_len = quint32(NLMSG_SPACE(GENL_HDRLEN) + NLA_ALIGN(a->nla_len));
    if (send(s, q, h->nlmsg_len, 0) < 0)
        return false;
    alignas(nlmsghdr) static char buffer[32768];
    for (;;) {
        ssize_t n = recv(s, buffer, sizeof buffer, 0);
        if (n <= 0)
            return false;
        for (auto *r = reinterpret_cast<nlmsghdr *>(buffer); NLMSG_OK(r, n); r = NLMSG_NEXT(r, n)) {
            if (r->nlmsg_type == NLMSG_DONE)
                return true;
            if (r->nlmsg_type == NLMSG_ERROR)
                return false;
            answer({static_cast<const char *>(NLMSG_DATA(r)) + GENL_HDRLEN, int(r->nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN)});
            if (!(flags & NLM_F_DUMP))
                return true;
        }
    }
}

} // namespace

WiFi readWiFi(int index)
{
    WiFi w;
    static int family = 0;
    const int s = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (s < 0)
        return w;
    const timeval wait{0, 200000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    if (!family)
        ask(s, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0, CTRL_ATTR_FAMILY_NAME, NL80211_GENL_NAME, sizeof NL80211_GENL_NAME, [](Attributes a) {
            a.each([](int type, const char *v, int) { if (type == CTRL_ATTR_FAMILY_ID) memcpy(&family, v, 2); });
        });
    if (family) {
        ask(s, family, NL80211_CMD_GET_INTERFACE, 0, NL80211_ATTR_IFINDEX, &index, 4, [&w](Attributes a) {
            a.each([&w](int type, const char *v, int n) { if (type == NL80211_ATTR_SSID) w.network = QString::fromUtf8(v, n); });
        });
        int generation = 0; // 1 for 802.11n and so on
        ask(s, family, NL80211_CMD_GET_STATION, NLM_F_DUMP, NL80211_ATTR_IFINDEX, &index, 4, [&](Attributes a) {
            a.each([&](int type, const char *v, int n) {
                if (type != NL80211_ATTR_STA_INFO)
                    return;
                Attributes{v, n}.each([&](int type, const char *v, int n) {
                    if (type == NL80211_STA_INFO_SIGNAL)
                        w.signal = qBound(0, 2 * (int(qint8(*v)) + 100), 100);
                    if (type != NL80211_STA_INFO_TX_BITRATE && type != NL80211_STA_INFO_RX_BITRATE)
                        return;
                    Attributes{v, n}.each([&](int type, const char *v, int) {
                        if (type == NL80211_RATE_INFO_BITRATE32) {
                            quint32 r;
                            memcpy(&r, v, 4);
                            w.speed = qMax(w.speed, r * 1e5);
                        }
                        const int g = type == NL80211_RATE_INFO_MCS ? 1 : type == NL80211_RATE_INFO_VHT_MCS ? 2 : type == NL80211_RATE_INFO_HE_MCS ? 3 : type == NL80211_RATE_INFO_EHT_MCS ? 4 : 0;
                        generation = qMax(generation, g);
                    });
                });
            });
        });
        static const char *const names[] = {"802.11", "802.11n", "802.11ac", "802.11ax", "802.11be"};
        if (w.signal >= 0)
            w.standard = QLatin1StringView(names[generation]);
    }
    close(s);
    return w;
}

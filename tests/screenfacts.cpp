// SPDX-License-Identifier: GPL-2.0-or-later
// Checks what is read from the data of monitors. With the name of a screen, such as eDP-1, it prints what this computer says about it.
#include "../src/common/screenfacts.h"
#include <cstdio>

static int failed;
static void check(const char *what, const QByteArray &edid, const QString &name, int year, int depth)
{
    const ScreenFacts f(edid);
    if (f.name == name && f.year == year && f.depth == depth)
        return;
    ++failed;
    printf("%s: \"%s\", %d, %d bits\n", what, qPrintable(f.name), f.year, f.depth);
}

// A monitor of 2020 with 8 bits for each colour. texts: what stands in its four descriptions, as (kind, text)
static QByteArray monitor(const QList<std::pair<int, QByteArray>> &texts)
{
    QByteArray e = QByteArray::fromHex("00ffffffffffff00") + QByteArray(120, '\0');
    e[17] = 30;
    e[18] = 1;
    e[19] = 4;
    e[20] = char(0xa5);
    for (int i = 0; i < 4; ++i) {
        const int at = 54 + 18 * i;
        if (i >= texts.size()) {
            e[at] = 1; // a mode
            continue;
        }
        e[at + 3] = char(texts[i].first);
        e.replace(at + 5, 13, (texts[i].second + '\n').leftJustified(13, ' ', true));
    }
    return e;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        ScreenInfo s;
        s.name = QString::fromLocal8Bit(argv[1]);
        const ScreenFacts f(s);
        printf("%s, %d, %s, %dx%d, %d bits, %s, HDR %d, varies %d, %s\n", qPrintable(f.name), f.year, qPrintable(f.plug), f.signal.width(), f.signal.height(), f.depth, qPrintable(f.format), f.hdr, f.varies, qPrintable(f.card));
        return 0;
    }
    const auto text = [](const char *t) { return QString::fromLatin1(t); };
    check("name", monitor({{0xfc, "DELL U2720Q"}}), text("DELL U2720Q"), 2020, 8);
    check("as long as possible", monitor({{0xfc, "ABCDEFGHIJKLM"}}), text("ABCDEFGHIJKLM"), 2020, 8);
    check("panel of a laptop", monitor({{0xfe, "BOE"}, {0xfe, "NV156FHM-N61"}}), text("NV156FHM-N61"), 2020, 8);
    check("the name counts more", monitor({{0xfc, "Name"}, {0xfe, "Panel"}}), text("Name"), 2020, 8);
    check("no text", monitor({{0xfe, "NV156"}, {0xfe, QByteArray("\x01\x41\x02", 3)}}), text("NV156"), 2020, 8);
    check("nameless", monitor({}), {}, 2020, 8);
    QByteArray e = monitor({{0xfc, "Old"}});
    e[19] = 3; // this version does not know bits
    check("version 1.3", e, text("Old"), 2020, 0);
    e = monitor({{0xfc, "Six"}});
    e[20] = char(0x95);
    check("6 bits", e, text("Six"), 2020, 6);
    check("nothing", {}, {}, 0, 0);
    check("cut off", monitor({{0xfc, "Cut"}}).left(100), {}, 0, 0);
    check("something else", QByteArray(128, 'x'), {}, 0, 0);
    printf("%d failed\n", failed);
    return failed;
}

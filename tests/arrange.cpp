// SPDX-License-Identifier: GPL-2.0-or-later
// Checks how the Settings app places screens. Prints what is wrong and returns how many checks failed.
#include "../src/settings/arrange.h"
#include <QRandomGenerator>
#include <cstdio>

static int failed;
static void check(const char *what, const QList<QRect> &is, const QList<QPoint> &should)
{
    bool ok = is.size() == should.size();
    for (int i = 0; ok && i < is.size(); ++i)
        ok = is[i].topLeft() == should[i];
    if (ok)
        return;
    ++failed;
    printf("%s:", what);
    for (const QRect &r : is)
        printf(" %d,%d (%dx%d)", r.x(), r.y(), r.width(), r.height());
    printf("\n");
}

int main()
{
    using namespace Arrange;
    const QRect big(0, 0, 2560, 1440), small(2560, 0, 1920, 1080);
    check("stays", join({big, small}, 1), {{0, 0}, {2560, 0}});
    check("dropped with a gap at the right", join({big, small.translated(300, 40)}, 1, 60), {{0, 0}, {2560, 0}});
    check("dropped at the left", join({big, QRect(-2100, 100, 1920, 1080)}, 1, 60), {{1920, 0}, {0, 100}});
    check("dropped above", join({big, QRect(300, -1300, 1920, 1080)}, 1, 60), {{0, 1080}, {320, 0}}); // lines up with the middle
    check("dropped on top of the other", join({big, QRect(1900, 300, 1920, 1080)}, 1, 0), {{0, 0}, {2560, 300}});
    check("the first one is moved to the right", join({QRect(4700, 0, 2560, 1440), small}, 0, 60), {{1920, 0}, {0, 0}});
    check("the middle one leaves", join({QRect(0, 0, 1000, 1000), QRect(1000, 2000, 1000, 1000), QRect(2000, 0, 1000, 1000)}, 1, 50), {{0, 0}, {1000, 1000}, {1000, 0}});
    check("gets smaller, right neighbour follows", resized({big, small}, 0, {1280, 720}), {{0, 0}, {1280, 0}});
    check("gets bigger, right neighbour makes room", resized({QRect(0, 0, 1280, 720), QRect(1280, 0, 1920, 1080)}, 0, {2560, 1440}), {{0, 0}, {2560, 0}});
    check("gets bigger, lower neighbour makes room", resized({QRect(0, 0, 1280, 720), QRect(0, 720, 1920, 1080)}, 0, {2560, 1440}), {{0, 0}, {0, 1440}});
    // whatever happens: joined, no overlap, starting at 0,0
    QRandomGenerator r(1);
    for (int n = 0; n < 20000; ++n) {
        QList<QRect> all;
        for (int i = 0, k = 1 + r.bounded(4); i < k; ++i)
            all << QRect(r.bounded(-4000, 4000), r.bounded(-3000, 3000), 640 + r.bounded(3200), 480 + r.bounded(1700));
        const QList<QRect> out = join(all, r.bounded(-1, int(all.size())), r.bounded(100));
        QList<int> seen{0};
        bool ok = true, left = false, top = false;
        for (int i = 0; i < out.size(); ++i) {
            left |= out[i].x() == 0, top |= out[i].y() == 0;
            ok &= out[i].x() >= 0 && out[i].y() >= 0 && out[i].size() == all[i].size();
            for (int j = 0; j < i; ++j)
                ok &= !out[i].intersects(out[j]);
        }
        for (int k = 0; k < seen.size(); ++k)
            for (int i = 0; i < out.size(); ++i)
                if (!seen.contains(i) && out[i].adjusted(-1, -1, 1, 1).intersects(out[seen[k]]))
                    seen << i;
        if (!ok || !left || !top || seen.size() != out.size()) {
            ++failed;
            printf("random case %d fails\n", n);
            if (failed > 5)
                break;
        }
    }
    printf("arrange: %d failed\n", failed);
    return failed;
}

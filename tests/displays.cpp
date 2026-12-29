// SPDX-License-Identifier: GPL-2.0-or-later
// The sizes and refresh rates that a virtual display may have
#include "../src/common/displays.h"

#include <QDebug>

int main()
{
    int failed = 0;
    const auto check = [&failed](const auto &got, const auto &wanted, const char *what) {
        if (got == wanted)
            return;
        ++failed;
        qWarning() << "FAIL" << what << "got" << got << "wanted" << wanted;
    };
    using Displays::allowedRate, Displays::allowedSize;
    check(allowedSize({1920, 1080}), QSize(1920, 1080), "a usual size");
    check(allowedSize({3840, 2160}), QSize(2560, 1440), "4K keeps its shape");
    check(allowedSize({2880, 1800}), QSize(2560, 1600), "16:10 keeps its shape");
    check(allowedSize({3440, 1440}), QSize(2560, 1072), "so does an ultra-wide one");
    check(allowedSize({1284, 2778}), QSize(1184, 2560), "a phone held upright");
    check(allowedSize({1600, 2560}), QSize(1600, 2560), "the largest one, upright");
    check(allowedSize({320, 200}), QSize(768, 480), "a small one grows");
    check(allowedSize({5000, 100}), QSize(2560, 480), "a shape that does not fit");
    check(allowedSize({1367, 769}), QSize(1368, 770), "odd numbers");
    check(allowedSize({}), QSize(1920, 1080), "none");
    check(allowedSize({0, 1080}), QSize(1920, 1080), "half of one");
    for (const QSize &s : Displays::virtualSizes()) {
        check(allowedSize(s), s, "from the list");
        check(allowedSize(s.transposed()), s.transposed(), "from the list, upright");
    }
    check(allowedRate(60), 60, "60 Hz");
    check(allowedRate(59.94), 60, "nearly 60 Hz");
    check(allowedRate(24), 30, "24 Hz");
    check(allowedRate(90), 120, "in the middle, the faster one");
    check(allowedRate(144), 120, "144 Hz");
    check(allowedRate(0), 60, "none");
    check(allowedRate(-5), 60, "nonsense");
    qInfo() << failed << "failed";
    return failed != 0;
}

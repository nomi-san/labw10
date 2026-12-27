// SPDX-License-Identifier: GPL-2.0-or-later
#include "clockwatch.h"

#include <QCoreApplication>
#include <QSocketNotifier>
#include <limits>
#include <sys/timerfd.h>
#include <unistd.h>

ClockWatch *ClockWatch::instance()
{
    static auto *w = new ClockWatch;
    return w;
}

// The kernel ends the wait for a point in time that never comes as soon as somebody sets the clock.
ClockWatch::ClockWatch() : QObject(qApp)
{
    const int fd = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
    if (fd < 0)
        return;
    const auto wait = [fd] {
        itimerspec never{};
        never.it_value.tv_sec = std::numeric_limits<time_t>::max();
        timerfd_settime(fd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &never, nullptr);
    };
    wait();
    connect(new QSocketNotifier(fd, QSocketNotifier::Read, this), &QSocketNotifier::activated, this, [this, fd, wait] {
        quint64 times;
        [[maybe_unused]] const ssize_t n = read(fd, &times, sizeof times);
        wait();
        Q_EMIT set();
    });
}

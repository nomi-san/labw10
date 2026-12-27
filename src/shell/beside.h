// SPDX-License-Identifier: GPL-2.0-or-later
// Work with files that can lie on a slow drive. The taskbar must not wait for it, so it runs beside the shell.
#pragma once
#include <QCoreApplication>
#include <QSemaphore>
#include <QThreadPool>
#include <memory>
#include <thread>

// "then" gets the result, again in the thread of the shell.
template <typename Work, typename Then>
void beside(Work work, Then then)
{
    QThreadPool::globalInstance()->start([work, then] {
        const auto result = work();
        QMetaObject::invokeMethod(qApp, [then, result] { then(result); });
    });
}

// The answer, or an empty one if it does not come at once: a menu cannot wait for it either.
template <typename Work>
auto soon(Work work)
{
    struct Answer { decltype(work()) it; QSemaphore there; };
    const auto answer = std::make_shared<Answer>();
    std::thread([answer, work] { answer->it = work(); answer->there.release(); }).detach();
    return answer->there.tryAcquire(1, 200) ? answer->it : decltype(work())();
}

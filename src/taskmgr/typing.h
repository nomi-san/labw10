// SPDX-License-Identifier: GPL-2.0-or-later
// Typing the beginning of a name in a list goes there. The same letter again and again goes through all names that begin with it.
#pragma once
#include <QElapsedTimer>
#include <QString>
#include <functional>

class Typing
{
public:
    // The line to go to, or -1. now: the line where the list is, or -1
    int find(const QString &text, int now, int count, const std::function<QString(int line)> &nameOf)
    {
        if (!m_last.isValid() || m_last.hasExpired(1000))
            m_typed.clear();
        m_last.start();
        m_typed += text;
        const auto search = [&](const QString &want, int from) {
            for (int k = 0; k < count; ++k)
                if (const int i = (from + k) % count; nameOf(i).startsWith(want, Qt::CaseInsensitive))
                    return i;
            return -1;
        };
        const int whole = search(m_typed, m_typed.size() == 1 ? now + 1 : qMax(now, 0));
        const bool sameLetter = m_typed.count(m_typed.front(), Qt::CaseInsensitive) == m_typed.size();
        return whole < 0 && sameLetter ? search(m_typed.left(1), now + 1) : whole;
    }

private:
    QString m_typed;
    QElapsedTimer m_last;
};

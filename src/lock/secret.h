// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

// The password while it is being typed. Its memory is never written to the disk, and it is erased as soon as possible.
class Secret
{
public:
    Secret() { mlock(m_text, sizeof m_text); }
    ~Secret() { clear(); }
    Q_DISABLE_COPY_MOVE(Secret)

    int length() const { return m_length; }
    QString text() const { return QString::fromUcs4(m_text, m_length); } // only to show it while the eye is held down
    void clear()
    {
        explicit_bzero(m_text, sizeof m_text);
        m_length = 0;
    }
    void add(const QString &s)
    {
        for (const char32_t c : s.toUcs4())
            if (c >= U' ' && c != 0x7f && m_length < most)
                m_text[m_length++] = c;
    }
    void chop()
    {
        if (m_length)
            m_text[--m_length] = 0;
    }
    // A pipe holds much more than this, so writing never waits for the reader.
    void write(int fd) const
    {
        char out[most * 4];
        size_t n = 0;
        for (int i = 0; i < m_length; ++i) { // as UTF-8
            const char32_t c = m_text[i];
            if (c < 0x80) {
                out[n++] = char(c);
                continue;
            }
            const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
            out[n++] = char((0xf0 << (3 - more) & 0xff) | c >> 6 * more);
            for (int k = more - 1; k >= 0; --k)
                out[n++] = char(0x80 | (c >> 6 * k & 0x3f));
        }
        [[maybe_unused]] const ssize_t written = ::write(fd, out, n);
        explicit_bzero(out, sizeof out);
    }

private:
    static constexpr int most = 256;
    char32_t m_text[most] = {};
    int m_length = 0;
};

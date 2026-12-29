// SPDX-License-Identifier: GPL-2.0-or-later
// The last snips. They are only in memory, packed as PNG, until the user removes their notification or signs out.
#pragma once
#include <QImage>
#include <QObject>
#include <future>

class Snips : public QObject
{
    Q_OBJECT
public:
    static Snips *instance();

    struct Snip {
        uint number;
        QSize size;
        std::shared_future<QByteArray> png; // The packing runs in the background. Who needs it earlier waits for it.
    };

    // Copies it to the clipboard too
    void add(const QImage &picture);
    // It was cropped or marked. The clipboard still has one entry for it, with the newest state. If something else was copied
    // meanwhile, the snip comes on top again.
    bool change(uint number, const QImage &picture);
    const Snip *find(uint number) const;
    void remove(uint number); // It can still be pasted if it is the last thing that was copied.

    static std::shared_future<QByteArray> pack(const QImage &picture);

private:
    static constexpr int most = 10;
    void copy(const Snip &snip);
    QList<Snip> m_snips; // the newest one last
    uint m_last = 0, m_copied = 0; // numbers
};

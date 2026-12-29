// SPDX-License-Identifier: GPL-2.0-or-later
// The last snips. They are only in memory, packed as PNG, until the user removes their notification or signs out. The last one can still
// be pasted then.
#pragma once
#include <QHash>
#include <QImage>
#include <QObject>
#include <functional>
#include <future>

class Snips : public QObject
{
    Q_OBJECT
public:
    static Snips *instance();

    using Png = std::shared_future<QByteArray>; // It is made in the background. Who needs it earlier waits for it.
    struct Snip {
        uint number;
        uint note; // the notification that shows it
        double scale; // of the screen that it comes from
        Png png;
    };

    // Copies it to the clipboard and tells the user. The device pixel ratio is the scale of the screen that it comes from.
    void add(const QImage &picture);
    // It was cropped or marked, and the new state comes through a pipe. The clipboard still has one entry for it, with the newest state.
    // If something else was copied meanwhile, the snip comes on top again. That also works if its notification is gone.
    void change(uint number, int pipe);
    void write(uint number, int pipe) const; // its picture as PNG, or nothing
    QList<uint> numbers() const; // the newest one last

private:
    Snips();
    static constexpr int most = 10;
    void copy(uint number, const Png &png);
    void show(uint number, const std::function<QImage()> &picture, double scale);
    QList<Snip> m_snips; // the newest one last
    QHash<uint, int> m_shown; // how often each one has changed
    uint m_last = 0, m_copied = 0; // numbers
    Png m_copy;
};

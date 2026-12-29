// SPDX-License-Identifier: GPL-2.0-or-later
// One thing that was copied, in one or more kinds, such as a text with and without its formatting
#pragma once
#include <QByteArray>
#include <QList>
#include <future>

struct Copy {
    // It may still be on its way, as the picture of a snip that is being packed. Who needs it waits for it, so not in the main thread.
    using Data = std::shared_future<QByteArray>;
    struct Kind {
        QByteArray type;
        Data data;
    };
    QList<Kind> kinds;
    bool files = false; // copied or cut files, and not the text of their names
    uint snip = 0; // its number, if it is one

    static constexpr char text[] = "text/plain;charset=utf-8", html[] = "text/html", png[] = "image/png";

    static Data ready(const QByteArray &data)
    {
        std::promise<QByteArray> p;
        p.set_value(data);
        return p.get_future().share();
    }
    bool has(QByteArrayView type) const { return find(type); }
    QByteArray get(QByteArrayView type) const // waits for it
    {
        const Kind *k = find(type);
        return k ? k->data.get() : QByteArray();
    }
    const Kind *find(QByteArrayView type) const
    {
        for (const Kind &k : kinds)
            if (k.type == type)
                return &k;
        return nullptr;
    }
    bool isCut() const { return files && (get("x-special/gnome-copied-files").startsWith("cut") || get("application/x-kde-cutselection").startsWith('1')); }
    const Kind *picture() const
    {
        for (const Kind &k : kinds)
            if (k.type.startsWith("image/"))
                return &k;
        return nullptr;
    }
};

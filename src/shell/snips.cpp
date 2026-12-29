// SPDX-License-Identifier: GPL-2.0-or-later
#include "snips.h"
#include "clipboard.h"

#include <QBuffer>
#include <QImageWriter>
#include <QThreadPool>
#include <algorithm>
#include <memory>

Snips *Snips::instance()
{
    static auto *s = new Snips;
    return s;
}

std::shared_future<QByteArray> Snips::pack(const QImage &picture)
{
    const auto result = std::make_shared<std::promise<QByteArray>>();
    QThreadPool::globalInstance()->start([result, picture] {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        QImageWriter writer(&buffer, "png");
        writer.setCompression(20); // the best compression takes ten times as long for a tenth less
        writer.write(picture);
        result->set_value(png);
    }, 1); // before thumbnails and the like
    return result->get_future().share();
}

const Snips::Snip *Snips::find(uint number) const
{
    const auto it = std::find_if(m_snips.cbegin(), m_snips.cend(), [number](const Snip &s) { return s.number == number; });
    return it == m_snips.cend() ? nullptr : &*it;
}

void Snips::copy(const Snip &snip)
{
    const auto png = [png = snip.png] { return png.get(); };
    if (std::exchange(m_copied, snip.number) == snip.number)
        Clipboard::instance()->change(png);
    else
        Clipboard::instance()->offer(png);
}

void Snips::add(const QImage &picture)
{
    if (picture.isNull())
        return;
    if (m_snips.size() == most)
        m_snips.removeFirst();
    m_snips.append({++m_last, picture.size(), pack(picture)});
    copy(m_snips.constLast());
}

bool Snips::change(uint number, const QImage &picture)
{
    const auto it = std::find_if(m_snips.begin(), m_snips.end(), [number](const Snip &s) { return s.number == number; });
    if (it == m_snips.end() || picture.isNull())
        return false;
    it->size = picture.size();
    it->png = pack(picture);
    copy(*it);
    return true;
}

void Snips::remove(uint number) { m_snips.removeIf([number](const Snip &s) { return s.number == number; }); }

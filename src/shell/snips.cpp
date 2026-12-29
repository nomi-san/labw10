// SPDX-License-Identifier: GPL-2.0-or-later
#include "snips.h"
#include "clipboard.h"
#include "notifications.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QImageWriter>
#include <QThreadPool>
#include <algorithm>
#include <memory>

Snips *Snips::instance()
{
    static auto *s = new Snips;
    return s;
}

static QByteArray packed(const QImage &picture)
{
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "png");
    writer.setCompression(20); // the best compression takes ten times as long for a tenth less
    writer.write(picture);
    return png;
}

std::shared_future<QByteArray> Snips::pack(const QImage &picture)
{
    const auto result = std::make_shared<std::promise<QByteArray>>();
    QThreadPool::globalInstance()->start([result, picture] { result->set_value(packed(picture)); }, 1); // before thumbnails and the like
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

// The upper part of a snip, as large as a notification shows it
static QByteArray reduced(const QImage &picture, double scale)
{
    static constexpr int wide = 362, high = 180; // as in Windows 10, at 100%
    const double width = qMin<double>(wide, picture.width() / picture.devicePixelRatio()) * scale, factor = width / picture.width();
    QImage part = picture.copy(0, 0, picture.width(), qMin(picture.height(), int(high * scale / factor) + 1));
    part.setDevicePixelRatio(1);
    if (qRound(width) != part.width())
        part = part.scaled(qRound(width), qMax(1, qRound(part.height() * factor)), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return packed(part);
}

Snips::Snips()
{
    connect(Notifications::instance(), &Notifications::removed, this, [this](uint note) { m_snips.removeIf([note](const Snip &s) { return s.note == note; }); });
}

void Snips::add(const QImage &picture)
{
    if (picture.isNull())
        return;
    if (m_snips.size() == most)
        Notifications::instance()->remove(m_snips.constFirst().note, Notifications::Closed);
    if (m_snips.size() == most) // its notification has not come yet
        m_snips.removeFirst();
    m_snips.append({++m_last, 0, pack(picture)});
    copy(m_snips.constLast());
    show(m_last, picture);
}

bool Snips::change(uint number, const QImage &picture)
{
    const auto it = std::find_if(m_snips.begin(), m_snips.end(), [number](const Snip &s) { return s.number == number; });
    if (it == m_snips.end() || picture.isNull())
        return false;
    it->png = pack(picture);
    copy(*it);
    show(number, picture);
    return true;
}

// Its notification, or the new state in the one that is there
void Snips::show(uint number, const QImage &picture)
{
    QThreadPool::globalInstance()->start([this, number, picture, scale = qGuiApp->devicePixelRatio()] {
        QMetaObject::invokeMethod(this, [this, number, png = reduced(picture, scale)] {
            const auto it = std::find_if(m_snips.begin(), m_snips.end(), [number](const Snip &s) { return s.number == number; });
            if (it == m_snips.end())
                return;
            if (it->note)
                return Notifications::instance()->setPicture(it->note, png);
            Note n;
            n.app = n.desktopEntry = QStringLiteral("labw10-snip");
            n.title = tr("Snip saved to clipboard");
            n.body = tr("Select here to mark up the image");
            n.picture = png;
            it->note = Notifications::instance()->post(n);
        });
    }, 1);
}

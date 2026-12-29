// SPDX-License-Identifier: GPL-2.0-or-later
#include "snips.h"
#include "clipboard.h"
#include "common/apps.h"
#include "common/pipes.h"
#include "notifications.h"

#include <QGuiApplication>
#include <QThreadPool>
#include <algorithm>
#include <memory>

Snips *Snips::instance()
{
    static auto *s = new Snips;
    return s;
}

// In a thread. Those that wait for a pipe do not hold up the others.
static Snips::Png made(const std::function<QByteArray()> &make)
{
    static QThreadPool pool;
    pool.setMaxThreadCount(4);
    const auto result = std::make_shared<std::promise<QByteArray>>();
    pool.start([result, make] { result->set_value(make()); });
    return result->get_future().share();
}

QList<uint> Snips::numbers() const
{
    QList<uint> all;
    for (const Snip &s : m_snips)
        all << s.number;
    return all;
}

void Snips::write(uint number, int pipe) const
{
    const auto it = std::find_if(m_snips.begin(), m_snips.end(), [number](const Snip &s) { return s.number == number; });
    made([pipe, png = it == m_snips.end() ? (number == m_copied ? m_copy : Png()) : it->png] {
        Pipes::write(pipe, png.valid() ? png.get() : QByteArray());
        return QByteArray();
    });
}

void Snips::copy(uint number, const Png &png)
{
    m_copy = png;
    const auto give = [png] { return png.get(); };
    if (std::exchange(m_copied, number) == number)
        Clipboard::instance()->change(give);
    else
        Clipboard::instance()->offer(give);
}

// The upper part of a snip, as large as a notification shows it
static QByteArray reduced(const QImage &picture, double own, double scale)
{
    if (picture.isNull())
        return {};
    static constexpr int wide = 362, high = 180; // as in Windows 10, at 100%
    const double width = qMin<double>(wide, picture.width() / own) * scale, factor = width / picture.width();
    QImage part = picture.copy(0, 0, picture.width(), qMin(picture.height(), int(high * scale / factor) + 1));
    part.setDevicePixelRatio(1);
    if (qRound(width) != part.width())
        part = part.scaled(qRound(width), qMax(1, qRound(part.height() * factor)), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return Pipes::png(part);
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
    m_snips.append({++m_last, 0, picture.devicePixelRatio(), made([picture] { return Pipes::png(picture); })});
    copy(m_last, m_snips.constLast().png);
    show(m_last, [picture] { return picture; }, picture.devicePixelRatio());
}

void Snips::change(uint number, int pipe)
{
    const auto it = std::find_if(m_snips.begin(), m_snips.end(), [number](const Snip &s) { return s.number == number; });
    const bool there = it != m_snips.end();
    const Png before = there ? it->png : number == m_copied ? m_copy : Png();
    const Png now = made([pipe, before] {
        const QByteArray png = Pipes::read(pipe);
        return Pipes::isWhole(png) ? png : before.valid() ? before.get() : QByteArray(); // The viewer has ended, or knows a newer one.
    });
    copy(number, now);
    if (!there)
        return;
    it->png = now;
    show(number, [now] { return QImage::fromData(now.get(), "png"); }, it->scale);
}

// Its notification, or the new state in the one that is there
void Snips::show(uint number, const std::function<QImage()> &picture, double scale)
{
    const int run = ++m_shown[number];
    made([this, number, run, picture, scale, dpr = qGuiApp->devicePixelRatio()] {
        const QByteArray png = reduced(picture(), scale, dpr);
        QMetaObject::invokeMethod(this, [this, number, run, png] {
            const auto it = std::find_if(m_snips.begin(), m_snips.end(), [number](const Snip &s) { return s.number == number; });
            if (it == m_snips.end())
                return void(m_shown.remove(number));
            if (run != m_shown.value(number) && it->note) // A newer state comes.
                return;
            if (it->note)
                return Notifications::instance()->setPicture(it->note, png);
            Note n;
            n.app = n.desktopEntry = QStringLiteral("labw10-snip");
            n.title = tr("Snip saved to clipboard");
            n.body = tr("Select here to mark up the image");
            n.picture = png;
            n.click = [number] { Apps::start({QStringLiteral("labw10-photos"), QStringLiteral("--snip"), QString::number(number)}); };
            it->note = Notifications::instance()->post(n);
        });
        return QByteArray();
    });
}

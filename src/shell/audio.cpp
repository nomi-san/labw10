// SPDX-License-Identifier: GPL-2.0-only
#include "audio.h"
#include "common/data.h"
#include "look.h"

#include <PulseAudioQt/Context>
#include <PulseAudioQt/Server>
#include <PulseAudioQt/Sink>
#include <QPainter>
#include <QWheelEvent>

using namespace PulseAudioQt;

Audio *Audio::instance()
{
    static auto *a = new Audio;
    return a;
}

Audio::Audio()
{
    Context *c = Context::instance();
    connect(c->server(), &Server::defaultSinkChanged, this, &Audio::pick);
    connect(c, &Context::sinkAdded, this, &Audio::pick);
    connect(c, &Context::sinkRemoved, this, [this] { QMetaObject::invokeMethod(this, &Audio::pick, Qt::QueuedConnection); });
    pick();
}

void Audio::pick()
{
    Sink *s = Context::instance()->server()->defaultSink();
    if (s != m_sink) {
        if (m_sink)
            disconnect(m_sink, nullptr, this, nullptr);
        m_sink = s;
        if (s) {
            connect(s, &Sink::volumeChanged, this, &Audio::changed);
            connect(s, &Sink::mutedChanged, this, &Audio::changed);
        }
    }
    Q_EMIT changed();
}

int Audio::percent() const { return m_sink ? qRound(100.0 * m_sink->volume() / normalVolume()) : 0; }
bool Audio::muted() const { return m_sink && m_sink->isMuted(); }

void Audio::setPercent(int percent)
{
    if (!m_sink)
        return;
    m_sink->setVolume(normalVolume() * qBound(0, percent, 100) / 100);
    if (percent > 0 && m_sink->isMuted())
        m_sink->setMuted(false);
}

void Audio::setMuted(bool on)
{
    if (m_sink)
        m_sink->setMuted(on);
}

QString Audio::icon() const
{
    if (!m_sink)
        return QStringLiteral("volume-none");
    if (muted())
        return QStringLiteral("volume-mute");
    const int v = percent();
    return QStringLiteral("volume-%1").arg(v == 0 ? 0 : v < 33 ? 1 : v < 66 ? 2 : 3);
}

// -------------------------------------------------------------------------------------------------

static constexpr int rowHeight = 44, sliderLeft = 60, sliderRight = 296;

VolumePanel::VolumePanel()
{
    setMouseTracking(true);
    connect(Audio::instance(), &Audio::changed, this, [this] { updateGeometry(); update(); });
}

QList<Sink *> VolumePanel::devices() const { return Context::instance()->sinks(); }
int VolumePanel::listHeight() const { return m_list ? int(devices().size()) * rowHeight + 40 : 0; }
QSize VolumePanel::sizeHint() const { return {360, 102 + listHeight()}; }

void VolumePanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Look::flyout);
    const qreal dpr = devicePixelRatioF();
    Audio *a = Audio::instance();
    QFont f = Labw10::uiFont();
    f.setPixelSize(15);
    p.setFont(f);

    if (m_list) {
        p.setPen(Look::dim);
        p.drawText(QRect(12, 0, width() - 24, 40), Qt::AlignVCenter | Qt::AlignLeft, tr("Select playback device"));
        const auto l = devices();
        for (int i = 0; i < l.size(); ++i) {
            const QRect r(0, 40 + i * rowHeight, width(), rowHeight);
            if (l[i] == a->output())
                p.fillRect(r, Labw10::accent().darker(140));
            if (r.contains(m_mouse))
                p.fillRect(r, QColor(255, 255, 255, 0x20));
            p.drawPixmap(16, r.y() + 14, Labw10::symbol(QStringLiteral("speaker"), 16, Qt::white, dpr));
            p.setPen(Qt::white);
            p.drawText(r.adjusted(46, -1, -12, -1), Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(l[i]->description(), Qt::ElideRight, width() - 58));
        }
    }

    const int top = listHeight();
    const QRect head(0, top, width(), 42);
    if (head.contains(m_mouse) && devices().size() > 0)
        p.fillRect(head, Look::over(Look::flyout, 0x18));
    p.setPen(Qt::white);
    p.drawText(head.adjusted(12, -1, -48, -1), Qt::AlignVCenter | Qt::AlignLeft,
               p.fontMetrics().elidedText(a->output() ? a->output()->description() : tr("No audio device"), Qt::ElideRight, width() - 60));
    if (devices().size() > 0)
        p.drawPixmap(width() - 32, top + 14, Labw10::symbol(m_list ? QStringLiteral("chevron-down") : QStringLiteral("chevron-up"), 12, Qt::white, dpr));

    const int y = top + 70;
    const QRect mute(6, y - 20, 40, 40);
    if (mute.contains(m_mouse))
        p.fillRect(mute, Look::over(Look::flyout, 0x20));
    const int v = a->percent();
    p.drawPixmap(16, y - 10, Labw10::symbol(!a->output() || a->muted() ? QStringLiteral("volume-mute") : QStringLiteral("volume-%1").arg(v == 0 ? 0 : v < 33 ? 1 : v < 66 ? 2 : 3), 20, Qt::white, dpr));
    if (!a->output())
        return;
    const int x = sliderLeft + (sliderRight - sliderLeft) * qMin(v, 100) / 100;
    const bool hot = m_drag || QRect(sliderLeft - 6, y - 20, sliderRight - sliderLeft + 12, 40).contains(m_mouse);
    const QColor accent = Labw10::accent().lighter(125);
    p.fillRect(sliderLeft, y - 1, sliderRight - sliderLeft, 2, QColor(0x8a, 0x8a, 0x8a));
    p.fillRect(sliderLeft, y - 1, x - sliderLeft, 2, accent);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(hot ? QColor(Qt::white) : accent);
    p.drawRoundedRect(QRectF(x - 4, y - 12, 8, 24), 4, 4);
    f = Labw10::uiFont(9, QFont::Light);
    f.setPixelSize(24);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRect(sliderRight + 4, y - 20, width() - sliderRight - 10, 38), Qt::AlignCenter, QString::number(v));
}

void VolumePanel::slideTo(int x) { Audio::instance()->setPercent(100 * (x - sliderLeft) / (sliderRight - sliderLeft)); }

void VolumePanel::mousePressEvent(QMouseEvent *e)
{
    const QPoint p = e->position().toPoint();
    const int top = listHeight();
    if (m_list && p.y() >= 40 && p.y() < top) {
        if (Sink *s = devices().value((p.y() - 40) / rowHeight))
            s->setDefault(true);
        m_list = false;
        updateGeometry();
    } else if (p.y() >= top && p.y() < top + 42) {
        m_list = !m_list && !devices().isEmpty();
        updateGeometry();
    } else if (p.y() > top + 42 && p.x() < 50) {
        Audio::instance()->setMuted(!Audio::instance()->muted());
    } else if (p.y() > top + 42 && p.x() < sliderRight + 8) {
        m_drag = true;
        slideTo(p.x());
    }
    update();
}

void VolumePanel::mouseMoveEvent(QMouseEvent *e)
{
    m_mouse = e->position().toPoint();
    if (m_drag)
        slideTo(m_mouse.x());
    update();
}

void VolumePanel::wheelEvent(QWheelEvent *e) { Audio::instance()->setPercent(Audio::instance()->percent() + (e->angleDelta().y() > 0 ? 2 : -2)); }

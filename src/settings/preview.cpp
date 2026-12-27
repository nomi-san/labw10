// SPDX-License-Identifier: GPL-2.0-or-later
#include "preview.h"
#include "common/data.h"
#include "common/ui.h"
#include "pictures.h"
#include "store.h"

#include <QDateTime>
#include <QLocale>
#include <QPainter>
#include <QScreen>

static constexpr int longSide = 328, bar = 12;

static void draw(QWidget *w, QPainter &p, const QPixmap &picture)
{
    if (picture.isNull())
        p.fillRect(w->rect(), Ui::theme().side);
    else
        p.drawPixmap(0, 0, picture);
}

DesktopPreview::DesktopPreview(bool withWindow) : m_withWindow(withWindow)
{
    setAccessibleName(tr("Desktop preview"));
    connect(Pictures::instance(), &Pictures::arrived, this, qOverload<>(&QWidget::update));
}

QSize DesktopPreview::sizeHint() const { return screen()->size().scaled(longSide, longSide, Qt::KeepAspectRatio) + QSize(0, screen()->size().width() * 9 == screen()->size().height() * 16); }

void DesktopPreview::show(const Backdrop::Scene &scene)
{
    m_scene = scene;
    m_new = true;
    update();
}

void DesktopPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    const QSize want = (QSizeF(size()) * dpr).toSize();
    if (m_new || m_picture.size() != want) {
        const QSize desk = (QSizeF(screen()->size()) * screen()->devicePixelRatio()).toSize();
        Backdrop::Scene s = m_scene;
        if (s.fit == Backdrop::Span) // one screen shows no more than a filled one
            s.fit = Backdrop::Fill;
        if (const QPixmap now = Pictures::instance()->of(s, desk, want); !now.isNull()) {
            m_picture = now;
            m_picture.setDevicePixelRatio(dpr);
            m_new = false;
        }
    }
    draw(this, p, m_picture);

    // The taskbar and the start menu, drawn as in Windows
    const QColor accent = Ui::accent(), dark = Store::isOn(QStringLiteral("accentOnTaskbar"), false) ? Ui::accent(-1) : QColor(Qt::black), text(0xcc, 0xcc, 0xcc);
    const int floor = height() - bar, top = floor - 120;
    p.fillRect(0, floor, width(), bar, dark);
    p.setClipRect(0, top, 157, 120);
    p.fillRect(0, top, 157, 120, dark);
    p.fillRect(6, top + 28, 30, 2, text);
    for (int i = 0; i < 8; ++i) {
        p.fillRect(6, top + 33 + 11 * i, 10, 10, accent);
        p.fillRect(18, top + 37 + 11 * i, i == 6 ? 10 : 17, 2, text);
    }
    p.fillRect(76, top + 28, 30, 2, text);
    const QRect big(76, top + 34, 49, 50);
    for (const QRect &r : {big, QRect(126, top + 34, 24, 25), QRect(126, top + 60, 24, 24), QRect(76, top + 85, 12, 12), QRect(89, top + 85, 11, 12), QRect(76, top + 98, 12, 12), QRect(89, top + 98, 11, 12),
                           QRect(101, top + 85, 49, 25), QRect(76, top + 111, 49, 25), QRect(126, top + 111, 24, 25)})
        p.fillRect(r, accent);
    p.setPen(Labw10::wantsWhite(accent) ? Qt::white : Qt::black);
    p.setFont(Ui::font(Ui::body));
    p.drawText(big.adjusted(0, -1, 0, 0), Qt::AlignCenter, QStringLiteral("Aa"));
    p.setClipping(false);

    if (!m_withWindow)
        return;
    const QRect w(QPoint(qRound((width() - 115) / 2.0 + 80), qRound((floor - 105) / 2.0)), QSize(115, 105));
    p.fillRect(w, accent);
    p.fillRect(w.adjusted(1, 1, -1, -1), Ui::theme().window);
    const bool title = Store::isOn(QStringLiteral("accentOnTitles"), false);
    if (title)
        p.fillRect(w.x() + 1, w.y() + 1, w.width() - 2, 14, accent);
    p.fillRect(w.x() + 9, w.y() + 7, 25, 2, title && Labw10::wantsWhite(accent) ? QColor(Qt::white) : Ui::ink(100));
    p.setPen(Ui::ink(100));
    p.setFont(Ui::font(Ui::small));
    Ui::line(p, w.topLeft() + QPointF(9, 19), tr("Sample Text"));
}

LockPreview::LockPreview()
{
    setAccessibleName(tr("Lock screen preview"));
    connect(Pictures::instance(), &Pictures::arrived, this, qOverload<>(&QWidget::update));
}

void LockPreview::show(const QString &file)
{
    if (std::exchange(m_file, file) == file && !m_picture.isNull())
        return;
    m_new = true;
    update();
}

void LockPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    const QSize want = (QSizeF(size()) * dpr).toSize();
    if (m_new || m_picture.size() != want)
        if (const QPixmap now = Pictures::instance()->of({m_file, Backdrop::Fill, QColor(0x00, 0x4e, 0x8c)}, want, want); !now.isNull()) {
            m_picture = now;
            m_picture.setDevicePixelRatio(dpr);
            m_new = false;
        }
    draw(this, p, m_picture);
    const QDateTime now = QDateTime::currentDateTime();
    p.setPen(Qt::white);
    p.setFont(Ui::font(48, QFont::Light));
    p.drawText(QPointF(9, 161), Labw10::lockTime(now));
    p.setFont(Ui::font(14, 350));
    p.drawText(QPointF(12, 188), QLocale().toString(now.date(), QStringLiteral("dddd, MMMM d")));
}

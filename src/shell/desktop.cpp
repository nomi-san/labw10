// SPDX-License-Identifier: GPL-2.0-or-later
#include "desktop.h"
#include "common/data.h"
#include "look.h"

#include <QDir>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QWindow>

using W = LayerShellQt::Window;

Wallpaper::Wallpaper(QScreen *screen)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setWindowFlag(Qt::WindowTransparentForInput);
    setScreen(screen);
    resize(screen->size());
    auto *ls = Look::panel(this, QStringLiteral("labw10-wallpaper"), W::LayerBackground,
                           W::Anchors(W::AnchorTop | W::AnchorBottom | W::AnchorLeft | W::AnchorRight), -1);
    Q_UNUSED(ls)
    windowHandle()->setScreen(screen);
    reload();
}

void Wallpaper::reload()
{
    QString file = Labw10::settings().value(QStringLiteral("wallpaper")).toString();
    if (file.startsWith(u"~/"))
        file.replace(0, 1, QDir::homePath());
    m_image = QImage(file.isEmpty() ? Labw10::dataPath(QStringLiteral("wallpaper.jpg")) : file);
    m_scaled = {};
    update();
}

void Wallpaper::resizeEvent(QResizeEvent *) { m_scaled = {}; }

void Wallpaper::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (m_image.isNull()) {
        p.fillRect(rect(), QColor(0x00, 0x4e, 0x8c)); // plain Windows blue
        return;
    }
    if (m_scaled.isNull()) { // fill the screen and cut off what does not fit
        const QSize want = size() * devicePixelRatioF();
        QImage i = m_image.scaled(want, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        m_scaled = QPixmap::fromImage(i.copy(QRect(QPoint((i.width() - want.width()) / 2, (i.height() - want.height()) / 2), want)));
        m_scaled.setDevicePixelRatio(devicePixelRatioF());
    }
    p.drawPixmap(0, 0, m_scaled);
}

Watermark::Watermark(QScreen *screen)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::WindowTransparentForInput);
    setFixedSize(480, 90);
    setScreen(screen);
    auto *ls = Look::panel(this, QStringLiteral("labw10-watermark"), W::LayerOverlay, W::Anchors(W::AnchorBottom | W::AnchorRight), 0);
    Q_UNUSED(ls)
    windowHandle()->setScreen(screen);
    reload();
}

void Watermark::reload()
{
    const QString mode = Labw10::settings().value(QStringLiteral("watermark"), QStringLiteral("off")).toString().toLower();
    const QString what = mode == u"windows" ? QStringLiteral("Windows") : mode == u"linux" ? QStringLiteral("Linux") : QString();
    m_title = QStringLiteral("Activate ") + what;
    m_text = QStringLiteral("Go to Settings to activate %1.").arg(what);
    setVisible(!what.isEmpty());
    update();
}

void Watermark::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QFont large = Labw10::uiFont(), small = large;
    large.setPixelSize(20);
    small.setPixelSize(15);
    // The longer line ends 56 px from the edge of the screen. The lines stand 60 and 39 px above the taskbar.
    const int x = width() - 56 - qMax(QFontMetrics(large).horizontalAdvance(m_title), QFontMetrics(small).horizontalAdvance(m_text));
    // Drawn twice, a pixel apart, so that it stays readable on white windows too.
    for (const QColor &c : {QColor(0, 0, 0, 0x30), QColor(0xff, 0xff, 0xff, 0x8c)}) {
        const int o = c.red() ? 0 : 1;
        p.setPen(c);
        p.setFont(large);
        p.drawText(x + o, height() - 60 + o, m_title);
        p.setFont(small);
        p.drawText(x + o, height() - 39 + o, m_text);
    }
}

// SPDX-License-Identifier: GPL-2.0-only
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
    setFixedSize(390, 80);
    setScreen(screen);
    auto *ls = Look::panel(this, QStringLiteral("labw10-watermark"), W::LayerOverlay, W::Anchors(W::AnchorBottom | W::AnchorRight), 0);
    ls->setMargins({0, 0, 0, 8});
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
    p.setPen(QColor(0xff, 0xff, 0xff, 0x80));
    // Drawn twice, a pixel apart, so that it stays readable on white windows too.
    for (const QColor &c : {QColor(0, 0, 0, 0x38), QColor(0xc8, 0xc8, 0xc8, 0x90)}) {
        const QPoint o = c.red() ? QPoint(0, 0) : QPoint(1, 1);
        p.setPen(c);
        p.setFont(Labw10::uiFont(15));
        p.drawText(rect().adjusted(24, 6, 0, 0).translated(o), Qt::AlignLeft | Qt::AlignTop, m_title);
        p.setFont(Labw10::uiFont(10.5));
        p.drawText(rect().adjusted(24, 34, 0, 0).translated(o), Qt::AlignLeft | Qt::AlignTop, m_text);
    }
}

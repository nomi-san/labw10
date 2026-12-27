// SPDX-License-Identifier: GPL-2.0-or-later
#include "dragpicture.h"
#include "common/data.h"

#include <QBackingStore>
#include <QDrag>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

// The box with the words: where it is, seen from the pointer, and how long the name in it can be
constexpr int boxLeft = 10, boxTop = 5, boxHeight = 23, longest = 260, wide = 400;

static DragPicture *theOne = nullptr;
DragPicture *DragPicture::current() { return theOne; }

// As in Windows, the picture is a little transparent. A large one covers only what is near the pointer, and fades towards its edges.
DragPicture::DragPicture(const QList<Icon> &icons, qreal scale, QDrag *drag)
{
    constexpr int reach = 300;
    QRectF all;
    for (const Icon &i : icons)
        all |= QRectF(i.at, i.picture.deviceIndependentSize());
    const QRect shown = all.toAlignedRect() & QRect(-reach, -reach, 2 * reach, 2 * reach), whole = shown | QRect(-wide, 0, 2 * wide, 2 * (boxTop + boxHeight));
    m_pointer = -whole.topLeft();
    m_size = whole.size();
    m_icons = QImage((QSizeF(m_size) * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
    m_icons.setDevicePixelRatio(scale);
    m_icons.fill(Qt::transparent);
    QPainter p(&m_icons);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.translate(m_pointer);
    p.setClipRect(shown);
    for (const Icon &i : icons)
        p.drawImage(i.at, i.picture);
    p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    p.fillRect(shown, QColor(0, 0, 0, 191));
    if (shown.width() > reach || shown.height() > reach)
        for (const bool across : {true, false}) {
            const double begin = across ? shown.left() : shown.top(), end = across ? shown.right() + 1 : shown.bottom() + 1;
            QLinearGradient fade(across ? QPointF(begin, 0) : QPointF(0, begin), across ? QPointF(end, 0) : QPointF(0, end));
            fade.setColorAt(0, begin < 0 ? Qt::transparent : Qt::black);
            fade.setColorAt(qBound(0.0, -begin / (end - begin), 1.0), Qt::black);
            fade.setColorAt(1, end > 0 ? Qt::transparent : Qt::black);
            p.fillRect(shown, fade);
        }
    p.end();
    drag->setPixmap(QPixmap::fromImage(m_icons));
    drag->setHotSpot(m_pointer);
    connect(drag, &QDrag::actionChanged, this, [this](Qt::DropAction a) {
        m_elsewhere = a == Qt::CopyAction ? Copy : a == Qt::LinkAction ? Link : a == Qt::IgnoreAction ? No : Move;
        if (!m_here)
            show(m_elsewhere);
    });
    theOne = this;
}

DragPicture::~DragPicture()
{
    theOne = nullptr;
    if (m_window)
        m_window->removeEventFilter(this);
}

void DragPicture::say(Sign sign, const QString &words, const QString &name, int room)
{
    m_here = true;
    show(sign, words, name, room);
}

void DragPicture::leave()
{
    m_here = false;
    show(m_elsewhere);
}

void DragPicture::show(Sign sign, const QString &words, const QString &name, int room)
{
    if (!m_window)
        for (QWindow *w : QGuiApplication::allWindows())
            if (w->inherits("QShapedPixmapWindow") && w->isVisible()) {
                m_window = w;
                w->installEventFilter(this);
            }
    room = qMin(room, wide);
    if (m_sign == sign && m_words == words && m_name == name && m_room == room)
        return;
    m_sign = sign;
    m_words = words;
    m_name = name;
    m_room = room;
    if (m_window)
        m_window->requestUpdate();
}

bool DragPicture::eventFilter(QObject *o, QEvent *e)
{
    if (o != m_window || (e->type() != QEvent::Paint && e->type() != QEvent::UpdateRequest) || !m_window->handle())
        return false;
    const QRect all(QPoint(), m_window->size());
    if (!m_store)
        m_store = std::make_unique<QBackingStore>(m_window);
    if (m_store->size() != all.size())
        m_store->resize(all.size());
    m_store->beginPaint(all);
    {
        QPainter p(m_store->paintDevice());
        paint(p);
    }
    m_store->endPaint();
    m_store->flush(all);
    return true;
}

// Own drawings that look like those of Windows, in a square of 20 pixels
static void drawSign(QPainter &p, const QPoint &corner, DragPicture::Sign sign)
{
    const QColor blue(0x00, 0x33, 0xcc), red(0xcc, 0x00, 0x00);
    p.save();
    p.translate(corner);
    p.setRenderHint(QPainter::Antialiasing);
    const auto strokes = [&p](const QPainterPath &path, const QColor &color) { // with a light and a dark rim
        for (const auto &[width, c] : {std::pair(5.6, QColor(0x30, 0x30, 0x30, 150)), std::pair(4.0, QColor(Qt::white)), std::pair(1.9, color)})
            p.strokePath(path, QPen(c, width, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    };
    QPainterPath path;
    switch (sign) {
    case DragPicture::Copy:
        p.fillRect(8, 4, 4, 12, Qt::white);
        p.fillRect(4, 8, 12, 4, Qt::white);
        p.fillRect(9, 5, 2, 10, blue);
        p.fillRect(5, 9, 10, 2, blue);
        break;
    case DragPicture::Move:
        path.moveTo(4, 10);
        path.lineTo(15, 10);
        path.moveTo(10.5, 5);
        path.lineTo(15.5, 10);
        path.lineTo(10.5, 15);
        strokes(path, blue);
        break;
    case DragPicture::Link:
        path.moveTo(14.2, 15);
        path.cubicTo(6.5, 16.5, 5.5, 10.5, 10.5, 7.5);
        strokes(path, blue);
        path = {};
        path.addPolygon(QPolygonF({{7.8, 5}, {13.5, 5}, {13.5, 10.7}, {7.8, 5}}));
        p.strokePath(path, QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(path, blue);
        break;
    case DragPicture::No:
        path.addEllipse(QPointF(10, 10), 5.5, 5.5);
        path.moveTo(6.3, 6.3);
        path.lineTo(13.7, 13.7);
        strokes(path, red);
        break;
    default:
        break;
    }
    p.restore();
}

void DragPicture::paint(QPainter &p) const
{
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QPoint(), m_icons);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    if (m_sign == Nothing)
        return;
    if (m_words.isEmpty()) // Only the program that is there knows more.
        return drawSign(p, m_pointer + QPoint(boxLeft + 1, boxTop + 1), m_sign);

    QFont font = Labw10::uiFont();
    font.setPixelSize(12);
    p.setFont(font);
    const QFontMetrics metrics(font);
    const QString name = metrics.elidedText(m_name, Qt::ElideRight, longest);
    const qsizetype gap = m_words.indexOf(u"%1");
    const QList<std::pair<QString, QColor>> parts{{m_words.left(gap), QColor(0x00, 0x00, 0x66)}, {gap < 0 ? QString() : name, QColor(0x00, 0x33, 0xcc)}, {gap < 0 ? QString() : m_words.mid(gap + 2), QColor(0x00, 0x00, 0x66)}};
    int width = 23 + 6;
    for (const auto &part : parts)
        width += metrics.horizontalAdvance(part.first);
    // At the edge of the screen it goes to the left, and then lies below the arrow of the pointer.
    const int left = qMax(-wide, qMin(boxLeft, m_room - width));
    const QRect box(m_pointer + QPoint(left, left < boxLeft ? boxTop + 19 : boxTop), QSize(width, boxHeight));
    p.fillRect(box, QColor(0x76, 0x76, 0x76));
    p.fillRect(box.adjusted(1, 1, -1, -1), Qt::white);
    drawSign(p, box.topLeft() + QPoint(1, 1), m_sign);
    int x = box.left() + 23;
    for (const auto &[text, color] : parts) {
        p.setPen(color);
        p.drawText(x, box.top() + 16, text);
        x += metrics.horizontalAdvance(text);
    }
}

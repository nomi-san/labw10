// SPDX-License-Identifier: GPL-2.0-or-later
#include "lockwindow.h"
#include "common/battery.h"
#include "common/data.h"
#include "lockscreen.h"

#include <QDateTime>
#include <QEasingCurve>
#include <QInputMethodEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTextLayout>
#include <QTimer>
#include <QtMath>

using L = LockScreen;
enum { Sheet = -1, Question = -2 }; // the boxes around the entries of the open menu and around the question before shutting down

// The clock page by the width of the screen: the size of the time and the date, the distance of both from the left edge and of
// their lines from the bottom, and the same for the symbols on the right.
struct ClockLook { int from, time, date, left; qreal timeUp, dateUp; int symbol, symbolUp, symbolGap; };
static constexpr ClockLook clockLooks[] = {
    {1921, 156, 64, 72, 268.8, 187.9, 24, 96, 32},
    {1367, 128, 56, 36, 185, 111.6, 24, 60, 32},
    {601, 96, 46, 24, 140.4, 78.4, 16, 40, 28},
    {0, 72, 24, 24, 112, 72, 0, 0, 0},
};

// The black layer in front of the picture. With this one, white text can be read on every part of any picture.
static constexpr qreal clockDark = 0.2, signInDark = 0.55;

// The sign-in page, measured from the top of the round picture of the user
static constexpr int faceSize = 192, middleTop = 286, boxTop = 294, capsTop = 338, signInTo = 28, boxWidth = 296, boxHeight = 36, cornerSize = 48;
static constexpr qreal nameLine = 253.6;
// The list of users at the lower left: where it starts, how high a row is, and the round pictures in it
static constexpr int listLeft = 24, listBottom = 28, listTop = 36, rowHeight = 56, smallFace = 48;
static constexpr int okWidth = 120, buttonHeight = 33, entryHeight = 40, questionWidth = 346;

static QFont font(int pixels, int weight = QFont::Normal)
{
    QFont f = Labw10::uiFont(9, weight);
    f.setPixelSize(pixels);
    // Windows draws this kind of page with free spacing between letters. These two come closest to it.
    f.setHintingPreference(pixels >= 40 ? QFont::PreferNoHinting : QFont::PreferVerticalHinting);
    return f;
}
static qreal widthOf(const QFont &f, const QString &text) { return QFontMetricsF(f).horizontalAdvance(text); }
// Large text starts at x with its ink, without the usual space in front of the first letter. middle centres the ink.
static void headline(QPainter &p, const QFont &f, qreal x, qreal line, bool middle, const QString &text)
{
    if (text.isEmpty())
        return;
    const QFontMetricsF m(f);
    const qreal before = m.leftBearing(text.front()), after = m.rightBearing(text.back());
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QPointF(x - before - (middle ? (m.horizontalAdvance(text) - before - after) / 2 : 0), line), text);
}
static QColor white(int alpha) { return QColor(0xff, 0xff, 0xff, alpha); }

// Text in lines of 20 px. Returns the height. middle centres the lines, otherwise x is where they start.
static int paragraph(QPainter *p, const QFont &f, qreal x, qreal y, int width, bool middle, const QString &text)
{
    QTextLayout layout(text, f);
    int lines = 0;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine(), ++lines) {
        line.setLineWidth(width);
        if (!p)
            continue;
        const QString part = text.mid(line.textStart(), line.textLength()).trimmed();
        p->setFont(f);
        p->drawText(QPointF(middle ? x - widthOf(f, part) / 2 : x, y + 16.2 + lines * 20), part);
    }
    layout.endLayout();
    return lines * 20;
}

// ------------------------------------------------------------------------------------------------- where things are

int LockWindow::top() const
{
    const int h = height();
    return qMax(12, h > width() ? qRound((h * 0.8 - 542) / 2) + 36 : (h - 600) / 2 + 72);
}

QList<int> LockWindow::items() const
{
    QList<int> l;
    if (this != m_lock->main() || !m_lock->isOpen())
        return l;
    if (m_lock->question())
        l << L::Anyway;
    for (int i = 0; i < entries().size(); ++i)
        l << (m_lock->menu() == L::PowerMenu ? L::Choices : L::Desktops) + i;
    if (!m_lock->choices().isEmpty())
        l << L::Power;
    if (m_lock->state() != L::Checking && !m_lock->desktops().isEmpty())
        l << L::Switch;
    if (m_lock->state() != L::Checking && m_lock->users().size() > 1)
        for (int i = 0; i < usersShown(); ++i)
            l << L::Users + firstUser() + i;
    if (m_lock->state() == L::Telling)
        l << L::Ok;
    if (m_lock->state() == L::Typing) {
        if (m_lock->secret().length())
            l << L::Eye;
        l << L::Submit << L::Field;
    }
    return l;
}

// With more users than there is room for, the list moves along with the selected one.
int LockWindow::usersShown() const { return qBound(1, (height() - listTop - listBottom) / rowHeight, int(m_lock->users().size())); }
int LockWindow::firstUser() const { return qBound(0, m_lock->user() - usersShown() / 2, int(m_lock->users().size()) - usersShown()); }

QStringList LockWindow::entries() const
{
    QStringList l;
    if (m_lock->menu() == L::PowerMenu)
        for (const L::Choice &c : m_lock->choices())
            l << c.text;
    else if (m_lock->menu() == L::DesktopMenu)
        for (const Desktop &d : m_lock->desktops())
            l << d.name;
    return l;
}

QRectF LockWindow::rectOf(int item) const
{
    const qreal mid = width() / 2.0, left = mid - boxWidth / 2.0;
    const int y = top() + boxTop;
    const QRectF power(width() - (height() > width() ? 12 : 24) - cornerSize, height() - 22 - cornerSize, cornerSize, cornerSize);
    const QRectF desktop = power.translated(m_lock->choices().isEmpty() ? 0 : -cornerSize, 0);
    // Menus are centred above their button, as far as the edge of the screen allows
    const auto above = [&](const QRectF &button, qreal w, qreal h) { return QRectF(qMin(qRound(button.center().x() - w / 2), width() - int(w)), button.top() - 4 - h, w, h); };
    switch (item) {
    case L::Field: return {left, qreal(y), boxWidth, boxHeight};
    case L::Submit: return {left + boxWidth - 33, y + 2.0, 31, 32};
    case L::Eye: return {left + boxWidth - 67, y + 2.0, 34, 32};
    case L::Ok: return {mid - okWidth / 2.0, qreal(top() + middleTop + paragraph(nullptr, font(15), 0, 0, width() / 2 - 24, true, m_lock->message()) + 28), okWidth, buttonHeight};
    case L::Power: return power;
    case L::Switch: return desktop;
    case Sheet: {
        const QStringList texts = entries();
        qreal w = 0;
        for (const QString &text : texts)
            w = qMax(w, widthOf(font(14), text));
        return above(m_lock->menu() == L::PowerMenu ? power : desktop, qCeil(w) + 26, entryHeight * texts.size() + 10);
    }
    case Question:
        return above(power, questionWidth, 75 + paragraph(nullptr, font(15), 0, 0, questionWidth - 26, false, m_lock->question()->warning));
    case L::Anyway: {
        const QRectF r = rectOf(Question);
        const int w = qCeil(widthOf(font(15), m_lock->question()->anyway)) + 20;
        return {r.right() - 13 - w, r.bottom() - 13 - buttonHeight, qreal(w), buttonHeight};
    }
    default:
        if (item >= L::Users) {
            qreal w = 0;
            for (const User &u : m_lock->users())
                w = qMax(w, widthOf(font(15), u.fullName));
            const int row = item - L::Users - firstUser();
            return {listLeft, qreal(height() - listBottom - rowHeight * (usersShown() - row)), qMin(qCeil(w) + 84.0, width() / 4 - 40.0), rowHeight};
        }
        if (item >= L::Choices) {
            const QRectF r = rectOf(Sheet);
            return {r.x() + 1, r.y() + 5 + entryHeight * (item - (item >= L::Desktops ? L::Desktops : L::Choices)), r.width() - 2, entryHeight};
        }
        return {};
    }
}

int LockWindow::itemAt(const QPointF &p) const
{
    for (int i : items())
        if (rectOf(i).contains(p))
            return i;
    return L::Nothing;
}

void LockWindow::updateMiddle() { update(QRect(width() / 2 - 210, top() + middleTop - 4, 420, capsTop - middleTop + 32 + (m_lock->desktops().isEmpty() ? 0 : signInTo))); }

// ------------------------------------------------------------------------------------------------- input

bool LockWindow::event(QEvent *e)
{
    if (e->type() == QEvent::InputMethodQuery) { // for letters that take several keys, such as accents
        auto *q = static_cast<QInputMethodQueryEvent *>(e);
        if (q->queries() & Qt::ImEnabled)
            q->setValue(Qt::ImEnabled, true);
        if (q->queries() & Qt::ImHints)
            q->setValue(Qt::ImHints, int(Qt::ImhSensitiveData | Qt::ImhHiddenText | Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText));
        q->accept();
        return true;
    }
    if (e->type() == QEvent::InputMethod) {
        const QString text = static_cast<QInputMethodEvent *>(e)->commitString();
        if (!text.isEmpty()) {
            m_lock->open();
            m_lock->insert(text);
        }
        return true;
    }
    if (e->type() == QEvent::DevicePixelRatioChange || (e->type() == QEvent::Leave && std::exchange(m_hover, 0)))
        update();
    return QRasterWindow::event(e);
}

void LockWindow::keyPressEvent(QKeyEvent *e) { m_lock->key(e); }
void LockWindow::wheelEvent(QWheelEvent *) { m_lock->open(); }

void LockWindow::mouseMoveEvent(QMouseEvent *e)
{
    m_lock->busy();
    const int now = itemAt(e->position());
    if (std::exchange(m_hover, now) == now)
        return;
    setCursor(now == L::Field ? Qt::IBeamCursor : Qt::ArrowCursor);
    update();
}

void LockWindow::mousePressEvent(QMouseEvent *e)
{
    if (this != m_lock->main())
        m_lock->moveTo(this);
    mouseMoveEvent(e);
    m_down = m_hover;
    if (m_lock->isOpen() && !m_down)
        m_lock->dismissMenu();
    update();
}

void LockWindow::mouseReleaseEvent(QMouseEvent *e)
{
    const int down = std::exchange(m_down, 0);
    if (!m_lock->isOpen())
        m_lock->open();
    else if (down && down == itemAt(e->position()))
        m_lock->activate(down);
    update();
}

// ------------------------------------------------------------------------------------------------- drawing

// Makes sure that kept holds the picture in this size, in the pixels of the screen. What does not fit is cut off.
static const QPixmap &fitted(QPixmap &kept, const QImage &picture, const QSize &size, qreal dpr)
{
    if (kept.size() != size && !size.isEmpty()) {
        const QImage i = picture.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        kept = QPixmap::fromImage(i.copy(QRect(QPoint((i.width() - size.width()) / 2, (i.height() - size.height()) / 2), size)));
    }
    kept.setDevicePixelRatio(dpr);
    return kept;
}

void LockWindow::resizeEvent(QResizeEvent *) { update(); }

void LockWindow::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setClipRegion(e->region());
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    const qreal progress = m_lock->progress();
    paintPicture(p, progress);
    if (this == m_lock->main()) {
        if (!m_lock->isOpen() || progress < 0.5)
            paintClock(p);
        if (m_lock->isOpen()) {
            p.setOpacity(progress);
            paintUser(p);
            if (m_lock->users().size() > 1)
                paintUsers(p);
            paintMiddle(p);
            paintCorner(p);
        }
    }
    p.end();
    m_lock->painted();
    if (m_lock->blurs() && m_blurred.size() != size() * devicePixelRatio()) // ready before somebody needs it
        QTimer::singleShot(150, this, &LockWindow::prepareBlur);
}

// Three passes of a moving average look like a soft lens.
static QImage blurred(QImage i, int radius)
{
    for (int pass = 0; pass < 6; ++pass) { // one along the rows, one along the columns, and so on
        QImage out(i.size(), i.format());
        const bool rows = pass % 2;
        const int lines = rows ? i.height() : i.width(), length = rows ? i.width() : i.height();
        const qsizetype pitch = i.bytesPerLine() / 4, next = rows ? 1 : pitch;
        for (int l = 0; l < lines; ++l) {
            const QRgb *from = reinterpret_cast<const QRgb *>(i.constBits()) + (rows ? l * pitch : l);
            QRgb *to = reinterpret_cast<QRgb *>(out.bits()) + (rows ? l * pitch : l);
            const auto at = [&](int k) { return from[qBound(0, k, length - 1) * next]; };
            int red = 0, green = 0, blue = 0;
            const auto count = [&](QRgb c, int sign) { red += sign * qRed(c); green += sign * qGreen(c); blue += sign * qBlue(c); };
            for (int k = -radius; k <= radius; ++k)
                count(at(k), 1);
            const int n = 2 * radius + 1;
            for (int k = 0; k < length; ++k) {
                to[k * next] = qRgb(red / n, green / n, blue / n);
                count(at(k + radius + 1), 1);
                count(at(k - radius), -1);
            }
        }
        i = out;
    }
    return i;
}

// The picture of the sign-in page. It is blurred in a small copy, which looks the same and takes much less time.
void LockWindow::prepareBlur()
{
    const QSize pixels = size() * devicePixelRatio();
    if (m_lock->picture().isNull() || m_blurred.size() == pixels || pixels.isEmpty())
        return;
    const QSize small = pixels / (8 * devicePixelRatio());
    QImage i = m_lock->picture().scaled(small * 1.02, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    i = i.copy(QRect(QPoint((i.width() - small.width()) / 2, (i.height() - small.height()) / 2), small));
    m_blurred = QPixmap::fromImage(blurred(i, 3).scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    m_blurred.setDevicePixelRatio(devicePixelRatio());
}

// On the way to the sign-in page the picture becomes blurred and darker, so that everything in front of it is easy to read.
// Or a plain colour takes its place there, if the user wants that.
void LockWindow::paintPicture(QPainter &p, qreal progress)
{
    const QRect all(QPoint(), size());
    if (m_lock->picture().isNull()) {
        p.fillRect(all, QColor(0x00, 0x4e, 0x8c));
    } else {
        const qreal soft = m_lock->blurs() ? progress : 0;
        if (soft < 1)
            p.drawPixmap(0, 0, fitted(m_still, m_lock->picture(), size() * devicePixelRatio(), devicePixelRatio()));
        if (soft > 0) {
            prepareBlur();
            p.setOpacity(soft);
            p.drawPixmap(0, 0, m_blurred);
            p.setOpacity(1);
        }
    }
    const bool plain = !m_lock->pictureOnSignIn();
    p.fillRect(all, QColor(0, 0, 0, qRound(255 * (plain ? clockDark : clockDark + (signInDark - clockDark) * progress))));
    if (plain) {
        p.setOpacity(progress);
        p.fillRect(all, Labw10::accent(-1));
        p.setOpacity(1);
    }
}

void LockWindow::paintNetwork(QPainter &p, const QPointF &at, int size)
{
    const auto draw = [&](const QString &name, qreal opacity) {
        const qreal before = p.opacity();
        p.setOpacity(before * opacity);
        p.drawPixmap(at, Labw10::symbol(name, size, Qt::white, devicePixelRatio()));
        p.setOpacity(before);
    };
    switch (m_lock->network().kind()) {
    case NetworkState::Unknown: break;
    case NetworkState::Offline: draw(QStringLiteral("no-network"), 1); break;
    case NetworkState::Cable: draw(QStringLiteral("ethernet"), 1); break;
    case NetworkState::Wifi:
        draw(QStringLiteral("wifi-4"), 0.5);
        draw(QStringLiteral("wifi-%1").arg(m_lock->network().bars()), 1);
    }
}

void LockWindow::paintClock(QPainter &p)
{
    const ClockLook &l = *std::find_if(std::begin(clockLooks), std::end(clockLooks), [this](const ClockLook &c) { return width() >= c.from; });
    // it leaves upwards when the sign-in page comes, and fades in when it comes back
    const qreal bottom = height() * (1 - (m_lock->isOpen() ? QEasingCurve(QEasingCurve::InCubic).valueForProgress(m_lock->progress() * 2) : 0));
    p.setOpacity(m_lock->clockProgress());
    const QDateTime now = QDateTime::currentDateTime();
    headline(p, font(l.time, QFont::Light), l.left, bottom - l.timeUp, false, Labw10::lockTime(now));
    headline(p, font(l.date, 350), l.left, bottom - l.dateUp, false, QLocale().toString(now.date(), QStringLiteral("dddd, MMMM d")));
    if (l.symbol) {
        qreal x = width() - l.left - l.symbol;
        if (const Battery *b = Battery::instance(); b->present()) {
            p.drawPixmap(QPointF(x, bottom - l.symbolUp), Labw10::symbol(b->symbol(), l.symbol, Qt::white, devicePixelRatio()));
            x -= l.symbol + l.symbolGap;
        }
        paintNetwork(p, QPointF(x, bottom - l.symbolUp), l.symbol);
    }
    p.setOpacity(1);
}

// The round picture of a user, or a grey one with a symbol. kept is what was drawn for this user before.
void LockWindow::paintFace(QPainter &p, const QRectF &circle, int user, QPixmap &kept)
{
    const qreal dpr = devicePixelRatio();
    const QImage &face = m_lock->users()[user].face;
    p.setPen(Qt::NoPen);
    if (!face.isNull()) {
        p.save();
        p.translate(circle.topLeft());
        p.setBrush(fitted(kept, face, circle.size().toSize() * dpr, dpr));
        p.drawEllipse(QRectF(QPointF(), circle.size()));
        p.restore();
        return;
    }
    const qreal part = circle.width() / faceSize;
    const int symbol = qRound(100 * part);
    p.setBrush(QColor(0xdd, 0xdd, 0xdd, 0xb3));
    p.drawEllipse(circle);
    p.drawPixmap(QPointF(circle.center().x() - symbol / 2.0, circle.y() + 46 * part), Labw10::symbol(QStringLiteral("user"), symbol, QColor(0x40, 0x40, 0x40), dpr));
}

void LockWindow::paintUser(QPainter &p)
{
    const qreal mid = width() / 2.0;
    if (std::exchange(m_faceOf, m_lock->user()) != m_lock->user())
        m_face = {};
    paintFace(p, QRectF(mid - faceSize / 2.0, top(), faceSize, faceSize), m_lock->user(), m_face);
    const QFont f = font(46, QFont::Light);
    const QString name = QFontMetricsF(f).elidedText(m_lock->users()[m_lock->user()].fullName, Qt::ElideRight, width() / 2.0);
    headline(p, f, mid, top() + nameLine, true, name);
}

// Everybody who can sign in, at the lower left. The selected one has the accent colour.
void LockWindow::paintUsers(QPainter &p)
{
    const QFont f = font(15);
    for (int i = firstUser(); i < firstUser() + usersShown(); ++i) {
        const QRectF r = rectOf(L::Users + i);
        const bool now = i == m_lock->user(), hot = m_hover == L::Users + i;
        if (now) {
            QColor c = Labw10::accent();
            c.setAlphaF(hot ? 0.8 : 0.6);
            p.fillRect(r, c);
        } else if (hot) {
            p.fillRect(r, white(m_down == L::Users + i ? 0x33 : 0x1a));
        }
        paintFace(p, QRectF(r.x() + 12, r.y() + 4, smallFace, smallFace), i, m_faces[i]);
        p.setPen(Qt::white);
        p.setFont(f);
        p.drawText(QPointF(r.x() + 72, r.y() + 34.2), QFontMetricsF(f).elidedText(m_lock->users()[i].fullName, Qt::ElideRight, r.width() - 84 + 1));
        if (now && m_lock->showsFocus() && m_lock->focus() == L::List) {
            p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(1, 1, -1, -1));
        }
    }
}

// The ring of dots that chase each other: for each dot, the angles at certain times and the curves between them
static void paintRing(QPainter &p, const QPointF &centre, qint64 ms)
{
    struct Step { qreal time, angle; QEasingCurve curve; };
    const auto bezier = [](qreal a, qreal b, qreal c, qreal d) {
        QEasingCurve e(QEasingCurve::BezierSpline);
        e.addCubicBezierSegment({a, b}, {c, d}, {1, 1});
        return e;
    };
    static const Step steps[] = {
        {0, -110, {}}, {0.433, 10, bezier(0.02, 0.33, 0.38, 0.77)}, {1.2, 93, {}}, {1.617, 205, bezier(0.57, 0.17, 0.95, 0.75)},
        {2.017, 357, bezier(0, 0.19, 0.07, 0.72)}, {2.783, 439, {}}, {3.217, 585, bezier(0, 0, 0.95, 0.37)},
    };
    const qreal t = (ms % 4305) / 1000.0;
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    for (int dot = 0; dot < 5; ++dot) {
        const qreal own = t - dot * 0.167;
        if (own < 0 || own >= steps[std::size(steps) - 1].time)
            continue;
        int i = 1;
        while (own > steps[i].time)
            ++i;
        const qreal part = steps[i].curve.valueForProgress((own - steps[i - 1].time) / (steps[i].time - steps[i - 1].time));
        const qreal angle = qDegreesToRadians(steps[i - 1].angle + (steps[i].angle - steps[i - 1].angle) * part - 6 * dot);
        const QPointF v(-13.9 * qCos(angle) + 2.1 * qSin(angle), -13.9 * qSin(angle) - 2.1 * qCos(angle));
        p.drawEllipse(centre + v, 2.1, 2.1);
    }
}

void LockWindow::paintButton(QPainter &p, int item, const QString &text)
{
    const QRectF r = rectOf(item);
    const bool down = m_down == item && m_hover == item, focus = m_lock->showsFocus() && m_lock->focus() == item;
    p.fillRect(r, white(down ? 0x66 : 0x33));
    if ((m_hover == item && !m_down) || focus) {
        p.setPen(QPen(white(focus ? 0xff : 0x66), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r.adjusted(1, 1, -1, -1));
    }
    const QFont f = font(15);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QPointF(r.center().x() - widthOf(f, text) / 2, r.y() + 22.2), text);
}

void LockWindow::paintMiddle(QPainter &p)
{
    const qreal mid = width() / 2.0, dpr = devicePixelRatio();
    const int y = top();
    if (m_lock->state() == L::Checking) {
        const QFont f = font(24, 350);
        const QString text = m_lock->message().isEmpty() ? tr("Welcome") : m_lock->message();
        const qreal x = qRound(mid - (40 + widthOf(f, text)) / 2);
        paintRing(p, QPointF(x + 16, y + middleTop + 16), m_lock->waited());
        headline(p, f, x + 40, y + middleTop + 25.9, false, text);
        return;
    }
    if (m_lock->state() == L::Telling) {
        p.setPen(Qt::white);
        paragraph(&p, font(15), mid, y + middleTop, width() / 2 - 24, true, m_lock->message());
        paintButton(p, L::Ok, tr("OK"));
        return;
    }

    const QRectF box = rectOf(L::Field), inside(box.x() + 2, box.y() + 2, boxWidth - 35, boxHeight - 4);
    const bool focus = m_lock->focus() == L::Field, peek = m_down == L::Eye && m_hover == L::Eye;
    for (const QRectF &edge : {QRectF(box.x(), box.y(), boxWidth, 2), QRectF(box.x(), box.bottom() - 2, boxWidth, 2), QRectF(box.x(), box.y() + 2, 2, boxHeight - 4), QRectF(box.right() - 2, box.y() + 2, 2, boxHeight - 4)})
        p.fillRect(edge, white(m_hover == L::Field && !focus ? 0xcc : 0x66));
    p.fillRect(inside, focus ? QColor(Qt::white) : QColor(0, 0, 0, 0x66));

    const QColor ink = focus ? Qt::black : Qt::white;
    const int n = m_lock->secret().length();
    const QFont f = font(15);
    const qreal pitch = 9.08, room = boxWidth - 35 - 16 - (n ? 34 : 0), line = box.y() + 24.2;
    p.setFont(f);
    p.save();
    p.setClipRect(QRectF(box.x() + 9, inside.y(), room + 3, inside.height()), Qt::IntersectClip);
    qreal used = n * pitch;
    if (peek) {
        const QString text = m_lock->secret().text();
        used = widthOf(f, text);
        p.setPen(ink);
        p.drawText(QPointF(box.x() + 10 - qMax(0.0, used - room), line), text);
    } else if (!n) {
        p.setPen(focus ? QColor(0, 0, 0, 0x66) : white(0x99));
        p.drawText(QPointF(box.x() + 10, line), tr("Password"));
    } else { // the end stays visible
        const qreal x = box.x() + 10 - qMax(0.0, used - room);
        if (m_lock->isSelected())
            p.fillRect(QRectF(x, box.y() + 8, used, 20), Labw10::accent());
        p.setPen(Qt::NoPen);
        p.setBrush(m_lock->isSelected() ? QColor(Qt::white) : ink);
        for (int i = 0; i < n; ++i)
            p.drawEllipse(QPointF(x + pitch * (i + 0.5), box.y() + 20), 3.22, 3.22);
    }
    if (focus && !peek && !m_lock->isSelected() && m_lock->caretVisible())
        p.fillRect(QRectF(box.x() + 10 + qMin(used, room), box.y() + 8, 1, 20), Qt::black);
    p.restore();

    if (n) {
        const QRectF eye = rectOf(L::Eye);
        if (peek)
            p.fillRect(eye, Labw10::accent());
        const QColor c = peek ? QColor(Qt::white) : m_hover == L::Eye && !m_down ? Labw10::accent() : focus ? QColor(0, 0, 0, 0xcc) : white(0xcc);
        p.drawPixmap(QPointF(eye.x() + 11, eye.y() + 10), Labw10::symbol(QStringLiteral("reveal"), 12, c, dpr));
    }
    const QRectF go = rectOf(L::Submit);
    p.fillRect(go, white(m_down == L::Submit && m_hover == L::Submit ? 0x66 : 0x33));
    p.drawPixmap(QPointF(go.x() + 8, go.y() + 8), Labw10::symbol(QStringLiteral("arrow-right"), 15, Qt::white, dpr));
    if (m_lock->showsFocus() && m_lock->focus() == L::Submit) {
        p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRect(go.adjusted(1, 1, -1, -1));
    }
    p.setPen(Qt::white);
    const bool several = !m_lock->desktops().isEmpty();
    if (several) // Windows has this line for the domain
        paragraph(&p, font(15), mid, y + capsTop, width(), true, tr("Sign in to: %1").arg(m_lock->desktops()[m_lock->desktop()].name));
    if (m_lock->capsLock())
        paragraph(&p, font(15, QFont::DemiBold), mid, y + capsTop + (several ? signInTo : 0), boxWidth, true, tr("Caps Lock is on"));
}

// The network on the left, which is only shown, then the button for the desktops and the power button, and their menus
void LockWindow::paintCorner(QPainter &p)
{
    const auto button = [&](int item, const QString &symbol) {
        const QRectF r = rectOf(item);
        const bool hot = m_hover == item;
        if (hot)
            p.fillRect(r, white(m_down == item ? 0x66 : 0x21));
        p.drawPixmap(r.topLeft() + QPointF(9, 9), Labw10::symbol(symbol, 30, white(hot && !m_down ? 0xcc : 0xff), devicePixelRatio()));
        if (m_lock->showsFocus() && m_lock->focus() == item) {
            p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(1, 1, -1, -1));
        }
    };
    const bool can = !m_lock->choices().isEmpty(), several = !m_lock->desktops().isEmpty();
    paintNetwork(p, rectOf(several ? L::Switch : L::Power).topLeft() + QPointF((can || several ? -cornerSize : 0) + 9, 9), 30);
    if (several)
        button(L::Switch, QStringLiteral("taskbar")); // a desktop with its taskbar
    if (can)
        button(L::Power, QStringLiteral("power"));
    const auto sheet = [&p](const QRectF &r) {
        p.fillRect(r, QColor(0x1c, 0x1c, 0x1c));
        p.fillRect(r.adjusted(1, 1, -1, -1), QColor(0x2b, 0x2b, 0x2b));
    };
    if (const QStringList texts = entries(); !texts.isEmpty()) {
        sheet(rectOf(Sheet));
        const int first = m_lock->menu() == L::PowerMenu ? L::Choices : L::Desktops;
        const QFont f = font(14);
        for (int i = 0; i < texts.size(); ++i) {
            const QRectF r = rectOf(first + i), inside = r.adjusted(1, 1, -1, -1);
            if (first == L::Desktops && i == m_lock->desktop()) // the chosen one, like the user in the list
                p.fillRect(inside, Labw10::accent());
            if (m_hover == first + i || m_lock->choice() == i)
                p.fillRect(inside, white(m_down == first + i ? 0x33 : 0x19));
            p.setPen(Qt::white);
            p.setFont(f);
            p.drawText(QPointF(r.x() + 12, r.y() + 25.5), texts[i]);
        }
    }
    if (const L::Choice *q = m_lock->question()) {
        const QRectF r = rectOf(Question);
        sheet(r);
        p.setPen(Qt::white);
        paragraph(&p, font(15), r.x() + 13, r.y() + 12, questionWidth - 26, false, q->warning);
        paintButton(p, L::Anyway, q->anyway);
    }
}

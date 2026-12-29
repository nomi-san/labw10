// SPDX-License-Identifier: GPL-2.0-or-later
#include "controls.h"
#include "effects.h"
#include "scroll.h"
#include "ui.h"

#include <QApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

using Ui::ink;

static constexpr int lineHeight = 19; // of 14 px text

// How high wrapped text gets
static int wrapped(const QString &text, int px, int width, int weight = QFont::Normal)
{
    return Ui::paragraph(nullptr, px, QRect(0, 0, qMax(20, width), 0), text, 9999, weight);
}

static void wrap(QPainter &p, const QRect &r, const QString &text, int px, const QColor &color, int weight = QFont::Normal)
{
    p.setPen(color);
    Ui::paragraph(&p, px, r, text, 9999, weight);
}

static void prepare(QWidget *w)
{
    w->setAttribute(Qt::WA_Hover);
    w->setAttribute(Qt::WA_NoSystemBackground);
    if (auto *b = qobject_cast<QAbstractButton *>(w))
        b->setShortcut({}); // Qt takes the & in "Power & sleep" for one
}

// -------------------------------------------------------------------------------------------------

Text::Text(const QString &text, Kind kind, QWidget *parent) : QWidget(parent), m_text(text), m_kind(kind) { setAccessibleName(text); }

void Text::setText(const QString &text)
{
    if (std::exchange(m_text, text) == text)
        return;
    setAccessibleName(text);
    updateGeometry();
    update();
}

void Text::setKind(Kind kind)
{
    if (std::exchange(m_kind, kind) == kind)
        return;
    updateGeometry();
    update();
}

static int pixels(Text::Kind k) { return k == Text::Heading ? 20 : k == Text::Small ? Ui::small : Ui::body; }
static int weight(Text::Kind k) { return k == Text::Strong ? QFont::DemiBold : QFont::Normal; }
int Text::heightForWidth(int width) const { return wrapped(m_text, pixels(m_kind), width, weight(m_kind)); }
QSize Text::sizeHint() const { return {Ui::widthOf(Ui::font(pixels(m_kind), weight(m_kind)), m_text), heightForWidth(9999)}; }

void Text::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (m_kind == Heading) {
        p.setPen(ink(100));
        Ui::headline(p, Ui::font(20), QPointF(), m_text);
    } else {
        wrap(p, rect(), m_text, pixels(m_kind), !isEnabled() ? ink(40) : m_kind == Wrong ? QColor(0xc5, 0x05, 0x00) : m_kind == Body || m_kind == Strong ? ink(100) : ink(60), weight(m_kind));
    }
}

// -------------------------------------------------------------------------------------------------

static constexpr int widest = 442; // of the title of a switch

Toggle::Toggle(const QString &title, QWidget *parent) : QCheckBox(title, parent)
{
    prepare(this);
    connect(&m_slide, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(this, &QCheckBox::toggled, this, [this](bool on) {
        m_slide.stop();
        if (!isVisible())
            return;
        m_slide.setStartValue(on ? 0.0 : 1.0);
        m_slide.setEndValue(on ? 1.0 : 0.0);
        m_slide.setDuration(Effects::time(Effects::Controls, 110));
        m_slide.start();
    });
}

int Toggle::titleHeight(int width) const { return text().isEmpty() ? -10 : wrapped(text(), Ui::body, qMin(width, widest)); }
int Toggle::heightForWidth(int width) const { return titleHeight(width) + 36; }
QSize Toggle::sizeHint() const { return {qMax(148, Ui::widthOf(Ui::font(Ui::body), text())), heightForWidth(9999)}; }

void Toggle::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (!text().isEmpty())
        wrap(p, QRect(0, 0, qMin(width(), widest), height()), text(), Ui::body, ink(isEnabled() ? 100 : 40));
    paintSwitch(p);
}

void Toggle::paintSwitch(QPainter &p)
{
    const bool on = isChecked(), hot = underMouse() && hitButton(mapFromGlobal(QCursor::pos()));
    p.save();
    p.translate(place());
    p.setPen(ink(isEnabled() ? 100 : 40));
    p.setFont(Ui::font(Ui::body));
    Ui::line(p, QPointF(56, 1), on ? tr("On") : tr("Off"));

    const qreal at = m_slide.state() == QAbstractAnimation::Running ? m_slide.currentValue().toReal() : on;
    p.setRenderHint(QPainter::Antialiasing);
    QColor knob;
    if (isDown()) {
        p.setPen(Qt::NoPen);
        p.setBrush(ink(60));
        p.drawRoundedRect(QRectF(0, 0, 44, 20), 10, 10);
        knob = Ui::theme().window;
    } else if (on) {
        p.setPen(Qt::NoPen);
        p.setBrush(!isEnabled() ? ink(20) : hot ? Ui::accent(1) : Ui::accent());
        p.drawRoundedRect(QRectF(0, 0, 44, 20), 10, 10);
        knob = isEnabled() ? Ui::theme().window : ink(40);
    } else {
        p.setPen(QPen(ink(!isEnabled() ? 40 : hot ? 100 : 80), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(1, 1, 42, 18), 9, 9);
        knob = ink(!isEnabled() ? 40 : hot ? 100 : 80);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(knob);
    p.drawEllipse(QRectF(5 + 24 * at, 5, 10, 10));
    p.restore();
}

void IconToggle::setSymbol(const QString &name, int size)
{
    m_symbol = name;
    m_size = size;
    update();
}

void IconToggle::setIcon(const QPixmap &icon, const QString &about)
{
    m_icon = icon;
    m_about = about;
    update();
}

void IconToggle::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(0, 0, 40, 40, Ui::accent());
    if (!m_symbol.isEmpty())
        p.drawPixmap(QPoint(40 - m_size, 40 - m_size) / 2, Labw10::symbol(m_symbol, m_size, Qt::white, devicePixelRatioF()));
    else
        p.drawPixmap(QRect(12, 12, 16, 16), m_icon);
    p.setFont(Ui::font(Ui::body));
    const auto line = [&](int y, const QString &t, int strength) {
        p.setPen(ink(strength));
        Ui::line(p, QPointF(50, y), p.fontMetrics().elidedText(t, Qt::ElideRight, 228));
    };
    line(m_about.isEmpty() ? 10 : -1, text(), 100);
    line(17, m_about, 60);
    paintSwitch(p);
}

// -------------------------------------------------------------------------------------------------

Check::Check(const QString &text, QWidget *parent) : QCheckBox(text, parent) { prepare(this); }
int Check::heightForWidth(int width) const { return wrapped(text(), Ui::body, width - 28) + 13; }
QSize Check::sizeHint() const { return {28 + Ui::widthOf(Ui::font(Ui::body), text()) + 1, lineHeight + 13}; }

void Check::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool on = isChecked(), hot = underMouse();
    if (isDown())
        p.fillRect(0, 6, 20, 20, ink(60));
    else if (on && isEnabled())
        p.fillRect(0, 6, 20, 20, Ui::accent());
    if (!isDown() && (!on || hot || !isEnabled())) {
        p.setPen(QPen(ink(!isEnabled() ? 40 : hot ? 100 : 80), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(QRectF(1, 7, 18, 18));
    }
    if (on)
        p.drawPixmap(0, 6, Labw10::symbol(QStringLiteral("check"), 20, isEnabled() ? QColor(Qt::white) : ink(40), devicePixelRatioF()));
    wrap(p, QRect(28, 6, width() - 28, height()), text(), Ui::body, ink(isEnabled() ? 100 : 40));
}

Radio::Radio(const QString &text, QWidget *parent) : QRadioButton(text, parent) { prepare(this); }
QSize Radio::sizeHint() const { return {qMax(120, 28 + Ui::widthOf(Ui::font(Ui::body), text()) + 1), 32}; }

void Radio::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool hot = underMouse() && isEnabled();
    p.setPen(ink(isEnabled() ? 100 : 40));
    p.setFont(Ui::font(Ui::body));
    Ui::line(p, QPointF(28, 6), text());
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(!isEnabled() ? ink(40) : isDown() ? ink(60) : isChecked() ? Ui::accent() : ink(hot ? 100 : 80), 2));
    p.drawEllipse(QRectF(1, 7, 18, 18));
    if (isChecked()) {
        p.setPen(Qt::NoPen);
        p.setBrush(ink(!isEnabled() ? 40 : isDown() ? 60 : hot ? 100 : 80));
        p.drawEllipse(QRectF(5, 11, 10, 10));
    }
}

// -------------------------------------------------------------------------------------------------

PressMotion::PressMotion(QAbstractButton *button)
{
    setStartValue(1.0);
    setEndValue(0.97);
    setEasingCurve(QEasingCurve::OutQuint);
    const auto go = [this](Direction d) { setDuration(Effects::time(Effects::Controls, 167)); setDirection(d); start(); };
    connect(this, &QVariantAnimation::valueChanged, button, qOverload<>(&QWidget::update));
    connect(button, &QAbstractButton::pressed, this, [go] { go(Forward); });
    connect(button, &QAbstractButton::released, this, [go] { go(Backward); });
}

void PressMotion::apply(QPainter &p) const
{
    const qreal size = currentValue().toReal();
    if (size >= 1)
        return;
    const QPointF middle(p.device()->width() / 2.0, p.device()->height() / 2.0);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.translate(middle);
    p.scale(size, size);
    p.translate(-middle);
}

Button::Button(const QString &text, QWidget *parent) : QPushButton(text, parent) { prepare(this); }
QSize Button::sizeHint() const { return {qMax(90, Ui::widthOf(Ui::font(Ui::body), text()) + 28), 31}; }

void Button::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    m_press.apply(p);
    const bool accent = m_accent && isEnabled();
    p.fillRect(rect(), accent ? Ui::accent(isDown() ? -1 : 0) : ink(isDown() ? 40 : 20));
    if (underMouse() && isEnabled() && !isDown()) {
        p.setPen(QPen(ink(40), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(QRectF(rect()).adjusted(1, 1, -1, -1));
    }
    p.setPen(accent && Labw10::wantsWhite(Ui::accent()) ? QColor(Qt::white) : ink(isEnabled() ? 100 : 40));
    p.setFont(m_strong ? Ui::font(15, QFont::DemiBold) : Ui::font(Ui::body));
    Ui::line(p, QPointF((width() - QFontMetricsF(p.font()).horizontalAdvance(text())) / 2, 6), text());
}

Link::Link(const QString &text, QWidget *parent, const QString &symbol) : QPushButton(text, parent), m_symbol(symbol), m_left(symbol.isEmpty() ? 0 : 32) { prepare(this); }
QSize Link::sizeHint() const { return {m_left + Ui::widthOf(Ui::font(Ui::body), text()), lineHeight}; }
int Link::heightForWidth(int width) const { return wrapped(text(), Ui::body, width - m_left); }

void Link::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (m_left)
        p.drawPixmap(0, 2, Labw10::symbol(m_symbol, 16, ink(100), devicePixelRatioF()));
    const QColor color = !isEnabled() || isDown() ? ink(40) : underMouse() ? ink(60) : Ui::accent();
    if (width() < sizeHint().width())
        return wrap(p, rect().adjusted(m_left, 0, 0, 0), text(), Ui::body, color);
    p.setPen(color);
    p.setFont(Ui::font(Ui::body));
    Ui::line(p, QPointF(m_left, 0), text());
}

// -------------------------------------------------------------------------------------------------

SymbolEntry::SymbolEntry(const QString &symbol, const QString &text, bool button, QWidget *parent) : QPushButton(text, parent), m_symbol(symbol), m_button(button), m_edge(button ? 10 : 0)
{
    prepare(this);
    setProperty("outdent", m_edge);
    setFocusPolicy(button ? Qt::StrongFocus : Qt::NoFocus);
    setAttribute(Qt::WA_TransparentForMouseEvents, !button);
}

void SymbolEntry::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    m_press.apply(p);
    const QRect square(m_edge, m_edge, 40, 40);
    const bool lit = m_button && isEnabled() && (underMouse() || isDown());
    if (lit)
        p.fillRect(rect(), Ui::theme().popup);
    p.fillRect(square, m_button ? ink(20) : Ui::accent());
    if (lit) { // now the square has an edge: its inside is a little lighter
        QColor light = Ui::theme().window;
        light.setAlphaF(0.1f);
        p.fillRect(square.adjusted(2, 2, -2, -2), light);
    }
    p.drawPixmap(square.topLeft() + QPoint(12, 12), Labw10::symbol(m_symbol, 16, m_button ? ink(isEnabled() ? 100 : 40) : QColor(Qt::white), devicePixelRatioF()));
    p.setPen(ink(isEnabled() ? 100 : 40));
    p.setFont(Ui::font(Ui::body));
    const QPoint corner = square.topLeft() + QPoint(50, m_button ? 0 : 10);
    Ui::line(p, corner, QFontMetrics(p.font()).elidedText(text(), Qt::ElideMiddle, width() - 10 - corner.x()));
}

// -------------------------------------------------------------------------------------------------

namespace {
// The open list. The entry in use lies over the box, as in Windows.
class DropList : public QWidget
{
public:
    static constexpr int row = 32, edge = 5, most = 15;

    DropList(Combo *box, std::function<void(int)> done) : QWidget(box, Qt::Popup | Qt::FramelessWindowHint), m_box(box), m_done(std::move(done)), m_hot(box->current())
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setMouseTracking(true);
        const int shown = qMin(most, count());
        const QRect r = box->box();
        resize(r.width(), shown * row + 2 * edge);
        m_bar->setNumbers(count() * row + 2 * edge - 2, rect().adjusted(1, 1, -1, -1));
        m_bar->setValue((m_hot - shown / 2) * row);
        m_bar->setNotch(3 * row);
        connect(m_bar, &OverlayBar::moved, this, qOverload<>(&QWidget::update));
        connect(m_bar, &OverlayBar::entered, this, [this] { m_hot = -1; update(); });
        move(box->mapToGlobal(r.topLeft() - QPoint(0, top(qMax(0, m_hot)))));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Ui::theme().popupLine);
        p.fillRect(rect().adjusted(1, 1, -1, -1), Ui::theme().popup);
        p.setFont(Ui::font(Ui::body));
        p.setClipRect(rect().adjusted(1, 1, -1, -1));
        for (int n = 0; n < count(); ++n) {
            const int y = top(n);
            const QRect r(2, y + 1, width() - 4, row - 2);
            if (n == m_box->current())
                p.fillRect(r, Ui::accent(n == m_hot && m_moved ? 2 : 3));
            else if (n == m_hot)
                p.fillRect(r, ink(m_down ? 20 : 10));
            p.setPen(ink(100));
            Ui::line(p, QPointF(12, y + 6), QFontMetrics(p.font()).elidedText(m_box->items()[n], Qt::ElideRight, width() - 24));
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        m_moved = true;
        m_hot = at(e->position().toPoint());
        update();
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (!rect().contains(e->position().toPoint()))
            return QWidget::mousePressEvent(e); // closes the list
        m_down = true;
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const int n = at(e->position().toPoint());
        if (n >= 0 && (std::exchange(m_down, false) || m_moved))
            finish(n);
    }
    void wheelEvent(QWheelEvent *e) override { m_bar->wheel(e); }
    void keyPressEvent(QKeyEvent *e) override
    {
        switch (e->key()) {
        case Qt::Key_Down: select(m_hot + 1); break;
        case Qt::Key_Up: select(m_hot - 1); break;
        case Qt::Key_PageDown: select(m_hot + most); break;
        case Qt::Key_PageUp: select(m_hot - most); break;
        case Qt::Key_Home: select(0); break;
        case Qt::Key_End: select(count() - 1); break;
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space: finish(m_hot); break;
        case Qt::Key_Escape: close(); break;
        default:
            if (const QString t = e->text(); !t.isEmpty())
                for (int i = 1; i <= count(); ++i)
                    if (const int n = (qMax(0, m_hot) + i) % count(); m_box->items()[n].startsWith(t, Qt::CaseInsensitive)) {
                        select(n);
                        break;
                    }
        }
    }

private:
    int count() const { return int(m_box->items().size()); }
    int at(const QPoint &p) const
    {
        const int y = p.y() - top(0);
        return rect().contains(p) && y >= 0 && y / row < count() ? y / row : -1;
    }
    int top(int n) const { return edge + n * row - m_bar->value(); }
    void select(int n)
    {
        m_moved = true;
        m_hot = qBound(0, n, count() - 1);
        const int over = edge - top(m_hot), below = top(m_hot) + row + edge - height();
        m_bar->setValue(m_bar->value() + (over > 0 ? -over : qMax(0, below)));
        update();
    }
    void finish(int n)
    {
        close();
        if (n >= 0)
            m_done(n);
    }

    Combo *m_box;
    std::function<void(int)> m_done;
    int m_hot;
    bool m_down = false, m_moved = false;
    OverlayBar *m_bar = new OverlayBar(OverlayBar::light, this);
};
} // namespace

Combo::Combo(const QString &title, int width, QWidget *parent) : QWidget(parent), m_title(title), m_width(width)
{
    prepare(this);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(title);
}

QRect Combo::box() const { return {0, m_title.isEmpty() ? 0 : lineHeight + m_gap, qMin(m_width, width()), 32}; }
QSize Combo::sizeHint() const { return {qMax(m_width, Ui::widthOf(Ui::font(Ui::body), m_title)), box().bottom() + 1}; }

void Combo::setItems(const QStringList &items, int current)
{
    m_items = items;
    setCurrent(current);
}

void Combo::setCurrent(int index)
{
    m_current = index >= 0 && index < m_items.size() ? index : -1;
    setAccessibleDescription(m_items.value(m_current));
    update();
}

void Combo::choose(int index)
{
    if (index < 0 || index >= m_items.size() || index == m_current)
        return;
    setCurrent(index);
    Q_EMIT chosen(index);
}

void Combo::drop()
{
    if (m_list || m_items.isEmpty())
        return;
    m_list = new DropList(this, [this](int n) { choose(n); });
    m_list->show();
    m_list->setFocus();
    connect(m_list, &QObject::destroyed, this, qOverload<>(&QWidget::update));
}

void Combo::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QRect r = box();
    const bool hot = underMouse() && r.contains(mapFromGlobal(QCursor::pos()));
    const QColor words = ink(isEnabled() ? 100 : 40);
    p.setFont(Ui::font(Ui::body));
    p.setPen(words);
    if (!m_title.isEmpty())
        Ui::line(p, QPointF(), m_title);
    if (isEnabled()) {
        p.fillRect(r, m_down ? ink(20) : Ui::theme().field);
        p.setPen(QPen(ink(hot && !m_down ? 60 : 40), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
    } else {
        p.fillRect(r, ink(20));
    }
    p.setPen(words);
    Ui::line(p, QPointF(12, r.y() + 6), QFontMetrics(p.font()).elidedText(m_items.value(m_current), Qt::ElideRight, r.width() - 44));
    p.drawPixmap(r.right() - 21, r.y() + 10, Labw10::symbol(QStringLiteral("chevron-down"), 12, ink(isEnabled() ? 80 : 40), devicePixelRatioF()));
}

void Combo::mousePressEvent(QMouseEvent *e)
{
    m_down = e->button() == Qt::LeftButton && box().contains(e->position().toPoint());
    update();
}

void Combo::mouseReleaseEvent(QMouseEvent *e)
{
    if (std::exchange(m_down, false) && box().contains(e->position().toPoint()))
        drop();
    update();
}

void Combo::keyPressEvent(QKeyEvent *e)
{
    const bool alt = e->modifiers() & Qt::AltModifier;
    switch (e->key()) {
    case Qt::Key_Space: case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_F4: drop(); break;
    case Qt::Key_Down: alt ? drop() : choose(m_current + 1); break;
    case Qt::Key_Up: alt ? drop() : choose(m_current - 1); break;
    default: QWidget::keyPressEvent(e);
    }
}

// -------------------------------------------------------------------------------------------------

static constexpr int thumbWidth = 8;

// It lies over everything else in the window.
class ValueTip : public QWidget
{
public:
    explicit ValueTip(QWidget *window) : QWidget(window)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        raise();
    }
    void tell(const QPointF &thumb, int value)
    {
        m_thumb = thumb;
        m_value = value;
        setGeometry(box(nullptr).toAlignedRect());
        show();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.translate(-pos());
        box(&p);
    }

private:
    QRectF box(QPainter *p) const { return Ui::valueTip(p, m_thumb, m_value, Ui::theme().popup, Ui::theme().popupLine, ink(100), devicePixelRatioF()); }
    QPointF m_thumb; // in the window
    int m_value = 0;
};

Slider::Slider(const QString &title, int width, QWidget *parent) : QSlider(Qt::Horizontal, parent), m_title(title), m_width(width)
{
    prepare(this);
    setMouseTracking(true);
    m_rest.setSingleShot(true);
    m_rest.setInterval(1000);
    connect(&m_rest, &QTimer::timeout, this, [this] { tell(true); });
    setAccessibleName(title);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(sizeHint().height()); // the style knows other sizes
    setRange(0, 100);
    setPageStep(10);
}

QRect Slider::thumb() const
{
    return {qRound(qreal(width() - thumbWidth) * (value() - minimum()) / qMax(1, maximum() - minimum())), top(), thumbWidth, 24};
}

int Slider::top() const { return m_title.isEmpty() ? 2 : lineHeight + 4; }

void Slider::tell(bool on)
{
    m_rest.stop();
    if (!on || m_quiet)
        return delete m_tip;
    auto *tip = static_cast<ValueTip *>(m_tip.data());
    if (!tip)
        m_tip = tip = new ValueTip(window());
    tip->tell(mapTo(window(), QPointF(thumb().x() + thumbWidth / 2.0, thumb().y())), value());
}

void Slider::sliderChange(SliderChange change)
{
    QSlider::sliderChange(change);
    if (m_tip)
        tell(true);
}

void Slider::wheelEvent(QWheelEvent *e)
{
    tell(false);
    e->ignore();
}

void Slider::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(ink(isEnabled() ? 100 : 40));
    p.setFont(Ui::font(Ui::body));
    Ui::line(p, QPointF(), m_title);
    const QRect t = thumb();
    const int y = t.y() + 11, x = t.x();
    const bool hot = underMouse() && !isSliderDown() && mapFromGlobal(QCursor::pos()).y() > top() - 4;
    p.fillRect(0, y, width(), 2, ink(hot ? 60 : 40));
    p.fillRect(0, y, x, 2, isEnabled() ? Ui::accent() : ink(40));
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(!isEnabled() || isSliderDown() ? QColor(0xcc, 0xcc, 0xcc) : hot ? QColor(0x17, 0x17, 0x17) : Ui::accent());
    p.drawRoundedRect(t, thumbWidth / 2, thumbWidth / 2);
}

void Slider::follow(int x) { setValue(minimum() + qRound(qreal(x - thumbWidth / 2) * (maximum() - minimum()) / qMax(1, width() - thumbWidth))); }

void Slider::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || e->position().y() < top() - 4)
        return;
    setSliderDown(true);
    follow(int(e->position().x()));
    tell(true);
}

void Slider::mouseMoveEvent(QMouseEvent *e)
{
    if (isSliderDown())
        follow(int(e->position().x()));
    else if (!thumb().contains(e->position().toPoint()))
        tell(false);
    else if (!m_tip && !m_rest.isActive())
        m_rest.start();
}

void Slider::mouseReleaseEvent(QMouseEvent *e)
{
    setSliderDown(false);
    tell(false);
    mouseMoveEvent(e); // it may rest there
    update();
}

// -------------------------------------------------------------------------------------------------

Field::Field(const QString &hint, const QString &symbol, QWidget *parent) : QLineEdit(parent), m_hint(hint), m_symbol(symbol)
{
    setAttribute(Qt::WA_Hover);
    setFrame(false);
    setAccessibleName(hint);
    setFont(Ui::font(Ui::body));
    setTextMargins(10, 0, symbol.isEmpty() ? 10 : 36, 1);
    QPalette p;
    p.setColor(QPalette::Base, Qt::transparent);
    p.setColor(QPalette::Text, ink(100));
    p.setColor(QPalette::Highlight, Ui::accent());
    p.setColor(QPalette::HighlightedText, Qt::white);
    setPalette(p);
}

void Field::paintEvent(QPaintEvent *e)
{
    {
        QPainter p(this);
        const bool focus = hasFocus();
        p.fillRect(rect(), focus ? Ui::theme().window : Ui::theme().field);
        p.setPen(QPen(focus ? Ui::accent() : ink(underMouse() ? 60 : 40), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(QRectF(rect()).adjusted(1, 1, -1, -1));
        if (text().isEmpty()) {
            p.setPen(ink(focus ? 40 : 60));
            p.setFont(font());
            Ui::line(p, QPointF(12, 5), m_hint);
        }
        if (!m_symbol.isEmpty())
            p.drawPixmap(width() - 21, 10, Labw10::symbol(m_symbol, 12, ink(focus ? 40 : 60), devicePixelRatioF()));
    }
    QLineEdit::paintEvent(e);
}

// -------------------------------------------------------------------------------------------------

void FocusRing::install(QObject *until)
{
    static QPointer<FocusRing> ring;
    if (ring)
        return;
    ring = new FocusRing;
    if (until)
        connect(until, &QObject::destroyed, ring, &QObject::deleteLater);
}

FocusRing::FocusRing()
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    hide();
    qApp->installEventFilter(this);
    connect(qApp, &QApplication::focusChanged, this, &FocusRing::follow);
}

bool FocusRing::eventFilter(QObject *o, QEvent *e)
{
    const bool keys = e->type() == QEvent::KeyPress ? true : e->type() == QEvent::MouseButtonPress ? false : m_keys;
    if (std::exchange(m_keys, keys) != keys)
        follow();
    if (e->type() == QEvent::KeyPress && !static_cast<QKeyEvent *>(e)->isAutoRepeat() && (static_cast<QKeyEvent *>(e)->key() == Qt::Key_Return || static_cast<QKeyEvent *>(e)->key() == Qt::Key_Enter))
        if (auto *b = qobject_cast<QPushButton *>(o)) { // like the space bar
            b->click();
            return true;
        }
    if (m_target && (o == m_target || o == m_target->parentWidget()) && (e->type() == QEvent::Move || e->type() == QEvent::Resize || e->type() == QEvent::Hide))
        follow();
    return false;
}

void FocusRing::follow()
{
    QWidget *w = m_keys ? QApplication::focusWidget() : nullptr;
    m_target = w;
    if (!w || !w->isVisible() || !w->parentWidget() || w->isWindow() || qobject_cast<QLineEdit *>(w) || w->property("noRing").toBool() || qobject_cast<QDialog *>(w->window())) { // windows in the old style show the focus themselves
        hide();
        return;
    }
    // Lists have the frame inside, other controls outside
    const int out = w->property("ringInside").toBool() ? 0 : 3;
    QRect r = w->geometry();
    if (auto *c = qobject_cast<Combo *>(w))
        r = c->box().translated(r.topLeft());
    else if (auto *t = qobject_cast<Toggle *>(w))
        r = QRect(r.topLeft() + t->place() - QPoint(4, 4), QSize(90, 27));
    else if (qobject_cast<Slider *>(w))
        r.adjust(-4, r.height() - 29, 4, -3); // below its title, 7 px wider on both sides
    else
        r.setTop(r.top() + w->property("ringFrom").toInt()); // other controls with a title
    QWidget *on = w->parentWidget();
    if (on->property("row").toBool()) { // no room for the frame in there
        r.translate(on->pos());
        on = on->parentWidget();
    }
    if (parentWidget() != on)
        setParent(on);
    setGeometry(r.adjusted(-out, -out, out, out));
    raise();
    show();
}

void FocusRing::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(QPen(ink(100), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.drawRect(QRectF(rect()).adjusted(1, 1, -1, -1));
    p.setPen(QPen(Ui::theme().window, 1));
    p.drawRect(QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5));
}

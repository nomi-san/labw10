// SPDX-License-Identifier: GPL-2.0-or-later
#include "bar.h"
#include "common/controls.h"
#include "common/ui.h"

#include <QLocale>
#include <QPainter>
#include <QSignalBlocker>
#include <cmath>

static constexpr int side = 40;

BarButton::BarButton(const QString &symbol, const QString &name, QWidget *parent, int size) : QPushButton(parent), m_symbol(symbol), m_size(size)
{
    setAttribute(Qt::WA_Hover);
    setProperty("ringInside", true);
    setFocusPolicy(Qt::TabFocus); // After a click, the arrow keys still go through the pictures.
    resize(side, side);
    setSymbol(symbol, name);
}

void BarButton::setSymbol(const QString &symbol, const QString &name)
{
    m_symbol = symbol;
    setToolTip(name);
    setAccessibleName(name.section(QStringLiteral(" ("), 0, 0));
    update();
}

void BarButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    draw(p);
}

void BarButton::draw(QPainter &p)
{
    if (isEnabled() && (underMouse() || isDown()))
        p.fillRect(rect(), Ui::ink(isDown() ? 20 : 10));
    const QPixmap s = Labw10::symbol(m_symbol, m_size, Ui::ink(isEnabled() ? 100 : 40), devicePixelRatioF());
    if (m_mirrored) {
        p.translate(width(), 0);
        p.scale(-1, 1);
    }
    p.drawPixmap((width() - m_size) / 2, (height() - m_size) / 2, s);
    if (m_chosen)
        p.fillRect(0, height() - 2, width(), 2, Ui::accent());
}

void BarButton::setChosen(bool on)
{
    if (std::exchange(m_chosen, on) != on)
        update();
}

OverButton::OverButton(const QString &symbol, const QString &name, QWidget *parent, int size) : BarButton(symbol, name, parent, size)
{
    setFocusPolicy(Qt::NoFocus); // There are keys for all of them.
    hide();
    m_fade.setDuration(150);
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(0.0);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_fade, &QVariantAnimation::finished, this, [this] {
        if (m_fade.endValue().toDouble() == 0)
            hide();
    });
    m_rest.setSingleShot(true);
    m_rest.setInterval(2000);
    connect(&m_rest, &QTimer::timeout, this, [this] { underMouse() ? m_rest.start() : run(0); });
}

void OverButton::run(double to)
{
    if (m_fade.endValue().toDouble() == to)
        return;
    const double from = m_fade.state() == QAbstractAnimation::Running ? m_fade.currentValue().toDouble() : 1 - to;
    m_fade.stop();
    m_fade.setStartValue(from);
    m_fade.setEndValue(to);
    m_fade.start();
}

void OverButton::setOffered(bool on)
{
    if (std::exchange(m_offered, on) == on || on)
        return;
    m_rest.stop();
    run(0);
}

void OverButton::come()
{
    if (!m_offered)
        return;
    show();
    run(1);
    m_rest.start();
}

void OverButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setOpacity(m_fade.currentValue().toDouble());
    p.fillRect(rect(), Qt::white);
    draw(p);
}

LowerBar::LowerBar(QWidget *parent)
    : QWidget(parent), left(new BarButton(QStringLiteral("rotate"), tr("Rotate left (Ctrl+,)"), this)), right(new BarButton(QStringLiteral("rotate"), tr("Rotate right (Ctrl+.)"), this)),
      edit(new BarButton(QStringLiteral("edit"), tr("Edit (Ctrl+E)"), this)), remove(new BarButton(QStringLiteral("delete"), tr("Delete (Del)"), this)), fit(new BarButton(QStringLiteral("fit"), {}, this)),
      smaller(new BarButton(QStringLiteral("minus"), tr("Zoom out (Ctrl+-)"), this, 12)), larger(new BarButton(QStringLiteral("add"), tr("Zoom in (Ctrl++)"), this, 12)),
      full(new BarButton(QStringLiteral("fullscreen"), tr("Full screen (F11)"), this)), m_slider(new Slider({}, 130, this))
{
    left->setMirrored();
    for (BarButton *b : {smaller, larger}) {
        b->resize(28, side);
        b->setAutoRepeat(true);
    }
    m_slider->setQuiet();
    m_slider->setFocusPolicy(Qt::TabFocus);
    m_slider->setAccessibleName(tr("Zoom"));
    m_slider->setRange(0, 1000);
    connect(m_slider, &QSlider::valueChanged, this, [this](int v) { Q_EMIT zoomChosen(v ? m_least * std::pow(m_most / m_least, v / 1000.0) : m_least); });
}

void LowerBar::setFacts(const QString &text)
{
    if (std::exchange(m_facts, text) != text)
        layOut();
}

void LowerBar::setZoom(double zoom, double least, double most, bool fitted)
{
    m_least = least;
    m_most = most;
    const bool there = zoom > 0;
    m_percent = there ? QLocale().toString(qRound(zoom * 100)) + u'%' : QString();
    if (!m_slider->isSliderDown()) {
        const QSignalBlocker quiet(m_slider);
        m_slider->setValue(there ? qRound(1000 * std::log(zoom / least) / std::log(most / least)) : 0);
    }
    for (QWidget *w : std::initializer_list<QWidget *>{left, right, edit, m_slider})
        w->setEnabled(there);
    smaller->setEnabled(there && !fitted);
    larger->setEnabled(there && zoom < most);
    fit->setEnabled(there && (!fitted || least < 1));
    fit->setSymbol(QStringLiteral("fit"), fitted ? tr("Actual size (Ctrl+Alt+0)") : tr("Fit to window (Ctrl+0)"));
    update();
}

// In a narrow window, the slider goes first and then the facts.
void LowerBar::layOut()
{
    const int y = (height - side) / 2, facts = m_facts.isEmpty() ? 0 : 16 + Ui::widthOf(Ui::font(Ui::small), m_facts) + 16;
    const QList<BarButton *> middle{left, right, edit, remove};
    const int wide = m_plain ? 0 : int(middle.size()) * side;
    const bool slider = width() >= facts + wide + 340;
    int x = width() - 6 - side;
    full->move(x, y);
    x -= 64; // the percentage
    if (slider) {
        larger->move(x -= larger->width(), y);
        m_slider->setGeometry(x -= 4 + 130, y + 6, 130, 30);
        smaller->move(x -= 4 + smaller->width(), y);
    }
    fit->move(x -= side + 4, y);
    for (QWidget *w : std::initializer_list<QWidget *>{smaller, larger, m_slider})
        w->setVisible(slider);
    const int room = x - 8 - wide; // The facts are not shown if there is not enough of it.
    int at = qMin((width() - wide) / 2, room >= facts ? room : room / 2);
    if (room >= facts)
        at = qMax(at, facts);
    for (BarButton *b : middle) {
        b->move(at, y);
        b->setVisible(!m_plain);
        at += side;
    }
    m_end = m_plain ? x : left->x();
    update();
}

void LowerBar::setPlain(bool on)
{
    if (std::exchange(m_plain, on) != on)
        layOut();
}

void LowerBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    p.setFont(Ui::font(Ui::small));
    if (16 + Ui::widthOf(p.font(), m_facts) + 4 <= m_end) {
        p.setPen(Ui::ink(60));
        Ui::line(p, QPointF(16, 16), m_facts);
    }
    p.setPen(Ui::ink(100));
    Ui::line(p, QPointF(full->x() - 32 - Ui::widthOf(p.font(), m_percent) / 2, 16), m_percent);
}

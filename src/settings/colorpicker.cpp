// SPDX-License-Identifier: GPL-2.0-or-later
#include "colorpicker.h"
#include "common/controls.h"
#include "common/dialog.h"
#include "common/ui.h"

#include <QIntValidator>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSlider>

namespace {
constexpr int side = 336, strip = 44, edge = 24, thumb = 8;

// Hues from left to right, paler colours further down, and the chosen colour next to them
class Spectrum : public QWidget
{
    Q_OBJECT
public:
    explicit Spectrum(QWidget *parent) : QWidget(parent)
    {
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
        setAccessibleName(tr("Color picker"));
        setFixedSize(side + 12 + strip, side);
    }
    void show(float hue, float saturation, const QColor &color)
    {
        m_hue = hue;
        m_saturation = saturation;
        m_color = color;
        update();
    }

Q_SIGNALS:
    void picked(float hue, float saturation);

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_field.isNull()) {
            m_field = QImage(side, side, QImage::Format_RGB32);
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x)
                    m_field.setPixelColor(x, y, QColor::fromHsvF(float(x) / side, 1 - float(y) / (side - 1), 1));
        }
        QPainter p(this);
        p.drawImage(0, 0, m_field);
        const QRect field(0, 0, side, side), own(side + 12, 0, strip, side);
        p.fillRect(own, m_color);
        p.setPen(QPen(QColor(0, 0, 0, 0x19), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        for (const QRect &r : {field, own})
            p.drawRect(r.adjusted(1, 1, -1, -1));
        p.setClipRect(field);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Labw10::wantsWhite(QColor::fromHsvF(m_hue, m_saturation, 1)) ? Qt::white : Qt::black, 2));
        p.drawEllipse(QPointF(m_hue * side, (1 - m_saturation) * (side - 1)), 7, 7);
    }
    void mousePressEvent(QMouseEvent *e) override { follow(e); }
    void mouseMoveEvent(QMouseEvent *e) override { follow(e); }
    void keyPressEvent(QKeyEvent *e) override
    {
        const float step = e->modifiers() & Qt::ControlModifier ? 0.1f : 0.01f;
        const int x = (e->key() == Qt::Key_Right) - (e->key() == Qt::Key_Left), y = (e->key() == Qt::Key_Up) - (e->key() == Qt::Key_Down);
        if (!x && !y)
            return QWidget::keyPressEvent(e);
        Q_EMIT picked(qBound(0.f, m_hue + x * step, 0.999f), qBound(0.f, m_saturation + y * step, 1.f));
    }

private:
    void follow(QMouseEvent *e)
    {
        if (e->buttons() & Qt::LeftButton)
            Q_EMIT picked(qBound(0.f, float(e->position().x()) / side, 0.999f), qBound(0.f, 1 - float(e->position().y()) / (side - 1), 1.f));
    }
    QImage m_field;
    float m_hue = 0, m_saturation = 0;
    QColor m_color;
};

// From black to the full colour
class Brightness : public QSlider
{
public:
    explicit Brightness(QWidget *parent) : QSlider(Qt::Horizontal, parent)
    {
        setRange(0, 100);
        setFixedSize(side + 12 + strip, 44);
        setAccessibleName(QCoreApplication::translate("ColorPicker", "Brightness"));
        setProperty("ringInside", true);
    }
    QColor full;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        QLinearGradient g(0, 0, width(), 0);
        g.setColorAt(0, Qt::black);
        g.setColorAt(1, full);
        p.fillRect(0, 14, width(), 11, g);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Ui::ink(100));
        p.drawRoundedRect(QRectF((width() - thumb) * value() / 100.0, 7, thumb, 24), thumb / 2, thumb / 2);
    }
    void mousePressEvent(QMouseEvent *e) override { follow(e); }
    void mouseMoveEvent(QMouseEvent *e) override { follow(e); }
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }

private:
    void follow(QMouseEvent *e)
    {
        if (e->buttons() & Qt::LeftButton)
            setValue(qRound(100 * (e->position().x() - thumb / 2.0) / (width() - thumb)));
    }
};

// "More" and "Less" with a small arrow
class MoreButton : public QPushButton
{
public:
    explicit MoreButton(QWidget *parent) : QPushButton(parent)
    {
        setCheckable(true);
        setFixedSize(120, 32);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(Ui::ink(isDown() ? 40 : underMouse() ? 60 : 100));
        p.setFont(Ui::font(Ui::body));
        const QString text = isChecked() ? QCoreApplication::translate("ColorPicker", "Less") : QCoreApplication::translate("ColorPicker", "More");
        Ui::line(p, QPointF(98 - Ui::widthOf(p.font(), text), 7), text);
        p.drawPixmap(106, 9, Labw10::symbol(isChecked() ? QStringLiteral("chevron-up") : QStringLiteral("chevron-down"), 12, p.pen().color(), devicePixelRatioF()));
    }
};

class Picker : public QWidget
{
    Q_OBJECT
public:
    Picker(const QString &title, const QColor &now, bool preview) : m_title(title), m_preview(preview)
    {
        m_spectrum = new Spectrum(this);
        m_spectrum->move(edge, 47);
        m_brightness = new Brightness(this);
        m_brightness->move(edge, 400);
        m_more = new MoreButton(this);
        m_more->move(296, 456);
        m_kind = new Combo({}, 120, this);
        m_kind->setItems({tr("RGB"), tr("HSV")}, 0);
        m_kind->setGeometry(edge, 500, 120, 32 + 27);
        m_hex = field(284, 500, 132);
        for (int i = 0; i < 3; ++i) {
            m_parts[i] = field(edge, 544 + 44 * i, 120);
            m_parts[i]->setValidator(new QIntValidator(0, 360, m_parts[i]));
        }
        m_hex->setMaxLength(7);
        connect(m_spectrum, &Spectrum::picked, this, [this](float h, float s) { m_hue = h; m_saturation = s; refresh(); });
        connect(m_brightness, &QSlider::valueChanged, this, [this](int v) { m_value = v / 100.f; refresh(); });
        connect(m_kind, &Combo::chosen, this, [this](int i) { m_kind->setCurrent(i); refresh(); });
        connect(m_more, &QPushButton::toggled, this, &Picker::unfold);
        connect(m_hex, &QLineEdit::textEdited, this, [this](QString t) {
            t = u'#' + t.remove(u'#').trimmed();
            if (t.size() == 7 && QColor::isValidColorName(t))
                take(QColor(t), m_hex);
        });
        for (Field *f : m_parts)
            connect(f, &QLineEdit::textEdited, this, [this, f] {
                int v[3];
                for (int i = 0; i < 3; ++i)
                    v[i] = m_parts[i]->text().toInt();
                take(m_kind->current() ? QColor::fromHsv(qBound(0, v[0], 359), qBound(0, v[1], 100) * 255 / 100, qBound(0, v[2], 100) * 255 / 100) : QColor(qBound(0, v[0], 255), qBound(0, v[1], 255), qBound(0, v[2], 255)), f);
            });
        take(now, nullptr);
        unfold();
    }
    QColor color() const { return m_exact.isValid() ? m_exact : QColor::fromHsvF(m_hue, m_saturation, m_value).toRgb(); }
    QSize sizeHint() const override { return {440, base() + (m_preview ? 131 : 0) + 8}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(Ui::ink(100));
        p.setFont(Ui::font(20));
        Ui::line(p, QPointF(edge, 0), m_title);
        p.setFont(Ui::font(Ui::body));
        if (m_more->isChecked())
            for (int i = 0; i < 3; ++i)
                Ui::line(p, QPointF(edge + 128, 551 + 44 * i), QStringList{tr("Red"), tr("Green"), tr("Blue"), tr("Hue"), tr("Saturation"), tr("Value")}[i + 3 * m_kind->current()]);
        if (!m_preview)
            return;
        const int y = base() + 20;
        Ui::line(p, QPointF(edge, y), tr("Color preview"));
        p.setFont(Ui::font(Ui::small));
        const QColor c = color(), back[] = {c, Labw10::shadeOf(c, -2), QColor(0x33, 0x33, 0x33), QColor(0xdd, 0xdd, 0xdd)};
        for (int i = 0; i < 4; ++i) {
            const QRect r(edge + 1 + i % 2 * 195, y + 31 + i / 2 * 40, 195, 40);
            p.fillRect(r, back[i]);
            p.setPen(i ? c : Labw10::wantsWhite(c) ? QColor(Qt::white) : QColor(Qt::black));
            p.drawText(r, Qt::AlignCenter, tr("Preview"));
        }
    }

private:
    int base() const { return m_more->isChecked() ? 664 : 488; }
    Field *field(int x, int y, int width)
    {
        auto *f = new Field({}, {}, this);
        f->setGeometry(x, y, width, 32);
        return f;
    }
    void unfold()
    {
        for (QWidget *w : {static_cast<QWidget *>(m_kind), static_cast<QWidget *>(m_hex), static_cast<QWidget *>(m_parts[0]), static_cast<QWidget *>(m_parts[1]), static_cast<QWidget *>(m_parts[2])})
            w->setVisible(m_more->isChecked());
        updateGeometry();
        update();
    }
    // from: the field that is being typed into, which stays as it is
    void take(const QColor &c, Field *from)
    {
        m_hue = qMax(0.f, c.hsvHueF());
        m_saturation = c.hsvSaturationF();
        m_value = c.valueF();
        refresh(from, c);
    }
    void refresh(Field *from = nullptr, const QColor &exact = {})
    {
        m_exact = exact;
        const QColor c = color();
        m_spectrum->show(m_hue, m_saturation, c);
        const QSignalBlocker quiet(m_brightness);
        m_brightness->setValue(qRound(m_value * 100));
        m_brightness->full = QColor::fromHsvF(m_hue, m_saturation, 1);
        m_brightness->update();
        if (from != m_hex)
            m_hex->setText(c.name().toUpper());
        const int rgb[] = {c.red(), c.green(), c.blue()}, hsv[] = {qRound(m_hue * 360), qRound(m_saturation * 100), qRound(m_value * 100)};
        const bool typing = from && from != m_hex;
        for (int i = 0; i < 3 && !typing; ++i)
            m_parts[i]->setText(QString::number(m_kind->current() ? hsv[i] : rgb[i]));
        update();
    }

    QString m_title;
    bool m_preview;
    Spectrum *m_spectrum;
    Brightness *m_brightness;
    MoreButton *m_more;
    Combo *m_kind;
    Field *m_hex, *m_parts[3];
    float m_hue = 0, m_saturation = 0, m_value = 0;
    QColor m_exact; // as it was given or typed, without rounding
};
} // namespace

void askForColor(QWidget *window, const QString &title, const QColor &now, bool preview, std::function<void(const QColor &)> done)
{
    auto *p = new Picker(title, now, preview);
    new Dialog(window, {}, p, {QCoreApplication::translate("ColorPicker", "Done"), QCoreApplication::translate("ColorPicker", "Cancel")}, [p, done](int button) {
        if (!button)
            done(p->color());
    });
}

#include "colorpicker.moc"

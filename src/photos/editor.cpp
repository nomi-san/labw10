// SPDX-License-Identifier: GPL-2.0-or-later
#include "editor.h"
#include "bar.h"
#include "common/controls.h"
#include "common/ui.h"
#include "sheet.h"

#include <QButtonGroup>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>

static constexpr int side = 40, row = 48;
static constexpr QRgb colors[] = {0x000000, 0x767676, 0xc8c8c8, 0xffffff, 0x880015, 0xe81123, 0xff8c00, 0xffc80e, 0x107c10, 0x6ccb5f, 0x002078, 0x0078d7, 0x60cdff, 0x5c2d91, 0xb4009e, 0xe3008c};
static constexpr QRgb yellow = 0xffe600; // of highlighters, which is brighter

static QSettings &state()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/photos.ini"), QSettings::IniFormat);
    return s;
}

// --- the list of a pen ---

namespace {
class Dot : public QAbstractButton
{
public:
    Dot(QRgb color, QWidget *parent) : QAbstractButton(parent), m_color(QColor::fromRgb(color))
    {
        setAttribute(Qt::WA_Hover);
        setProperty("noRing", true);
        setCheckable(true);
        resize(27, 28);
        setAccessibleName(m_color.name());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF middle(13.5, 14);
        p.setPen(QPen(QColor(0x96, 0x96, 0x96), 1));
        p.setBrush(m_color);
        p.drawEllipse(middle, 9, 9);
        p.setBrush(Qt::NoBrush);
        if (isChecked() || underMouse() || hasFocus()) {
            p.setPen(QPen(isChecked() ? Ui::ink(100) : Ui::ink(40), 2));
            p.drawEllipse(middle, 12, 12);
        }
    }

private:
    const QColor m_color;
};

class Ends : public QAbstractButton
{
public:
    Ends(int ends, const QString &name, QWidget *parent) : QAbstractButton(parent), m_ends(ends)
    {
        setAttribute(Qt::WA_Hover);
        setCheckable(true);
        resize(50, 32);
        setToolTip(name);
        setAccessibleName(name);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isChecked() || underMouse())
            p.fillRect(rect(), Ui::ink(isChecked() ? 20 : 10));
        if (isChecked())
            p.fillRect(0, height() - 2, width(), 2, Ui::accent());
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Ui::ink(100), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(10, 16), QPointF(40, 16));
        if (m_ends > 0)
            p.drawPolyline(QPolygonF{{34, 11}, {40, 16}, {34, 21}});
        if (m_ends > 1)
            p.drawPolyline(QPolygonF{{16, 11}, {10, 16}, {16, 21}});
    }

private:
    const int m_ends;
};

class PenList : public QWidget
{
public:
    PenList(BarButton *button, Drawer::What what, Drawer::Tip &tip, std::function<void()> changed)
        : QWidget(button->window(), Qt::Popup | Qt::FramelessWindowHint), m_pen(what == Drawer::Pen), m_tip(tip), m_slider(new Slider({}, 134, this)), m_changed(std::move(changed))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        resize(248, m_pen ? 178 : 130);
        auto *dots = new QButtonGroup(this), *ends = new QButtonGroup(this); // only one of each
        for (int i = 0; i < 16; ++i) {
            const QRgb color = i == 7 && !m_pen ? yellow : colors[i];
            auto *d = new Dot(color, this);
            d->move(int(14 + 27.5 * (i % 8)), 32 + 28 * (i / 8));
            dots->addButton(d);
            d->setChecked(QColor::fromRgb(color) == tip.color);
            connect(d, &QAbstractButton::clicked, this, [this, color] {
                m_tip.color = QColor::fromRgb(color);
                m_changed();
            });
        }
        m_slider->setGeometry(60, 92, 134, 30);
        m_slider->setQuiet();
        m_slider->setAccessibleName(tr("Size"));
        m_slider->setRange(Drawer::sizes[what].first, Drawer::sizes[what].second);
        m_slider->setPageStep(4);
        m_slider->setValue(tip.size);
        connect(m_slider, &QSlider::valueChanged, this, [this](int v) {
            m_tip.size = v;
            m_changed();
            update();
        });
        const QString names[] = {tr("Line"), tr("Arrow at the end"), tr("Arrows at both ends")};
        for (int i = 0; i < 3 && m_pen; ++i) {
            auto *e = new Ends(i, names[i], this);
            e->move(60 + 58 * i, 132);
            ends->addButton(e);
            e->setChecked(i == tip.ends);
            connect(e, &QAbstractButton::clicked, this, [this, i] {
                m_tip.ends = i;
                m_changed();
            });
        }
        // below the button, but inside the window
        const QPoint corner = button->mapTo(button->window(), QPoint(button->width() / 2 - width() / 2, button->height() + 6));
        move(button->window()->mapToGlobal(QPoint(qBound(4, corner.x(), button->window()->width() - width() - 4), corner.y())));
    }

protected:
    static QString tr(const char *text) { return QCoreApplication::translate("Editor", text); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Ui::theme().popupLine);
        p.fillRect(rect().adjusted(1, 1, -1, -1), Ui::theme().popup);
        p.setPen(Ui::ink(100));
        p.setFont(Ui::font(Ui::body));
        Ui::line(p, QPointF(14, 9), tr("Color"));
        Ui::line(p, QPointF(14, 97), tr("Size"));
        Ui::line(p, QPointF(206, 97), QString::number(m_tip.size));
        if (m_pen)
            Ui::line(p, QPointF(14, 138), tr("Ends"));
    }

private:
    const bool m_pen;
    Drawer::Tip &m_tip;
    Slider *m_slider;
    std::function<void()> m_changed;
};
} // namespace

// A shape for the part that stays
class RatioButton : public QPushButton
{
public:
    explicit RatioButton(QWidget *parent) : QPushButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setProperty("ringInside", true);
        setFocusPolicy(Qt::TabFocus);
        resize(62, side);
    }
    bool chosen = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (underMouse() || isDown())
            p.fillRect(rect(), Ui::ink(isDown() ? 20 : 10));
        const QFont f = Ui::font(Ui::small, chosen ? QFont::DemiBold : QFont::Normal);
        p.setFont(f);
        p.setPen(Ui::ink(100));
        Ui::line(p, QPointF((width() - Ui::widthOf(f, text())) / 2, 12), text());
        if (chosen)
            p.fillRect(8, height() - 2, width() - 16, 2, Ui::accent());
    }
};

// --- the bar ---

Editor::Editor(View *view, QWidget *parent) : QWidget(parent), m_view(view), m_drawer(new Drawer(view, this)), m_cropper(new Cropper(view, this))
{
    const auto button = [this](const char *symbol, const QString &name, auto run) {
        auto *b = new BarButton(QString::fromLatin1(symbol), name, this);
        connect(b, &QPushButton::clicked, this, run);
        return b;
    };
    m_back = button("arrow-left", tr("Exit editing (Esc)"), [this] { Q_EMIT left(); });
    m_undo = button("undo", tr("Undo (Ctrl+Z)"), [this] { undo(); });
    m_redo = button("redo", tr("Redo (Ctrl+Y)"), [this] { redo(); });
    m_pen = button("pen", tr("Pen"), [this] { choose(Drawer::Pen); });
    m_highlighter = button("highlighter", tr("Highlighter"), [this] { choose(Drawer::Highlighter); });
    m_eraser = button("eraser", tr("Eraser"), [this] { choose(Drawer::Eraser); });
    m_clear = button("delete", tr("Clear all marks"), [this] {
        m_sheet->clear();
        m_view->revise(m_sheet->picture());
        Q_EMIT changed();
    });
    m_crop = button("crop", tr("Crop and rotate"), [this] { crop(); });
    m_copy = button("copy", tr("Copy (Ctrl+C)"), [this] { Q_EMIT copied(); });
    m_save = button("save", {}, [this] { Q_EMIT saved(); });
    m_left = button("rotate", tr("Rotate left (Ctrl+,)"), [this] { turn(3); });
    m_left->setMirrored();
    m_right = button("rotate", tr("Rotate right (Ctrl+.)"), [this] { turn(1); });
    for (int i = 0; i < 6; ++i) {
        auto *r = new RatioButton(this);
        connect(r, &QPushButton::clicked, this, [this, i] { chooseRatio(i); });
        m_ratios << r;
    }
    m_apply = new Button(tr("Apply"), this);
    m_apply->setAccent();
    m_cancel = new Button(tr("Cancel"), this);
    for (Button *b : {m_apply, m_cancel})
        b->setFocusPolicy(Qt::TabFocus);
    connect(m_apply, &QPushButton::clicked, this, &Editor::apply);
    connect(m_cancel, &QPushButton::clicked, this, [this] { setCropping(false); });

    connect(m_drawer, &Drawer::drawn, this, [this](const Stroke &stroke) {
        m_sheet->draw(stroke);
        m_view->revise(m_sheet->picture(), [&stroke](QPainter &p) { stroke.draw(p); });
        Q_EMIT changed();
    });
    connect(m_drawer, &Drawer::erased, this, [this](qsizetype stroke) {
        m_sheet->erase(stroke);
        m_view->revise(m_sheet->picture());
        Q_EMIT changed();
    });
    connect(this, &Editor::changed, this, &Editor::refresh);

    const auto tip = [](const QString &name, QRgb color, int size, std::pair<int, int> range) {
        const QColor c(state().value(name + QStringLiteral("/color")).toString());
        return Drawer::Tip{c.isValid() ? c : QColor::fromRgb(color), qBound(range.first, state().value(name + QStringLiteral("/size"), size).toInt(), range.second), qBound(0, state().value(name + QStringLiteral("/ends")).toInt(), 2)};
    };
    m_drawer->tips[Drawer::Pen] = tip(QStringLiteral("pen"), 0xe81123, 4, Drawer::sizes[0]);
    m_drawer->tips[Drawer::Highlighter] = tip(QStringLiteral("highlighter"), yellow, 36, Drawer::sizes[1]);
    m_drawer->tips[Drawer::Highlighter].ends = 0;
    hide();
}

void Editor::begin(Sheet *sheet, bool photo)
{
    m_sheet = sheet;
    m_photo = photo;
    m_cropping = false;
    m_drawer->sheet = sheet;
    // A pen of this size looks the same on every picture that fits into the window.
    m_drawer->unit = m_view->devicePixelRatioF() / m_view->least();
    m_view->setTool(m_resting ? nullptr : static_cast<Tool *>(m_drawer));
    refresh();
    Q_EMIT shapeChanged();
}

void Editor::end()
{
    m_sheet = nullptr;
    m_drawer->sheet = nullptr;
    m_cropping = false;
    m_view->setTool(nullptr);
    Q_EMIT shapeChanged();
}

void Editor::setSaving(const QString &tip) { m_save->setSymbol(QStringLiteral("save"), tip); }

void Editor::rest(bool on)
{
    m_resting = on;
    if (m_sheet)
        m_view->setTool(on ? nullptr : m_cropping ? static_cast<Tool *>(m_cropper) : m_drawer);
}

QColor Editor::ground() const { return m_cropping ? QColor(82, 86, 92) : QColor(0xee, 0xf3, 0xfa); }

void Editor::refresh()
{
    if (!m_sheet)
        return;
    m_undo->setEnabled(m_sheet->canUndo());
    m_redo->setEnabled(m_sheet->canRedo());
    m_clear->setEnabled(!m_sheet->strokes().isEmpty());
    m_pen->setChosen(m_drawer->what == Drawer::Pen);
    m_highlighter->setChosen(m_drawer->what == Drawer::Highlighter);
    m_eraser->setChosen(m_drawer->what == Drawer::Eraser);
    for (int i = 0; i < m_ratios.size(); ++i) {
        m_ratios[i]->setText(nameOf(i));
        m_ratios[i]->chosen = i == m_ratio;
        m_ratios[i]->update();
    }
    layOut();
}

int Editor::heightFor(int width) const { return m_cropping && width < 700 ? 2 * row : row; }

void Editor::layOut()
{
    const int y = (row - side) / 2;
    for (BarButton *b : {m_undo, m_redo, m_pen, m_highlighter, m_eraser, m_clear, m_crop, m_copy, m_save})
        b->setVisible(!m_cropping);
    m_back->setVisible(!m_cropping && m_photo);
    for (QWidget *w : std::initializer_list<QWidget *>{m_left, m_right, m_apply, m_cancel})
        w->setVisible(m_cropping);
    for (RatioButton *r : std::as_const(m_ratios))
        r->setVisible(m_cropping);
    if (m_cropping) {
        m_left->move(8, y);
        m_right->move(48, y);
        const int wide = 92;
        m_cancel->setGeometry(width() - 12 - wide, (row - 32) / 2, wide, 32);
        m_apply->setGeometry(width() - 20 - 2 * wide, (row - 32) / 2, wide, 32);
        const bool below = heightFor(width()) > row;
        int x = (width() - int(m_ratios.size()) * 64) / 2;
        if (!below)
            x = qBound(96, x, m_apply->x() - 8 - int(m_ratios.size()) * 64);
        for (RatioButton *r : std::as_const(m_ratios)) {
            r->move(x, below ? row + y : y);
            x += 64;
        }
        return;
    }
    int x = 8;
    for (BarButton *b : {m_back, m_undo, m_redo})
        if (b != m_back || m_photo) {
            b->move(x, y);
            x += side;
        }
    m_save->move(width() - 8 - side, y);
    m_copy->move(width() - 8 - 2 * side, y);
    const QList<BarButton *> middle{m_pen, m_highlighter, m_eraser, m_clear, m_crop};
    x = qBound(x, (width() - int(middle.size()) * side) / 2, qMax(x, m_copy->x() - int(middle.size()) * side));
    for (BarButton *b : middle) {
        b->move(x, y);
        x += side;
    }
}

void Editor::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
}

// A second click on the pen in use opens its list.
void Editor::choose(Drawer::What what)
{
    if (m_drawer->what == what && what != Drawer::Eraser) {
        auto *l = new PenList(what == Drawer::Pen ? m_pen : m_highlighter, what, m_drawer->tips[what], [this, what] {
            const Drawer::Tip &t = m_drawer->tips[what];
            const QString name = what == Drawer::Pen ? QStringLiteral("pen") : QStringLiteral("highlighter");
            state().setValue(name + QStringLiteral("/color"), t.color.name());
            state().setValue(name + QStringLiteral("/size"), t.size);
            state().setValue(name + QStringLiteral("/ends"), t.ends);
        });
        connect(l, &QObject::destroyed, m_view, [view = m_view] { view->setFocus(); });
        l->show();
    }
    m_drawer->what = what;
    m_view->setFocus();
    refresh();
}

void Editor::undo()
{
    if (!m_sheet || m_cropping || !m_sheet->canUndo())
        return;
    m_sheet->undo();
    m_view->revise(m_sheet->picture());
    Q_EMIT changed();
}

void Editor::redo()
{
    if (!m_sheet || m_cropping || !m_sheet->canRedo())
        return;
    m_sheet->redo();
    m_view->revise(m_sheet->picture());
    Q_EMIT changed();
}

// While it is being cropped, this belongs to the cropping. Otherwise it is a step of its own.
void Editor::turn(int turns)
{
    if (!m_sheet)
        return;
    if (!m_cropping) {
        m_sheet->cut(QRect({}, turns & 1 ? m_sheet->picture().size().transposed() : m_sheet->picture().size()), turns);
        m_view->setPicture(m_sheet->picture());
        Q_EMIT changed();
        return;
    }
    m_turns = (m_turns + turns) & 3;
    m_cropper->turn(turns);
    m_view->setPicture(m_view->picture().transformed(QTransform().rotate(90 * turns)));
    if (m_ratio > 2)
        m_flipped = !m_flipped;
    refresh();
}

// --- cropping ---

static constexpr std::pair<int, int> shapes[] = {{0, 0}, {0, 0}, {1, 1}, {16, 9}, {4, 3}, {3, 2}};

double Editor::ratioOf(int n) const
{
    const QSize s = m_view->picture().size();
    if (n < 2)
        return n ? double(s.width()) / s.height() : 0;
    const auto [a, b] = shapes[n];
    return m_flipped ? double(b) / a : double(a) / b;
}

QString Editor::nameOf(int n) const
{
    if (n < 3)
        return n == 0 ? tr("Free") : n == 1 ? tr("Original") : tr("Square");
    const auto [a, b] = shapes[n];
    return QStringLiteral("%1 : %2").arg(m_flipped ? b : a).arg(m_flipped ? a : b);
}

// A second click on the same one turns it.
void Editor::chooseRatio(int n)
{
    if (n > 2 && n == m_ratio)
        m_flipped = !m_flipped;
    m_ratio = n;
    m_cropper->setRatio(ratioOf(n));
    m_view->setFocus();
    refresh();
}

void Editor::setCropping(bool on)
{
    if (m_cropping == on || !m_sheet)
        return;
    m_cropping = on;
    const QSize s = m_sheet->picture().size();
    m_turns = m_ratio = 0;
    m_flipped = s.height() > s.width();
    m_view->setPicture(m_sheet->picture());
    m_cropper->begin(s);
    m_view->setTool(on ? static_cast<Tool *>(m_cropper) : m_drawer);
    m_view->setFocus();
    refresh();
    Q_EMIT shapeChanged();
}

void Editor::crop()
{
    if (!m_cropping && !m_resting)
        setCropping(true);
}

void Editor::apply()
{
    if (!m_cropping)
        return;
    const QRect part = m_cropper->part();
    const int turns = m_turns;
    m_sheet->cut(part, turns);
    setCropping(false);
    Q_EMIT changed();
}

bool Editor::escape()
{
    if (!m_cropping)
        return false;
    setCropping(false);
    return true;
}

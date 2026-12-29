// SPDX-License-Identifier: GPL-2.0-or-later
#include "dialog.h"
#include "controls.h"
#include "scroll.h"
#include "ui.h"

#include <QApplication>
#include <LayerShellQt/window.h>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

static constexpr int room = 24, gap = 4, titleHeight = 27;

namespace {
// Fades the window and keeps the mouse away from it
class Fade : public QWidget
{
public:
    explicit Fade(QWidget *window) : QWidget(window)
    {
        setProperty("covers", true);
        setGeometry(window->rect());
        window->installEventFilter(this);
        show();
        raise();
    }
    static void paint(QPainter &p, const QRect &r)
    {
        QColor c = Ui::theme().window;
        c.setAlphaF(0.6f);
        p.fillRect(r, c);
    }

protected:
    void paintEvent(QPaintEvent *) override { QPainter p(this); paint(p, rect()); }
    void mousePressEvent(QMouseEvent *) override {}
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return false;
    }
};
} // namespace

Dialog::Dialog(QWidget *window, const QString &title, QWidget *content, const QStringList &buttons, std::function<void(int)> done, QScreen *screen)
    : QWidget(screen ? nullptr : window), m_title(title), m_content(content), m_done(std::move(done)), m_before(QApplication::focusWidget())
{
    setAccessibleName(title);
    setFocusPolicy(Qt::NoFocus);
    setProperty("covers", true);
    m_view = new ThinScroll(content, this, OverlayBar::light);
    m_view->viewport()->installEventFilter(this);
    for (int i = 0; i < buttons.size(); ++i) {
        auto *b = new Button(buttons[i], this);
        connect(b, &QPushButton::clicked, this, [this, i] { choose(i); });
        m_buttons << b;
    }
    if (screen) {
        if (window)
            m_fade = new Fade(window);
        else
            FocusRing::install(this);
        setWindowTitle(title);
        setWindowFlag(Qt::FramelessWindowHint);
        setScreen(screen);
        layOut();
        winId(); // layer-shell needs the native window
        windowHandle()->setScreen(screen);
        auto *l = LayerShellQt::Window::get(windowHandle());
        l->setScope(QStringLiteral("labw10-question"));
        l->setLayer(LayerShellQt::Window::LayerOverlay);
        l->setAnchors({}); // the middle of the screen
        l->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
        if (window)
            connect(window, &QObject::destroyed, this, [this] { choose(int(m_buttons.size()) - 1); });
    } else {
        window->installEventFilter(this);
        layOut();
    }
    show();
    raise();
    setFocusOn(0);
}

void Dialog::setFocusOn(int button) { m_buttons[button]->setFocus(Qt::OtherFocusReason); }

void Dialog::choose(int button)
{
    hide();
    deleteLater();
    delete m_fade;
    if (m_before)
        m_before->setFocus(Qt::OtherFocusReason);
    if (m_done)
        std::exchange(m_done, {})(button);
}

void Dialog::layOut()
{
    if (parentWidget())
        setGeometry(parentWidget()->rect());
    const int inner = qBound(320, m_content->sizeHint().width(), parentWidget() ? qMin(500, width() - 2 * room - 40) : 500);
    const int high = m_content->hasHeightForWidth() ? m_content->heightForWidth(inner) : m_content->sizeHint().height();
    const int head = m_title.isEmpty() ? 19 : room + titleHeight + 16, foot = 28 + 32 + room;
    const int seen = parentWidget() ? qMin(high, qMax(80, height() - head - foot)) : high;
    m_box = QRect(0, 0, inner + 2 * room, head + seen + foot);
    if (parentWidget())
        m_box.moveCenter(rect().center());
    else
        setFixedSize(m_box.size());
    m_content->setMinimumHeight(high);
    m_view->setGeometry(m_box.x() + room, m_box.y() + head, inner, seen);
    const int n = int(m_buttons.size()), w = (inner - (n - 1) * gap) / qMax(1, n);
    for (int i = 0; i < n; ++i)
        m_buttons[i]->setGeometry(m_box.x() + room + i * (w + gap), m_box.bottom() + 1 - room - 32, w, 32);
}

void Dialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (parentWidget())
        Fade::paint(p, rect());
    p.fillRect(m_box, Ui::theme().window);
    p.setPen(parentWidget() ? QColor(0xcc, 0xcc, 0xcc) : QColor(0x70, 0x70, 0x70)); // the second one is that of windows
    p.drawRect(QRectF(m_box).adjusted(.5, .5, -.5, -.5));
    p.setPen(Ui::ink(100));
    p.setFont(Ui::font(20));
    Ui::line(p, m_box.topLeft() + QPointF(room, room), m_title);
}

void Dialog::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        choose(int(m_buttons.size()) - 1);
    else if (auto *b = qobject_cast<QPushButton *>(QApplication::focusWidget()); b && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter))
        b->click();
}

bool Dialog::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == (o == parentWidget() ? QEvent::Resize : QEvent::LayoutRequest)) { // of the window, or of the content
        layOut();
        update();
    }
    return false;
}

bool Dialog::event(QEvent *e)
{
    if (e->type() == QEvent::LayoutRequest) { // the text got longer
        layOut();
        update();
    }
    return QWidget::event(e);
}

// Tab stays inside
bool Dialog::focusNextPrevChild(bool next)
{
    QList<QWidget *> all;
    for (QWidget *w : findChildren<QWidget *>())
        if (w->isVisible() && w->isEnabled() && w->focusPolicy() & Qt::TabFocus)
            all << w;
    if (all.isEmpty())
        return true;
    const auto now = all.indexOf(QApplication::focusWidget());
    all[(now + (next ? 1 : all.size() - 1)) % all.size()]->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

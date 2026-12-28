// SPDX-License-Identifier: GPL-2.0-or-later
#include "window.h"
#include "common/battery.h"
#include "common/scroll.h"
#include "page.h"
#include "pages.h"
#include "search.h"
#include "startpage.h"
#include "common/ui.h"

#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

static constexpr int sidebar = 320, barHeight = 32, headHeight = 96, narrowBelow = 720;

// Back arrow, title and the three window buttons
class TitleBar : public QWidget
{
    Q_OBJECT
public:
    explicit TitleBar(QWidget *window) : QWidget(window) { setMouseTracking(true); }
    void setCanGoBack(bool on) { m_back = on; update(); }

Q_SIGNALS:
    void back();

protected:
    enum Part { Nothing, Back, Minimize, Maximize, Close };
    QRect rectOf(Part p) const { return p == Back ? (m_back ? QRect(0, 0, 48, barHeight) : QRect()) : QRect(width() - 46 * (Close - p + 1), 0, 46, barHeight); }
    Part at(const QPoint &pos) const
    {
        for (Part p : {Back, Minimize, Maximize, Close})
            if (rectOf(p).contains(pos))
                return p;
        return Nothing;
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const bool active = isActiveWindow();
        const qreal dpr = devicePixelRatioF();
        const std::pair<Part, QString> symbols[] = {{Back, QStringLiteral("arrow-left")}, {Minimize, QStringLiteral("minimize")},
                                                    {Maximize, window()->isMaximized() ? QStringLiteral("restore") : QStringLiteral("maximize")}, {Close, QStringLiteral("close")}};
        for (const auto &[part, symbol] : symbols) {
            const QRect r = rectOf(part);
            if (r.isEmpty())
                continue;
            const bool hot = m_hover == part, down = hot && m_down == part;
            if (hot)
                p.fillRect(r, part == Close ? QColor(down ? 0xf1707a : 0xe81123) : Ui::ink(down ? 20 : 10));
            const int size = part == Back ? 12 : 10;
            p.drawPixmap(r.x() + (r.width() - size) / 2, (barHeight - size) / 2, Labw10::symbol(symbol, size, hot && part == Close ? QColor(Qt::white) : Ui::ink(active || hot ? 100 : 40), dpr));
        }
        p.setPen(Ui::ink(100));
        p.setFont(Ui::font(Ui::small));
        Ui::line(p, QPointF(m_back ? 62 : 14, 8), window()->windowTitle());
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton && m_down == Nothing && m_moving) {
            m_moving = false;
            window()->windowHandle()->startSystemMove();
        }
        if (const Part p = at(e->position().toPoint()); std::exchange(m_hover, p) != p)
            update();
    }
    void leaveEvent(QEvent *) override { m_hover = Nothing; update(); }
    void mousePressEvent(QMouseEvent *e) override
    {
        const Part p = at(e->position().toPoint());
        if (e->button() == Qt::RightButton && p == Nothing) { // the menu of the window, made by labwc
            if (auto *w = dynamic_cast<QtWaylandClient::QWaylandWindow *>(window()->windowHandle()->handle()); w && w->shellSurface())
                w->shellSurface()->showWindowMenu(w->display()->currentInputDevice());
            return;
        }
        if (e->button() != Qt::LeftButton)
            return e->ignore();
        m_down = p;
        m_moving = p == Nothing;
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        m_moving = false;
        const Part p = std::exchange(m_down, Nothing);
        update();
        if (e->button() != Qt::LeftButton || p != at(e->position().toPoint()))
            return;
        switch (p) {
        case Back: Q_EMIT back(); break;
        case Minimize: window()->showMinimized(); break;
        case Maximize: toggleMaximized(); break;
        case Close: window()->close(); break;
        case Nothing: break;
        }
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && at(e->position().toPoint()) == Nothing)
            toggleMaximized();
        else
            mousePressEvent(e);
    }

private:
    void toggleMaximized() { window()->isMaximized() ? window()->showNormal() : window()->showMaximized(); }
    bool m_back = false, m_moving = false;
    Part m_hover = Nothing, m_down = Nothing;
};

// An entry of the sidebar
class NavEntry : public QPushButton
{
    Q_OBJECT
public:
    NavEntry(const QString &symbol, const QString &text, QWidget *parent) : QPushButton(text, parent), m_symbol(symbol)
    {
        setAttribute(Qt::WA_Hover);
        setProperty("ringInside", true);
        setShortcut({}); // the & in "Power & sleep" is none
    }
    bool chosen = false, small = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isDown() || underMouse())
            p.fillRect(rect(), Ui::ink(isDown() ? 20 : 10));
        if (chosen)
            p.fillRect(0, 12, 4, 24, Ui::accent());
        p.drawPixmap(small || !property("page").isNull() ? 16 : 17, 16, Labw10::symbol(m_symbol, 16, Ui::ink(100), devicePixelRatioF()));
        p.setPen(Ui::ink(100));
        if (!small)
            Ui::headline(p, Ui::font(Ui::body), QPointF(48, 15), text());
    }

private:
    QString m_symbol;
};

static QSettings &state()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/settings.ini"), QSettings::IniFormat);
    return s;
}

Window::Window()
    : m_bar(new TitleBar(this)), m_home(new NavEntry(QStringLiteral("home"), tr("Home"), this)), m_smallHome(new NavEntry(QStringLiteral("home"), tr("Home"), this)),
      m_search(new SearchBox(this)), m_start(new StartPage(this))
{
    setWindowFlag(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setWindowTitle(tr("Settings"));
    setMinimumSize(500, 320);
    static_cast<NavEntry *>(m_smallHome)->small = true;
    FocusRing::install();

    connect(m_bar, &TitleBar::back, this, &Window::back);
    qApp->installEventFilter(this);
    for (auto *b : {m_home, static_cast<NavEntry *>(m_smallHome)})
        connect(b, &QPushButton::clicked, this, [this] { open({}); });
    // The page Battery comes and goes with the battery, which UPower tells about a moment after the start.
    connect(Battery::instance(), &Battery::changed, this, [this, before = false]() mutable {
        if (const bool there = Battery::instance()->present(); std::exchange(before, there) != there) {
            qDeleteAll(m_nav);
            m_nav.clear();
            show(m_id);
        }
    });
    const auto go = [this](const QString &page, const QString &entry) { open(page, entry); };
    connect(m_search, &SearchBox::found, this, go);
    connect(m_start, &StartPage::found, this, go);
    connect(m_start, &StartPage::open, this, [this](const QString &page) { open(page); });

    // After a change to a smaller screen, the window shrinks with it, once all screens have found their places.
    auto *settled = new QTimer(this);
    settled->setSingleShot(true);
    settled->setInterval(500);
    connect(settled, &QTimer::timeout, this, [this] {
        const QSize room = screen()->size() - QSize(0, 40);
        if (!isMaximized() && (width() > room.width() || height() > room.height()))
            resize(size().boundedTo(room).expandedTo(minimumSize()));
    });
    const auto watch = [settled](QScreen *s) { connect(s, &QScreen::geometryChanged, settled, qOverload<>(&QTimer::start)); };
    connect(qGuiApp, &QGuiApplication::screenAdded, this, watch);
    for (QScreen *s : QGuiApplication::screens())
        watch(s);

    const QSize room = screen()->availableSize();
    resize(state().value(QStringLiteral("window/size"), QSize(1200, 780)).toSize().boundedTo(QSize(room.width() - 40, room.height() - 60)));
    if (state().value(QStringLiteral("window/maximized")).toBool())
        setWindowState(Qt::WindowMaximized);
}

void Window::Open(const QString &page)
{
    open(page);
    showNormal();
    // Only the taskbar may bring windows to the front.
    const auto shell = QStringLiteral("org.labw10.Shell");
    QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Run"));
    m << QStringLiteral("activate labw10-settings");
    QDBusConnection::sessionBus().asyncCall(m);
}

void Window::open(const QString &page, const QString &entry)
{
    const QString id = pageInfo(page) ? page : QString();
    if (id != m_id || !m_shown) {
        if (isVisible())
            m_history << m_id;
        show(id);
    }
    if (m_page && !entry.isEmpty())
        QMetaObject::invokeMethod(m_page, [p = m_page, entry] { p->reveal(entry); }, Qt::QueuedConnection); // after it has its size
}

void Window::back()
{
    if (!m_history.isEmpty())
        show(m_history.takeLast());
}

void Window::show(const QString &id)
{
    const PageInfo *now = pageInfo(id), *before = pageInfo(m_id);
    m_id = id;
    m_shown = true;
    delete m_scroll;
    m_scroll = nullptr;
    m_page = nullptr;
    if (now) {
        m_page = now->create();
        m_page->addLinks(*now);
        connect(m_page, &Page::open, this, [this](const QString &page) { open(page); });
        m_scroll = new ThinScroll(m_page, this, OverlayBar::light);
        m_scroll->show();
    }
    if (now && !now->category.isEmpty() && (m_nav.isEmpty() || !before || before->category != now->category)) {
        qDeleteAll(m_nav);
        m_nav.clear();
        for (const PageInfo &p : pages()) {
            if (p.category != now->category || !p.useful())
                continue;
            auto *n = new NavEntry(p.symbol, p.title, this);
            n->setProperty("page", p.id);
            connect(n, &QPushButton::clicked, this, [this, page = p.id] { open(page); });
            m_nav << n;
        }
    }
    for (NavEntry *n : std::as_const(m_nav)) {
        n->chosen = n->property("page").toString() == id;
        n->update();
    }
    m_bar->setCanGoBack(!m_history.isEmpty());
    layOut();
    if (isVisible())
        setFocus(Qt::OtherFocusReason); // Tab then starts at the top
    update();
}

Window::Shape Window::shape() const
{
    const PageInfo *p = pageInfo(m_id);
    return !p ? Start : p->category.isEmpty() ? Alone : width() < narrowBelow ? Narrow : WithSidebar;
}

void Window::layOut()
{
    const Shape s = shape();
    m_bar->setGeometry(0, 0, width(), barHeight);
    m_bar->raise();
    m_start->setVisible(s == Start);
    m_start->setNarrow(width() < narrowBelow);
    m_start->setGeometry(0, 0, width(), height());
    const bool side = s == WithSidebar;
    m_home->setVisible(side);
    m_search->setVisible(side);
    for (int i = 0; i < m_nav.size(); ++i) {
        m_nav[i]->setVisible(side);
        m_nav[i]->setGeometry(0, 200 + i * 48, sidebar, 48);
    }
    m_home->setGeometry(0, 48, sidebar, 48);
    m_search->setGeometry(16, 104, 288, 32);
    m_smallHome->setVisible(s == Narrow || s == Alone);
    m_smallHome->setGeometry(s == Alone ? 10 : 2, 48, 48, 48);
    if (m_scroll) {
        const int left = side ? sidebar : 0;
        m_page->setEdge(s == Narrow ? 16 : 24);
        m_scroll->setGeometry(left, headHeight, width() - left, height() - headHeight);
    }
}

void Window::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const Shape s = shape();
    p.fillRect(rect(), Ui::theme().window);
    const PageInfo *page = pageInfo(m_id);
    if (!page)
        return;
    int x = sidebar + 24;
    if (s == WithSidebar) {
        p.fillRect(0, 0, sidebar, height(), Ui::theme().side);
        p.setPen(Ui::ink(100));
        p.setFont(Ui::font(Ui::body, QFont::DemiBold));
        for (const Category &c : categories())
            if (c.id == page->category)
                Ui::line(p, QPointF(16, 156), c.title);
    } else {
        if (s == Narrow)
            p.fillRect(0, 0, width(), headHeight, Ui::theme().side);
        x = s == Narrow ? 50 : 67;
    }
    p.setPen(Ui::ink(100));
    Ui::headline(p, Ui::font(28, 350), QPointF(x, 52), page->title);
}

void Window::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::ActivationChange || e->type() == QEvent::WindowStateChange)
        m_bar->update();
    QWidget::changeEvent(e);
}

void Window::closeEvent(QCloseEvent *e)
{
    state().setValue(QStringLiteral("window/maximized"), isMaximized());
    if (!isMaximized())
        state().setValue(QStringLiteral("window/size"), size());
    QWidget::closeEvent(e);
}

// The button on the side of a mouse and Alt+Left go back, wherever the pointer or the focus is in the window.
bool Window::eventFilter(QObject *o, QEvent *e)
{
    const auto isBack = [e] {
        if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick)
            return static_cast<QMouseEvent *>(e)->button() == Qt::BackButton;
        if (e->type() != QEvent::KeyPress)
            return false;
        const auto *k = static_cast<QKeyEvent *>(e);
        return k->key() == Qt::Key_Back || (k->key() == Qt::Key_Left && k->modifiers() == Qt::AltModifier);
    };
    if (o->isWidgetType() && static_cast<QWidget *>(o)->window() == this && isBack()) {
        for (auto *w = static_cast<QWidget *>(o); w; w = w->parentWidget())
            if (w->property("covers").toBool()) // a question waits for its answer
                return false;
        back();
        return true;
    }
    return QWidget::eventFilter(o, e);
}

void Window::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::BackButton)
        back();
    else if (QWidget *f = focusWidget()) // a click on an empty place ends typing, as in Windows
        f->clearFocus();
}

#include "window.moc"

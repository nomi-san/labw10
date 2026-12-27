// SPDX-License-Identifier: GPL-2.0-or-later
#include "taskbar.h"
#include "common/apps.h"
#include "common/clockwatch.h"
#include "common/data.h"
#include "common/toplevels.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "searchbox.h"
#include "shell.h"
#include "tasklist.h"
#include "tray.h"

#include <QApplication>
#include <QDateTime>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>
#include <QSettings>
#include <QWindow>
#include <QtMath>

BarButton::BarButton(int along, QWidget *parent) : QWidget(parent) { setFixedSize(Look::dock.size(along)); }

void BarButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QRect lit = Look::dock.upright() ? rect().adjusted(0, 0, 0, -m_gap) : rect().adjusted(0, 0, -m_gap, 0);
    if (const int white = m_down ? 0x11 : m_checked ? m_hover ? m_openHover : m_open : m_hover ? 0x19 : 0)
        p.fillRect(lit, Look::over(Look::bar, white));
    paintContent(p);
}

bool BarButton::event(QEvent *e)
{
    if (e->type() != QEvent::ToolTip)
        return QWidget::event(e);
    Look::tip(this, static_cast<QHelpEvent *>(e)->pos(), rect(), toolTip());
    return true;
}

void BarButton::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::RightButton)
        Q_EMIT menuRequested(e->globalPosition().toPoint());
    else if (e->button() == Qt::LeftButton)
        m_down = true;
    update();
}

void BarButton::mouseReleaseEvent(QMouseEvent *e)
{
    if (std::exchange(m_down, false) && rect().contains(e->position().toPoint()))
        Q_EMIT clicked();
    update();
}

namespace {

// The logo that the distribution brings along. /etc/os-release tells its name, except on Debian. For openSUSE it is the head of
// the chameleon, which belongs to its welcome program, or else the sign of Tumbleweed, which is in no icon theme.
QImage distributionLogo()
{
    const QString named = QSettings(QStringLiteral("/etc/os-release"), QSettings::IniFormat).value(QStringLiteral("LOGO")).toString();
    for (const QString &name : {QStringLiteral("org.opensuse.Welcome"), named, QSysInfo::productType() + QStringLiteral("-logo")})
        if (const QImage i = QIcon::fromTheme(name).pixmap(QSize(96, 96), 1.0).toImage(); !i.isNull())
            return i;
    return QIcon(QStringLiteral("/usr/share/pixmaps/distribution-logos/square-symbolic.svg")).pixmap(QSize(96, 96), 1.0).toImage();
}

class StartButton : public BarButton
{
public:
    explicit StartButton(QWidget *parent) : BarButton(Look::dock.start, parent)
    {
        m_open = m_openHover = 0x11;
        const QImage logo = distributionLogo();
        QRect area;
        int points = 0;
        for (int y = 0; y < logo.height(); ++y)
            for (int x = 0; x < logo.width(); ++x)
                if (qAlpha(logo.pixel(x, y)) > 127) {
                    area |= QRect(x, y, 1, 1);
                    ++points;
                }
        if (points)
            m_logo = logo.copy(area); // without the empty edges, which differ a lot
        m_colourful = points > 0.7 * area.width() * area.height(); // a drawing on a disc or a square: in one colour it would only be a spot
    }

protected:
    void paintContent(QPainter &p) override
    {
        // Like the logo of Windows it is white, and takes the accent colour on hover.
        const QColor c = m_hover || m_checked ? Labw10::accent().lighter(130) : QColor(Qt::white);
        if (!m_logo.isNull()) {
            const qreal dpr = devicePixelRatioF();
            const int size = qRound(20 * dpr);
            QPixmap logo = QPixmap::fromImage(m_logo.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            if (!m_colourful)
                logo = Look::filled(logo, c);
            const QPointF corner(qFloor((width() * dpr - logo.width()) / 2) / dpr, qFloor((height() * dpr - logo.height()) / 2) / dpr);
            logo.setDevicePixelRatio(dpr);
            p.drawPixmap(corner, logo);
            return;
        }
        // labw10's own symbol: a flask from the laboratory, 16 px large
        p.translate((width() - 16) / 2, (height() - 16) / 2);
        p.fillRect(QRect(4, 0, 8, 2), c);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath glass({6, 2});
        glass.lineTo(6, 6);
        glass.lineTo(1.6, 13);
        glass.quadTo(0.9, 15, 2.8, 15);
        glass.lineTo(13.2, 15);
        glass.quadTo(15.1, 15, 14.4, 13);
        glass.lineTo(10, 6);
        glass.lineTo(10, 2);
        p.strokePath(glass, QPen(c, 2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPolygon(QPolygonF({{3.5, 10}, {12.5, 10}, {14.5, 14}, {1.5, 14}})); // reaches into the outline, so that no seam shows
    }

private:
    QImage m_logo;
    bool m_colourful = false;
};

// Takes the place of the search box if the user wants that, on the other screens, and in an upright taskbar
class SearchIcon : public BarButton
{
public:
    explicit SearchIcon(QWidget *parent) : BarButton(Look::dock.start, parent) {}

protected:
    void paintContent(QPainter &p) override
    {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::FlatCap));
        if (Look::dock.small) {
            p.translate((width() - 16) / 2, (height() - 16) / 2);
            p.drawEllipse(QPointF(9.5, 6.5), 5.5, 5.5);
            p.drawLine(QPointF(5.6, 10.4), QPointF(0.6, 15.4));
        } else {
            p.translate((width() - 48) / 2, (height() - 40) / 2);
            p.drawEllipse(QPointF(26, 18), 8, 8);
            p.drawLine(QPointF(20.5, 23.5), QPointF(13.7, 30.3));
        }
    }
};

class Clock : public BarButton
{
public:
    explicit Clock(QWidget *parent) : BarButton(Look::dock.clock, parent)
    {
        m_open = 0;
        m_openHover = 0x19;
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &Clock::tick);
        connect(ClockWatch::instance(), &ClockWatch::set, this, &Clock::tick);
        tick();
    }

protected:
    void paintContent(QPainter &p) override
    {
        const QDateTime now = QDateTime::currentDateTime();
        p.setFont(Labw10::uiFont());
        p.setPen(Qt::white);
        const int down = devicePixelRatioF() > 1; // measured at 100% and 150%
        const auto line = [&](int y, const char *key, const char *fallback) {
            const QString format = Labw10::settings().value(QLatin1StringView(key), QLatin1StringView(fallback)).toString();
            Look::text(p, QRect(0, y + down, width(), 16), Qt::AlignHCenter, now.toString(format), Look::Ink::Taskbar);
        };
        const bool upright = Look::dock.upright();
        line(upright ? 12 : Look::dock.small ? 6 : 2, "clock/time", "h:mm AP");
        if (upright || !Look::dock.small)
            line(upright ? 29 : 20, "clock/date", "M/d/yy");
    }
    void enterEvent(QEnterEvent *e) override
    {
        setToolTip(QLocale().toString(QDate::currentDate(), QLocale::LongFormat));
        BarButton::enterEvent(e);
    }

private:
    void tick()
    {
        update();
        m_timer.start(60000 - QTime::currentTime().msecsSinceStartOfDay() % 60000 + 20);
    }
    QTimer m_timer;
};

class ActionButton : public BarButton
{
public:
    explicit ActionButton(QWidget *parent) : BarButton(Look::dock.action, parent)
    {
        m_gap = 8; // so that it is clear where the strip next to it starts
        connect(Shell::instance(), &Shell::unreadChanged, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintContent(QPainter &p) override
    {
        const int unread = Shell::instance()->unread();
        const qreal dpr = devicePixelRatioF();
        const bool upright = Look::dock.upright();
        const QPoint at = upright ? QPoint((width() - 16) / 2, 8) : QPoint(12, (height() - 16) / 2);
        p.drawPixmap(at, Look::shellIcon(unread ? QStringLiteral("notify-new") : QStringLiteral("notify-empty"), 16, dpr));
        if (!unread || (Look::dock.small && !upright)) // no room for the number
            return;
        const QString n = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
        p.setFont(Labw10::uiFont());
        const int w = qMax(17, (p.fontMetrics().horizontalAdvance(n) + 6) | 1); // odd, because its middle is in the middle of a pixel
        const QRect badge(at.x() + 15 - w / 2, at.y() + 7, w, 17);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x33, 0x33, 0x33, 0xa7));
        p.drawRoundedRect(badge.adjusted(1, 1, -1, -1), 7.5, 7.5);
        p.setPen(QPen(QColor(0xab, 0xab, 0xab, 0xba), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(badge).adjusted(.5, .5, -.5, -.5), 8, 8);
        p.setPen(Qt::white);
        Look::text(p, QRect(badge.x(), badge.y() - 1, w, 16), Qt::AlignHCenter, n, Look::Ink::Taskbar);
    }
};

// The thin strip at the far end that shows the desktop
class PeekButton : public BarButton
{
public:
    explicit PeekButton(QWidget *parent) : BarButton(Look::peekLength, parent)
    {
        setToolTip(QStringLiteral("Show desktop"));
        setAcceptDrops(true);
        m_rest.setSingleShot(true);
        m_rest.setInterval(Preview::rest);
        connect(&m_rest, &QTimer::timeout, this, [] {
            if (auto *windows = Toplevels::instance(); !windows->isDesktopShown())
                windows->toggleShowDesktop();
        });
    }

protected:
    void dragEnterEvent(QDragEnterEvent *) override { m_rest.start(); } // Files are dropped on the desktop then.
    void dragLeaveEvent(QDragLeaveEvent *) override { m_rest.stop(); }
    void paintContent(QPainter &p) override
    {
        const QColor line(0x70, 0x70, 0x70);
        Look::dock.upright() ? p.fillRect(0, 0, width(), 1, line) : p.fillRect(0, 0, 1, height(), line);
    }

private:
    QTimer m_rest;
};

class Strip : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *e) override { QPainter(this).fillRect(e->rect(), Look::bar); }
};

} // namespace

using W = LayerShellQt::Window;

static bool on(const char *key) { return Labw10::settings().value(QLatin1StringView(key), true).toBool(); }

// hidden, icon or box
static QString searchMode()
{
    const QString s = Labw10::settings().value(QStringLiteral("taskbar/search"), QStringLiteral("box")).toString();
    return s == u"true" ? QStringLiteral("box") : s == u"false" ? QStringLiteral("hidden") : s; // it was only on or off once
}

static W::Anchors anchors()
{
    W::Anchors a = W::Anchors(W::AnchorTop) | W::AnchorBottom | W::AnchorLeft | W::AnchorRight;
    switch (Look::dock.edge) {
    case Look::Edge::Left: return a.setFlag(W::AnchorRight, false);
    case Look::Edge::Top: return a.setFlag(W::AnchorBottom, false);
    case Look::Edge::Right: return a.setFlag(W::AnchorLeft, false);
    default: return a.setFlag(W::AnchorTop, false);
    }
}

Taskbar::Taskbar(QScreen *screen, bool main)
    : m_screen(screen), m_main(main), m_strip(new Strip(this)), m_start(new StartButton(m_strip)), m_clock(new Clock(m_strip)),
      m_action(new ActionButton(m_strip)), m_peek(new PeekButton(m_strip)), m_searchIcon(new SearchIcon(m_strip)),
      m_search(new SearchBox(Look::dock.size(Look::dock.search), m_strip)), m_tasks(new TaskList(main, m_strip))
{
    const Look::Dock &dock = Look::dock;
    setAttribute(dock.autoHide ? Qt::WA_TranslucentBackground : Qt::WA_OpaquePaintEvent);
    setScreen(screen);
    resize(dock.on(screen->geometry()).size());
    Look::panel(this, QStringLiteral("labw10-taskbar"), W::LayerTop, anchors(), dock.autoHide ? 0 : dock.thick);
    windowHandle()->setScreen(screen);

    m_peek->setVisible(main);
    if (main) {
        auto *tray = new TrayArea(m_strip);
        m_tray = tray;
        connect(tray, &TrayArea::resized, this, &Taskbar::place);
    }

    Shell *shell = Shell::instance();
    connect(m_start, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::Start, m_screen); });
    connect(m_clock, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::CalendarInfo, m_screen); });
    connect(m_action, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::NotificationList, m_screen); });
    connect(m_searchIcon, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::Search, m_screen); });
    connect(m_peek, &BarButton::clicked, this, [] { Flyout::dismissAll(); Toplevels::instance()->toggleShowDesktop(); });
    for (BarButton *b : {m_start, m_clock, m_action, m_peek, m_searchIcon})
        connect(b, &BarButton::menuRequested, this, &Taskbar::contextMenu);
    connect(shell, &Shell::openStateChanged, this, [=, this] {
        m_start->setChecked(shell->isOpen(Shell::Start, m_screen));
        m_clock->setChecked(shell->isOpen(Shell::CalendarInfo, m_screen));
        m_action->setChecked(shell->isOpen(Shell::NotificationList, m_screen));
        m_searchIcon->setChecked(shell->isOpen(Shell::Search, m_screen));
        if (m_slide && shell->anyOpen(m_screen))
            slide(true);
        askForKeyboard();
    });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, &Taskbar::askForKeyboard);
    m_search->installEventFilter(this);
    connect(shell, &Shell::settingsChanged, this, &Taskbar::applySettings);
    applySettings();

    if (dock.autoHide) {
        m_slide = new QPropertyAnimation(m_strip, "pos", this);
        m_slide->setDuration(200);
        m_slide->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_slide, &QPropertyAnimation::finished, this, [this] { // only the visible line takes the pointer then
            windowHandle()->setMask(m_in ? QRegion() : QRegion(rect() & m_strip->geometry()));
        });
        m_watch.setInterval(400);
        connect(&m_watch, &QTimer::timeout, this, [this] { if (!inUse()) slide(false); });
        m_watch.start();
        windowHandle()->installEventFilter(this);
    }
    show();
    // Wayland does not tell a panel where it is, but menus are placed relative to it.
    const auto takePlace = [this, screen] { setGeometry(Look::dock.on(screen->geometry())); };
    takePlace();
    connect(screen, &QScreen::geometryChanged, this, takePlace);
}

void Taskbar::applySettings()
{
    const QString search = searchMode();
    const bool box = search == u"box" && m_main && !Look::dock.upright();
    m_search->setVisible(box);
    m_searchIcon->setVisible(search != u"hidden" && !box);
    m_clock->setVisible(on("tray/clock"));
    m_action->setVisible(m_main && on("tray/actionCenter"));
    place();
}

void Taskbar::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(e->rect(), m_slide ? QColor(Qt::transparent) : Look::bar);
}

void Taskbar::resizeEvent(QResizeEvent *)
{
    m_strip->resize(size());
    place();
}

void Taskbar::place()
{
    const Look::Dock &dock = Look::dock;
    int from = 0, to = dock.along(size());
    const auto put = [&](QWidget *w, int at) { w->move(dock.upright() ? QPoint(0, at) : QPoint(at, 0)); };
    for (QWidget *w : {static_cast<QWidget *>(m_start), m_search, static_cast<QWidget *>(m_searchIcon)}) {
        if (w->isHidden())
            continue;
        put(w, from);
        from += dock.along(w->size());
    }
    for (QWidget *w : {static_cast<QWidget *>(m_peek), static_cast<QWidget *>(m_action), static_cast<QWidget *>(m_clock), m_tray}) {
        if (!w || w->isHidden())
            continue;
        to -= dock.along(w->size());
        put(w, to);
    }
    put(m_tasks, from);
    m_tasks->resize(dock.size(qMax(0, to - from)));
}

int Taskbar::searchBoxStart() const { return Look::dock.along(m_search->pos()); }

// While the taskbar is hidden, a line of two pixels stays.
void Taskbar::slide(bool in)
{
    if (!m_slide || std::exchange(m_in, in) == in)
        return;
    const int far = Look::dock.thick - 2;
    const QPoint out = Look::dock.edge == Look::Edge::Left ? QPoint(-far, 0) : Look::dock.edge == Look::Edge::Top ? QPoint(0, -far)
                     : Look::dock.edge == Look::Edge::Right ? QPoint(far, 0) : QPoint(0, far);
    m_slide->stop();
    m_slide->setStartValue(m_strip->pos());
    m_slide->setEndValue(in ? QPoint() : out);
    m_slide->start();
    if (in) {
        windowHandle()->setMask({});
        m_watch.start();
    } else {
        m_watch.stop();
    }
}

// The taskbar stays as long as the pointer or the keyboard is there, or something that belongs to it is open.
bool Taskbar::inUse() const
{
    return underMouse() || m_dragged || isActiveWindow() || QApplication::activePopupWidget() || Preview::instance()->isVisible() || Shell::instance()->anyOpen(m_screen);
}

// A click on the taskbar takes the keyboard away from the active window. The taskbar asks for that only now, because
// labwc would otherwise also give it the keyboard when it appears.
void Taskbar::enterEvent(QEnterEvent *)
{
    slide(true);
    m_entered = true;
    askForKeyboard();
}

// The start menu and the search keep the keyboard during a click into the search box, because it belongs to them. Otherwise it would go
// to a program once the right-click menu of the box is closed.
void Taskbar::askForKeyboard()
{
    const Shell *shell = Shell::instance();
    const bool theirs = m_search->underMouse() && (shell->isOpen(Shell::Start, m_screen) || shell->isOpen(Shell::Search, m_screen));
    const auto want = theirs ? W::KeyboardInteractivityNone : W::KeyboardInteractivityOnDemand;
    W *panel = W::get(windowHandle());
    if (!m_entered || panel->keyboardInteractivity() == want || (theirs && QGuiApplication::focusWindow() == windowHandle())) // they do not have it yet
        return;
    panel->setKeyboardInteractivity(want);
    update(0, 0, 1, 1); // sends the change
}

bool Taskbar::eventFilter(QObject *o, QEvent *e)
{
    if (o == windowHandle()) { // Files are dragged to a taskbar that hides itself.
        if (e->type() == QEvent::DragEnter)
            slide(m_dragged = true);
        else if (e->type() == QEvent::DragLeave)
            m_dragged = false;
    } else if (e->type() == QEvent::Enter || e->type() == QEvent::Leave) { // the search box
        askForKeyboard();
    }
    return false;
}

void Taskbar::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        Flyout::dismissAll();
}

void Taskbar::mousePressEvent(QMouseEvent *e)
{
    Flyout::dismissAll();
    if (e->button() == Qt::RightButton)
        contextMenu(e->globalPosition().toPoint());
}

void Taskbar::contextMenu(const QPoint &pointer)
{
    Flyout::dismissAll();
    Preview::instance()->hideNow();
    QMenu *m = Look::darkMenu(this), *search = Look::darkMenu(m);
    search->setAttribute(Qt::WA_DeleteOnClose, false);
    search->setTitle(tr("Search"));
    for (const auto &[mode, text] : {std::pair(QStringLiteral("hidden"), tr("Hidden")), std::pair(QStringLiteral("icon"), tr("Show search icon")),
                                     std::pair(QStringLiteral("box"), tr("Show search box"))}) {
        QAction *a = search->addAction(text, this, [mode] {
            Labw10::settings().setValue(QStringLiteral("taskbar/search"), mode);
            Q_EMIT Shell::instance()->settingsChanged();
        });
        a->setCheckable(true);
        a->setChecked(mode == searchMode());
    }
    m->addMenu(search);
    m->addSeparator();
    auto *windows = Toplevels::instance();
    m->addAction(windows->isDesktopShown() ? tr("Show open windows") : tr("Show the desktop"), windows, &Toplevels::toggleShowDesktop);
    m->addSeparator();
    m->addAction(tr("Task Manager"), this, [] { Apps::run(QStringLiteral("labw10-taskmgr")); });
    m->addSeparator();
    m->addAction(Labw10::symbol(QStringLiteral("gear"), 16, Qt::white, devicePixelRatioF()), tr("Taskbar settings"), this,
                 [] { Shell::instance()->openSettings(QStringLiteral("taskbar")); });
    Look::popUpAt(m, this, pointer);
}

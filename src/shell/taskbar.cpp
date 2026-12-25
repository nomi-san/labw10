// SPDX-License-Identifier: GPL-2.0-only
#include "taskbar.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "shell.h"
#include "tasklist.h"
#include "toplevels.h"
#include "tray.h"

#include <QDateTime>
#include <QFile>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSettings>
#include <QSvgRenderer>
#include <QWindow>

BarButton::BarButton(int width, QWidget *parent) : QWidget(parent) { setFixedSize(width, Look::barHeight); }

void BarButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (m_down)
        p.fillRect(rect(), Look::over(Look::bar, 0x10));
    else if (m_hover || m_checked)
        p.fillRect(rect(), Look::over(Look::bar, m_checked ? 0x30 : 0x20));
    paintContent(p);
}

void BarButton::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::RightButton)
        Q_EMIT menuRequested(mapTo(window(), e->position().toPoint()).x());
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

class StartButton : public BarButton
{
public:
    explicit StartButton(QWidget *parent) : BarButton(Look::startWidth, parent) {}

protected:
    void paintContent(QPainter &p) override
    {
        // labw10's own symbol: a flask from the laboratory, 16 px large. On hover it takes the accent colour.
        const QColor c = m_hover || m_checked ? Labw10::accent().lighter(130) : QColor(Qt::white);
        p.translate(16, 12);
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
};

class SearchBox : public QWidget
{
    // The "search highlights" picture, if there is one. taskbar/searchPicture can name another SVG file or be off.
    QSvgRenderer &picture()
    {
        const QString want = Labw10::settings().value(QStringLiteral("taskbar/searchPicture"), Labw10::dataPath(QStringLiteral("search-highlight.svg"))).toString();
        if (want != m_file) {
            m_file = want;
            m_picture.load(QFile::exists(want) ? want : QString());
        }
        return m_picture;
    }
    QString m_file;
    QSvgRenderer m_picture;

public:
    explicit SearchBox(QWidget *parent) : QWidget(parent)
    {
        setFixedSize(Look::searchWidth, Look::barHeight);
        connect(Shell::instance(), &Shell::searchTextChanged, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QString typed = Shell::instance()->searchText();
        const bool open = Shell::instance()->isOpen(Shell::Search);
        p.fillRect(rect(), Look::searchBox);
        p.fillRect(0, 0, width(), 1, open ? Labw10::accent() : Look::searchLine);
        p.fillRect(0, height() - 1, width(), 1, open ? Labw10::accent() : Look::searchLine);
        // today's picture at the right end, until something is typed
        if (!open && typed.isEmpty() && picture().isValid()) {
            p.setClipRect(0, 1, width(), height() - 2);
            picture().render(&p, QRectF(width() - 80, 0, 80, 40));
            p.setClipping(false);
        }
        p.drawPixmap(12, 12, Labw10::symbol(QStringLiteral("search"), 16, Qt::black, devicePixelRatioF()));
        QFont f = Labw10::uiFont();
        f.setPixelSize(15);
        p.setFont(f);
        p.setPen(Look::searchText);
        const QRect r(40, 0, width() - 52, height() - 1);
        const QString shown = typed.isEmpty() ? tr("Type here to search") : p.fontMetrics().elidedText(typed, Qt::ElideLeft, r.width());
        p.drawText(r, Qt::AlignVCenter | Qt::AlignLeft, shown);
        if (open) // the caret
            p.fillRect(40 + (typed.isEmpty() ? 0 : p.fontMetrics().horizontalAdvance(shown) + 1), 11, 1, 18, Look::searchText);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            Shell::instance()->toggle(Shell::Search, screen());
        else
            e->ignore();
    }
};

class Clock : public BarButton
{
public:
    explicit Clock(QWidget *parent) : BarButton(Look::clockWidth, parent)
    {
        connect(&m_timer, &QTimer::timeout, this, [this] { update(); schedule(); });
        m_timer.setSingleShot(true);
        schedule();
    }

protected:
    void paintContent(QPainter &p) override
    {
        const QDateTime now = QDateTime::currentDateTime();
        p.setFont(Labw10::uiFont());
        p.setPen(Qt::white);
        const auto fmt = [](const char *key, const char *fallback) { return Labw10::settings().value(QLatin1StringView(key), QLatin1StringView(fallback)).toString(); };
        p.drawText(QRect(0, 3, width(), 16), Qt::AlignCenter, now.toString(fmt("clock/time", "h:mm AP")));
        p.drawText(QRect(0, 21, width(), 16), Qt::AlignCenter, now.toString(fmt("clock/date", "M/d/yy")));
    }
    void enterEvent(QEnterEvent *e) override
    {
        setToolTip(QLocale().toString(QDate::currentDate(), QLocale::LongFormat));
        BarButton::enterEvent(e);
    }

private:
    void schedule() { m_timer.start(60000 - QTime::currentTime().msecsSinceStartOfDay() % 60000 + 20); }
    QTimer m_timer;
};

class ActionButton : public BarButton
{
public:
    explicit ActionButton(QWidget *parent) : BarButton(Look::actionWidth, parent)
    {
        connect(Shell::instance(), &Shell::unreadChanged, this, qOverload<>(&QWidget::update));
    }

protected:
    void paintContent(QPainter &p) override
    {
        const int unread = Shell::instance()->unread();
        const qreal dpr = devicePixelRatioF();
        p.drawPixmap(12, 12, Look::shellIcon(unread ? QStringLiteral("notify-new") : QStringLiteral("notify-empty"), 16, dpr));
        if (!unread)
            return;
        const QString n = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
        QFont f = Labw10::uiFont(7.5);
        p.setFont(f);
        const int w = qMax(15, p.fontMetrics().horizontalAdvance(n) + 6);
        const QRect badge(37 - w, 19, w, 15);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Look::bar, 1));
        p.setBrush(QColor(0x2b, 0x2b, 0x2b));
        p.drawRoundedRect(QRectF(badge).adjusted(.5, .5, -.5, -.5), 7, 7);
        p.setPen(Qt::white);
        p.drawText(badge.adjusted(0, -1, 0, 0), Qt::AlignCenter, n);
    }
};

// The thin strip at the far right that shows the desktop
class PeekButton : public BarButton
{
public:
    explicit PeekButton(QWidget *parent) : BarButton(Look::peekWidth, parent) { setToolTip(QStringLiteral("Show desktop")); }

protected:
    void paintContent(QPainter &p) override { p.fillRect(0, 0, 1, height(), QColor(0x70, 0x70, 0x70)); }
};

} // namespace

using W = LayerShellQt::Window;

Taskbar::Taskbar(QScreen *screen)
    : m_screen(screen), m_start(new StartButton(this)), m_clock(new Clock(this)), m_action(new ActionButton(this)),
      m_peek(new PeekButton(this)), m_search(new SearchBox(this)), m_tasks(new TaskList(this))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setScreen(screen);
    resize(screen->size().width(), Look::barHeight);
    Look::panel(this, QStringLiteral("labw10-taskbar"), W::LayerTop, W::Anchors(W::AnchorBottom | W::AnchorLeft | W::AnchorRight), Look::barHeight);
    windowHandle()->setScreen(screen);

    auto *tray = new TrayArea(this);
    m_tray = tray;
    connect(tray, &TrayArea::resized, this, &Taskbar::place);

    Shell *shell = Shell::instance();
    connect(m_start, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::Start, m_screen); });
    connect(m_clock, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::CalendarInfo, m_screen); });
    connect(m_action, &BarButton::clicked, this, [=, this] { shell->toggle(Shell::NotificationList, m_screen); });
    connect(m_peek, &BarButton::clicked, this, [] { Flyout::dismissAll(); Toplevels::instance()->toggleShowDesktop(); });
    for (BarButton *b : {m_start, m_clock, m_action, m_peek})
        connect(b, &BarButton::menuRequested, this, &Taskbar::contextMenu);
    connect(shell, &Shell::openStateChanged, this, [=, this] {
        m_start->setChecked(shell->isOpen(Shell::Start));
        m_clock->setChecked(shell->isOpen(Shell::CalendarInfo));
        m_action->setChecked(shell->isOpen(Shell::NotificationList));
        m_search->update();
    });
    connect(shell, &Shell::settingsChanged, this, &Taskbar::applySettings);
    applySettings();
    show();
    // Wayland does not tell a panel where it is, but menus are placed relative to it.
    const auto atBottom = [this, screen] {
        const QRect g = screen->geometry();
        setGeometry(g.x(), g.bottom() + 1 - Look::barHeight, g.width(), Look::barHeight);
    };
    atBottom();
    connect(screen, &QScreen::geometryChanged, this, atBottom);
}

void Taskbar::applySettings()
{
    m_search->setVisible(Labw10::settings().value(QStringLiteral("taskbar/search"), true).toBool());
    place();
}

void Taskbar::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.fillRect(e->rect(), Look::bar);
}

void Taskbar::resizeEvent(QResizeEvent *) { place(); }

void Taskbar::place()
{
    int left = 0, right = width();
    m_start->move(0, 0);
    left += m_start->width();
    if (!m_search->isHidden()) {
        m_search->move(left, 0);
        left += m_search->width();
    }
    for (QWidget *w : {static_cast<QWidget *>(m_peek), static_cast<QWidget *>(m_action), static_cast<QWidget *>(m_clock), m_tray}) {
        if (!w)
            continue;
        right -= w->width();
        w->move(right, 0);
    }
    m_tasks->setGeometry(left, 0, qMax(0, right - left), height());
}

void Taskbar::mousePressEvent(QMouseEvent *e)
{
    Flyout::dismissAll();
    if (e->button() == Qt::RightButton)
        contextMenu(int(e->position().x()));
}

void Taskbar::contextMenu(int x)
{
    Flyout::dismissAll();
    Preview::instance()->hideNow();
    QSettings &s = Labw10::settings();
    QMenu *m = Look::darkMenu(this);

    const auto option = [&](QMenu *menu, const QString &text, bool on, const QString &key, const QVariant &value) {
        QAction *a = menu->addAction(text, this, [&s, key, value] {
            s.setValue(key, value);
            Q_EMIT Shell::instance()->settingsChanged();
        });
        a->setCheckable(true);
        a->setChecked(on);
    };
    const bool search = !m_search->isHidden();
    option(m, tr("Show search box"), search, QStringLiteral("taskbar/search"), !search);
    const bool all = s.value(QStringLiteral("tray/showAll"), true).toBool();
    option(m, tr("Always show all tray icons"), all, QStringLiteral("tray/showAll"), !all);
    QMenu *mark = Look::darkMenu(m);
    mark->setAttribute(Qt::WA_DeleteOnClose, false);
    mark->setTitle(tr("Watermark"));
    const QString now = s.value(QStringLiteral("watermark"), QStringLiteral("off")).toString();
    option(mark, tr("Off"), now == u"off", QStringLiteral("watermark"), QStringLiteral("off"));
    option(mark, tr("Activate Windows"), now == u"windows", QStringLiteral("watermark"), QStringLiteral("windows"));
    option(mark, tr("Activate Linux"), now == u"linux", QStringLiteral("watermark"), QStringLiteral("linux"));
    m->addMenu(mark);
    m->addSeparator();
    m->addAction(tr("Show the desktop"), this, [] { Toplevels::instance()->toggleShowDesktop(); });
    m->addSeparator();
    m->addAction(Labw10::symbol(QStringLiteral("settings"), 16, Qt::white, devicePixelRatioF()), tr("Taskbar settings"), this,
                 [] { Shell::instance()->openSettings(); });
    Look::popUpAbove(m, this, x);
}

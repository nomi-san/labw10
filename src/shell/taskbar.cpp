// SPDX-License-Identifier: GPL-2.0-or-later
#include "taskbar.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "preview.h"
#include "shell.h"
#include "tasklist.h"
#include "toplevels.h"
#include "tray.h"

#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QInputMethodEvent>
#include <QLineEdit>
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
        setCursor(Qt::IBeamCursor);
        setFocusPolicy(Qt::ClickFocus);
        setAttribute(Qt::WA_InputMethodEnabled);
        connect(Shell::instance(), &Shell::searchTextChanged, this, qOverload<>(&QWidget::update));
        // The panel that opens gives the pointer its normal shape again.
        connect(qApp, &QGuiApplication::focusWindowChanged, this, [this] {
            if (underMouse()) {
                unsetCursor();
                setCursor(Qt::IBeamCursor);
            }
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QString typed = Shell::instance()->searchText();
        const bool open = isOpen();
        p.fillRect(rect(), Look::searchBox);
        for (const QRect &line : {QRect(0, 0, width(), 1), QRect(0, height() - 1, width(), 1), QRect(0, 0, 1, height()), QRect(width() - 1, 0, 1, height())})
            p.fillRect(line, open ? Labw10::accent() : Look::searchLine);
        // today's picture at the right end, until something is typed
        if (!open && typed.isEmpty() && picture().isValid()) {
            p.setClipRect(1, 1, width() - 2, height() - 2);
            picture().render(&p, QRectF(width() - 80, 0, 80, 40));
            p.setClipping(false);
        }
        p.drawPixmap(12, 12, Labw10::symbol(QStringLiteral("search"), 16, Qt::black, devicePixelRatioF()));
        p.setFont(textFont());
        p.setPen(Look::searchText);
        const QRect area(textLeft, 0, width() - 52, height() + 1);
        if (typed.isEmpty()) {
            Look::text(p, area, Qt::AlignLeft, tr("Type here to search"));
            if (open)
                p.fillRect(textLeft, 11, 1, 18, Look::searchText);
            return;
        }
        // The text itself is in the search panel, which usually has the keyboard. A long one moves so that the caret stays visible.
        const QLineEdit *in = Shell::instance()->searchInput();
        const int caret = xOf(in->cursorPosition());
        m_shift = qBound(qMax(0, caret - area.width() + 1), m_shift, qMin(caret, qMax(0, xOf(int(typed.size())) - area.width() + 1)));
        const QRect line = area.adjusted(-m_shift, 0, 0, 0);
        p.setClipRect(area);
        Look::text(p, line, Qt::AlignLeft, typed);
        if (in->hasSelectedText()) {
            const int from = xOf(in->selectionStart()), to = xOf(in->selectionEnd());
            const QRect marked = QRect(line.x() + from, 10, to - from, 20) & area;
            p.fillRect(marked, Look::selection);
            p.setClipRect(marked);
            p.setPen(Qt::white);
            Look::text(p, line, Qt::AlignLeft, typed);
        } else if (open) {
            p.fillRect(line.x() + caret, 11, 1, 18, Look::searchText);
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton) {
            e->ignore();
        } else if (!isOpen()) {
            Shell::instance()->toggle(Shell::Search, screen());
        } else if (m_doubleClick.isValid() && !m_doubleClick.hasExpired(QApplication::doubleClickInterval())) { // the third click
            Shell::instance()->searchInput()->selectAll();
        } else {
            QLineEdit *in = Shell::instance()->searchInput();
            const int at = indexAt(e->position().x());
            m_anchor = !(e->modifiers() & Qt::ShiftModifier) ? at : !in->hasSelectedText() ? in->cursorPosition()
                     : in->cursorPosition() == in->selectionStart() ? in->selectionEnd() : in->selectionStart();
            in->setSelection(m_anchor, at - m_anchor);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (m_anchor >= 0 && isOpen())
            Shell::instance()->searchInput()->setSelection(m_anchor, indexAt(e->position().x()) - m_anchor);
    }
    void mouseReleaseEvent(QMouseEvent *) override { m_anchor = -1; }
    void mouseDoubleClickEvent(QMouseEvent *e) override // selects the word
    {
        if (e->button() != Qt::LeftButton || !isOpen())
            return;
        const QString t = Shell::instance()->searchText();
        int from = indexAt(e->position().x()), to = from;
        while (from > 0 && !t[from - 1].isSpace())
            --from;
        while (to < t.size() && !t[to].isSpace())
            ++to;
        Shell::instance()->searchInput()->setSelection(from, to - from);
        m_doubleClick.start();
    }

    // A click here gives the keyboard to the taskbar. What is typed still belongs to the search panel.
    void keyPressEvent(QKeyEvent *e) override
    {
        if (isOpen())
            QCoreApplication::sendEvent(Shell::instance()->searchInput(), e);
        else
            e->ignore();
    }
    void inputMethodEvent(QInputMethodEvent *e) override
    {
        if (isOpen())
            QCoreApplication::sendEvent(Shell::instance()->searchInput(), e);
    }
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override
    {
        return isOpen() ? Shell::instance()->searchInput()->inputMethodQuery(q) : QWidget::inputMethodQuery(q);
    }

private:
    static constexpr int textLeft = 40;
    bool isOpen() const { return Shell::instance()->isOpen(Shell::Search, screen()); }
    static QFont textFont()
    {
        QFont f = Labw10::uiFont();
        f.setPixelSize(15);
        f.setStyleStrategy(QFont::PreferDefault); // the only text here that Windows smooths with colour
        return f;
    }
    int xOf(int index) const { return QFontMetrics(textFont()).horizontalAdvance(Shell::instance()->searchText().left(index)); }
    int indexAt(double x) const
    {
        int i = 0;
        for (const int n = int(Shell::instance()->searchText().size()); i < n && (xOf(i) + xOf(i + 1)) / 2.0 < x - textLeft + m_shift; ++i) { }
        return i;
    }

    int m_shift = 0, m_anchor = -1;
    QElapsedTimer m_doubleClick;
};

// Takes the place of the search box on the other screens
class SearchIcon : public BarButton
{
public:
    explicit SearchIcon(QWidget *parent) : BarButton(Look::startWidth, parent) {}

protected:
    void paintContent(QPainter &p) override
    {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::FlatCap));
        p.drawEllipse(QPointF(26, 18), 8, 8);
        p.drawLine(QPointF(20.5, 23.5), QPointF(13.7, 30.3));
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
        const int down = devicePixelRatioF() > 1; // measured at 100% and 150%
        const auto fmt = [](const char *key, const char *fallback) { return Labw10::settings().value(QLatin1StringView(key), QLatin1StringView(fallback)).toString(); };
        Look::text(p, QRect(0, 2 + down, width(), 16), Qt::AlignHCenter, now.toString(fmt("clock/time", "h:mm AP")), Look::Ink::Taskbar);
        Look::text(p, QRect(0, 20 + down, width(), 16), Qt::AlignHCenter, now.toString(fmt("clock/date", "M/d/yy")), Look::Ink::Taskbar);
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
        Look::text(p, badge.adjusted(0, -1, 0, 0), Qt::AlignHCenter, n, Look::Ink::Taskbar);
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

Taskbar::Taskbar(QScreen *screen, bool main)
    : m_screen(screen), m_main(main), m_start(new StartButton(this)), m_clock(new Clock(this)), m_action(new ActionButton(this)),
      m_peek(new PeekButton(this)), m_searchIcon(new SearchIcon(this)), m_search(new SearchBox(this)), m_tasks(new TaskList(this))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setScreen(screen);
    resize(screen->size().width(), Look::barHeight);
    Look::panel(this, QStringLiteral("labw10-taskbar"), W::LayerTop, W::Anchors(W::AnchorBottom | W::AnchorLeft | W::AnchorRight), Look::barHeight);
    windowHandle()->setScreen(screen);

    m_action->setVisible(main);
    m_peek->setVisible(main);
    if (main) {
        auto *tray = new TrayArea(this);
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
    const bool search = Labw10::settings().value(QStringLiteral("taskbar/search"), true).toBool();
    m_search->setVisible(search && m_main);
    m_searchIcon->setVisible(search && !m_main);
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
    for (QWidget *w : {m_search, static_cast<QWidget *>(m_searchIcon)}) {
        if (w->isHidden())
            continue;
        w->move(left, 0);
        left += w->width();
    }
    for (QWidget *w : {static_cast<QWidget *>(m_peek), static_cast<QWidget *>(m_action), static_cast<QWidget *>(m_clock), m_tray}) {
        if (!w || w->isHidden())
            continue;
        right -= w->width();
        w->move(right, 0);
    }
    m_tasks->setGeometry(left, 0, qMax(0, right - left), height());
}

// A click on the taskbar takes the keyboard away from the active window. The taskbar asks for that only now, because
// labwc would otherwise also give it the keyboard when it appears.
void Taskbar::enterEvent(QEnterEvent *)
{
    W::get(windowHandle())->setKeyboardInteractivity(W::KeyboardInteractivityOnDemand);
    update(0, 0, 1, 1); // sends the change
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
    const bool search = s.value(QStringLiteral("taskbar/search"), true).toBool();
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
    // Selawik comes with labw10. Segoe UI is there if the user installed it. The settings file can name any other font.
    QStringList names{QStringLiteral("Selawik")};
    const QString font = Labw10::fontName();
    for (const QString &name : {QStringLiteral("Segoe UI"), font})
        if (!names.contains(name) && QFontDatabase::hasFamily(name))
            names << name;
    if (names.size() > 1) {
        QMenu *fonts = Look::darkMenu(m);
        fonts->setAttribute(Qt::WA_DeleteOnClose, false);
        fonts->setTitle(tr("Font"));
        for (const QString &name : std::as_const(names))
            option(fonts, name, name == font, QStringLiteral("font"), name);
        m->addMenu(fonts);
    }
    m->addSeparator();
    m->addAction(tr("Show the desktop"), this, [] { Toplevels::instance()->toggleShowDesktop(); });
    m->addSeparator();
    m->addAction(Labw10::symbol(QStringLiteral("gear"), 16, Qt::white, devicePixelRatioF()), tr("Taskbar settings"), this,
                 [] { Shell::instance()->openSettings(); });
    Look::popUpAbove(m, this, x);
}

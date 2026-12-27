// SPDX-License-Identifier: GPL-2.0-or-later
#include "window.h"
#include "commandbar.h"
#include "common/toplevels.h"
#include "detailspage.h"
#include "frame.h"
#include "ontop.h"
#include "performancepage.h"
#include "processes.h"
#include "processpage.h"
#include "rundialog.h"
#include "servicespage.h"
#include "smallview.h"
#include "startuppage.h"
#include "state.h"
#include "traymeter.h"
#include "ui.h"

#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QMenuBar>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>
#include <QWindow>

static constexpr int menuHeight = 19, tabsHeight = 28, tabLineAt = 22, compactTop = 8;
static constexpr QSize smallSize(363, 333), largeSize(664, 561);
static const auto minimizeOnUse = QStringLiteral("minimizeOnUse"), alwaysOnTop = QStringLiteral("alwaysOnTop");

QSettings &state()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/taskmgr.ini"), QSettings::IniFormat);
    return s;
}

class Tabs : public QTabBar
{
public:
    explicit Tabs(QWidget *parent) : QTabBar(parent)
    {
        setDrawBase(false); // the window draws the line below the tabs, because it goes through to the right edge
        setExpanding(false);
        setUsesScrollButtons(false);
        setElideMode(Qt::ElideNone);
    }

protected:
    void paintEvent(QPaintEvent *e) override
    {
        QTabBar::paintEvent(e);
        QPainter p(this);
        for (int i = 0; i < count(); ++i)
            if (const QRect r = tabRect(i); i != currentIndex())
                p.fillRect(QRect(r.x() + (i == currentIndex() + 1 ? 2 : 0), tabLineAt, r.width() - (i == currentIndex() + 1 ? 2 : i == currentIndex() - 1 ? 2 : 0), 1), Ui::tabLine);
    }
};

Window::Window() : m_menu(new QMenuBar(this)), m_tabs(new Tabs(this)), m_pages(new QStackedWidget(this)), m_small(new SmallView(this)), m_processes(new ProcessPage(this)), m_performance(new PerformancePage(this)), m_details(new DetailsPage(this)), m_services(new ServicesPage(this)), m_bar(new CommandBar(this))
{
    setWindowTitle(tr("Task Manager"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(300, 240);
    m_menu->setNativeMenuBar(false);

    for (const auto &[id, title] : {std::pair(QStringLiteral("processes"), tr("Processes")), std::pair(QStringLiteral("performance"), tr("Performance")),
                                    std::pair(QStringLiteral("startup"), tr("Startup")), std::pair(QStringLiteral("details"), tr("Details")), std::pair(QStringLiteral("services"), tr("Services"))})
        addPage(id, title, id == u"processes" ? m_processes : id == u"performance" ? m_performance : id == u"startup" ? new StartupPage(this) : id == u"details" ? m_details : static_cast<Page *>(m_services));
    makeMenus();

    connect(m_tabs, &QTabBar::currentChanged, this, &Window::showPage);
    connect(m_bar, &CommandBar::moreClicked, this, [this] { setLarge(!m_large); });
    connect(m_small, &Page::actionsChanged, this, &Window::takeActions);
    for (Page *p : std::initializer_list<Page *>{m_processes, m_small})
        connect(p, &Page::switched, this, [this] { if (state().value(minimizeOnUse, true).toBool()) showMinimized(); });
    connect(Toplevels::instance(), &Toplevels::changed, this, [this](Toplevel *w) {
        if (w->pid != QCoreApplication::applicationPid() || w->title != windowTitle())
            return;
        if (!std::exchange(m_opened, true) && m_onTop->isChecked())
            OnTop::set(true); // not earlier, since labwc does this only to windows that it knows
        if (std::exchange(Page::minimized, w->minimized) != w->minimized)
            Processes::instance()->rest(w->minimized);
    });
    auto *meter = new TrayMeter(m_onTop, this);
    connect(meter, &TrayMeter::restoreWanted, this, &Window::restore);
    connect(meter, &TrayMeter::closeWanted, this, &QWidget::close);
    meter->show();
    connect(m_processes, &ProcessPage::detailsWanted, this, &Window::showDetails);
    connect(m_small, &SmallView::detailsWanted, this, &Window::showDetails);
    connect(m_services, &ServicesPage::detailsWanted, this, &Window::showDetails);
    connect(m_details, &DetailsPage::servicesWanted, this, [this](const QString &unit, bool ofUser) {
        goTo(m_services);
        m_services->choose(unit, ofUser);
    });
    connect(m_performance, &PerformancePage::compactWanted, this, &Window::setCompact);
    const auto key = [this](QKeySequence k, auto run) { connect(new QShortcut(k, this), &QShortcut::activated, this, run); };
    key(Qt::Key_Escape, [this] { close(); });
    key(Qt::Key_F5, [] { Processes::instance()->next(); });
    key(Qt::Key_Delete, [this] {
        for (const auto &a : page()->actions())
            if (a.enabled)
                return a.run();
    });
    const auto step = [this](int by) { if (m_large && !m_performance->compact()) m_tabs->setCurrentIndex((m_tabs->currentIndex() + by + m_tabs->count()) % m_tabs->count()); };
    key(Qt::CTRL | Qt::Key_Tab, [step] { step(1); });
    key(Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab, [step] { step(-1); });

    const int tab = int(m_ids.indexOf(state().value(QStringLiteral("defaultTab"), QStringLiteral("processes")).toString()));
    m_tabs->setCurrentIndex(qMax(0, tab));
    m_large = !state().value(QStringLiteral("large")).toBool();
    setLarge(!m_large);
}

void Window::addPage(const QString &id, const QString &title, Page *page)
{
    m_ids << id;
    m_pages->addWidget(page);
    connect(page, &Page::actionsChanged, this, &Window::takeActions);
    m_tabs->addTab(title);
}

Page *Window::page() const { return m_large ? static_cast<Page *>(m_pages->currentWidget()) : m_small; }

void Window::makeMenus()
{
    QMenu *file = m_menu->addMenu(tr("&File"));
    QAction *task = file->addAction(tr("Run &new task"), this, &Window::runNewTask);
    file->addAction(tr("E&xit"), this, &QWidget::close);

    QMenu *options = m_menu->addMenu(tr("&Options"));
    m_onTop = options->addAction(tr("&Always on top")); // The small view and the tray icon show it as well.
    for (const auto &[a, key, standard] : {std::tuple(m_onTop, alwaysOnTop, false), std::tuple(options->addAction(tr("&Minimize on use")), minimizeOnUse, true),
                                           std::tuple(options->addAction(tr("&Hide when minimized")), QStringLiteral("hideMinimized"), false)}) { // the taskbar reads the last one
        a->setCheckable(true);
        a->setChecked(state().value(key, standard).toBool());
        connect(a, &QAction::toggled, this, [key = key](bool on) {
            state().setValue(key, on);
            state().sync();
        });
    }
    connect(m_onTop, &QAction::toggled, this, &OnTop::set);
    m_small->setCommonActions({task, m_onTop});
    QMenu *first = options->addMenu(tr("Set &default tab"));
    static const char *const letters[] = {"P&rocesses", "P&erformance", "S&tartup", "Detai&ls", "Ser&vices"};
    auto *one = new QActionGroup(this);
    for (int i = 0; i < m_ids.size(); ++i) {
        QAction *a = first->addAction(tr(letters[i]), this, [id = m_ids[i]] { state().setValue(QStringLiteral("defaultTab"), id); });
        a->setCheckable(true);
        a->setChecked(state().value(QStringLiteral("defaultTab"), QStringLiteral("processes")) == m_ids[i]);
        one->addAction(a);
    }

    m_view = m_menu->addMenu(tr("&View"));
    connect(m_view, &QMenu::aboutToShow, this, [this] {
        m_view->clear();
        auto *p = Processes::instance();
        m_view->addAction(tr("&Refresh now") + QStringLiteral("\tF5"), p, &Processes::next);
        QMenu *speeds = m_view->addMenu(tr("&Update speed"));
        auto *one = new QActionGroup(speeds);
        for (const auto &[speed, text] : {std::pair(Processes::High, tr("&High")), std::pair(Processes::Normal, tr("&Normal")), std::pair(Processes::Low, tr("&Low")), std::pair(Processes::Paused, tr("&Paused"))}) {
            QAction *a = speeds->addAction(text, p, [p, speed] { p->setSpeed(speed); });
            a->setCheckable(true);
            a->setChecked(speed == p->speed());
            one->addAction(a);
        }
        page()->fillViewMenu(m_view);
    });
}

void Window::setLarge(bool large)
{
    if (large == m_large)
        return;
    setCompact(PerformancePage::Full);
    const auto key = [](bool l) { return l ? QStringLiteral("largeSize") : QStringLiteral("smallSize"); };
    if (isVisible() && !isMaximized())
        state().setValue(key(m_large), size());
    m_large = large;
    state().setValue(QStringLiteral("large"), large);
    m_menu->setVisible(large);
    m_tabs->setVisible(large);
    m_pages->setVisible(large);
    m_small->setVisible(!large);
    m_bar->setLarge(large);
    const QSize room = screen()->availableSize() - QSize(20, 50);
    if (!isMaximized())
        resize(state().value(key(large), large ? largeSize : smallSize).toSize().boundedTo(room).expandedTo(minimumSize()));
    layOut();
    takeActions();
    page()->setFocus();
}

// Shows only the graphs, or only the list, of the performance page. The window has no frame then and can be moved with every part of it.
void Window::setCompact(int compact)
{
    const auto to = PerformancePage::Compact(compact);
    if (to == m_performance->compact())
        return;
    QSize size = m_fullSize;
    if (to) {
        m_fullSize = isMaximized() ? QSize() : this->size();
        const QSize full = isMaximized() ? state().value(QStringLiteral("largeSize"), largeSize).toSize() : m_fullSize;
        size = m_performance->sizeOf(to, full - QSize(0, CommandBar::high + 1 + tabsTop() + tabsHeight)) + QSize(2, to == PerformancePage::GraphOnly ? compactTop + 1 : 2);
        if (isMaximized())
            showNormal();
    }
    m_performance->setCompact(to);
    m_menu->setVisible(!to);
    m_tabs->setVisible(!to);
    m_bar->setVisible(!to);
    unsetCursor();
    if (to)
        Frame::take(windowHandle());
    else
        Frame::giveBack();
    setMinimumSize(to ? QSize(120, 60) : QSize(300, 240));
    if (size.isValid())
        resize(size);
    else
        showMaximized();
    layOut();
    page()->setFocus();
}

Qt::Edges Window::edgesAt(const QPoint &pos) const
{
    constexpr int reach = 5;
    Qt::Edges e;
    e.setFlag(Qt::LeftEdge, pos.x() < reach);
    e.setFlag(Qt::RightEdge, pos.x() >= width() - reach);
    e.setFlag(Qt::TopEdge, pos.y() < reach);
    e.setFlag(Qt::BottomEdge, pos.y() >= height() - reach);
    return e;
}

void Window::mousePressEvent(QMouseEvent *e)
{
    m_pressed = e->position().toPoint();
    if (const Qt::Edges edges = edgesAt(m_pressed); edges && m_performance->compact() && e->button() == Qt::LeftButton)
        windowHandle()->startSystemResize(edges);
}

void Window::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_performance->compact())
        return;
    const QPoint at = e->position().toPoint();
    if (e->buttons() & Qt::LeftButton) {
        if ((at - m_pressed).manhattanLength() >= QApplication::startDragDistance())
            windowHandle()->startSystemMove();
        return;
    }
    const Qt::Edges edges = edgesAt(at);
    const bool sides = edges & (Qt::LeftEdge | Qt::RightEdge), ends = edges & (Qt::TopEdge | Qt::BottomEdge);
    setCursor(sides && ends ? (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor) : sides ? Qt::SizeHorCursor : ends ? Qt::SizeVerCursor : Qt::ArrowCursor);
}

void Window::showPage(int index)
{
    m_pages->setCurrentIndex(index);
    takeActions();
    if (!m_tabs->hasFocus())
        page()->setFocus();
}

void Window::goTo(Page *page)
{
    m_tabs->setCurrentIndex(m_pages->indexOf(page));
    page->setFocus();
}

void Window::showDetails(int process)
{
    setLarge(true);
    goTo(m_details);
    m_details->choose({process});
}

void Window::takeActions()
{
    if (!sender() || sender() == page() || sender() == m_tabs || sender() == m_bar)
        m_bar->setActions(page()->actions());
}

// The style that is used without the files of Windows needs more room for the menu bar.
int Window::tabsTop() const { return 3 + qMax(menuHeight, m_menu->sizeHint().height() - 1); }

void Window::layOut()
{
    if (const int compact = m_performance->compact()) {
        const int top = compact == PerformancePage::GraphOnly ? compactTop : 1;
        m_pages->setGeometry(1, top, width() - 2, height() - top - 1);
        update();
        return;
    }
    const int bottom = height() - CommandBar::high, top = tabsTop() + tabsHeight;
    m_menu->setGeometry(0, -1, width(), tabsTop() - 2); // one line up, which puts the text where Windows has it
    m_tabs->setGeometry(0, tabsTop(), width(), tabsHeight);
    m_pages->setGeometry(0, top, width(), bottom - 1 - top);
    m_small->setGeometry(0, 0, width(), bottom - 1);
    m_bar->setGeometry(0, bottom, width(), CommandBar::high);
    update();
}

void Window::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    if (m_performance->compact()) {
        for (const QRect &side : {QRect(0, 0, width(), 1), QRect(0, height() - 1, width(), 1), QRect(0, 0, 1, height()), QRect(width() - 1, 0, 1, height())})
            p.fillRect(side, 0x707070); // like the frame of labwc
        return;
    }
    p.fillRect(0, height() - CommandBar::high - 1, width(), 1, Ui::line);
    if (!m_large)
        return;
    p.fillRect(0, tabsTop() - 3, width(), 1, Ui::edge);
    p.fillRect(0, tabsTop() + tabLineAt, width(), 1, Ui::tabLine);
    p.fillRect(0, tabsTop() + tabsHeight, 1, height() - CommandBar::high - 1 - tabsTop() - tabsHeight, Ui::edge);
}

void Window::closeEvent(QCloseEvent *e)
{
    state().setValue(QStringLiteral("maximized"), m_performance->compact() ? !m_fullSize.isValid() : isMaximized());
    if (const QSize s = m_performance->compact() ? m_fullSize : size(); !isMaximized() && s.isValid())
        state().setValue(m_large ? QStringLiteral("largeSize") : QStringLiteral("smallSize"), s);
    QWidget::closeEvent(e);
    QCoreApplication::quit(); // an icon in the tray would keep the program running
}

void Window::open(const QString &tab)
{
    if (const qsizetype i = m_ids.indexOf(tab.toLower()); i >= 0) {
        setCompact(PerformancePage::Full);
        m_tabs->setCurrentIndex(int(i));
        setLarge(true);
    }
}

void Window::Open(const QString &tab)
{
    open(tab);
    restore();
}

void Window::restore()
{
    for (Toplevel *w : Toplevels::instance()->windows())
        if (w->pid == QCoreApplication::applicationPid() && !w->active)
            w->activate();
}

void Window::runNewTask() { RunDialog(this).exec(); }

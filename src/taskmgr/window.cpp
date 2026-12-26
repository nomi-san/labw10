// SPDX-License-Identifier: GPL-2.0-or-later
#include "window.h"
#include "commandbar.h"
#include "common/toplevels.h"
#include "processes.h"
#include "processpage.h"
#include "smallview.h"
#include "state.h"
#include "ui.h"

#include <QActionGroup>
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

static constexpr int menuHeight = 19, tabsHeight = 28, tabLineAt = 22;
static constexpr QSize smallSize(363, 333), largeSize(664, 561);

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

Window::Window() : m_menu(new QMenuBar(this)), m_tabs(new Tabs(this)), m_pages(new QStackedWidget(this)), m_small(new SmallView(this)), m_bar(new CommandBar(this))
{
    setWindowTitle(tr("Task Manager"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(300, 240);
    m_menu->setNativeMenuBar(false);

    for (const auto &[id, title] : {std::pair(QStringLiteral("processes"), tr("Processes")), std::pair(QStringLiteral("performance"), tr("Performance")),
                                    std::pair(QStringLiteral("startup"), tr("Startup")), std::pair(QStringLiteral("details"), tr("Details")), std::pair(QStringLiteral("services"), tr("Services"))})
        addPage(id, title, id == u"processes" ? new ProcessPage(this) : new Page(this));
    makeMenus();

    connect(m_tabs, &QTabBar::currentChanged, this, &Window::showPage);
    connect(m_bar, &CommandBar::moreClicked, this, [this] { setLarge(!m_large); });
    connect(m_small, &Page::actionsChanged, this, &Window::takeActions);
    const auto key = [this](QKeySequence k, auto run) { connect(new QShortcut(k, this), &QShortcut::activated, this, run); };
    key(Qt::Key_Escape, [this] { close(); });
    key(Qt::Key_F5, [] { Processes::instance()->refresh(); });
    key(Qt::Key_Delete, [this] {
        for (const auto &a : page()->actions())
            if (a.enabled)
                return a.run();
    });
    const auto step = [this](int by) { if (m_large) m_tabs->setCurrentIndex((m_tabs->currentIndex() + by + m_tabs->count()) % m_tabs->count()); };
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
    file->addAction(tr("E&xit"), this, &QWidget::close);

    QMenu *options = m_menu->addMenu(tr("&Options")), *first = options->addMenu(tr("Set &default tab"));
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
        m_view->addAction(tr("&Refresh now") + QStringLiteral("\tF5"), p, &Processes::refresh);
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

void Window::showPage(int index)
{
    m_pages->setCurrentIndex(index);
    takeActions();
    if (!m_tabs->hasFocus())
        page()->setFocus();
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
    p.fillRect(0, height() - CommandBar::high - 1, width(), 1, Ui::line);
    if (!m_large)
        return;
    p.fillRect(0, tabsTop() - 3, width(), 1, Ui::edge);
    p.fillRect(0, tabsTop() + tabLineAt, width(), 1, Ui::tabLine);
    p.fillRect(0, tabsTop() + tabsHeight, 1, height() - CommandBar::high - 1 - tabsTop() - tabsHeight, Ui::edge);
}

void Window::closeEvent(QCloseEvent *e)
{
    state().setValue(QStringLiteral("maximized"), isMaximized());
    if (!isMaximized())
        state().setValue(m_large ? QStringLiteral("largeSize") : QStringLiteral("smallSize"), size());
    QWidget::closeEvent(e);
}

void Window::open(const QString &tab)
{
    if (const qsizetype i = m_ids.indexOf(tab.toLower()); i >= 0) {
        m_tabs->setCurrentIndex(int(i));
        setLarge(true);
    }
}

void Window::Open(const QString &tab)
{
    open(tab);
    for (Toplevel *w : Toplevels::instance()->windows())
        if (w->appId == QGuiApplication::desktopFileName() && !w->active)
            w->activate();
}

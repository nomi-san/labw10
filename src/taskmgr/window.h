// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

class CommandBar;
class Page;
class DetailsPage;
class PerformancePage;
class ProcessPage;
class ServicesPage;
class SmallView;
class QAction;
class QMenu;
class QMenuBar;
class QStackedWidget;
class QTabBar;

class Window : public QWidget
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.labw10.TaskManager")
public:
    Window();
    // Shows a tab, such as "startup", and nothing else if the name is empty.
    void open(const QString &tab);

public Q_SLOTS:
    // Called by a second start of the program
    Q_SCRIPTABLE void Open(const QString &tab);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { layOut(); }
    void closeEvent(QCloseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;

private:
    void addPage(const QString &id, const QString &title, Page *page);
    void makeMenus();
    void setLarge(bool large);
    void setCompact(int compact);
    Qt::Edges edgesAt(const QPoint &pos) const;
    void showPage(int index);
    void goTo(Page *page);
    void showDetails(int process);
    void takeActions();
    void restore();
    void runNewTask();
    void layOut();
    int tabsTop() const;
    Page *page() const;

    QMenuBar *m_menu;
    QMenu *m_view = nullptr;
    QAction *m_onTop = nullptr;
    QTabBar *m_tabs;
    QStackedWidget *m_pages;
    SmallView *m_small;
    ProcessPage *m_processes;
    PerformancePage *m_performance;
    DetailsPage *m_details;
    ServicesPage *m_services;
    CommandBar *m_bar;
    QStringList m_ids;
    bool m_large = false, m_opened = false;
    QSize m_fullSize; // before the compact view
    QPoint m_pressed;
};

// SPDX-License-Identifier: GPL-2.0-or-later
// The window with its own title bar. labwc adds the frame and the shadow, see the window rule in rc.xml.
#pragma once
#include <QStringList>
#include <QWidget>

class NavEntry;
class Page;
class SearchBox;
class StartPage;
class ThinScroll;
class TitleBar;

class Window : public QWidget
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.labw10.Settings")
public:
    Window();
    // An empty name is the start page. entry gets the focus.
    void open(const QString &page, const QString &entry = {});

public Q_SLOTS:
    // Called by a second start of the program
    Q_SCRIPTABLE void Open(const QString &page);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { layOut(); }
    void changeEvent(QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    enum Shape { Start, WithSidebar, Narrow, Alone }; // Alone: pages behind a link have no sidebar
    Shape shape() const;
    void show(const QString &page);
    void back();
    void layOut();

    TitleBar *m_bar;
    NavEntry *m_home;
    QWidget *m_smallHome;
    SearchBox *m_search;
    QList<NavEntry *> m_nav;
    ThinScroll *m_scroll = nullptr;
    StartPage *m_start;
    Page *m_page = nullptr;
    QString m_id;
    QStringList m_history;
    bool m_shown = false;
};

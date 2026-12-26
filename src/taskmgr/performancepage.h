// SPDX-License-Identifier: GPL-2.0-or-later
// The tab "Performance"
#pragma once
#include "graph.h"
#include "page.h"

#include <QAbstractScrollArea>
#include <QScrollArea>

struct Card;

// The list on the left
class ResourceList : public QAbstractScrollArea
{
    Q_OBJECT
public:
    struct Part {
        QString text;
        bool grey = false;
    };
    struct Entry {
        QString key, title;
        QList<QList<Part>> lines;
        const GraphColors *colors = nullptr;
        Graph graph;
    };
    explicit ResourceList(QWidget *parent);
    void setEntries(const QList<Entry> &entries);
    void choose(const QString &key);
    void setGraphs(bool on);
    void setAlone(bool on); // without the rest of the window
    int fullHeight() const;

Q_SIGNALS:
    void chosen(const QString &key);
    void menuWanted(const QPoint &global);
    void doubleClicked();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void scrollContentsBy(int, int) override { viewport()->update(); }
    bool viewportEvent(QEvent *e) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override { Q_EMIT doubleClicked(); }
    void contextMenuEvent(QContextMenuEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void focusInEvent(QFocusEvent *) override { viewport()->update(); }
    void focusOutEvent(QFocusEvent *) override { viewport()->update(); }

private:
    int heightOf(const Entry &e) const;
    int at(int y) const;
    QList<Entry> m_entries;
    QString m_key;
    int m_touched = -1;
    bool m_graphs = false, m_alone = false;
};

// Graphs and numbers of the entry that is chosen
class ResourceView : public QWidget
{
    Q_OBJECT
public:
    explicit ResourceView(QWidget *parent = nullptr);
    void show(const QString &key);
    void setGraphOnly(bool on);
    QString asText() const;
    void makeMenu(QMenu *menu);
    QSize least() const; // below that there are scroll bars
    int numbersHeight() const;

Q_SIGNALS:
    void menuWanted(const QPoint &global);
    void doubleClicked();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override { Q_EMIT doubleClicked(); }
    void contextMenuEvent(QContextMenuEvent *) override;
    bool event(QEvent *) override;

private:
    struct Figure {
        QString label, value;
        QColor mark; // none: no line in front of it
        bool dashed = false;
    };
    struct Sheet {
        QString title, name;
        QList<QList<Figure>> figures;             // the large numbers, in rows
        QList<std::pair<QString, QString>> facts; // on the right of them
    };
    Sheet sheet() const;
    static int numbersHeight(const Sheet &s) { return qMax(int(s.figures.size()) * 51 - 8, int(s.facts.size()) * 18); }
    const Card *card() const;
    void drawTitles(QPainter &p, int x, int right, int y, const QString &left, const QString &more) const;
    void drawTime(QPainter &p, int x, int right, int y) const;
    void drawProcessor(QPainter &p, const QRect &area) const;
    void drawMemory(QPainter &p, const QRect &area);
    void drawDisk(QPainter &p, const QRect &area) const;
    void drawConnection(QPainter &p, const QRect &area) const;
    void drawCard(QPainter &p, const QRect &area);
    QStringList enginesOf(const Card &c) const; // the four that are shown
    void engineMenu(int place, const QPoint &at);

    QString m_key = QStringLiteral("cpu");
    QList<std::pair<QRect, QString>> m_tips; // parts of the memory bar with their explanation
    QList<QRect> m_selectors;                // of the engines
    int m_touched = -1;
    bool m_graphOnly = false;
};

class PerformancePage : public Page
{
    Q_OBJECT
public:
    enum Compact { Full, GraphOnly, ListOnly };
    explicit PerformancePage(QWidget *parent);
    Compact compact() const { return m_compact; }
    void setCompact(Compact c);
    // The size of a window that shows only this part of a page with the given size
    QSize sizeOf(Compact c, const QSize &page) const;

Q_SIGNALS:
    void compactWanted(int compact);

protected:
    void resizeEvent(QResizeEvent *) override { layOut(); }
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override { fill(); }

private:
    void fill();
    void choose(const QString &key);
    void menu(const QPoint &at, bool ofList);
    void copy();
    void layOut();
    ResourceList *m_list;
    QScrollArea *m_scroll;
    ResourceView *m_view;
    QString m_key;
    Compact m_compact = Full;
};

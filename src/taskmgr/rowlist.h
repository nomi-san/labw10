// SPDX-License-Identifier: GPL-2.0-or-later
// The list of Task Manager: rows with an icon and a name that can unfold, headlines for groups, and columns with numbers whose
// colour shows how large they are.
#pragma once
#include "typing.h"

#include <QAbstractScrollArea>
#include <QIcon>
#include <QSet>
#include <vector>

class RowHeader;

class RowList : public QAbstractScrollArea
{
    Q_OBJECT
public:
    struct Column {
        QString id, title;
        int width = 100;
        bool number = false; // on the right side, with a colour behind it
        QString sum;         // the large number above the title
        QString hint;
    };
    struct Row {
        quint64 id = 0; // stays the same as long as the thing exists
        QString name;
        QIcon icon;
        QStringList text;  // for the columns after the name
        QList<int> heat;   // colours of the numbers, see Ui::heat()
        bool plain = false; // has no numbers, like a window of a program
        std::vector<Row> children;
    };
    struct Group {
        QString title; // none: no headline
        std::vector<Row> rows;
    };

    // Without columns the list has only names and no header, like the small view.
    explicit RowList(QWidget *parent = nullptr);

    void setColumns(const QList<Column> &columns);
    void setHeaderHeight(int height); // smaller if no column has a sum
    const QList<Column> &columns() const { return m_columns; }
    void setSums(const QStringList &sums); // for the columns after the name
    void setSorted(int column, bool descending);
    // Keeps what is chosen and unfolded, and the place in the list.
    void setGroups(std::vector<Group> groups);
    void setEmptyText(const QString &text) { m_empty = text; }

    quint64 chosen() const { return m_chosen; }
    void choose(quint64 id, bool show = true);
    const Row *row(quint64 id) const;
    const Row *parentOf(quint64 id) const;
    bool isOpen(quint64 id) const { return m_open.contains(id); }
    void setOpen(quint64 id, bool open);
    void setAllOpen(bool open);

Q_SIGNALS:
    void chosenChanged();
    void activated(quint64 id); // a double click on a row that does not unfold, or Enter
    void menuWanted(quint64 id, const QPoint &global);
    void columnMenuWanted(int column, const QPoint &global);
    void columnClicked(int column);
    void columnResized(int column);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void scrollContentsBy(int, int) override;
    bool viewportEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void focusInEvent(QFocusEvent *) override { viewport()->update(); }
    void focusOutEvent(QFocusEvent *) override { viewport()->update(); }

private:
    friend class RowHeader;
    struct Line { // a row, or the headline of a group
        int y, height;
        const Row *row, *parent;
        int group;
    };
    void layOut();
    int contentWidth() const;
    int nameWidth() const;
    const Line *lineAt(const QPoint &viewportPos) const;
    qsizetype lineOf(quint64 id) const;
    void paintLine(QPainter &p, const Line &l, int left);
    void show(qsizetype line);
    void setTouched(quint64 id);

    QList<Column> m_columns;
    std::vector<Group> m_groups;
    std::vector<Line> m_lines;
    QSet<quint64> m_open;
    RowHeader *m_header;
    QString m_empty;
    Typing m_typing;
    quint64 m_chosen = 0, m_touched = 0;
    int m_sorted = 0, m_height = 0, m_headerHeight = 43;
    bool m_descending = false;
};

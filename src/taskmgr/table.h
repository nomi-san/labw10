// SPDX-License-Identifier: GPL-2.0-or-later
// The tables of the tabs "Details" and "Services", which look like the classic lists of Windows.
#pragma once
#include "typing.h"

#include <QIcon>
#include <QTreeView>
#include <vector>

class TableModel;

class Table : public QTreeView
{
    Q_OBJECT
public:
    enum Kind {
        Text,
        Number, // sorted by its value
        Amount, // the same, on the right side, and the largest ones come first
    };
    struct Column {
        QString id, title;
        int width = 100;
        Kind kind = Text;
        QString hint;
        int indent = 0; // of its title
    };
    struct Row {
        quint64 id = 0; // stays the same as long as the thing exists
        QIcon icon;
        QStringList text;    // for each column
        QList<double> value; // for each column, used for those with numbers
    };
    explicit Table(QWidget *parent = nullptr);

    // One column takes the room that the others leave.
    void setColumns(const QList<Column> &columns, const QString &wide);
    void setSorted(const QString &id, bool descending);
    // Keeps what is chosen and the place in the list.
    void setRows(std::vector<Row> rows);

    QList<quint64> chosen() const;
    void choose(const QList<quint64> &ids);
    void keyboardSearch(const QString &typed) override;

Q_SIGNALS:
    void chosenChanged();
    void menuWanted(const QPoint &global);
    void columnMenuWanted(const QString &id, const QPoint &global);
    void sortedBy(const QString &id, bool descending);
    void columnResized(const QString &id, int width);
    void columnsMoved(const QStringList &ids);

protected:
    void drawRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &index) const override;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    bool viewportEvent(QEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void selectionChanged(const QItemSelection &now, const QItemSelection &before) override;

private:
    friend class TableHeader;
    void fit();
    TableModel *m_model;
    Typing m_typing;
    QString m_wide;
    int m_touched = -1;
    bool m_fitting = false;
};

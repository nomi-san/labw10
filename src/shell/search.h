// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

struct App;
class QLineEdit;
class SearchBox;

// The results panel beside the search box. It has its own box if there is none in the taskbar.
class SearchPanel : public QWidget
{
    Q_OBJECT
public:
    SearchPanel();
    QSize sizeHint() const override;
    void reset(bool ownBox);
    QLineEdit *input() const { return m_input; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    bool event(QEvent *) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Entry { QString symbol, text; std::function<void()> action; };
    void refresh();
    void select(int i);
    void run(int entry);
    QRect resultRect(int i) const;
    QRect arrowRect(int i) const; // at the end of a result. It shows the details without starting the program.
    QRect entryRect(int i) const;
    int top() const; // where the results begin
    int at(const QPoint &p) const; // results from 0, their arrows from 500, entries of the right side from 1000

    QLineEdit *m_input;
    SearchBox *m_box;
    QList<const App *> m_results;
    QList<Entry> m_entries;
    int m_selected = 0, m_hover = -1;
};

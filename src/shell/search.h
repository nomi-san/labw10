// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>

struct App;
class QLineEdit;

// The results panel above the search box. The typed text itself is shown in the taskbar.
class SearchPanel : public QWidget
{
    Q_OBJECT
public:
    SearchPanel();
    QSize sizeHint() const override { return {640, 520}; }
    void reset(const QString &text);
    void append(const QString &text);
    QLineEdit *input() const { return m_input; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Entry { QString symbol, text; std::function<void()> action; };
    void refresh();
    void select(int i);
    QRect resultRect(int i) const;
    QRect entryRect(int i) const;
    int at(const QPoint &p) const; // results from 0, entries of the right side from 1000

    QLineEdit *m_input;
    QList<const App *> m_results;
    QList<Entry> m_entries;
    int m_selected = 0, m_hover = -1;
};

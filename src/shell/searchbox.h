// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QElapsedTimer>
#include <QSvgRenderer>
#include <QWidget>

// The light input field of the search. It is in the taskbar, or in the search panel if that taskbar has none. The text
// belongs to a hidden input field in the search panel, which usually has the keyboard. This one shows it.
class SearchBox : public QWidget
{
    Q_OBJECT
public:
    SearchBox(const QSize &size, QWidget *parent);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override { m_anchor = -1; }
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void inputMethodEvent(QInputMethodEvent *) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery) const override;

private:
    QSvgRenderer &picture();
    bool isOpen() const;
    int xOf(int index) const;
    int indexAt(double x) const;

    int m_shift = 0, m_anchor = -1;
    QElapsedTimer m_doubleClick;
    QString m_file;
    QSvgRenderer m_picture;
};

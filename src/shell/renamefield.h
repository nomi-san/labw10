// SPDX-License-Identifier: GPL-2.0-or-later
// The field over the name of an icon while the user changes it. As in Windows it grows with the name.
#pragma once
#include <QPointer>
#include <QWidget>

class QTextEdit;

class RenameField : public QWidget
{
    Q_OBJECT
public:
    // "marked": how many letters are chosen at first. "under": the place of the icon from left to right, and the upper edge of the
    // field, in the coordinates of all screens.
    RenameField(QWidget *view, const QString &name, qsizetype marked, const QRect &under);

Q_SIGNALS:
    // Without a name nothing is to change. "next" is 1 or -1 after Tab, when the next or the previous icon is to follow.
    void ended(const QString &name, int next);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void closeEvent(QCloseEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void fit();
    void finish(bool keep, int next = 0);

    QTextEdit *m_text;
    QString m_before;
    QRect m_box; // the field itself. The window around it is as large as the field can get, and nothing of that can be seen or clicked.
    QRect m_under; // seen from this window
    bool m_done = false;
};

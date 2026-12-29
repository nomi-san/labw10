// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPointer>
#include <QWidget>
#include <functional>

class QScreen;

// A question in front of the window, which is faded meanwhile. Escape is the last button. With a screen, the question stands
// in the middle of that screen, wherever the window is, and also without one.
class Dialog : public QWidget
{
    Q_OBJECT
public:
    Dialog(QWidget *window, const QString &title, QWidget *content, const QStringList &buttons, std::function<void(int)> done, QScreen *screen = nullptr);
    void choose(int button);
    void setFocusOn(int button);

protected:
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;
    bool event(QEvent *) override;
    bool focusNextPrevChild(bool next) override;

private:
    void layOut();
    QString m_title;
    QWidget *m_content;
    class ThinScroll *m_view;
    QList<QWidget *> m_buttons;
    std::function<void(int)> m_done;
    QRect m_box;
    QPointer<QWidget> m_fade;
    QPointer<QWidget> m_before; // had the focus
};

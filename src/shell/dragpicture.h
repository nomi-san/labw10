// SPDX-License-Identifier: GPL-2.0-or-later
// What follows the pointer while something is dragged: a picture of it, and a sign with words that say what would happen here.
#pragma once
#include <QImage>
#include <QObject>
#include <QPointer>
#include <memory>

class QBackingStore;
class QDrag;
class QPainter;
class QWindow;

class DragPicture : public QObject
{
    Q_OBJECT
public:
    // Icons with their places, seen from the pointer
    struct Icon { QImage picture; QPointF at; };
    // Call it before the drag begins, which then has to end before this goes.
    DragPicture(const QList<Icon> &icons, qreal scale, QDrag *drag);
    ~DragPicture();
    static DragPicture *current(); // of the drag that began in the shell, or null

    enum Sign { Nothing, Copy, Move, Link, No };
    // For our own windows. "Move to %1" with the name of a folder. "room" is what the screen has to the right of the pointer.
    void say(Sign sign, const QString &words = {}, const QString &name = {}, int room = 9999);
    void leave(); // Other programs only say which sign it is.

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void show(Sign sign, const QString &words = {}, const QString &name = {}, int room = 9999);
    void paint(QPainter &p) const;
    QImage m_icons;
    QPoint m_pointer; // in the picture
    QSize m_size;
    Sign m_sign = Nothing, m_elsewhere = No;
    bool m_here = false; // over one of our own windows
    QString m_words, m_name;
    int m_room = 0;
    QPointer<QWindow> m_window; // Qt makes it when the drag begins, and shows only a picture that stays the same
    std::unique_ptr<QBackingStore> m_store;
};

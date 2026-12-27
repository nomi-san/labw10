// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QHash>
#include <QPixmap>
#include <QRasterWindow>

class LockScreen;

// The lock screen on one screen of the computer: draws it and finds out what the mouse points at. All sizes, colours and
// movements are the ones of Windows 10 at the same screen width.
class LockWindow : public QRasterWindow
{
    Q_OBJECT
public:
    explicit LockWindow(LockScreen *lock) : m_lock(lock) {}
    void updateMiddle(); // the password box and what takes its place

protected:
    bool event(QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void resizeEvent(QResizeEvent *) override;
    void paintEvent(QPaintEvent *e) override;

private:
    int top() const;
    QList<int> items() const;
    QRectF rectOf(int item) const;
    int itemAt(const QPointF &p) const;
    int usersShown() const;
    int firstUser() const;
    QStringList entries() const; // of the menu that is open
    void paintPicture(QPainter &p, qreal progress);
    void paintClock(QPainter &p);
    void paintUser(QPainter &p);
    void paintFace(QPainter &p, const QRectF &circle, int user, QPixmap &kept);
    void paintUsers(QPainter &p);
    void paintMiddle(QPainter &p);
    void paintCorner(QPainter &p);
    void paintNetwork(QPainter &p, const QPointF &at, int size);
    void paintButton(QPainter &p, int item, const QString &text);

    LockScreen *const m_lock;
    void prepareBlur();

    QPixmap m_still, m_blurred, m_face; // the picture for the clock page and for the sign-in page, and the one of the user
    QHash<int, QPixmap> m_faces; // small ones for the list of users
    int m_hover = 0, m_down = 0, m_faceOf = -1;
};

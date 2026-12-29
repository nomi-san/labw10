// SPDX-License-Identifier: GPL-2.0-or-later
// The window of Photo Viewer. There is only one.
#pragma once
#include "reader.h"

#include <QStringList>
#include <QTimer>
#include <QWidget>

class Album;
class LowerBar;
class OverButton;
class QMenu;
class View;

class Window : public QWidget
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.labw10.Photos")
public:
    Window();
    void open(const QByteArrayList &files);

public Q_SLOTS:
    // By a second start of the program. The addresses are like file:///home/anna/A%20photo.jpg.
    Q_SCRIPTABLE void Open(const QStringList &addresses);

protected:
    void resizeEvent(QResizeEvent *) override { layOut(); }
    void changeEvent(QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

private:
    void layOut();
    void go(int step); // to another picture
    void go(const QByteArray &file);
    void take(const Picture &picture);
    void play();
    void tellFacts();
    void written();
    void leave();

    void turn(int steps);
    void remove(bool forGood);
    void undo();
    void copy();
    void setAs(bool lockScreen);
    void addPrograms(QMenu *menu);

    QAction *action(const QString &name, const QList<QKeySequence> &keys, auto run);

    View *m_view;
    LowerBar *m_bar;
    OverButton *m_before, *m_after, *m_small;
    Album *m_album;
    Reader *m_reader;
    Picture m_picture;
    int m_step = 1;      // which way the user goes through the pictures
    int m_film = 0;      // counts the moving pictures, so that an old one stops
    bool m_closed = false; // It still holds what was copied.
    bool m_turned = false; // only here, not in the file
    QString m_note;      // why
    QByteArray m_awaited; // It comes back from the Recycle Bin.
    QByteArrayList m_deleted;
    QTimer m_slow, m_still;
    QThreadPool m_writer; // one file after another
    QAction *m_rightTurn, *m_leftTurn, *m_copy, *m_delete, *m_properties;
};

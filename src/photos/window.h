// SPDX-License-Identifier: GPL-2.0-or-later
// The window of Photo Viewer. There is only one.
#pragma once
#include "reader.h"
#include "sheet.h"

#include <QStringList>
#include <QTimer>
#include <QWidget>

class Album;
class Editor;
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
    void openSnip(uint number);

public Q_SLOTS:
    // By a second start of the program. The addresses are like file:///home/anna/A%20photo.jpg.
    Q_SCRIPTABLE void Open(const QStringList &addresses);
    Q_SCRIPTABLE void OpenSnip(uint number);

protected:
    void resizeEvent(QResizeEvent *) override { layOut(); }
    void changeEvent(QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

private:
    // The picture in the window is from a file or a snip. A photo can be looked at or edited, and a snip is always edited.
    bool isEditing() const { return m_sheet != nullptr; }
    bool isFile() const { return !m_picture.file.isEmpty() && m_picture.bytes >= 0; } // not a snip, and not the name of a file that is not there
    void layOut();
    void raise();
    void offerOthers();
    void go(int step); // to another picture
    void go(const QByteArray &file);
    void take(const Picture &picture);
    void play();
    void tellFacts();
    void written();
    void leave();

    void changed();
    void showSnip(uint number);
    void takeSnip(uint number, const QByteArray &png, const QImage &picture);
    void putAway();
    void edit();
    void endEditing();
    // Asks what shall become of changes to a photo, and goes on unless the answer is to stay.
    void safely(const std::function<void()> &then);
    void come(const std::function<void()> &then); // for a second start
    void goOn();
    void save(const std::function<void()> &then = {});
    void saveAs(const std::function<void()> &then = {});
    void write(const QByteArray &file, const QByteArray &format, const std::function<void(bool)> &done);
    bool canSave() const; // over the file
    int difference() const;
    void tell(const QString &title, const QString &text);

    void turn(int steps);
    void remove(bool forGood);
    void undo();
    void copy();
    void setAs(bool lockScreen);
    void addPrograms(QMenu *menu);

    QAction *action(const QString &name, const QList<QKeySequence> &keys, auto run);

    View *m_view;
    LowerBar *m_bar;
    Editor *m_editor;
    OverButton *m_before, *m_after, *m_small;
    Album *m_album;
    Reader *m_reader;
    Picture m_picture;
    std::shared_ptr<Sheet> m_sheet; // while it is edited
    uint m_snip = 0; // its number, or 0 for a photo
    struct Kept {
        QByteArray png; // as it was at first
        std::shared_ptr<Sheet> sheet;
    };
    QHash<uint, Kept> m_kept; // The other snips that were changed in this window, so that the changes can still be taken back.
    bool m_saving = false, m_asking = false, m_closing = false; // The last one: as soon as it is saved
    std::function<void()> m_next; // what a second start wants while a question is open or a file is being saved
    int m_step = 1;      // which way the user goes through the pictures
    int m_film = 0;      // counts the moving pictures, so that an old one stops
    bool m_closed = false; // It still holds what was copied.
    int m_turns = 0;     // by so many quarters, only here and not in the file
    QString m_note;      // about a snip
    QByteArray m_awaited; // It comes back from the Recycle Bin.
    QByteArrayList m_deleted;
    QTimer m_slow, m_still;
    QThreadPool m_writer; // one file after another
    QAction *m_rightTurn, *m_leftTurn, *m_copy, *m_delete, *m_properties, *m_edit, *m_save, *m_saveAs;
};

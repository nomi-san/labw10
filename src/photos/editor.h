// SPDX-License-Identifier: GPL-2.0-or-later
// The bar above the picture for marking and cropping it. It works on a sheet that belongs to the window.
#pragma once
#include "tools.h"

#include <QWidget>

class BarButton;
class Button;
class Sheet;

class Editor : public QWidget
{
    Q_OBJECT
public:
    Editor(View *view, QWidget *parent);

    void begin(Sheet *sheet, bool photo); // A photo can be left again, and saved over its file.
    void end();
    bool isOn() const { return m_sheet; }
    bool isCropping() const { return m_cropping; }
    void setSaving(const QString &tip); // of the button for it
    void rest(bool on); // In full screen there are no tools.

    int heightFor(int width) const;
    QColor ground() const; // around the picture
    int margin() const { return m_cropping ? 20 : 15; }

    void undo();
    void redo();
    void turn(int turns);
    void crop();
    void apply(); // the cropping
    bool escape(); // whether that ended something

Q_SIGNALS:
    void changed();   // the picture. The window shows it, and a snip is copied again.
    void shapeChanged(); // of the bar, and the ground
    void copied();    // was pressed
    void saved();     // was pressed
    void left();      // was pressed

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { layOut(); }

private:
    void layOut();
    void refresh();
    void choose(Drawer::What what);
    void setCropping(bool on);
    void chooseRatio(int n);
    double ratioOf(int n) const;
    QString nameOf(int n) const;

    View *m_view;
    Sheet *m_sheet = nullptr;
    bool m_photo = false, m_cropping = false, m_resting = false;
    Drawer *m_drawer;
    Cropper *m_cropper;
    BarButton *m_back, *m_undo, *m_redo, *m_pen, *m_highlighter, *m_eraser, *m_clear, *m_crop, *m_copy, *m_save, *m_left, *m_right;
    QList<class RatioButton *> m_ratios;
    Button *m_apply, *m_cancel;
    int m_ratio = 0, m_turns = 0;
    bool m_flipped = false; // 9 : 16 instead of 16 : 9
};

// SPDX-License-Identifier: GPL-2.0-or-later
// The controls of modern Windows 10 apps. They build on Qt's own ones, so keyboard and screen readers work as usual.
#pragma once
#include <QCheckBox>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QStringList>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>

// Text that wraps
class Text : public QWidget
{
    Q_OBJECT
public:
    enum Kind { Body, Grey, Heading, Small, Strong, Wrong }; // the last one is for errors
    explicit Text(const QString &text, Kind kind = Body, QWidget *parent = nullptr);
    void setText(const QString &text);
    void setKind(Kind kind);
    QString text() const { return m_text; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_text;
    Kind m_kind;
};

// A switch below its title, with "On" or "Off" next to it
class Toggle : public QCheckBox
{
    Q_OBJECT
public:
    explicit Toggle(const QString &title, QWidget *parent = nullptr);
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    virtual QPoint place() const { return {0, titleHeight(width()) + 10}; } // of the switch itself

protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &pos) const override { return QRect(place() - QPoint(0, 6), QSize(96, 32)).contains(pos); }
    void paintSwitch(QPainter &p);

private:
    int titleHeight(int width) const;
    QVariantAnimation m_slide;
};

// A switch in a list: with an icon on an accent coloured square, a name, and maybe a grey line below that
class IconToggle : public Toggle
{
    Q_OBJECT
public:
    explicit IconToggle(const QString &name, QWidget *parent = nullptr) : Toggle(name, parent) {}
    void setSymbol(const QString &name, int size);
    void setIcon(const QPixmap &icon, const QString &about);
    int heightForWidth(int) const override { return 40; }
    QSize sizeHint() const override { return {448, 40}; }
    QPoint place() const override { return {294, m_about.isEmpty() ? 12 : 0}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_symbol, m_about;
    int m_size = 16;
    QPixmap m_icon;
};

class Check : public QCheckBox
{
    Q_OBJECT
public:
    explicit Check(const QString &text, QWidget *parent = nullptr);
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
};

class Radio : public QRadioButton
{
    Q_OBJECT
public:
    explicit Radio(const QString &text, QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
};

// Makes a button a little smaller while it is held down
class PressMotion : public QVariantAnimation
{
public:
    explicit PressMotion(QAbstractButton *button);
    void apply(QPainter &p) const; // before the button paints anything
};

class Button : public QPushButton
{
    Q_OBJECT
public:
    explicit Button(const QString &text, QWidget *parent = nullptr);
    void setStrong() { m_strong = true; } // larger and bolder, as in some windows of Windows
    void setAccent() { m_accent = true; } // the one that people mostly want
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    PressMotion m_press{this};
    bool m_strong = false, m_accent = false;
};

// Blue text that opens something, maybe with a symbol in front of it
class Link : public QPushButton
{
    Q_OBJECT
public:
    explicit Link(const QString &text, QWidget *parent = nullptr, const QString &symbol = {});
    QSize sizeHint() const override;
    int heightForWidth(int width) const override; // a long one wraps where there is less room

protected:
    void paintEvent(QPaintEvent *) override;

private:
    const QString m_symbol;
    const int m_left; // where the text begins
};

// A symbol in a square with a text next to it: a button, or with an accent coloured square only information
class SymbolEntry : public QPushButton
{
    Q_OBJECT
public:
    SymbolEntry(const QString &symbol, const QString &text, bool button, QWidget *parent = nullptr);
    QSize sizeHint() const override { return {448, 40 + 2 * m_edge}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    const QString m_symbol;
    const bool m_button;
    const int m_edge; // the ground of a button under the pointer is larger by this, and reaches over the edge of the page
    PressMotion m_press{this};
};

// A drop-down list below its title
class Combo : public QWidget
{
    Q_OBJECT
public:
    explicit Combo(const QString &title, int width = 280, QWidget *parent = nullptr);
    void setItems(const QStringList &items, int current);
    void setCurrent(int index);
    int current() const { return m_current; }
    const QStringList &items() const { return m_items; }
    void setGap(int below) { m_gap = below; } // between the title and the box
    QSize sizeHint() const override;
    QRect box() const; // without the title

Q_SIGNALS:
    void chosen(int index); // by the user, and only if it is another entry

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void changeEvent(QEvent *) override { update(); }

private:
    void drop();
    void choose(int index);
    QString m_title;
    QStringList m_items;
    int m_current = -1, m_width, m_gap = 8;
    bool m_down = false;
    QPointer<QWidget> m_list;
};

// A slider below its title. A box above the thumb tells the value while it is held, and when the pointer rests on it.
class Slider : public QSlider
{
    Q_OBJECT
public:
    explicit Slider(const QString &title, int width = 280, QWidget *parent = nullptr); // as wide as a list
    ~Slider() override { delete m_tip; }
    QSize sizeHint() const override { return {m_width, m_title.isEmpty() ? 30 : 51}; }
    void setQuiet() { m_quiet = true; } // without that box

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { tell(isSliderDown()); }
    void hideEvent(QHideEvent *) override { tell(false); }
    void wheelEvent(QWheelEvent *e) override; // the page scrolls instead
    void sliderChange(SliderChange change) override;

private:
    QRect thumb() const;
    int top() const; // of the thumb
    void follow(int x);
    void tell(bool on);
    QString m_title;
    int m_width;
    bool m_quiet = false;
    QPointer<QWidget> m_tip;
    QTimer m_rest;
};

// A text box, optionally with a symbol at the right end
class Field : public QLineEdit
{
    Q_OBJECT
public:
    explicit Field(const QString &hint, const QString &symbol = {}, QWidget *parent = nullptr);
    QSize sizeHint() const override { return {288, 32}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_hint, m_symbol;
};

// The frame around the control with the focus. It shows only while the keyboard is in use, as in Windows.
class FocusRing : public QWidget
{
    Q_OBJECT
public:
    static void install(QObject *until = nullptr); // for the whole program, or until this one is gone

protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    FocusRing();
    void follow();
    bool m_keys = false;
    QPointer<QWidget> m_target;
};

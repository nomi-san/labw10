// SPDX-License-Identifier: GPL-2.0-or-later
// The controls around the picture
#pragma once
#include <QPushButton>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

class Slider;

// A symbol in a square of 40 px
class BarButton : public QPushButton
{
    Q_OBJECT
public:
    BarButton(const QString &symbol, const QString &name, QWidget *parent, int size = 16);
    void setSymbol(const QString &symbol, const QString &name);
    void setMirrored() { m_mirrored = true; }
    void setChosen(bool on); // with a line below it
    bool isChosen() const { return m_chosen; }

protected:
    void paintEvent(QPaintEvent *) override;
    void draw(QPainter &p);

private:
    QString m_symbol;
    const int m_size;
    bool m_mirrored = false, m_chosen = false;
};

// A white one over the picture. It comes when the mouse moves, and goes when it rests.
class OverButton : public BarButton
{
    Q_OBJECT
public:
    OverButton(const QString &symbol, const QString &name, QWidget *parent, int size = 12);
    void setOffered(bool on); // whether it comes at all
    void come(); // for two seconds

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void run(double to);
    bool m_offered = false;
    QVariantAnimation m_fade;
    QTimer m_rest;
};

// Below the picture: its size, what can be done with it, and how large it is shown
class LowerBar : public QWidget
{
    Q_OBJECT
public:
    static constexpr int height = 48;

    explicit LowerBar(QWidget *parent);
    void setFacts(const QString &text);
    void setZoom(double zoom, double least, double most, bool fitted); // zoom 0: there is no picture
    void setPlain(bool on); // without the buttons for photos, because there is a bar with tools above
    BarButton *const left, *const right, *const edit, *const remove, *const fit, *const smaller, *const larger, *const full;

Q_SIGNALS:
    void zoomChosen(double zoom);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { layOut(); }

private:
    void layOut();
    Slider *m_slider;
    QString m_facts, m_percent;
    bool m_plain = false;
    double m_least = 1, m_most = 8;
    int m_end = 0; // of the room for the facts
};

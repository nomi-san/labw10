// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "data.h"

#include <QAbstractButton>
#include <QLineEdit>
#include <QPainter>

// The button at the right end of a text box, as in Windows: the cross that empties it, or the eye that shows a password.
// An icon that a QLineEdit shows by itself is always stretched to 16 px, which breaks the thin lines of our symbols.
class FieldButton : public QAbstractButton
{
public:
    static constexpr int wide = 32; // what it takes of the text box. Another 2 px of it are cut off.

    FieldButton(const QString &symbol, const QString &name, QLineEdit *field) : QAbstractButton(field), m_symbol(symbol)
    {
        setAccessibleName(name);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
        setAttribute(Qt::WA_Hover);
    }
    void place(const QSize &field) { setGeometry(field.width() - wide, 0, wide + 2, field.height()); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isDown())
            p.fillRect(rect(), Labw10::accent());
        p.drawPixmap(11, 10, Labw10::symbol(m_symbol, 12, isDown() ? QColor(Qt::white) : underMouse() ? Labw10::accent() : QColor(0, 0, 0, 0xcc), devicePixelRatioF()));
    }

private:
    const QString m_symbol;
};

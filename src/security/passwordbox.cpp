// SPDX-License-Identifier: GPL-2.0-or-later
#include "passwordbox.h"
#include "common/ui.h"

#include <QAbstractButton>
#include <QKeyEvent>
#include <QStyle>

using Ui::ink;

// Measured in Windows: where the text starts, its height, and the distance and size of the dots
static constexpr int left = 9, top = 7, high = 19, eyeWidth = 34;
static constexpr double pitch = 8.47, radius = 3.05;

class Eye : public QAbstractButton
{
public:
    explicit Eye(QWidget *parent) : QAbstractButton(parent)
    {
        setAccessibleName(PasswordBox::tr("Show password"));
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
        setAttribute(Qt::WA_Hover);
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isDown())
            p.fillRect(rect(), Ui::accent());
        p.drawPixmap(11, 10, Labw10::symbol(QStringLiteral("reveal"), 12, isDown() ? QColor(Qt::white) : underMouse() ? Ui::accent() : ink(80), devicePixelRatioF()));
    }
};

PasswordBox::PasswordBox(QWidget *parent) : QLineEdit(parent), m_eye(new Eye(this))
{
    setAttribute(Qt::WA_Hover);
    setFrame(false);
    setMaxLength(511); // the most that polkit reads
    connect(m_eye, &QAbstractButton::pressed, this, [this] { showLetters(true); });
    connect(m_eye, &QAbstractButton::released, this, [this] { showLetters(false); });
    connect(this, &QLineEdit::textChanged, this, &PasswordBox::follow);
    connect(this, &QLineEdit::selectionChanged, this, qOverload<>(&QWidget::update));
    ask(tr("Password"));
}

void PasswordBox::ask(const QString &what, bool visible)
{
    m_hint = what;
    m_secret = !visible;
    setAccessibleName(what);
    showLetters(visible);
}

void PasswordBox::showLetters(bool letters)
{
    m_letters = letters;
    setEchoMode(letters ? Normal : Password);
    QFont f = Ui::font(Ui::body);
    QPalette p;
    p.setColor(QPalette::Base, Qt::transparent);
    for (const auto role : {QPalette::Text, QPalette::HighlightedText, QPalette::Highlight}) // the dots are drawn here
        p.setColor(role, !letters ? QColor(Qt::transparent) : role == QPalette::Text ? ink(m_busy ? 40 : 100) : role == QPalette::Highlight ? Ui::accent() : QColor(Qt::white));
    if (!letters) // With this distance, Qt knows where the dots are, for the mouse and for scrolling.
        f.setLetterSpacing(QFont::AbsoluteSpacing, pitch - QFontMetricsF(f).horizontalAdvance(QChar(style()->styleHint(QStyle::SH_LineEdit_PasswordCharacter, nullptr, this))));
    setFont(f);
    setPalette(p);
    follow();
}

void PasswordBox::setBusy(bool busy)
{
    m_busy = busy;
    setReadOnly(busy);
    showLetters(!m_secret);
}

// The space between the text and the right edge
int PasswordBox::right() const { return m_eye->isHidden() ? left : 41; }

void PasswordBox::follow()
{
    if (text().isEmpty()) {
        m_typedNow = true;
        setText({}); // or Ctrl+Z would bring back what was there before
    }
    const bool eye = m_secret && m_typedNow && !m_busy && hasFocus() && !text().isEmpty();
    m_eye->setVisible(eye);
    if (!eye && m_secret && m_letters) { // It was held down. Qt does not tell when a hidden button is let go.
        m_eye->setDown(false);
        return showLetters(false);
    }
    setTextMargins(left - 2, 6, right() - 2, 1); // Qt adds 2 px on both sides
    update();
}

void PasswordBox::resizeEvent(QResizeEvent *e)
{
    QLineEdit::resizeEvent(e);
    m_eye->setGeometry(width() - eyeWidth + 2, 0, eyeWidth, height()); // its last 2 px are cut off
}

void PasswordBox::focusInEvent(QFocusEvent *e)
{
    QLineEdit::focusInEvent(e);
    follow();
}

void PasswordBox::focusOutEvent(QFocusEvent *e)
{
    QLineEdit::focusOutEvent(e);
    m_typedNow = m_typedNow && e->reason() == Qt::PopupFocusReason; // its own menu
    follow();
}

void PasswordBox::keyPressEvent(QKeyEvent *e)
{
    // A key that is held down for too long must not send the same wrong password several times.
    if (e->isAutoRepeat() && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter))
        return;
    QLineEdit::keyPressEvent(e);
}

void PasswordBox::paintEvent(QPaintEvent *e)
{
    const bool focus = hasFocus();
    {
        QPainter p(this);
        if (m_busy) {
            p.fillRect(rect(), ink(20));
        } else {
            p.fillRect(rect(), QColor(255, 255, 255, focus ? 0xff : underMouse() ? 0x99 : 0x66));
            p.setPen(focus ? Ui::accent() : ink(underMouse() ? 60 : 40));
            p.drawRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5));
        }
        if (text().isEmpty()) {
            p.setPen(ink(focus || m_busy ? 40 : 60));
            QFont f = Ui::font(Ui::body);
            f.setLetterSpacing(QFont::AbsoluteSpacing, 0); // or it takes that of the dots
            p.setFont(f);
            Ui::line(p, QPointF(left, top), m_hint);
        }
    }
    QLineEdit::paintEvent(e); // the caret and the letters, and it scrolls if the text is too long
    if (m_letters)
        return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(QRect(left - 1, 1, width() - left + 2 - right(), height() - 2));
    const double start = cursorRect().x() + 5 - qRound(cursorPosition() * pitch); // that rectangle is a little wider than the caret
    const int from = selectionStart(), to = from < 0 ? -1 : selectionEnd();
    if (from >= 0)
        p.fillRect(QRectF(start + from * pitch, top, (to - from) * pitch, high), Ui::accent());
    p.setPen(Qt::NoPen);
    for (int i = 0; i < text().size(); ++i) {
        p.setBrush(m_busy ? ink(40) : i >= from && i < to ? QColor(Qt::white) : ink(100));
        p.drawEllipse(QPointF(start + (i + .5) * pitch, top + 11), radius, radius);
    }
}

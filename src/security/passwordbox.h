// SPDX-License-Identifier: GPL-2.0-or-later
// The box for a password, with dots instead of letters and an eye that shows them while it is held down
#pragma once
#include <QLineEdit>

class QAbstractButton;

class PasswordBox : public QLineEdit
{
    Q_OBJECT
public:
    explicit PasswordBox(QWidget *parent = nullptr);
    void ask(const QString &what, bool visible = false); // visible: the answer is no secret
    bool isSecret() const { return m_secret; }
    void setBusy(bool busy); // looks disabled, but keeps the focus
    QSize sizeHint() const override { return {296, 32}; }

protected:
    void paintEvent(QPaintEvent *) override;
    void focusInEvent(QFocusEvent *) override;
    void focusOutEvent(QFocusEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void follow(); // the text or the focus
    int right() const;
    void showLetters(bool on);
    QString m_hint;
    QAbstractButton *m_eye;
    bool m_secret = true, m_letters = false, m_busy = false;
    bool m_typedNow = true; // since the focus came. Nobody can come later and look at a password that was typed before.
};

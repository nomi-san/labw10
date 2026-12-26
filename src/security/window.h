// SPDX-License-Identifier: GPL-2.0-or-later
// The window that asks for a password. It looks like "Windows Security". All sizes come from the layout files of that window.
#pragma once
#include "check.h"
#include "common/capslock.h"
#include "common/users.h"
#include "question.h"

#include <QWidget>

class PasswordBox;
class QAbstractButton;
class QScrollArea;
class Text;

class SecurityWindow : public QWidget
{
    Q_OBJECT
public:
    enum { Right, Dismissed }; // exit codes
    explicit SecurityWindow(const Question &question);

protected:
    bool event(QEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void closeEvent(QCloseEvent *) override;

private:
    void choose(int user);
    void startAgain(const QString &error);
    void submit();
    void send();
    void asked(const QString &what, bool visible);
    void ended(bool right);
    void setBusy(bool busy);
    void tell(const QString &info, const QString &error);
    void layOut();

    const Question m_question;
    QList<User> m_users;
    int m_user = 0;
    PasswordCheck m_check;
    bool m_early = false;   // the check starts before something was typed
    bool m_asked = false;   // it has asked for something
    bool m_waits = false;   // it waits for an answer
    bool m_answers = false; // "OK" was pressed before it has asked
    bool m_sent = false;    // it has got an answer
    bool m_busy = false, m_moving = false;
    CapsLock m_caps;

    QWidget *m_body, *m_accounts;
    QScrollArea *m_view;
    Text *m_heading, *m_message, *m_name, *m_account, *m_capsText, *m_info, *m_error;
    PasswordBox *m_box;
    QAbstractButton *m_close, *m_more, *m_ok, *m_cancel;
    int m_most = 0; // how high the window may get
};

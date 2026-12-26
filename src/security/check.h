// SPDX-License-Identifier: GPL-2.0-or-later
// Lets polkit check a password. It starts a program of its own for that, which has the right to do so and asks PAM.
#pragma once
#include <QByteArray>
#include <QObject>

typedef struct _PolkitAgentSession PolkitAgentSession;

class PasswordCheck : public QObject
{
    Q_OBJECT
public:
    explicit PasswordCheck(const QByteArray &cookie, QObject *parent = nullptr) : QObject(parent), m_cookie(cookie) {}
    ~PasswordCheck() override { stop(); }

    // Whether PAM will ask this user for a password and for nothing else. Then the check can wait until one was typed. On some
    // systems, a question that was asked and not answered counts as a wrong password, and a few of those lock the account.
    static bool wantsOnlyPassword(uint user);

    bool isRunning() const { return m_session; }
    void start(uint user);
    void answer(const QString &text);
    void stop(); // nothing more will be heard of it

Q_SIGNALS:
    void asks(const QString &what, bool visible); // visible: the answer is no secret
    void says(const QString &message);
    void ended(bool right);

private:
    PolkitAgentSession *m_session = nullptr;
    const QByteArray m_cookie;
};

// SPDX-License-Identifier: GPL-2.0-or-later
#include "window.h"
#include "common/controls.h"
#include "common/scroll.h"
#include "common/ui.h"
#include "passwordbox.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QShortcut>
#include <QSysInfo>
#include <QWindow>
#include <unistd.h>

using Ui::ink;

static constexpr int wide = 456, edge = 1, titleHeight = 32, room = 24, inner = wide - 2 * (edge + room);

namespace {
class CloseButton : public QAbstractButton
{
public:
    explicit CloseButton(QWidget *parent) : QAbstractButton(parent)
    {
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(SecurityWindow::tr("Close"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const bool hot = underMouse() || isDown();
        if (hot)
            p.fillRect(rect(), QColor(0xe8, 0x11, 0x23, isDown() ? 0x99 : 0xff));
        p.drawPixmap(17, 11, Labw10::symbol(QStringLiteral("close"), 10, hot ? QColor(Qt::white) : ink(100), devicePixelRatioF()));
    }
};

// Somebody who may type a password
class Account : public QAbstractButton
{
public:
    static constexpr int high = 62;
    Account(const User &user, const QString &account, QWidget *parent) : QAbstractButton(parent), m_user(user), m_account(account)
    {
        setText(user.fullName);
        setCheckable(true);
        setAutoExclusive(true);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setProperty("ringInside", true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (isChecked()) {
            QColor c = Ui::accent();
            c.setAlphaF(isDown() ? 0.7f : underMouse() ? 0.6f : 0.4f);
            p.fillRect(rect(), c);
        } else if (isDown() || underMouse()) {
            p.fillRect(rect(), ink(isDown() ? 20 : 10));
        }

        static constexpr int face = 32;
        const QRect circle(24, 16, face, face);
        p.setPen(Qt::NoPen);
        if (m_user.face.isNull()) {
            p.setBrush(ink(20));
            p.drawEllipse(circle);
            p.drawPixmap(circle.x() + 8, circle.y() + 8, Labw10::symbol(QStringLiteral("user"), 16, ink(80), devicePixelRatioF()));
        } else {
            const int size = qRound(face * devicePixelRatioF());
            QImage i = m_user.face.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            i = i.copy((i.width() - size) / 2, (i.height() - size) / 2, size, size);
            i.setDevicePixelRatio(devicePixelRatioF());
            p.translate(circle.topLeft());
            p.setBrush(i);
            p.drawEllipse(0, 0, face, face);
            p.resetTransform();
        }

        p.setPen(ink(100));
        const QRect all(68, 12, width() - 80, high - 24);
        const QFontMetricsF m(Ui::font(Ui::body));
        p.setFont(Ui::font(Ui::body));
        Ui::line(p, all.topLeft(), m.elidedText(text(), Qt::ElideRight, all.width()));
        Ui::line(p, all.topLeft() + QPointF(0, 19), m.elidedText(m_account, Qt::ElideRight, all.width()));
    }

private:
    const User m_user;
    const QString m_account;
};
} // namespace

static QString accountOf(const User &u) { return QSysInfo::machineHostName() + u'\\' + u.name; }

SecurityWindow::SecurityWindow(const Question &question) : m_question(question), m_check(question.cookie), m_body(new QWidget)
{
    setWindowTitle(tr("Linux Security"));
    setWindowFlag(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_OpaquePaintEvent);
    FocusRing::install();

    for (const uint id : question.users) {
        if (id == getuid())
            m_user = int(m_users.size());
        m_users << User::of(id, question.users.size() > 1); // pictures are only in the list
    }

    // in the order in which the Tab key goes through them
    m_view = new ThinScroll(m_body, this, OverlayBar::light);
    m_heading = new Text(question.asker(), Text::Heading, m_body);
    m_message = new Text(question.text(), Text::Body, m_body);
    m_name = new Text({}, Text::Body, m_body);
    m_box = new PasswordBox(m_body);
    m_account = new Text({}, Text::Body, m_body);
    m_capsText = new Text(tr("Caps Lock is on"), Text::Strong, m_body);
    m_info = new Text({}, Text::Body, m_body);
    m_error = new Text({}, Text::Wrong, m_body);
    m_more = new Link(tr("More choices"), m_body);
    m_accounts = new QWidget(m_body);
    m_heading->setHidden(m_heading->text().isEmpty());
    m_more->setHidden(m_users.size() < 2);
    for (QWidget *w : {static_cast<QWidget *>(m_capsText), static_cast<QWidget *>(m_info), static_cast<QWidget *>(m_error), m_accounts})
        w->hide();
    for (int i = 0; i < m_users.size(); ++i) {
        auto *a = new Account(m_users[i], accountOf(m_users[i]), m_accounts);
        a->setGeometry(0, i * Account::high, inner, Account::high);
        a->setChecked(i == m_user);
        connect(a, &QAbstractButton::toggled, this, [this, i](bool on) { if (on) choose(i); });
    }
    m_ok = new Button(tr("OK"), this);
    m_cancel = new Button(tr("Cancel"), this);
    m_close = new CloseButton(this);

    connect(m_box, &QLineEdit::returnPressed, this, &SecurityWindow::submit);
    connect(m_box, &QLineEdit::textEdited, this, [this] { m_view->ensureWidgetVisible(m_box, 0, 30); }); // after a very long command
    connect(m_ok, &QAbstractButton::clicked, this, &SecurityWindow::submit);
    connect(m_cancel, &QAbstractButton::clicked, this, &QWidget::close);
    connect(m_close, &QAbstractButton::clicked, this, &QWidget::close);
    connect(m_more, &QAbstractButton::clicked, this, [this] { m_accounts->setVisible(m_accounts->isHidden()); layOut(); });
    connect(new QShortcut(Qt::ALT | Qt::Key_O, this), &QShortcut::activated, m_ok, &QAbstractButton::click);
    connect(new QShortcut(Qt::ALT | Qt::Key_C, this), &QShortcut::activated, m_cancel, &QAbstractButton::click);
    connect(&m_caps, &CapsLock::changed, this, &SecurityWindow::layOut);
    connect(&m_check, &PasswordCheck::asks, this, &SecurityWindow::asked);
    connect(&m_check, &PasswordCheck::says, this, [this](const QString &message) {
        tell(m_info->text() + (m_info->text().isEmpty() ? QString() : QStringLiteral("\n")) + message, m_error->text());
    });
    connect(&m_check, &PasswordCheck::ended, this, &SecurityWindow::ended);
    choose(m_user);
}

// ------------------------------------------------------------------------------------------------- the check

void SecurityWindow::choose(int user)
{
    if (user >= m_users.size())
        return;
    m_user = user;
    m_check.stop();
    m_name->setText(m_users[user].fullName);
    m_account->setText(accountOf(m_users[user]));
    m_early = !PasswordCheck::wantsOnlyPassword(m_question.users[user]);
    startAgain({});
    if (m_early)
        m_check.start(m_question.users[user]);
}

// Back to an empty box, without a check
void SecurityWindow::startAgain(const QString &error)
{
    m_asked = m_waits = m_answers = m_sent = false;
    m_box->clear();
    m_box->ask(tr("Password"));
    setBusy(false);
    tell({}, error);
}

void SecurityWindow::submit()
{
    if (m_busy)
        return;
    setBusy(true);
    tell(m_info->text(), {});
    if (m_waits)
        return send();
    m_answers = true;
    if (!m_check.isRunning())
        m_check.start(m_question.users[m_user]);
}

void SecurityWindow::send()
{
    m_waits = m_answers = false;
    m_sent = true;
    if (m_early) // What was said before, for example by a fingerprint reader, does not belong to this answer.
        tell({}, {});
    m_check.answer(m_box->text());
}

void SecurityWindow::asked(const QString &what, bool visible)
{
    const bool first = !std::exchange(m_asked, true);
    if (m_answers && !visible) // "OK" was pressed before the question came. Only a password can have been typed then.
        return send();
    m_answers = false;
    m_waits = true;
    if (!first || visible)
        m_box->clear();
    static const QRegularExpression end(QStringLiteral("[\\s:]+$"));
    m_box->ask(QString(what).remove(end), visible);
    setBusy(false);
    layOut();
}

void SecurityWindow::ended(bool right)
{
    if (right)
        return QCoreApplication::exit(Right);
    // PAM has its own words for some things, such as an account that is locked for a while.
    const QString own = m_info->text();
    const bool again = m_early && m_asked; // a check that fails without a question would start again and again
    startAgain(!own.isEmpty() ? own : m_sent ? tr("The password is incorrect. Try again.") : tr("That did not work. Try again."));
    if (again)
        m_check.start(m_question.users[m_user]);
}

void SecurityWindow::setBusy(bool busy)
{
    m_busy = busy;
    m_box->setBusy(busy);
    m_box->setFocus(Qt::OtherFocusReason); // or it would go to "Cancel", and pressing Enter twice would cancel
    m_ok->setEnabled(!busy);
    m_more->setEnabled(!busy);
    m_accounts->setEnabled(!busy);
}

// An error stays until the next try, also if the check has started again and says something new.
void SecurityWindow::tell(const QString &info, const QString &error)
{
    m_info->setText(info);
    m_info->setHidden(info.isEmpty());
    m_error->setText(error);
    m_error->setHidden(error.isEmpty());
    layOut();
}

// ------------------------------------------------------------------------------------------------- the window

void SecurityWindow::layOut()
{
    m_capsText->setHidden(!m_caps.isOn() || !m_box->isSecret());

    int y = 0;
    const auto place = [&](QWidget *w, int before, int after, int width = inner) {
        if (w->isHidden())
            return;
        y += before;
        const QSize s = w->sizeHint();
        const int high = w->hasHeightForWidth() ? w->heightForWidth(width) : w == m_accounts ? int(m_users.size()) * Account::high : s.height();
        w->setGeometry(room, y, w == m_more ? s.width() : width, high);
        y += high + after;
    };
    place(m_heading, 0, 12);
    place(m_message, 8, 12);
    y += 5;
    place(m_name, 0, 12);
    place(m_box, 0, 12, m_box->sizeHint().width());
    place(m_account, 0, 12);
    for (QWidget *w : {static_cast<QWidget *>(m_capsText), static_cast<QWidget *>(m_info), static_cast<QWidget *>(m_error)})
        place(w, 12, 0);
    place(m_more, 18, 0);
    place(m_accounts, 0, 0);

    static constexpr int below = 20 + 32 + room + edge; // the two buttons and the space around them
    const int top = edge + titleHeight, whole = top + y + below;
    if (!m_most) { // The window opens in the middle and grows downwards, as far as the taskbar.
        const int screenHeight = screen()->size().height() - 40;
        m_most = qMax(260, (screenHeight + qMin(whole, screenHeight - 40)) / 2);
    }
    const int high = qMin(whole, m_most), buttons = high - room - edge - 32;
    m_body->setMinimumHeight(y);
    m_view->setGeometry(edge, top, wide - 2 * edge, high - top - below);
    m_ok->setGeometry(edge + room, buttons, inner / 2 - 2, 32);
    m_cancel->setGeometry(wide / 2 + 2, buttons, inner / 2 - 2, 32);
    m_close->setGeometry(wide - edge - 44, edge, 44, titleHeight);
    setFixedSize(wide, high);
}

bool SecurityWindow::event(QEvent *e)
{
    if (e->type() == QEvent::WindowActivate) // earlier, there may be no keyboard yet
        m_caps.listen();
    return QWidget::event(e);
}

void SecurityWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Ui::accent());
    p.fillRect(rect().adjusted(edge, edge, -edge, -edge), Ui::theme().side);
    p.setPen(ink(100));
    p.setFont(Ui::font(Ui::small));
    Ui::line(p, QPointF(edge + 23, edge + 7), windowTitle());
}

void SecurityWindow::mousePressEvent(QMouseEvent *e) { m_moving = e->button() == Qt::LeftButton && e->position().y() <= titleHeight; }

void SecurityWindow::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton && std::exchange(m_moving, false))
        windowHandle()->startSystemMove();
}

void SecurityWindow::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        close();
}

void SecurityWindow::closeEvent(QCloseEvent *) { QCoreApplication::exit(Dismissed); }

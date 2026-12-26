// SPDX-License-Identifier: GPL-2.0-or-later
#include "ask.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QUrl>
#include <QUrlQuery>

namespace Ask {

static QString tr(const char *text) { return QCoreApplication::translate("Ask", text); }

static QString headline(const QString &text) { return QStringLiteral("<span style='font-size:12pt; color:#003399'>%1</span>").arg(text.toHtmlEscaped()); }

bool sure(QWidget *window, const QString &question, const QString &why, const QString &yes)
{
    QMessageBox b(QMessageBox::NoIcon, tr("Task Manager"), headline(question), QMessageBox::NoButton, window);
    b.setInformativeText(why);
    const QPushButton *ok = b.addButton(yes, QMessageBox::AcceptRole);
    b.setDefaultButton(b.addButton(QMessageBox::Cancel));
    b.exec();
    return b.clickedButton() == ok;
}

void failed(QWidget *window, const QString &what, const QString &why)
{
    QMessageBox b(QMessageBox::Critical, tr("Task Manager"), headline(what), QMessageBox::Ok, window);
    b.setInformativeText(why.isEmpty() ? tr("The operation could not be completed.\n\nAccess is denied.") : why);
    b.exec();
}

void asRoot(QObject *owner, const QStringList &command, std::function<void(bool)> then)
{
    auto *p = new QProcess(owner);
    QObject::connect(p, &QProcess::finished, p, [p, then](int code) {
        p->deleteLater();
        // Without the right password, the program that asked for it has already said so.
        if (code != 126 && !(code == 127 && p->readAllStandardError().contains("Not authorized")))
            then(code == 0);
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [p, then](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        p->deleteLater();
        then(false);
    });
    p->start(QStringLiteral("/usr/bin/pkexec"), command);
}

void online(const QString &words)
{
    QUrl u(QStringLiteral("https://www.bing.com/search"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("q"), words);
    u.setQuery(q);
    QDesktopServices::openUrl(u);
}

} // namespace Ask

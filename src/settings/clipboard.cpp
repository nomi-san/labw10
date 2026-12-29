// SPDX-License-Identifier: GPL-2.0-or-later
// Whether the things that were copied are remembered, and a button that deletes them
#include "page.h"
#include "pages.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {
QDBusPendingCall askShell(const QString &method, const QVariantList &with = {})
{
    const QString shell = QStringLiteral("org.labw10.Shell");
    QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, method);
    m.setArguments(with);
    return QDBusConnection::sessionBus().asyncCall(m);
}

class ClipboardPage : public Page
{
    Q_OBJECT
public:
    ClipboardPage()
    {
        add(new Text(tr("When you copy or cut something, it's copied to the clipboard for you to paste.")), 6, 433);
        heading(tr("Clipboard history"), 39);
        toggle(tr("Save multiple items to the clipboard to use later. Press Win + V to view your clipboard history and paste from it."), QStringLiteral("clipboard/history"), false, 20)
            ->setAccessibleName(tr("Clipboard history"));
        heading(tr("Clear clipboard data"), 29);
        add(new Text(tr("Clear everything (except pinned items).")), 21);
        m_clear = add(new Button(tr("Clear")), 24);
        m_clear->setAccessibleName(tr("Clear clipboard data"));
        m_clear->setEnabled(false);
        connect(m_clear, &QPushButton::clicked, this, [] { askShell(QStringLiteral("Run"), {QStringLiteral("clear-clipboard")}); });

        const QString shell = QStringLiteral("org.labw10.Shell");
        QDBusConnection::sessionBus().connect(shell, QStringLiteral("/Shell"), shell, QStringLiteral("copiesChanged"), this, SLOT(show(bool)));
        auto *w = new QDBusPendingCallWatcher(askShell(QStringLiteral("HasCopies")), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            const QDBusPendingReply<bool> any = *w;
            show(any.isValid() && any.value());
            w->deleteLater();
        });
    }

private Q_SLOTS:
    void show(bool any) { m_clear->setEnabled(any); }

private:
    Button *m_clear;
};
} // namespace

Page *newClipboardPage() { return new ClipboardPage; }

#include "clipboard.moc"

// SPDX-License-Identifier: GPL-2.0-or-later
// The picture of the lock screen, and of the login screen before anybody signs in
#include "common/backdrop.h"
#include "page.h"
#include "pages.h"
#include "picturechoice.h"
#include "preview.h"
#include "store.h"

#include <QDBusConnection>

namespace {
const QString shell = QStringLiteral("org.labw10.Shell");

class LockScreenPage : public Page
{
    Q_OBJECT
public:
    LockScreenPage()
    {
        heading(tr("Preview"), 1);
        m_preview = add(new LockPreview, 20);
        m_kind = add(new Combo(tr("Background")), 10);
        m_kind->setItems({tr("Spotlight"), tr("Picture")}, 1);
        connect(m_kind, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("lock/kind"), i ? QStringLiteral("picture") : QStringLiteral("spotlight")); });
        m_pictures = new PictureChoice(this, QStringLiteral("lock/wallpaper"), QStringLiteral("lock/recent"), Backdrop::ownLockPicture());
        m_spotlight = new SpotlightChoice(this, Spotlight::Lock);
        toggle(tr("Show lock screen background picture on the sign-in screen"), QStringLiteral("lock/pictureOnSignIn"), true, 50);
        connect(Store::instance(), &Store::changed, this, &LockScreenPage::refresh);
        // Today's picture has arrived. The shell tells this for the desktop and for the lock screen.
        QDBusConnection::sessionBus().connect(shell, QStringLiteral("/Shell"), shell, QStringLiteral("spotlightChanged"), this, SLOT(refresh()));
        refresh();
    }

private Q_SLOTS:
    void refresh()
    {
        const bool daily = Store::get(QStringLiteral("lock/kind")).toString() == u"spotlight";
        m_kind->setCurrent(!daily);
        m_preview->show(Backdrop::lockPicture());
        m_pictures->setVisible(!daily);
        m_spotlight->setVisible(daily);
    }

private:
    LockPreview *m_preview;
    Combo *m_kind;
    PictureChoice *m_pictures;
    SpotlightChoice *m_spotlight;
};
} // namespace

Page *newLockScreenPage() { return new LockScreenPage; }

#include "lockscreen.moc"

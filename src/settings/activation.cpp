// SPDX-License-Identifier: GPL-2.0-or-later
// The home of the watermark, which says "Go to Settings to activate Linux."
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QSysInfo>

namespace {
class ActivationPage : public Page
{
    Q_OBJECT
public:
    ActivationPage()
    {
        heading(tr("Linux"), 2);
        m_facts = add(new Text({}, Text::Body), 20);
        m_about = add(new Text(tr("Activate Linux now to remove the watermark from your desktop. No product key needed, it is free."), Text::Grey), 20);
        m_activate = add(new Button(tr("Activate")), 15);
        connect(m_activate, &QPushButton::clicked, this, [] { Store::set(QStringLiteral("watermark"), QStringLiteral("off")); });
        heading(tr("Watermark"), 43);
        m_mark = add(new Combo(tr("Show on the desktop")), 20);
        connect(m_mark, &Combo::chosen, this, [](int i) { Store::set(QStringLiteral("watermark"), names.value(i)); });
        connect(Store::instance(), &Store::changed, this, &ActivationPage::refresh);
        refresh();
    }

private:
    static inline const QStringList names{QStringLiteral("off"), QStringLiteral("windows"), QStringLiteral("linux")};

    void refresh()
    {
        const int now = qMax(0, int(names.indexOf(Store::get(QStringLiteral("watermark")).toString().toLower())));
        m_mark->setItems({tr("Nothing"), tr("Activate Windows"), tr("Activate Linux")}, now);
        m_facts->setText(tr("Edition: %1\nActivation: %2").arg(QSysInfo::prettyProductName(), now ? tr("Linux is not activated") : tr("Linux is activated with a digital license")));
        m_about->setVisible(now);
        m_activate->setVisible(now);
    }

    Text *m_facts, *m_about;
    Button *m_activate;
    Combo *m_mark;
};
} // namespace

Page *newActivationPage() { return new ActivationPage; }

#include "activation.moc"

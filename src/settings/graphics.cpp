// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/graphics.h"
#include "common/outputs.h"
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QPointer>
#include <QSignalBlocker>

namespace {

class GraphicsPage : public Page
{
    Q_OBJECT
public:
    GraphicsPage()
    {
        m_vary << heading(tr("Variable refresh rate"), 16)
               << toggle(tr("When possible, get a higher frame rate and reduce screen tearing in games that don't support variable refresh rate by default. You might need to restart your game for this to take effect."),
                         QStringLiteral("graphics/variableRefresh"), false, 21);
        m_gtk = heading(tr("Hardware-accelerated GTK 4 apps"), 16);
        auto *t = add(new Toggle(tr("Let apps made with GTK 4 draw with the graphics card. Turning this off saves memory. You might need to restart the app for your changes to take effect.")), 21);
        connect(t, &QCheckBox::toggled, t, [](bool on) { Store::set(QStringLiteral("graphics/gtk4"), on ? QStringLiteral("on") : QStringLiteral("off")); });
        const auto show = [t] {
            const QSignalBlocker quiet(t);
            t->setChecked(Graphics::onCard());
            t->update();
        };
        connect(Store::instance(), &Store::changed, t, show);
        show();

        offerVarying(false);
        connect(Outputs::instance(), &Outputs::changed, this, &GraphicsPage::ask);
        ask();
    }

private:
    void ask()
    {
        Outputs::instance()->canVary([page = QPointer(this)](bool can) {
            if (page)
                page->offerVarying(can);
        });
    }
    void offerVarying(bool can)
    {
        for (QWidget *w : std::as_const(m_vary))
            w->setVisible(can);
        setAbove(m_gtk, can ? 28 : 16);
    }

    QList<QWidget *> m_vary;
    Text *m_gtk;
};
} // namespace

Page *newGraphicsPage() { return new GraphicsPage; }

#include "graphics.moc"

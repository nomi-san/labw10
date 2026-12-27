// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/graphics.h"
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QSignalBlocker>

namespace {

class GraphicsPage : public Page
{
    Q_OBJECT
public:
    GraphicsPage()
    {
        heading(tr("Hardware-accelerated GTK 4 apps"), 16);
        auto *t = add(new Toggle(tr("Let apps made with GTK 4 draw with the graphics card. Turning this off saves memory. You might need to restart the app for your changes to take effect.")), 21);
        connect(t, &QCheckBox::toggled, t, [](bool on) { Store::set(QStringLiteral("graphics/gtk4"), on ? QStringLiteral("on") : QStringLiteral("off")); });
        const auto show = [t] {
            const QSignalBlocker quiet(t);
            t->setChecked(Graphics::onCard());
            t->update();
        };
        connect(Store::instance(), &Store::changed, t, show);
        show();
    }
};
} // namespace

Page *newGraphicsPage() { return new GraphicsPage; }

#include "graphics.moc"

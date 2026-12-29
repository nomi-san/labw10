// SPDX-License-Identifier: GPL-2.0-or-later
// The accent colour and where it shows. The taskbar and Start are always dark.
#include "colorpicker.h"
#include "common/accent.h"
#include "page.h"
#include "pages.h"
#include "preview.h"
#include "store.h"
#include "tiles.h"

namespace {
class ColorsPage : public Page
{
    Q_OBJECT
public:
    ColorsPage()
    {
        m_preview = add(new DesktopPreview(true), 0);
        // Not yet: this waits for the dark mode of all programs.
        add(new Text(tr("Choose your default app mode")), 51);
        auto *light = add(new Radio(tr("Light")), 8);
        light->setChecked(true);
        light->setEnabled(false);
        add(new Radio(tr("Dark")), 12)->setEnabled(false);

        heading(tr("Choose your accent color"), 46);
        m_auto = add(new Check(tr("Automatically pick an accent color from my background")), 20);
        connect(m_auto, &QCheckBox::clicked, this, [](bool on) { Store::set(QStringLiteral("accentAuto"), on); });
        add(new Text(tr("Recent colors")), 20);
        m_recent = add(new ColorTiles(tr("Recent colors")), 8);
        add(new Text(tr("Accent colors")), 32);
        m_all = add(new ColorTiles(tr("Accent colors")), 8);
        for (ColorTiles *t : {m_recent, m_all})
            connect(t, &ColorTiles::chosen, this, &ColorsPage::choose);
        auto *custom = add(new SymbolEntry(QStringLiteral("add"), tr("Custom color"), true), 12);
        connect(custom, &QPushButton::clicked, this, [this] {
            askForColor(window(), tr("Choose a custom accent color"), Labw10::accent(), true, [self = QPointer(this)](const QColor &c) { if (self) self->choose(c); });
        });

        add(new Text(tr("Show accent color on the following surfaces")), 37);
        m_bar = add(new Check(tr("Start, taskbar, and action center")), 12);
        m_titles = add(new Check(tr("Title bars and window borders")), 12);
        connect(m_bar, &QCheckBox::clicked, this, [](bool on) { Store::set(QStringLiteral("accentOnTaskbar"), on); });
        connect(m_titles, &QCheckBox::clicked, this, [](bool on) { Store::set(QStringLiteral("accentOnTitles"), on); });
        connect(Store::instance(), &Store::changed, this, &ColorsPage::refresh);
        refresh();
    }

private:
    static QStringList recent()
    {
        QStringList all = Store::get(QStringLiteral("accentRecent")).toStringList();
        all << QStringLiteral("#0078d7") << QStringLiteral("#00b7c3") << QStringLiteral("#4c4a48") << QStringLiteral("#e81123") << QStringLiteral("#ea005e");
        all.removeDuplicates();
        return all.first(5);
    }

    void choose(QColor c)
    {
        QStringList all = recent();
        all.removeAll(c.name());
        all.prepend(c.name());
        Store::set(QStringLiteral("accentRecent"), all.first(5));
        Store::set(QStringLiteral("accentAuto"), false);
        Store::set(QStringLiteral("accent"), c.name());
    }

    void refresh()
    {
        const QColor now = Labw10::accent();
        QList<QColor> some, all;
        for (const QString &c : recent())
            some << QColor(c);
        for (const Labw10::NamedColor &c : Labw10::accentColors)
            all << QColor(c.rgb);
        m_recent->setColors(some, {});
        m_all->setColors(all, now);
        m_auto->setChecked(Store::isOn(QStringLiteral("accentAuto"), false));
        m_bar->setChecked(Store::isOn(QStringLiteral("accentOnTaskbar"), false));
        m_titles->setChecked(Store::isOn(QStringLiteral("accentOnTitles"), false));
        m_preview->show(Backdrop::scene());
        window()->update(); // the other parts of the window show the colour too
    }

    DesktopPreview *m_preview;
    Check *m_auto, *m_bar, *m_titles;
    ColorTiles *m_recent, *m_all;
};
} // namespace

Page *newColorsPage() { return new ColorsPage; }

#include "colors.moc"

// SPDX-License-Identifier: GPL-2.0-or-later
// What Qt programs ask the desktop for: style, colours, font and icons. Qt looks for this plugin under the name of the desktop in
// XDG_CURRENT_DESKTOP. The rest, such as the icons in the tray, comes from Qt's theme for unknown desktops.
#include "common/data.h"

#include <QFont>
#include <QPalette>
#include <qpa/qplatformthemeplugin.h>
#if __has_include(<private/qgenericunixtheme_p.h>)
#include <private/qgenericunixtheme_p.h>
#else
#include <private/qgenericunixthemes_p.h>
#endif

class Labw10Theme : public QGenericUnixTheme
{
public:
    const QFont *font(Font type) const override { return type == SystemFont ? &m_font : QGenericUnixTheme::font(type); }
    const QPalette *palette(Palette type) const override { return type == SystemPalette ? &m_palette : QGenericUnixTheme::palette(type); }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // These colours are always light. Without this answer Qt says "unknown", and some programs then draw themselves dark.
    Qt::ColorScheme colorScheme() const override { return Qt::ColorScheme::Light; }
#endif

    QVariant themeHint(ThemeHint hint) const override
    {
        switch (hint) {
        case StyleNames: return QStringList{QStringLiteral("labw10"), QStringLiteral("Fusion")};
        case SystemIconThemeName: return QStringLiteral("labw10");
        case DialogButtonBoxButtonsHaveIcons: return false;
        default: return QGenericUnixTheme::themeHint(hint);
        }
    }

private:
    const QFont m_font = Labw10::uiFont();
    const QPalette m_palette = Labw10::palette();
};

class Labw10ThemePlugin : public QPlatformThemePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformThemeFactoryInterface_iid FILE "labw10.json")
public:
    QPlatformTheme *create(const QString &key, const QStringList &) override
    {
        return key.compare(QStringLiteral("labw10"), Qt::CaseInsensitive) ? nullptr : new Labw10Theme;
    }
};

#include "labw10theme.moc"

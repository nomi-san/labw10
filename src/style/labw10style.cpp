// SPDX-License-Identifier: GPL-2.0-or-later
#include "labw10style.h"
#include "common/data.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QProxyStyle>
#include <QSlider>
#include <QStyleOption>
#include <QStylePlugin>

QPalette Labw10Style::standardPalette() const
{
    // GetSysColor() on Windows 10 with the default light theme
    QPalette p;
    const QColor face(0xf0, 0xf0, 0xf0), grey(0x6d, 0x6d, 0x6d);
    const QColor accent = Labw10::accent();
    p.setColor(QPalette::WindowText, Qt::black);
    p.setColor(QPalette::Text, Qt::black);
    p.setColor(QPalette::ButtonText, Qt::black);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Window, face);
    p.setColor(QPalette::Button, face);
    p.setColor(QPalette::Base, Qt::white);
    p.setColor(QPalette::AlternateBase, QColor(0xf5, 0xf5, 0xf5));
    p.setColor(QPalette::Light, Qt::white);
    p.setColor(QPalette::Midlight, QColor(0xe3, 0xe3, 0xe3));
    p.setColor(QPalette::Mid, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Dark, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Shadow, QColor(0x69, 0x69, 0x69));
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Accent, accent);
    p.setColor(QPalette::Link, QColor(0x00, 0x66, 0xcc));
    p.setColor(QPalette::LinkVisited, QColor(0x80, 0x00, 0x80));
    p.setColor(QPalette::ToolTipBase, Qt::white);
    p.setColor(QPalette::ToolTipText, QColor(0x57, 0x57, 0x57));
    p.setColor(QPalette::PlaceholderText, grey);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::HighlightedText})
        p.setColor(QPalette::Disabled, role, grey);
    p.setColor(QPalette::Disabled, QPalette::Base, face);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(0xcc, 0xcc, 0xcc));
    // a selection in a window without focus stays visible but turns grey
    p.setColor(QPalette::Inactive, QPalette::Highlight, face);
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, Qt::black);
    return p;
}

void Labw10Style::polish(QPalette &pal)
{
    pal = standardPalette();
    QWindowsVistaStyle::polish(pal);
    pal.setColor(QPalette::AlternateBase, QColor(0xf5, 0xf5, 0xf5));
}

void Labw10Style::polish(QApplication *app)
{
    QWindowsVistaStyle::polish(app);
    app->installEventFilter(this);
    setUpApplication();
}

void Labw10Style::setUpApplication()
{
    // Outside a full desktop environment nothing else sets these.
    if (!QApplication::font().resolveMask() || QApplication::font().family().startsWith(u"Sans"))
        QApplication::setFont(Labw10::uiFont());
    QIcon::setThemeName(QStringLiteral("labw10"));
}

void Labw10Style::drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    if ((element == PE_IndicatorArrowRight || element == PE_IndicatorArrowLeft) && qobject_cast<const QMenu *>(widget)) {
        // Qt draws a filled triangle for submenus; Windows 10 has a thin arrow in its theme
        QWindowsThemeData theme(widget, painter, QWindowsVistaStylePrivate::MenuTheme, MENU_POPUPSUBMENU,
                                option->state & State_Enabled ? MSM_NORMAL : MSM_DISABLED, option->rect);
        theme.mirrorHorizontally = element == PE_IndicatorArrowLeft;
        const_cast<QWindowsVistaStylePrivate *>(static_cast<const QWindowsVistaStylePrivate *>(d_ptr.data()))->drawBackground(theme);
        return;
    }
    if (element == PE_IndicatorTabClose) {
        const bool hover = option->state & State_MouseOver, down = option->state & State_Sunken;
        if (hover || down)
            painter->fillRect(option->rect, down ? QColor(0xca, 0xca, 0xcb) : QColor(0xe5, 0xe5, 0xe5));
        const QPixmap x = Labw10::symbol(QStringLiteral("close"), 10, hover || down ? Qt::black : QColor(0x60, 0x60, 0x60),
                                         painter->device()->devicePixelRatio());
        painter->drawPixmap(option->rect.x() + (option->rect.width() - 10) / 2, option->rect.y() + (option->rect.height() - 10) / 2, x);
        return;
    }
    QWindowsVistaStyle::drawPrimitive(element, option, painter, widget);
}

// Windows puts text a little higher than the exact middle, which is where Qt puts it. The numbers here and below were
// measured on Windows 10 at 100% scale.
void Labw10Style::drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    const auto moved = [&](auto copy, int x, int y) {
        copy.rect.translate(x, y);
        QWindowsVistaStyle::drawControl(element, &copy, painter, widget);
    };
    if (auto *button = qstyleoption_cast<const QStyleOptionButton *>(option); button && element == CE_PushButtonLabel)
        return moved(*button, 0, -1);
    if (auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(option); combo && element == CE_ComboBoxLabel)
        return moved(*combo, -1, -1);
    if (auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option); tab && element == CE_TabBarTabLabel)
        return moved(*tab, 0, tab->state & State_Selected ? -2 : -1);
    QWindowsVistaStyle::drawControl(element, option, painter, widget);
}

QRect Labw10Style::subControlRect(ComplexControl control, const QStyleOptionComplex *option, SubControl part, const QWidget *widget) const
{
    const QRect r = QWindowsVistaStyle::subControlRect(control, option, part, widget);
    return control == CC_GroupBox && part == SC_GroupBoxLabel ? r.translated(0, -1) : r;
}

QRect Labw10Style::subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget) const
{
    const QRect r = QWindowsVistaStyle::subElementRect(element, option, widget);
    switch (element) {
    case SE_CheckBoxContents: return r.translated(-1, -2);
    case SE_RadioButtonContents: return r.translated(-2, -1);
    case SE_LineEditContents: // the text field inside a spin box has no frame of its own
        return widget && qobject_cast<const QAbstractSpinBox *>(widget->parentWidget()) ? r.translated(-1, -3) : r.translated(0, -2);
    default: return r;
    }
}

static constexpr int sliderThickness = 21; // the thumb is 19 px long, with a pixel on each side

int Labw10Style::pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const
{
    switch (metric) {
    case PM_ScrollBarExtent: return 17;
    case PM_SmallIconSize: return 16;
    case PM_ButtonIconSize: return 16;
    case PM_LargeIconSize: return 32;
    case PM_TitleBarHeight: return 22;
    case PM_MdiSubWindowFrameWidth: return 4;
    case PM_TabBarTabHSpace: return 14;
    case PM_SliderThickness: return sliderThickness;
    case PM_SliderControlThickness: // with ticks, the thumb sits at the edge and the ticks follow right after it
        if (auto *s = qstyleoption_cast<const QStyleOptionSlider *>(option); s && s->tickPosition != QSlider::NoTicks)
            return qMin(sliderThickness, s->orientation == Qt::Horizontal ? s->rect.height() : s->rect.width());
        return QWindowsVistaStyle::pixelMetric(metric, option, widget);
    default: return QWindowsVistaStyle::pixelMetric(metric, option, widget);
    }
}

int Labw10Style::styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const
{
    switch (hint) {
    case SH_UnderlineShortcut: // Windows hides the underlines until Alt is pressed
        return m_altSeen;
    case SH_Menu_SubMenuPopupDelay:
        return 400;
    default:
        return QWindowsVistaStyle::styleHint(hint, option, widget, data);
    }
}

// Windows gives a line of text 1.33 em. Selawik takes less and Qt's Segoe UI a little more. This is the difference in pixels.
static int missingLineHeight(const QStyleOption *option, const QWidget *widget)
{
    const QFont font = widget ? widget->font() : QApplication::font();
    const int px = font.pixelSize() > 0 ? font.pixelSize() : qRound(font.pointSizeF() * 96 / 72);
    return qBound(-4, qRound(px * 1.33) - option->fontMetrics.height(), 4);
}

QSize Labw10Style::sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const
{
    if (!option)
        return QWindowsVistaStyle::sizeFromContents(type, option, size, widget);

    // Give rows and buttons the height they have on Windows, by measuring as if the text were Segoe UI.
    QSize content = size;
    const bool singleLine = size.height() > 0 && size.height() < 3 * option->fontMetrics.height();
    switch (type) {
    case CT_PushButton: case CT_CheckBox: case CT_RadioButton: case CT_ComboBox: case CT_LineEdit: case CT_SpinBox:
    case CT_ItemViewItem: case CT_HeaderSection: case CT_TabBarTab: case CT_MenuBarItem:
        if (singleLine)
            content.rheight() += missingLineHeight(option, widget);
        break;
    default:
        break;
    }

    // The remaining numbers were measured on Windows 10 at 100% scale.
    switch (type) {
    case CT_MenuBarItem:
        return size.isEmpty() ? size : content + QSize(14, 3);
    case CT_ItemViewItem:
        return QWindowsVistaStyle::sizeFromContents(type, option, content, widget) + QSize(0, 1);
    case CT_MenuItem:
        if (auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option)) {
            QSize s = QWindowsVistaStyle::sizeFromContents(type, option, content, widget);
            if (item->menuItemType == QStyleOptionMenuItem::Separator)
                return {s.width(), item->text.isEmpty() ? 7 : s.height()};
            // Windows keeps room for shortcuts even in menus that have none. A row is 22 px high.
            return s + QSize(item->reservedShortcutWidth > 0 ? 17 : 30, singleLine ? missingLineHeight(option, widget) - 1 : 0);
        }
        break;
    default:
        break;
    }
    return QWindowsVistaStyle::sizeFromContents(type, option, content, widget);
}

bool Labw10Style::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Alt && !m_altSeen) {
        m_altSeen = true;
        for (QWidget *w : QApplication::topLevelWidgets())
            w->update();
    } else if (m_altSeen && (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::ApplicationDeactivate)) {
        m_altSeen = false;
        for (QWidget *w : QApplication::topLevelWidgets())
            w->update();
    }
    return QWindowsVistaStyle::eventFilter(o, e);
}

// Without the Windows theme images there is nothing to draw from. Qt's own flat style with our colours
// and font looks far better than the 1995 look that the ported code would fall back to.
class PlainStyle : public QProxyStyle
{
public:
    PlainStyle() : QProxyStyle(QStringLiteral("fusion")) {}
    QPalette standardPalette() const override { return m_ours.standardPalette(); }
    void polish(QPalette &pal) override { pal = m_ours.standardPalette(); }
    void polish(QApplication *app) override { QProxyStyle::polish(app); Labw10Style::setUpApplication(); }
    void polish(QWidget *w) override { QProxyStyle::polish(w); }

private:
    Labw10Style m_ours;
};

class Labw10StylePlugin : public QStylePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "labw10.json")
public:
    QStyle *create(const QString &key) override
    {
        if (key.compare(QStringLiteral("labw10"), Qt::CaseInsensitive) != 0)
            return nullptr;
        return Ux::available() ? static_cast<QStyle *>(new Labw10Style) : new PlainStyle;
    }
};

#include "labw10style.moc"

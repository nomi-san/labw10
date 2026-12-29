// SPDX-License-Identifier: GPL-2.0-or-later
#include "labw10style.h"
#include "common/data.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QBackingStore>
#include <QKeyEvent>
#include <QMenu>
#include <QPointer>
#include <QProxyStyle>
#include <QSlider>
#include <QStyleOption>
#include <QStylePlugin>
#include <QWindow>

QPalette Labw10Style::standardPalette() const { return Labw10::palette(); }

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

#if QT_VERSION < QT_VERSION_CHECK(6, 12, 0)
// These versions of Qt keep the pictures of a window when the screen gets another scale. If such a picture still has the right
// number of pixels, as in a maximized window, it is used again with the old scale. Then this corrects it and draws once more.
class ScaleRepair : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() != QEvent::Paint || !o->isWidgetType())
            return false;
        QWidget *w = static_cast<QWidget *>(o)->window();
        const QBackingStore *pictures = w->backingStore();
        QPaintDevice *d = pictures ? const_cast<QBackingStore *>(pictures)->paintDevice() : nullptr;
        if (d && d->devType() == QInternal::Image && !qFuzzyCompare(d->devicePixelRatioF(), w->devicePixelRatioF())) {
            static_cast<QImage *>(d)->setDevicePixelRatio(w->devicePixelRatioF());
            QMetaObject::invokeMethod(w, qOverload<>(&QWidget::update), Qt::QueuedConnection);
        }
        return false;
    }
};
#endif

#if QT_VERSION < QT_VERSION_CHECK(6, 10, 0)
// Some programs show a message that blocks them, but do not say which window it belongs to. labwc then takes the one that was used
// last. These versions of Qt do not tell labwc that such a message blocks, so it has to get its window here.
class ParentRepair : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        QWidget *w = o->isWidgetType() ? static_cast<QWidget *>(o) : nullptr;
        if (!w || !w->isWindow())
            return false;
        if (e->type() == QEvent::WindowActivate && !w->isModal())
            m_last = w;
        if (e->type() == QEvent::Show && w->isModal() && w->windowHandle() && !w->windowHandle()->transientParent()) {
            const QWidget *blocking = QApplication::activeModalWidget(), *owner = blocking && blocking != w ? blocking : m_last.data();
            if (owner && owner->isVisible())
                w->windowHandle()->setTransientParent(owner->windowHandle());
        }
        return false;
    }

private:
    QPointer<QWidget> m_last;
};
#endif

// A button and the like tells the middle of itself as the place of its text cursor, and Win+V would open its list there.
class CursorRepair : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() != QEvent::InputMethodQuery || !o->isWidgetType() || static_cast<QWidget *>(o)->testAttribute(Qt::WA_InputMethodEnabled))
            return false;
        o->event(e);
        static_cast<QInputMethodQueryEvent *>(e)->setValue(Qt::ImCursorRectangle, QRect());
        return true;
    }
};

// The chosen entry of a menu stays a little longer than the rest and fades out. labwc does this. It takes the entry from the input
// region, which the menu limits to it here right before it closes.
class ChosenEntry : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        const QEvent::Type type = e->type();
        if (type != QEvent::MouseButtonRelease && type != QEvent::KeyPress && type != QEvent::Close)
            return false;
        auto *menu = qobject_cast<QMenu *>(o);
        if (!menu)
            return false;
        if (type != QEvent::Close) {
            // It is a choice if the menu closes while it still handles this event.
            if (type == QEvent::MouseButtonRelease || chooses(static_cast<QKeyEvent *>(e))) {
                m_used = menu;
                QMetaObject::invokeMethod(this, [this] { m_used = nullptr; }, Qt::QueuedConnection);
            }
            return false;
        }
        QAction *a = menu == m_used ? menu->activeAction() : nullptr;
        QWindow *w = menu->windowHandle();
        if (a && a->isEnabled() && !a->isSeparator() && !a->menu() && w) {
            const QRect place = menu->actionGeometry(a);
            w->setMask(place);
            menu->repaint(place);
            QMetaObject::invokeMethod(w, [w] { w->setMask(QRegion()); }, Qt::QueuedConnection); // it may open again
        }
        return false;
    }

private:
    static bool chooses(const QKeyEvent *e) // the other keys close it without a choice, or go to the next menu
    {
        return e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || (!e->text().isEmpty() && e->text().at(0).isPrint());
    }

    const QObject *m_used = nullptr;
};

void Labw10Style::setUpApplication()
{
    // Outside a full desktop environment nothing else sets these.
    if (!QApplication::font().resolveMask() || QApplication::font().family().startsWith(u"Sans"))
        QApplication::setFont(Labw10::uiFont());
    QIcon::setThemeName(QStringLiteral("labw10"));
    static bool once = QGuiApplication::platformName().startsWith(u"wayland");
    if (!std::exchange(once, false))
        return;
    qApp->installEventFilter(new ChosenEntry(qApp));
    qApp->installEventFilter(new CursorRepair(qApp));
#if QT_VERSION < QT_VERSION_CHECK(6, 12, 0)
    qApp->installEventFilter(new ScaleRepair(qApp));
#endif
#if QT_VERSION < QT_VERSION_CHECK(6, 10, 0)
    qApp->installEventFilter(new ParentRepair(qApp));
#endif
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
                                         painter->device()->devicePixelRatioF());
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
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return moved(*combo, -1, -1);
#else // which leaves a pixel less in front of the text
        return moved(*combo, combo->direction == Qt::RightToLeft ? -2 : 0, -1);
#endif
    if (auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option); tab && element == CE_TabBarTabLabel)
        return moved(*tab, 0, tab->state & State_Selected ? -2 : -1);
    QWindowsVistaStyle::drawControl(element, option, painter, widget);
}

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
void Labw10Style::drawItemText(QPainter *painter, const QRect &rect, int flags, const QPalette &pal, bool enabled, const QString &text, QPalette::ColorRole role) const
{
    const QRect r = flags & Qt::AlignVCenter ? QWindowsVistaStylePrivate::textRect(rect, painter->font(), painter->fontMetrics()) : rect;
    QWindowsVistaStyle::drawItemText(painter, r, flags, pal, enabled, text, role);
}
#endif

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
        return QWindowsVistaStylePrivate::textRect(widget && qobject_cast<const QAbstractSpinBox *>(widget->parentWidget()) ? r.translated(-1, -3) : r.translated(0, -2),
                                                   widget ? widget->font() : QApplication::font(), option->fontMetrics);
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
static int missingLineHeight(const QFont &font, const QFontMetrics &metrics)
{
    return qBound(-4, qRound(QWindowsVistaStylePrivate::pixelSize(font) * 1.33) - metrics.height(), 4);
}

QSize Labw10Style::sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const
{
    if (!option)
        return QWindowsVistaStyle::sizeFromContents(type, option, size, widget);

    // Give rows and buttons the height they have on Windows, by measuring as if the text were Segoe UI.
    QSize content = size;
    const int line = option->fontMetrics.height();
    const bool singleLine = size.height() > 0 && size.height() < 3 * line;
    const QFont font = widget ? widget->font() : QApplication::font();
    switch (type) {
    case CT_CheckBox: case CT_RadioButton: case CT_LineEdit: case CT_TabBarTab: case CT_MenuBarItem:
        if (singleLine)
            content.rheight() += missingLineHeight(font, option->fontMetrics);
        break;
    case CT_PushButton: case CT_ComboBox: case CT_ToolButton: // unless an icon decides the height
        if (singleLine && size.height() <= line + (type == CT_ComboBox ? 2 : 0))
            content.rheight() += missingLineHeight(font, option->fontMetrics);
        break;
    default:
        break;
    }

    // The remaining numbers were measured on Windows 10 at 100% scale.
    switch (type) {
    case CT_MenuBarItem:
        return size.isEmpty() ? size : content + QSize(14, 3);
    case CT_ItemViewItem: { // Qt measures the text of this, of headers and of menus itself
        QSize s = QWindowsVistaStyle::sizeFromContents(type, option, content, widget) + QSize(0, 1);
        if (auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option)) {
            const bool icon = item->features & QStyleOptionViewItem::HasDecoration, check = item->features & QStyleOptionViewItem::HasCheckIndicator;
            const int text = line + (icon || check ? 5 : 3), picture = icon ? item->decorationSize.height() + 5 : 0;
            if (s.height() == qMax(text, picture))
                s.setHeight(qMax(text + missingLineHeight(item->font, item->fontMetrics), picture));
        }
        return s;
    }
    case CT_HeaderSection: {
        QSize s = QWindowsVistaStyle::sizeFromContents(type, option, content, widget);
        QFont bold = font; // what Qt measures with, unless the model has a font of its own
        bold.setBold(true);
        if (s.height() == line + 2 * proxy()->pixelMetric(PM_HeaderMargin, option, widget) && line == QFontMetrics(bold).height())
            s.rheight() += missingLineHeight(font, option->fontMetrics);
        return s;
    }
    case CT_MenuItem:
        if (auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option)) {
            QSize s = QWindowsVistaStyle::sizeFromContents(type, option, content, widget);
            if (item->menuItemType == QStyleOptionMenuItem::Separator)
                return {s.width(), item->text.isEmpty() ? 7 : s.height()};
            // Qt makes the row as high as this text, but at least as high as the check mark, which is 22 px
            const int text = line + (item->icon.isNull() ? 6 : 8);
            if (singleLine && s.height() == qMax(22, text))
                s.setHeight(qMax(22, text + missingLineHeight(item->font, item->fontMetrics)));
            // Windows keeps room for shortcuts even in menus that have none. A row is 22 px high.
            return s + QSize(item->reservedShortcutWidth > 0 ? 17 : 30, singleLine ? -1 : 0);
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

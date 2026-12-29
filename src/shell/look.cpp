// SPDX-License-Identifier: GPL-2.0-or-later
#include "look.h"
#include "common/data.h"
#include "common/ui.h"
#include "flyout.h"
#include "taskbar.h"

#include <QSettings>
#include <QApplication>
#include <QBackingStore>
#include <QClipboard>
#include <QCloseEvent>
#include <QDateTime>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QPointer>
#include <QProxyStyle>
#include <QScreen>
#include <QStandardPaths>
#include <QStyleOption>
#include <QStylePainter>
#include <QTextLayout>
#include <QTimer>
#include <QToolTip>
#include <QWindow>
#include <QtMath>

namespace Look {

QRect Dock::on(const QRect &s) const
{
    switch (edge) {
    case Edge::Left: return {s.x(), s.y(), thick, s.height()};
    case Edge::Top: return {s.x(), s.y(), s.width(), thick};
    case Edge::Right: return {s.x() + s.width() - thick, s.y(), thick, s.height()};
    default: return {s.x(), s.y() + s.height() - thick, s.width(), thick};
    }
}

QRect Dock::beside(const QRect &screen) const { return screen.marginsRemoved(all()); }

bool takeDock()
{
    const auto get = [](const char *key) { return Labw10::settings().value(QLatin1StringView(key)); };
    const QString place = get("taskbar/position").toString();
    Dock d;
    d.edge = place == u"left" ? Edge::Left : place == u"top" ? Edge::Top : place == u"right" ? Edge::Right : Edge::Bottom;
    d.small = get("taskbar/smallButtons").toBool();
    d.autoHide = get("taskbar/autoHide").toBool();
    // The clock needs room for the longest date and time in the user's format.
    const QFontMetrics font(Labw10::uiFont());
    int text = 0;
    for (int month = 1; month <= 12; ++month)
        for (const auto &[key, format] : {std::pair("clock/time", "h:mm AP"), std::pair("clock/date", "M/d/yy")})
            text = qMax(text, font.horizontalAdvance(QDateTime(QDate(2026, month, 20 + month % 7), QTime(month % 2 ? 22 : 10, 58, 58))
                                                         .toString(Labw10::settings().value(QLatin1StringView(key), QLatin1StringView(format)).toString())));
    if (d.upright()) {
        d.thick = qMax(65, text + 15);
        d.start = d.search = d.small ? 30 : 40;
        d.task = d.small ? 30 : 46;
        d.clock = 57;
        d.action = 40;
    } else {
        d.clock = qMax(61, text + 11);
        if (d.small) {
            d.thick = 30;
            d.start = d.task = 36;
            d.search = 258;
        }
    }
    if (d.small)
        d.icon = 16;
    return std::exchange(dock, d) != d;
}

bool takeColors()
{
    using Labw10::accent;
    const bool own = Labw10::settings().value(QStringLiteral("accentOnTaskbar")).toBool();
    const QColor dark = own ? accent(-1) : QColor(0x1f, 0x1f, 0x1f), low = own ? accent(-1) : QColor(0x10, 0x10, 0x10);
    bool fresh = false;
    const auto set = [&](QColor &c, const QColor &to) { fresh |= std::exchange(c, to) != to; };
    set(bar, low);
    set(barActive, own ? over(low, 0x25) : QColor(0x33, 0x33, 0x33));
    set(flyout, dark);
    set(flyoutLine, own ? over(dark, 0x33) : QColor(0x4c, 0x4c, 0x4c));
    set(rail, own ? accent(-2) : QColor(0x2c, 0x2c, 0x2c));
    set(card, own ? over(dark, 0x0a) : QColor(0x28, 0x28, 0x28));
    set(cardHover, own ? over(dark, 0x1b) : QColor(0x37, 0x37, 0x37));
    set(tile, own ? over(dark, 0x19) : QColor(0x35, 0x35, 0x35));
    set(tileLight, own ? over(dark, 0x80) : QColor(0x8f, 0x8f, 0x8f));
    set(underline, accent(2));
    set(underlineGap, accent(2).darker(167));
    set(underlineMore, accent(2).darker(125));
    set(link, accent(3));
    set(selection, accent());
    return fresh;
}

QColor over(const QColor &base, int alpha)
{
    const auto mix = [alpha](int c) { return c + (255 - c) * alpha / 255; };
    return QColor(mix(base.red()), mix(base.green()), mix(base.blue()));
}

void clear(QPainter &p, const QRect &r)
{
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(r, Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
}

namespace {
// labwc tells all panels their size whenever one of them changes. Qt then sends each whole picture again, also the large one of
// the desktop, and that just when a popup begins to move. If the size is still the same, the picture is there already.
class SameSize : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() != QEvent::Expose && e->type() != QEvent::Paint) // Paint: it was visible before
            return false;
        const auto *w = static_cast<QWindow *>(o);
        const std::pair now(w->size(), w->devicePixelRatio());
        return std::exchange(m_last, now) == now && e->type() == QEvent::Paint;
    }

private:
    std::pair<QSize, qreal> m_last;
};

// Qt draws a whole window again when it gets or loses the keyboard, because it could have other colours then. A panel has not, and just
// at that time a popup begins to move.
class SameColors : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *, QEvent *e) override { return e->type() == QEvent::WindowActivate || e->type() == QEvent::WindowDeactivate; }
};
} // namespace

LayerShellQt::Window *panel(QWidget *w, const QString &scope, LayerShellQt::Window::Layer layer,
                            LayerShellQt::Window::Anchors anchors, int exclusiveZone,
                            LayerShellQt::Window::KeyboardInteractivity keyboard)
{
    w->setAttribute(Qt::WA_AlwaysShowToolTips); // Qt shows them only in the window with the focus, and panels rarely have it
    w->setWindowFlag(Qt::FramelessWindowHint);
    w->winId(); // creates the native window that layer-shell needs
    w->windowHandle()->installEventFilter(new SameSize(w));
    w->installEventFilter(new SameColors(w));
    auto *ls = LayerShellQt::Window::get(w->windowHandle());
    ls->setScope(scope);
    ls->setLayer(layer);
    ls->setAnchors(anchors);
    ls->setExclusiveZone(exclusiveZone);
    ls->setKeyboardInteractivity(keyboard);
    ls->setCloseOnDismissed(true);
    return ls;
}

void placePanel(QWidget *w, QScreen *screen, const QSize &size)
{
    if (screen && !w->isVisible()) {
        w->setScreen(screen);
        w->windowHandle()->setScreen(screen);
    }
    w->setFixedSize(size);
    w->windowHandle()->resize(size);
}

void dropPictures(QWidget *closed)
{
    QTimer::singleShot(2000, closed, [closed] {
        QBackingStore *pictures = closed->backingStore();
        if (closed->isVisible() || !pictures)
            return;
        pictures->resize({1, 1});
        pictures->beginPaint(QRect(0, 0, 1, 1)); // this is when Qt lets go of the old ones
        pictures->endPaint();
    });
}

namespace {

// Without the & marks of keyboard shortcuts. && stands for a real &.
QString plain(QString s)
{
    for (qsizetype i = s.indexOf(u'&'); i >= 0; i = s.indexOf(u'&', i + 1))
        s.remove(i, 1);
    return s;
}

// Draws menus dark, with the row height, check marks and arrows of the Windows 10 shell.
class DarkMenuStyle : public QProxyStyle
{
    static constexpr int row = 32;
    const bool jumpList;
    const int textLeft = jumpList ? 41 : 35, iconLeft = jumpList ? 13 : 10;

public:
    explicit DarkMenuStyle(bool jumpList) : jumpList(jumpList) {}

    int pixelMetric(PixelMetric m, const QStyleOption *o, const QWidget *w) const override
    {
        switch (m) {
        case PM_MenuPanelWidth: return jumpList ? 0 : 1;
        case PM_MenuHMargin: return 0;
        case PM_MenuVMargin: return jumpList ? 7 : 8;
        case PM_SmallIconSize: return 16;
        default: return QProxyStyle::pixelMetric(m, o, w);
        }
    }
    int styleHint(StyleHint h, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const override
    {
        if (h == SH_UnderlineShortcut)
            return 0;
        if (h == SH_Menu_SubMenuPopupDelay)
            return 250;
        return QProxyStyle::styleHint(h, o, w, r);
    }
    QSize sizeFromContents(ContentsType t, const QStyleOption *o, const QSize &s, const QWidget *w) const override
    {
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (t != CT_MenuItem || !item)
            return QProxyStyle::sizeFromContents(t, o, s, w);
        if (item->menuItemType == QStyleOptionMenuItem::Separator)
            return {60, 9};
        return {qMax(jumpList ? 256 : 0, textLeft + item->fontMetrics.horizontalAdvance(plain(item->text.section(u'\t', 0, 0))) + 48), row};
    }
    void drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == PE_PanelMenu || e == PE_FrameMenu) {
            if (e == PE_PanelMenu)
                p->fillRect(o->rect, jumpList ? Look::bar : QColor(0x2b, 0x2b, 0x2b));
            if (jumpList)
                return;
            p->setPen(QColor(0xa0, 0xa0, 0xa0));
            p->drawRect(o->rect.adjusted(0, 0, -1, -1));
            return;
        }
        QProxyStyle::drawPrimitive(e, o, p, w);
    }
    void drawControl(ControlElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == CE_MenuEmptyArea)
            return;
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (e != CE_MenuItem || !item)
            return QProxyStyle::drawControl(e, o, p, w);
        const QRect r = o->rect;
        if (item->menuItemType == QStyleOptionMenuItem::Separator) {
            p->fillRect(r.x() + 11, r.y() + r.height() / 2, r.width() - 22, 1, QColor(0x80, 0x80, 0x80));
            return;
        }
        const bool enabled = o->state & State_Enabled;
        const QColor ink = enabled ? Qt::white : QColor(0x80, 0x80, 0x80);
        if (enabled && (o->state & State_Selected))
            p->fillRect(r, jumpList ? Look::over(Look::bar, 0x20) : QColor(0x41, 0x41, 0x41));
        const qreal dpr = p->device()->devicePixelRatio();
        if (item->checked)
            p->drawPixmap(r.x() + iconLeft + 1, r.y() + 9, Labw10::symbol(QStringLiteral("accept"), 13, ink, dpr));
        else if (!item->icon.isNull())
            p->drawPixmap(r.x() + iconLeft, r.y() + (r.height() - 16) / 2, Apps::picture(item->icon, 16, dpr, enabled ? QIcon::Normal : QIcon::Disabled));
        p->setPen(ink);
        p->setFont(item->font);
        Look::text(*p, r.adjusted(textLeft, -1, -20, -1), Qt::AlignLeft, plain(item->text.section(u'\t', 0, 0)), jumpList ? Ink::Popup : Ink::Taskbar);
        if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
            p->drawPixmap(r.right() - 20, r.y() + (r.height() - 10) / 2, Labw10::symbol(QStringLiteral("chevron-right"), 10, ink, dpr));
    }
};

} // namespace

namespace {
// The right-click menus of the desktop, which look different from those of programs
class LightMenuStyle : public QProxyStyle
{
    static constexpr int row = 22, textLeft = 34, sides = 111; // without the frame of 1 px

    static QFont fontOf(const QStyleOptionMenuItem *item)
    {
        QFont f = item->font;
        f.setHintingPreference(QFont::PreferFullHinting); // nearest to the letters of Windows
        f.setBold(item->menuItemType == QStyleOptionMenuItem::DefaultItem);
        return f;
    }

public:
    int pixelMetric(PixelMetric m, const QStyleOption *o, const QWidget *w) const override
    {
        switch (m) {
        case PM_MenuPanelWidth: return 1;
        case PM_MenuHMargin: return 0;
        case PM_MenuVMargin: return 4;
        case PM_SubMenuOverlap: return -5;
        case PM_SmallIconSize: return 16;
        default: return QProxyStyle::pixelMetric(m, o, w);
        }
    }
    int styleHint(StyleHint h, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const override
    {
        return h == SH_UnderlineShortcut ? 0 : h == SH_Menu_SubMenuPopupDelay ? 250 : QProxyStyle::styleHint(h, o, w, r);
    }
    QSize sizeFromContents(ContentsType t, const QStyleOption *o, const QSize &s, const QWidget *w) const override
    {
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (t != CT_MenuItem || !item)
            return QProxyStyle::sizeFromContents(t, o, s, w);
        if (item->menuItemType == QStyleOptionMenuItem::Separator)
            return {60, 7};
        return {qCeil(QFontMetricsF(fontOf(item)).horizontalAdvance(plain(item->text.section(u'\t', 0, 0)))) + sides, row}; // Qt adds the width of the keys.
    }
    void drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == PE_PanelMenu) {
            p->fillRect(o->rect, QColor(0xa0, 0xa0, 0xa0));
            p->fillRect(o->rect.adjusted(1, 1, -1, -1), QColor(0xee, 0xee, 0xee));
        } else if (e != PE_FrameMenu) {
            QProxyStyle::drawPrimitive(e, o, p, w);
        }
    }
    void drawControl(ControlElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == CE_MenuEmptyArea)
            return;
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (e != CE_MenuItem || !item)
            return QProxyStyle::drawControl(e, o, p, w);
        const QRect r = o->rect;
        if (item->menuItemType == QStyleOptionMenuItem::Separator) {
            p->fillRect(r.x() + 10, r.y() + 3, r.width() - 20, 1, QColor(0x91, 0x91, 0x91));
            return;
        }
        const bool enabled = o->state & State_Enabled;
        const QColor ink = enabled ? Qt::black : QColor(0x6d, 0x6d, 0x6d);
        if (enabled && (o->state & State_Selected))
            p->fillRect(r, Qt::white);
        const qreal dpr = p->device()->devicePixelRatio();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (item->checked && item->checkType == QStyleOptionMenuItem::Exclusive) {
            p->setPen(Qt::NoPen);
            p->setBrush(ink);
            p->drawEllipse(QPointF(r.x() + 18, r.y() + 11), 3.1, 3.1);
        } else if (item->checked) {
            p->drawPixmap(r.x() + 11, r.y() + 4, Labw10::symbol(QStringLiteral("accept"), 13, ink, dpr));
        } else if (!item->icon.isNull()) {
            p->drawPixmap(r.x() + 10, r.y() + 3, Apps::picture(item->icon, 16, dpr, enabled ? QIcon::Normal : QIcon::Disabled));
        }
        if (item->menuItemType == QStyleOptionMenuItem::SubMenu) {
            const qreal x = r.x() + r.width() - 17.6, y = r.y() + 4.2;
            p->setPen(QPen(ink, 1.1));
            p->drawPolyline(QPolygonF{{x, y}, {x + 6.4, y + 6.4}, {x, y + 12.8}});
        }
        p->restore();
        p->setPen(ink);
        p->setFont(fontOf(item));
        p->drawText(QPointF(r.x() + textLeft, r.y() + 15), plain(item->text.section(u'\t', 0, 0)));
        if (const QString keys = item->text.section(u'\t', 1); !keys.isEmpty())
            p->drawText(QPointF(r.x() + r.width() - 24 - item->reservedShortcutWidth, r.y() + 15), keys);
    }
};

// The light menu of newer programs: only text, with much room around it
class RoomyMenuStyle : public QProxyStyle
{
    static constexpr int row = 34, sides = 13; // without the frame of 1 px
    static QFont font() { return Look::fieldFont(14); }

public:
    int pixelMetric(PixelMetric m, const QStyleOption *o, const QWidget *w) const override
    {
        return m == PM_MenuPanelWidth ? 1 : m == PM_MenuHMargin ? 0 : m == PM_MenuVMargin ? 4 : QProxyStyle::pixelMetric(m, o, w);
    }
    int styleHint(StyleHint h, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const override
    {
        return h == SH_UnderlineShortcut ? 0 : QProxyStyle::styleHint(h, o, w, r);
    }
    QSize sizeFromContents(ContentsType t, const QStyleOption *o, const QSize &s, const QWidget *w) const override
    {
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (t != CT_MenuItem || !item)
            return QProxyStyle::sizeFromContents(t, o, s, w);
        if (item->menuItemType == QStyleOptionMenuItem::Separator)
            return {96, 9};
        return {qMax(96, qCeil(QFontMetricsF(font()).horizontalAdvance(plain(item->text))) + 2 * sides), row};
    }
    void drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == PE_PanelMenu) {
            p->fillRect(o->rect, QColor(0xd1, 0xd1, 0xd1));
            p->fillRect(o->rect.adjusted(1, 1, -1, -1), QColor(0xf2, 0xf2, 0xf2));
        } else if (e != PE_FrameMenu) {
            QProxyStyle::drawPrimitive(e, o, p, w);
        }
    }
    void drawControl(ControlElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == CE_MenuEmptyArea)
            return;
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (e != CE_MenuItem || !item)
            return QProxyStyle::drawControl(e, o, p, w);
        const QRect r = o->rect;
        if (item->menuItemType == QStyleOptionMenuItem::Separator)
            return p->fillRect(r.x() + 12, r.y() + 4, r.width() - 24, 1, QColor(0x91, 0x91, 0x91));
        const bool enabled = o->state & State_Enabled;
        if (enabled && (o->state & State_Selected))
            p->fillRect(r.adjusted(2, 2, -2, -2), QColor(0xda, 0xda, 0xda));
        p->setPen(enabled ? Qt::black : QColor(0x91, 0x91, 0x91));
        p->setFont(font());
        p->drawText(QPointF(r.x() + sides, r.y() + 21), plain(item->text));
    }
};

// The light menu of text fields: only text, which is larger than in the dark ones
class TextMenuStyle : public QProxyStyle
{
    static constexpr int row = 32, side = 12;

public:
    int pixelMetric(PixelMetric m, const QStyleOption *o, const QWidget *w) const override
    {
        return m == PM_MenuPanelWidth ? 1 : m == PM_MenuHMargin ? 0 : m == PM_MenuVMargin ? 8 : QProxyStyle::pixelMetric(m, o, w);
    }
    QSize sizeFromContents(ContentsType t, const QStyleOption *o, const QSize &s, const QWidget *w) const override
    {
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        return t == CT_MenuItem && item ? QSize(qRound(QFontMetricsF(fieldFont(15)).horizontalAdvance(item->text)) + 2 * side, row) : QProxyStyle::sizeFromContents(t, o, s, w);
    }
    void drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (e == PE_PanelMenu) {
            p->fillRect(o->rect, QColor(0xcc, 0xcc, 0xcc));
            p->fillRect(o->rect.adjusted(1, 1, -1, -1), QColor(0xf2, 0xf2, 0xf2));
        } else if (e != PE_FrameMenu) {
            QProxyStyle::drawPrimitive(e, o, p, w);
        }
    }
    void drawControl(ControlElement e, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(o);
        if (e == CE_MenuEmptyArea)
            return;
        if (e != CE_MenuItem || !item)
            return QProxyStyle::drawControl(e, o, p, w);
        const bool enabled = o->state & State_Enabled;
        if (enabled && (o->state & State_Selected))
            p->fillRect(o->rect, QColor(0, 0, 0, 0x19));
        p->setPen(QColor(0, 0, 0, enabled ? 0xff : 0x66));
        p->setFont(fieldFont(15));
        Look::text(*p, o->rect.adjusted(side, 0, 0, 0), Qt::AlignLeft, item->text, Ink::Field);
    }
};

class ShellMenu : public QMenu
{
public:
    using QMenu::QMenu;

protected:
    // Qt keeps a click next to the menu for itself. In Windows it closes the menu and also does its usual work.
    void mousePressEvent(QMouseEvent *e) override
    {
        const QPoint at = e->globalPosition().toPoint();
        const auto button = e->button();
        const auto keys = e->modifiers();
        QMenu::mousePressEvent(e);
        if (!QApplication::activePopupWidget())
            QMetaObject::invokeMethod(qApp, [at, button, keys] { clickBelow(at, button, keys); }, Qt::QueuedConnection);
    }
    // labwc closes a menu when the click goes to another program or the desktop. The popup with that menu closes as well.
    void closeEvent(QCloseEvent *e) override
    {
        if (e->spontaneous())
            Flyout::dismissAll();
        QMenu::closeEvent(e);
    }
};
} // namespace

void clickBelow(const QPoint &at, Qt::MouseButton button, Qt::KeyboardModifiers keys)
{
    using LayerShellQt::Window;
    QWidget *found = nullptr;
    int highest = -1;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        const QWindow *h = w->windowHandle();
        if (!w->isVisible() || !h || w->windowType() == Qt::Popup || !w->geometry().contains(at) || h->flags() & Qt::WindowTransparentForInput)
            continue;
        if (const QRegion shape = h->mask(); !shape.isEmpty() && !shape.contains(at - w->geometry().topLeft()))
            continue;
        if (const int layer = Window::get(const_cast<QWindow *>(h))->layer(); layer > highest) {
            highest = layer;
            found = w;
        }
    }
    if (!found)
        return;
    QPointer<QWidget> target = found->childAt(found->mapFromGlobal(at));
    if (!target)
        target = found;
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease})
        if (target) {
            QMouseEvent e(type, target->mapFromGlobal(QPointF(at)), at, button, type == QEvent::MouseButtonPress ? button : Qt::NoButton, keys);
            QCoreApplication::sendEvent(target, &e);
        }
}

QMenu *darkMenu(QWidget *parent, bool jumpList)
{
    static DarkMenuStyle *const styles[] = {new DarkMenuStyle(false), new DarkMenuStyle(true)};
    auto *m = new ShellMenu(parent);
    m->setStyle(styles[jumpList]);
    m->setAttribute(Qt::WA_DeleteOnClose);
    return m;
}

QMenu *roomyMenu(QWidget *parent)
{
    static auto *const style = new RoomyMenuStyle;
    auto *m = new ShellMenu(parent);
    m->setStyle(style);
    m->setAttribute(Qt::WA_DeleteOnClose);
    return m;
}

QMenu *lightMenu(QWidget *parent)
{
    static auto *const style = new LightMenuStyle;
    auto *m = new ShellMenu(parent);
    m->setStyle(style);
    m->setAttribute(Qt::WA_DeleteOnClose);
    return m;
}

static QPoint besideBar(const QWidget *bar, const QSize &s, int along)
{
    const auto fit = [along](int size, int room) { return qBound(0, along, qMax(0, room - size)); };
    switch (dock.edge) {
    case Edge::Left: return {bar->width(), fit(s.height(), bar->height())};
    case Edge::Top: return {fit(s.width(), bar->width()), bar->height()};
    case Edge::Right: return {-s.width(), fit(s.height(), bar->height())};
    default: return {fit(s.width(), bar->width()), -s.height()};
    }
}

void popUp(QMenu *menu, QWidget *w, int along)
{
    const QSize s = menu->sizeHint();
    menu->popup(w->window()->mapToGlobal(besideBar(w->window(), s, along - dock.along(s) / 2)));
}

void popUpAt(QMenu *menu, QWidget *w, const QPoint &pointer)
{
    const QSize s = menu->sizeHint();
    const QRect all = w->screen()->geometry();
    const int right = all.x() + all.width() - s.width(), bottom = all.y() + all.height() - s.height();
    menu->popup({qBound(all.x(), pointer.x(), qMax(all.x(), right)), pointer.y() <= bottom ? pointer.y() : qMax(all.y(), pointer.y() - s.height())});
}

void textMenu(QLineEdit *field, QWidget *w, const QPoint &pointer)
{
    static auto *const style = new TextMenuStyle;
    auto *m = new ShellMenu(w);
    m->setStyle(style);
    m->setAttribute(Qt::WA_DeleteOnClose);
    if (field->hasSelectedText()) {
        m->addAction(QObject::tr("Cut"), field, &QLineEdit::cut);
        m->addAction(QObject::tr("Copy"), field, &QLineEdit::copy);
    }
    // Only one line. It is read now, because Qt drops what other programs have copied when the menu closes.
    const QString copied = QGuiApplication::clipboard()->text().section(u'\n', 0, 0).trimmed();
    m->addAction(QObject::tr("Paste"), field, [field, copied] { field->insert(copied); })->setEnabled(!copied.isEmpty());
    if (field->isUndoAvailable())
        m->addAction(QObject::tr("Undo"), field, &QLineEdit::undo);
    if (field->isRedoAvailable())
        m->addAction(QObject::tr("Redo"), field, &QLineEdit::redo);
    if (!field->text().isEmpty())
        m->addAction(QObject::tr("Select All"), field, &QLineEdit::selectAll);
    popUpAt(m, w, pointer - QPoint((m->sizeHint().width() + 1) / 2, 0));
}

namespace {
// Looks and goes away like QToolTip, which has another place
class Tip : public QLabel
{
public:
    Tip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &text, bool below) : Tip(w, on, text)
    {
        setForegroundRole(QPalette::ToolTipText);
        setBackgroundRole(QPalette::ToolTipBase);
        setPalette(QToolTip::palette());
        setFont(QToolTip::font());
        ensurePolished();
        setMargin(1 + style()->pixelMetric(QStyle::PM_ToolTipLabelFrameWidth, nullptr, this));
        setIndent(1);
        resize(sizeHint() + QSize(1, 0));
        const QWidget *window = w->window();
        const QPoint at = w->mapTo(window, pointer);
        QPoint corner(qBound(0, at.x(), qMax(0, window->width() - width())), at.y() - height());
        constexpr int arrow = 20; // of the pointer
        if (below)
            corner.setY(at.y() + arrow + height() <= window->height() ? at.y() + arrow : corner.y());
        else if (qobject_cast<const Taskbar *>(window)) {
            if (dock.upright())
                corner = besideBar(window, size(), w->mapTo(window, on.topLeft()).y() - height());
            else if (dock.edge == Edge::Top)
                corner.setY(at.y() + arrow);
        }
        move(window->mapToGlobal(corner));
    }
    Tip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &title, const QString &text) : Tip(w, on, text)
    {
        m_title = title;
        setFont(fieldFont(12));
        QPalette ink = palette();
        ink.setColor(QPalette::WindowText, Qt::black);
        setPalette(ink);
        setWordWrap(true);
        setAlignment(Qt::AlignLeft | Qt::AlignTop);
        setContentsMargins(sides, 32, sides, 8);
        const int wide = qMax(QFontMetrics(bold()).horizontalAdvance(title), QFontMetrics(font()).boundingRect(QRect(0, 0, 262, 1000), Qt::TextWordWrap, text).width());
        resize(wide + 2 * sides, heightForWidth(wide + 2 * sides));
        move(w->mapToGlobal(QPoint(pointer.x() - width() / 2, on.y() - 6 - height())));
    }

protected:
    void paintEvent(QPaintEvent *e) override
    {
        if (!m_title.isEmpty()) {
            QPainter p(this);
            p.fillRect(rect(), QColor(0xd1, 0xd1, 0xd1));
            p.fillRect(rect().adjusted(1, 1, -1, -1), QColor(0xf2, 0xf2, 0xf2));
            p.setFont(bold());
            p.drawText(sides, 19, m_title);
            p.end();
            return QLabel::paintEvent(e);
        }
        QStylePainter p(this);
        QStyleOptionFrame o;
        o.initFrom(this);
        p.drawPrimitive(QStyle::PE_PanelTipLabel, o);
        p.end();
        QLabel::paintEvent(e);
    }
    bool eventFilter(QObject *o, QEvent *e) override
    {
        const auto t = e->type();
        const bool left = o == parent()
            && (t == QEvent::Leave || (t == QEvent::MouseMove && !m_on.contains(static_cast<QMouseEvent *>(e)->position().toPoint())));
        if (left || t == QEvent::MouseButtonPress || t == QEvent::Wheel || t == QEvent::KeyPress)
            deleteLater();
        return false;
    }

private:
    static constexpr int sides = 9;
    Tip(QWidget *w, const QRect &on, const QString &text) : QLabel(text, w, Qt::ToolTip), m_on(on)
    {
        if (!on.isNull())
            qApp->installEventFilter(this);
        QTimer::singleShot(10000, this, &QObject::deleteLater);
    }
    QFont bold() const
    {
        QFont f = font();
        f.setBold(true);
        return f;
    }

    QRect m_on;
    QString m_title;
};

void show(Tip *tip)
{
    static QPointer<Tip> now;
    delete now;
    now = tip;
    if (tip)
        tip->show();
}
} // namespace

void tip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &text, bool below)
{
    show(text.isEmpty() ? nullptr : new Tip(w, pointer, on, text, below));
}

void titledTip(QWidget *w, const QPoint &pointer, const QRect &on, const QString &title, const QString &text) { show(new Tip(w, pointer, on, title, text)); }

// Windows draws the grey text of its shell wider and softer than FreeType: a stroke also covers a part of the pixels next to
// it. Without that, ours has only 80 to 90% of the original's brightness. The numbers are fitted to DrawThemeTextEx, which
// draws the taskbar's clock and menu, and to captures of the popups at 100% and 150%.
static void draw(QPainter &p, const QPointF &baseline, const QString &text, Ink ink)
{
    if (ink == Ink::Field || !(p.font().styleStrategy() & QFont::NoSubpixelAntialias) || text.isEmpty()) { // the latter: smoothed with colour
        p.drawText(baseline, text);
        return;
    }
    const qreal scale = p.deviceTransform().m11();
    const QPointF at = p.deviceTransform().map(baseline);
    const QFontMetricsF m(p.font());
    const int edge = qCeil(3 * scale);
    const QPoint corner(qFloor(at.x()) - edge, qFloor(at.y() - m.ascent() * scale) - edge);
    QImage i(qCeil(m.horizontalAdvance(text) * scale) + 2 * edge, qCeil(m.height() * scale) + 2 * edge, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter q(&i);
    q.setTransform(QTransform(scale, 0, 0, scale, at.x() - corner.x(), at.y() - corner.y()));
    q.setFont(p.font());
    q.setPen(p.pen());
    q.drawText(QPointF(), text);
    q.end();

    // parts of 256 that a pixel gets from the left neighbour, itself and the right neighbour
    const bool heavy = ink == Ink::Taskbar && scale < 1.4;
    const int left = heavy ? 54 : 36, own = heavy ? 246 : 228, right = heavy ? 38 : 36, most = p.pen().color().alpha();
    for (int y = 0; y < i.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(i.scanLine(y));
        QRgb before = 0;
        for (int x = 0; x + 1 < i.width(); ++x) {
            const QRgb now = line[x], after = line[x + 1];
            if (before | now | after) {
                const auto mix = [&](int shift) { return ((before >> shift & 0xff) * left + (now >> shift & 0xff) * own + (after >> shift & 0xff) * right) >> 8; };
                const uint a = mix(24), part = a > uint(most) ? most * 256 / a : 256;
                line[x] = qRgba(mix(16) * part >> 8, mix(8) * part >> 8, mix(0) * part >> 8, a * part >> 8);
            }
            before = now;
        }
    }
    p.save();
    p.scale(1 / scale, 1 / scale);
    p.drawImage(p.deviceTransform().inverted().map(QPointF(corner)), i);
    p.restore();
}

QFont fieldFont(int px)
{
    QFont f = Labw10::uiFont();
    f.setPixelSize(px);
    f.setHintingPreference(QFont::PreferVerticalHinting);
    return f;
}

static int pixelSize(const QFont &f) { return f.pixelSize() > 0 ? f.pixelSize() : qRound(f.pointSizeF() * 96 / 72); }

void text(QPainter &p, const QRect &r, Qt::Alignment horizontal, const QString &text, Ink ink)
{
    // the shell was measured with Selawik, whose letters reach 0.99 em up and 0.21 em down
    const int px = pixelSize(p.font());
    const qreal y = r.y() + (r.height() + qCeil(px * 0.99) - qCeil(px * 0.21)) / 2.0;
    const qreal free = r.width() - QFontMetricsF(p.font()).horizontalAdvance(text);
    draw(p, QPointF(r.x() + (horizontal & Qt::AlignRight ? free : horizontal & Qt::AlignHCenter ? free / 2 : 0), y), text, ink);
}

void line(QPainter &p, const QPointF &corner, const QString &text) { draw(p, corner + QPointF(0, qRound(pixelSize(p.font()) * 1.0791)), text, Ink::Popup); }

int paragraph(QPainter *p, const QFont &font, const QRect &area, const QString &text, int lines, Qt::Alignment vertical)
{
    if (text.isEmpty())
        return 0;
    const int px = pixelSize(font), pitch = qRound(px * 1.33), up = qRound(px * 1.079);
    const QString all = QString(text).replace(u'\n', QChar::LineSeparator);
    QTextLayout layout(all, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    QStringList parts;
    layout.beginLayout();
    while (parts.size() < lines) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(area.width());
        parts << (parts.size() == lines - 1 ? all.mid(line.textStart()) : all.mid(line.textStart(), line.textLength()));
    }
    layout.endLayout();
    const int height = int(parts.size()) * pitch;
    if (p) {
        int y = vertical & Qt::AlignBottom ? area.bottom() + 1 - height : vertical & Qt::AlignVCenter ? area.y() + (area.height() - height) / 2 : area.y();
        p->setFont(font);
        for (qsizetype i = 0; i < parts.size(); ++i, y += pitch) {
            QString part = parts[i].replace(QChar::LineSeparator, u' ').trimmed();
            if (i == lines - 1)
                part = QFontMetrics(font).elidedText(part, Qt::ElideRight, area.width());
            draw(*p, QPoint(area.x(), y + up), part, Ink::Popup);
        }
    }
    return height;
}

void Slider::paint(QPainter &p, int percent, State state) const
{
    const QRect t = thumbAt(percent);
    p.fillRect(left, y - 1, right - left, 2, state == Hover ? QColor(0xa5, 0xa5, 0xa5) : QColor(0x79, 0x79, 0x79));
    p.fillRect(left, y - 1, t.x() - left, 2, pale ? over(Labw10::accent(), 0x43) : Labw10::accent());
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(state == Held ? QColor(0x76, 0x76, 0x76) : state == Hover ? QColor(0xf2, 0xf2, 0xf2) : Labw10::accent());
    p.drawRoundedRect(t, 4, 4);
    p.restore();
}

void Slider::tell(QPainter &p, int percent) const
{
    Ui::valueTip(&p, thumbAt(percent).topLeft() + QPointF(thumb / 2.0, 0), percent, QColor(0x2b, 0x2b, 0x2b), QColor(0x1c, 0x1c, 0x1c), Qt::white, p.device()->devicePixelRatio());
}

void switchTile(QPainter &p, const QRect &r, const QString &symbol, const QString &name, bool available, bool on, const QPoint &mouse)
{
    const QColor back = available && on ? Labw10::accent() : QColor(0x4c, 0x4c, 0x4c), ink = available ? QColor(Qt::white) : QColor(0x8c, 0x8c, 0x8c);
    p.fillRect(r, available && r.contains(mouse) ? over(back, 0x19) : back);
    p.drawPixmap(r.x() + 4, r.y() + 8, Labw10::symbol(symbol, 16, ink, p.device()->devicePixelRatio()));
    QFont f = Labw10::uiFont();
    f.setPixelSize(12);
    p.setPen(ink);
    paragraph(&p, f, QRect(r.x() + 4, r.y() + 28, r.width() - 5, 32), name, 2, Qt::AlignBottom);
}

QPixmap filled(QPixmap picture, const QColor &color)
{
    QPainter p(&picture);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(picture.rect(), color);
    p.end();
    return picture;
}

QPixmap pixmap(const QIcon &icon, int size, qreal dpr)
{
    const QPixmap pm = Apps::picture(icon, size, dpr);
    return !pm.isNull() && icon.name().endsWith(u"-symbolic") ? filled(pm, Qt::white) : pm; // those are made for light windows
}

QPixmap shellIcon(const QString &name, int size, qreal dpr)
{
    const QString key = QStringLiteral("labw10shell/%1/%2/%3").arg(name).arg(size).arg(dpr);
    QPixmap pm;
    if (QPixmapCache::find(key, &pm))
        return pm;
    const int want = qRound(size * dpr);
    const auto load = [&](int s) {
        const QString f = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("icons/labw10/%1x%1/shell/%2.png").arg(s).arg(name));
        return !f.isEmpty() && pm.load(f);
    };
    // the nearest size that is large enough, or else the largest one
    static constexpr int sizes[] = {16, 20, 24, 28, 32, 40, 48, 64};
    std::any_of(std::begin(sizes), std::end(sizes), [&](int s) { return s >= want && load(s); }) || std::any_of(std::rbegin(sizes), std::rend(sizes), load);
    if (pm.isNull()) { // no Windows files: similar icons from the icon theme, in white
        static const QHash<QString, QString> names = {
            {QStringLiteral("net-ethernet"), QStringLiteral("network-wired")}, {QStringLiteral("net-ethernet-limited"), QStringLiteral("network-wired")},
            {QStringLiteral("net-ethernet-off"), QStringLiteral("network-disconnect")}, {QStringLiteral("net-none"), QStringLiteral("network-disconnect")},
            {QStringLiteral("net-airplane"), QStringLiteral("network-flightmode-on")}, {QStringLiteral("net-wifi-available"), QStringLiteral("network-wireless-available")},
            {QStringLiteral("net-wifi-off"), QStringLiteral("network-wireless-disconnected")}, {QStringLiteral("notify-empty"), QStringLiteral("notifications")},
            {QStringLiteral("notify-new"), QStringLiteral("notifications")}, {QStringLiteral("volume-none"), QStringLiteral("audio-volume-muted")},
            {QStringLiteral("volume-mute"), QStringLiteral("audio-volume-muted")}, {QStringLiteral("volume-0"), QStringLiteral("audio-volume-low")},
            {QStringLiteral("volume-1"), QStringLiteral("audio-volume-low")}, {QStringLiteral("volume-2"), QStringLiteral("audio-volume-medium")},
            {QStringLiteral("volume-3"), QStringLiteral("audio-volume-high")},
        };
        static const char *const strength[] = {"none", "weak", "ok", "good", "excellent"};
        QString icon = names.value(name);
        const int level = name.back().digitValue();
        if (level >= 0 && name.startsWith(u"net-wifi-"))
            icon = QStringLiteral("network-wireless-signal-") + QLatin1StringView(strength[qBound(0, level, 4)]);
        else if (level >= 0 && name.startsWith(u"battery-charging-"))
            icon = QStringLiteral("battery-%1-charging").arg(qRound(level / 0.9) * 10, 3, 10, QLatin1Char('0'));
        else if (level >= 0 && name.startsWith(u"battery-"))
            icon = QStringLiteral("battery-%1").arg(qRound(level / 0.8) * 10, 3, 10, QLatin1Char('0'));
        QImage i = QIcon::fromTheme(icon).pixmap(QSize(want, want), 1.0).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        if (i.isNull())
            return {};
        QPainter p(&i);
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(i.rect(), Qt::white);
        p.end();
        pm = QPixmap::fromImage(i);
    }
    if (pm.width() != want)
        pm = pm.scaled(want, want, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pm.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, pm);
    return pm;
}

} // namespace Look

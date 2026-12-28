// Copyright (C) 2016 The Qt Company Ltd.
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
//
// The Windows Vista to 10 widget style of Qt, for Linux.
// Taken from Qt 6.8.2 (qtbase/src/plugins/styles/modernwindows), which offers it under
// LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only. Changed for labw10: the parts that talk to
// Windows are replaced by uxtheme.h, and dark mode handling is left out.

#pragma once
#include "uxtheme.h"
#include "vssym.h"
#include "common/effects.h"

#include <QtWidgets/private/qwindowsstyle_p.h>
#include <QtWidgets/private/qwindowsstyle_p_p.h>
#include <QPainter>
#include <QTime>
#include <QWidget>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
// The names that Qt 5 has for these
#define resolveMask resolve
#define setResolveMask resolve
#define reservedShortcutWidth tabWidth
#endif

QT_BEGIN_NAMESPACE

class QWindowsVistaStylePrivate;

class QWindowsVistaStyle : public QWindowsStyle
{
    Q_OBJECT
public:
    QWindowsVistaStyle();
    ~QWindowsVistaStyle() override;

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override;
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override;
    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option, QPainter *painter, const QWidget *widget) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const override;
    QRect subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget) const override;
    QRect subControlRect(ComplexControl cc, const QStyleOptionComplex *opt, SubControl sc, const QWidget *widget) const override;
    SubControl hitTestComplexControl(ComplexControl control, const QStyleOptionComplex *option, const QPoint &pos, const QWidget *widget = nullptr) const override;
    QIcon standardIcon(StandardPixmap standardIcon, const QStyleOption *option = nullptr, const QWidget *widget = nullptr) const override;
    QPixmap standardPixmap(StandardPixmap standardPixmap, const QStyleOption *opt, const QWidget *widget = nullptr) const override;
    int pixelMetric(PixelMetric metric, const QStyleOption *option = nullptr, const QWidget *widget = nullptr) const override;
    int styleHint(StyleHint hint, const QStyleOption *opt = nullptr, const QWidget *widget = nullptr, QStyleHintReturn *returnData = nullptr) const override;

    void polish(QWidget *widget) override;
    void unpolish(QWidget *widget) override;
    void polish(QPalette &pal) override;
    void polish(QApplication *app) override;

protected:
    QWindowsVistaStyle(QWindowsVistaStylePrivate &dd);

private:
    Q_DISABLE_COPY_MOVE(QWindowsVistaStyle)
    Q_DECLARE_PRIVATE(QWindowsVistaStyle)
};

// One theme part to draw or measure.
class QWindowsThemeData
{
public:
    explicit QWindowsThemeData(const QWidget *w = nullptr, QPainter *p = nullptr, int themeIn = -1,
                               int part = 0, int state = 0, const QRect &r = QRect())
        : widget(w), painter(p), theme(themeIn), partId(part), stateId(state),
          mirrorHorizontally(false), mirrorVertically(false), noBorder(false), noContent(false), invertPixels(false), rect(r)
    {}

    HTHEME handle();
    bool isValid() { return Ux::available() && theme >= 0 && handle(); }
    QSizeF size();
    static QSizeF themeSize(const QWidget *w = nullptr, QPainter *p = nullptr, int themeIn = -1, int part = 0, int state = 0)
    {
        return QWindowsThemeData(w, p, themeIn, part, state).size();
    }
    QMarginsF margins(int propId = TMT_CONTENTMARGINS);
    QMarginsF margins(const QRect &, int propId = TMT_CONTENTMARGINS) { return margins(propId); }

    const QWidget *widget;
    QPainter *painter;
    int theme;
    HTHEME htheme = nullptr;
    int partId;
    int stateId;
    uint mirrorHorizontally : 1;
    uint mirrorVertically : 1;
    uint noBorder : 1;
    uint noContent : 1;
    uint invertPixels : 1;
    uint rotate = 0;
    QRect rect;
};

class QWindowsVistaStylePrivate : public QWindowsStylePrivate
{
    Q_DECLARE_PUBLIC(QWindowsVistaStyle)

public:
    enum Theme {
        ButtonTheme, ComboboxTheme, EditTheme, HeaderTheme, ListViewTheme, MenuTheme, ProgressTheme, RebarTheme,
        ScrollBarTheme, SpinTheme, TabTheme, TaskDialogTheme, ToolBarTheme, ToolTipTheme, TrackBarTheme, WindowTheme,
        StatusTheme, VistaTreeViewTheme, // the "Explorer" look of trees and lists
        NThemes
    };

    static HTHEME createTheme(int theme);
    static bool isItemViewDelegateLineEdit(const QWidget *widget);
    static int pixelMetricFromSystemDp(QStyle::PixelMetric pm, const QStyleOption *option = nullptr, const QWidget *widget = nullptr);
    static int fixedPixelMetric(QStyle::PixelMetric pm);
    static bool isLineEditBaseColorSet(const QStyleOption *option, const QWidget *widget);
    static HWND winId(const QWidget *) { return nullptr; }
    // Qt divides by the scale of the screen, because Windows gives it sizes for that scale. Ours are always those for 100%.
    static qreal nativeMetricScaleFactor(const QWidget * = nullptr) { return 1; }
    static bool useVista() { return Ux::available(); }

    // Where a line of text has to be centred. Qt 5 rounds its height in another way than Qt 6, and would put it a pixel too high.
    static QRect textRect(const QRect &r, const QFont &font, const QFontMetrics &metrics);
    static int pixelSize(const QFont &font) { return font.pixelSize() > 0 ? font.pixelSize() : qRound(font.pointSizeF() * 96 / 72); }

    bool isTransparent(QWindowsThemeData &themeData);
    QRegion region(QWindowsThemeData &themeData) { return themeData.rect; }
    bool drawBackground(QWindowsThemeData &themeData, qreal correctionFactor = 1);

    QTime animationTime() const;
    bool transitionsEnabled() const { return Effects::on(Effects::Controls); }

    QRgb groupBoxTextColor = 0;
    QRgb groupBoxTextColorDisabled = 0;
    QRgb sliderTickColor = 0;
    bool hasInitColors = false;
    QIcon dockFloat, dockClose;
};

QT_END_NAMESPACE

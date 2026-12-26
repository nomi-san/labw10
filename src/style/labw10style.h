// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "vistastyle_p.h"

// Windows 10 on top of Qt's port-neutral drawing code: the system colours, sizes and font that Qt
// would normally ask Windows for.
class Labw10Style : public QWindowsVistaStyle
{
    Q_OBJECT
public:
    QPalette standardPalette() const override;
    void polish(QPalette &pal) override;
    void polish(QApplication *app) override;
    static void setUpApplication(); // font and icon theme
    using QWindowsVistaStyle::polish;

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override;
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override;
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    void drawItemText(QPainter *painter, const QRect &rect, int flags, const QPalette &pal, bool enabled, const QString &text, QPalette::ColorRole role = QPalette::NoRole) const override;
#endif
    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *option, SubControl part, const QWidget *widget) const override;
    QRect subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget) const override;
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override;
    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const override;

    bool eventFilter(QObject *o, QEvent *e) override;

private:
    bool m_altSeen = false;
};

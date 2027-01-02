// SPDX-License-Identifier: GPL-2.0-or-later
// Square corners for programs that are written in QML and draw all of their controls themselves. They are laid out like modern Windows
// apps, only rounder. Qt asks a plugin of this kind for every rectangle, so the programs themselves stay as they are. labw10theme.cpp
// turns it on for the programs that need it.
#include <private/qsgcontextplugin_p.h>
#include <private/qsgdefaultcontext_p.h>
#include <private/qsgdefaultinternalrectanglenode_p.h>

class SquareRectangle : public QSGDefaultInternalRectangleNode
{
public:
    void setRect(const QRectF &rect) override
    {
        m_size = rect.size();
        QSGDefaultInternalRectangleNode::setRect(rect);
        apply();
    }
    void setRadius(qreal radius) override
    {
        m_radius = radius;
        apply();
    }
    void setTopLeftRadius(qreal) override {}
    void setTopRightRadius(qreal) override {}
    void setBottomLeftRadius(qreal) override {}
    void setBottomRightRadius(qreal) override {}

private:
    // Dots and switches are round in Windows 10 as well.
    void apply()
    {
        const qreal w = m_size.width(), h = m_size.height();
        const bool dot = qAbs(w - h) < 0.5, toggle = h >= 22 && h <= 26 && w > 1.5 * h && w < 2.2 * h;
        QSGDefaultInternalRectangleNode::setRadius((dot || toggle) && m_radius >= h / 2 - 0.5 ? m_radius : 0);
    }

    QSizeF m_size;
    qreal m_radius = 0;
};

class SquareContext : public QSGDefaultContext
{
public:
    QSGInternalRectangleNode *createInternalRectangleNode() override { return new SquareRectangle; }
};

class Labw10QuickPlugin : public QSGContextPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QSGContextFactoryInterface_iid FILE "labw10.json")
public:
    QStringList keys() const override { return {QStringLiteral("labw10")}; }
    Flags flags(const QString &) const override { return {}; }
    QSGContext *create(const QString &) const override
    {
        qunsetenv("QT_QUICK_BACKEND"); // Qt has read it, and programs that are started from this one must not get it
        return new SquareContext;
    }
};

#include "labw10quick.moc"

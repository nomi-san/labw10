// SPDX-License-Identifier: GPL-2.0-or-later
#include "commandbar.h"
#include "ui.h"

#include <QPainter>
#include <QPushButton>
#include <QStyleOption>

class MoreButton : public QAbstractButton
{
public:
    explicit MoreButton(QWidget *parent) : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::TabFocus);
    }
    bool large = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const bool hot = underMouse() || hasFocus();
        const QColor ring = isDown() ? QColor(0x666666) : hot ? QColor(Qt::black) : QColor(0x999999), arrow = isDown() || hot ? QColor(0x808080) : QColor(0xa5a5a5);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(ring, 1.25));
        p.setBrush(isDown() ? QColor(0xe0e0e0) : QColor(Qt::white));
        const QPointF c(9.5, 13.5);
        p.drawEllipse(c, 8.8, 8.8);
        p.setPen(QPen(arrow, 1.4));
        p.setBrush(Qt::NoBrush);
        const double way = large ? -2.1 : 2.1;
        p.drawPolyline(QPolygonF({c + QPointF(-4.3, -way), c + QPointF(0, way), c + QPointF(4.3, -way)}));
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(Qt::black);
        p.setFont(font());
        const QFontMetrics m(font());
        const int x = 19 + 5 + 2, base = 6 + Ui::ascent(12);
        QStyleOptionButton o;
        o.initFrom(this);
        const int flags = Qt::AlignLeft | (style()->styleHint(QStyle::SH_UnderlineShortcut, &o, this) ? Qt::TextShowMnemonic : Qt::TextHideMnemonic);
        p.drawText(QRect(x, base - m.ascent(), width(), m.height()), flags, text());
    }
};

CommandBar::CommandBar(QWidget *parent) : QWidget(parent), m_more(new MoreButton(this))
{
    connect(m_more, &QAbstractButton::clicked, this, &CommandBar::moreClicked);
    setLarge(false);
}

void CommandBar::setLarge(bool large)
{
    m_more->large = large;
    m_more->setText(large ? tr("Fewer &details") : tr("More &details"));
    m_more->setGeometry(8, 10, 19 + 5 + 2 + Ui::widthOf(m_more->font(), m_more->text().remove(u'&')) + 4, 28);
    m_more->update();
}

void CommandBar::setActions(const QList<Page::Action> &actions)
{
    m_actions = actions;
    while (m_buttons.size() > actions.size())
        delete m_buttons.takeLast();
    while (m_buttons.size() < actions.size()) {
        auto *b = new QPushButton(this);
        QPalette colours = b->palette();
        colours.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x7e859c));
        b->setPalette(colours);
        b->setAutoDefault(false);
        const qsizetype i = m_buttons.size();
        connect(b, &QPushButton::clicked, this, [this, i] {
            const auto run = m_actions[i].run; // the action may change the buttons
            run();
        });
        m_buttons << b;
        b->show();
    }
    for (qsizetype i = 0; i < actions.size(); ++i) {
        if (m_buttons[i]->text() != actions[i].text)
            m_buttons[i]->setText(actions[i].text);
        m_buttons[i]->setEnabled(actions[i].enabled);
    }
    layOut();
}

void CommandBar::layOut()
{
    int right = width() - 8;
    for (auto b = m_buttons.rbegin(); b != m_buttons.rend(); ++b) {
        const int w = qMax(85, Ui::widthOf((*b)->font(), (*b)->text().remove(u'&')) + 14);
        (*b)->setGeometry(right - w, 12, w, 23);
        right -= w + 4;
    }
}

void CommandBar::paintEvent(QPaintEvent *) { QPainter(this).fillRect(rect(), Qt::white); }

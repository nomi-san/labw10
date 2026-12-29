// SPDX-License-Identifier: GPL-2.0-or-later
#include "displayfacts.h"
#include "common/hardware.h"
#include "common/screenfacts.h"
#include "common/ui.h"

#include <QCoreApplication>
#include <QEvent>
#include <cmath>

QString DisplayFacts::sizeText(const QSize &s) { return QStringLiteral("%1 × %2").arg(s.width()).arg(s.height()); }
QString DisplayFacts::rateText(int refresh, int digits) { return tr("%1 Hz").arg(refresh / 1000.0, 0, 'f', digits); }

void DisplayFacts::show(const ScreenInfo &s, int number)
{
    const ScreenFacts f(s);
    m_name = f.name;
    m_card = f.card;
    m_number = number;
    m_virtual = s.isVirtual();
    m_lines.clear();
    const auto line = [this](const QString &label, const QString &value) {
        if (!value.isEmpty())
            m_lines << std::pair(label, value);
    };
    if (s.now.on) {
        const bool turned = s.now.turn == ScreenState::Portrait || s.now.turn == ScreenState::PortraitFlipped;
        line(tr("Desktop resolution"), sizeText(turned ? s.now.size.transposed() : s.now.size));
        line(tr("Active signal resolution"), sizeText(f.signal.isValid() ? f.signal : s.now.size));
        line(tr("Refresh rate (Hz)"), s.now.refresh ? rateText(s.now.refresh, 3) : QString());
        line(tr("Bit depth"), f.depth ? tr("%1-bit").arg(f.depth) : QString());
        line(tr("Color format"), f.format);
        line(tr("Color space"), f.hdr ? tr("High dynamic range (HDR)") : tr("Standard dynamic range (SDR)"));
    }
    line(tr("Connection"), f.plug);
    if (const QSize mm = s.millimeters; mm.width() > 160 && s.now.size.isValid()) { // some say 160 x 90 and mean 16:9
        const double inches = std::hypot(mm.width(), mm.height()) / 25.4;
        line(tr("Size"), tr("%1 inches, %2 pixels per inch").arg(inches, 0, 'f', 1).arg(qRound(std::hypot(s.now.size.width(), s.now.size.height()) / inches)));
    }
    line(tr("Variable refresh rate"), f.varies < 0 ? QString() : f.varies ? tr("Supported") : tr("Not supported"));
    if (!s.make.isEmpty() && s.make != u"Unknown" && !s.make.startsWith(u"PNP("))
        line(tr("Manufacturer"), f.year ? tr("%1, %2").arg(s.make).arg(f.year) : s.make);

    if (!m_card.isEmpty() && !m_cards.contains(m_card)) {
        m_cards.insert(m_card, {});
        Hardware::cardName(this, m_card, [this, card = m_card](const QString &name) {
            m_cards.insert(card, name);
            update();
        });
    }
    update();
}

QString DisplayFacts::place() const
{
    const QString card = m_cards.value(m_card);
    return m_virtual ? tr("Display %1: Exists only in memory").arg(m_number) : card.isEmpty() ? tr("Display %1").arg(m_number) : tr("Display %1: Connected to %2").arg(m_number).arg(card);
}

void DisplayFacts::update()
{
    QStringList all{m_name, place()};
    for (const auto &[label, value] : std::as_const(m_lines))
        all << label + QStringLiteral(": ") + value;
    setAccessibleName(all.join(u'\n'));
    updateGeometry();
    QCoreApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest)); // the height can differ
    QWidget::update();
}

int DisplayFacts::arrange(QPainter *p, int width) const
{
    static constexpr int text = 48, labels = 9, values = 178, gap = 6;
    const auto put = [p](int x, int y, int right, const QString &words, int strength) {
        if (p)
            p->setPen(Ui::ink(strength));
        return Ui::paragraph(p, Ui::body, QRect(x, y, qMax(40, right - x), 0), words);
    };
    int y = put(text, 0, width, m_name, 100);
    y += put(text, y, width, place(), 60) + 12;
    for (const auto &[label, value] : m_lines) {
        const int high = put(labels, y, values - 8, label, 100);
        y += qMax(high, put(values, y, width, value, 60)) + gap;
    }
    return y - gap;
}

void DisplayFacts::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.drawPixmap(12, 4, Labw10::symbol(QStringLiteral("display"), 24, Ui::ink(100), devicePixelRatio()));
    arrange(&p, width());
}

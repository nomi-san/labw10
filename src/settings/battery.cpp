// SPDX-License-Identifier: GPL-2.0-or-later
// How full the battery is, and battery saver
#include "common/backlight.h"
#include "common/battery.h"
#include "common/ui.h"
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QPainter>
#include <algorithm>

namespace {

// The percentage, with a bar below it
class Charge : public QWidget
{
    Q_OBJECT
public:
    Charge() { connect(Battery::instance(), &Battery::changed, this, qOverload<>(&QWidget::update)); }
    QSize sizeHint() const override { return {280, 68}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const int percent = Battery::instance()->percent();
        const qreal dpr = devicePixelRatioF(), y = qRound(61.5 * dpr) / dpr;
        p.setPen(Ui::ink(100));
        p.setFont(Ui::font(46, QFont::Light));
        Ui::line(p, {}, QStringLiteral("%1%").arg(percent));
        p.fillRect(QRectF(0, y, width(), 6), Ui::ink(20));
        p.fillRect(QRectF(0, y, qRound(width() * percent * dpr / 100) / dpr, 6), Ui::accent());
    }
};

class BatteryPage : public Page
{
    Q_OBJECT
public:
    BatteryPage()
    {
        add(new Charge, 4);
        heading(tr("Battery saver"), 61);
        m_saver = add(new Toggle(tr("To get more from your battery when it’s running low, limit background activity and turn off animations.")), 20);
        m_saver->setAccessibleName(tr("Battery saver"));
        connect(m_saver, &QCheckBox::clicked, Battery::instance(), &Battery::setSaving);
        m_level = add(new Combo(tr("Turn battery saver on automatically at"), 100), 40);
        m_level->setGap(5);
        connect(m_level, &Combo::chosen, this, [](int i) {
            Store::set(QStringLiteral("power/saverAt"), levels().value(i));
            Store::set(QStringLiteral("power/saver"), QStringLiteral("auto")); // this is newer than what was said with the switch
        });
        m_dims = check(tr("Lower screen brightness while in battery saver"), QStringLiteral("power/saverDims"), true, 25);
        m_dims->setVisible(Backlight::instance()->available());

        connect(Battery::instance(), &Battery::changed, this, &BatteryPage::refresh);
        connect(Store::instance(), &Store::changed, this, &BatteryPage::refresh);
        refresh();
    }

private:
    // The usual ones, and the one that is set if it is another one. 0 is never, 100 always.
    static QList<int> levels()
    {
        QList<int> all{0, 10, 20, 30, 40, 50, 100};
        if (const int now = Store::get(QStringLiteral("power/saverAt"), 20).toInt(); now > 0 && now < 100 && !all.contains(now))
            all.insert(std::lower_bound(all.begin(), all.end(), now), now);
        return all;
    }

    void refresh()
    {
        const Battery *b = Battery::instance();
        const QSignalBlocker quiet(m_saver);
        m_saver->setEnabled(b->onBattery());
        m_saver->setChecked(b->saving());
        m_saver->update();
        QStringList names;
        for (int l : levels())
            names << (l == 0 ? tr("Never") : l == 100 ? tr("Always") : tr("%1%").arg(l));
        m_level->setItems(names, int(levels().indexOf(qBound(0, Store::get(QStringLiteral("power/saverAt"), 20).toInt(), 100))));
    }

    Toggle *m_saver;
    Combo *m_level;
    Check *m_dims;
};
} // namespace

Page *newBatteryPage() { return new BatteryPage; }

#include "battery.moc"

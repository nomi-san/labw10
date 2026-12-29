// SPDX-License-Identifier: GPL-2.0-or-later
// Warmer colours in the evening: how warm, and when
#include "nightlight.h"
#include "common/clockwatch.h"
#include "page.h"
#include "pages.h"
#include "store.h"
#include "timebox.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QTimer>
#include <algorithm>

QString timeText(const QDateTime &t) { return t.toString(Store::get(QStringLiteral("clock/time"), QStringLiteral("h:mm AP")).toString()); }

void followNightLight(QObject *page, std::function<void(const NightLight::Plan &, bool, const QDateTime &)> show)
{
    auto *next = new QTimer(page);
    next->setSingleShot(true);
    next->setTimerType(Qt::PreciseTimer);
    const auto look = [next, show] {
        const NightLight::Plan p = NightLight::plan();
        const QDateTime now = QDateTime::currentDateTime(), until = NightLight::nextSwitch(p, now);
        show(p, NightLight::isOn(p, now), until);
        next->stop();
        if (until.isValid())
            next->start(int(std::clamp<qint64>(now.msecsTo(until) + 20, 100, 3600000)));
    };
    QObject::connect(next, &QTimer::timeout, page, look);
    QObject::connect(Store::instance(), &Store::changed, page, look);
    QObject::connect(ClockWatch::instance(), &ClockWatch::set, page, look);
    look();
}

namespace {
class NightLightPage : public Page
{
    Q_OBJECT
public:
    NightLightPage()
    {
        static constexpr int wide = 415;
        add(new Text(tr("Screens emit blue light, which can keep you up at night. Night light displays warmer colors to help you sleep.")), 21, wide);
        m_state = add(new Text({}), 24);
        m_switch = add(new Button({}), 24);
        m_strength = add(new Slider(tr("Strength"), wide), 28);
        heading(tr("Schedule"), 44);
        m_scheduled = add(new Toggle(tr("Schedule night light")), 20);
        m_sunset = add(new Radio({}), 10);
        m_noPlace = add(new Text(tr("The time zone of this computer has no city, so nobody knows when the sun sets here."), Text::Grey), 4);
        m_hours = add(new Radio(tr("Set hours")), 17);
        m_from = add(new TimeBox(tr("Turn on")), 17);
        m_to = add(new TimeBox(tr("Turn off")), 25);

        connect(m_switch, &QPushButton::clicked, this, [this] {
            NightLight::setOn(!m_on);
            Q_EMIT Store::instance()->changed();
        });
        for (QAbstractButton *b : std::initializer_list<QAbstractButton *>{m_scheduled, m_sunset, m_hours})
            connect(b, &QAbstractButton::clicked, this, &NightLightPage::schedule);
        for (TimeBox *t : {m_from, m_to})
            connect(t, &TimeBox::chosen, this, &NightLightPage::schedule);
        m_follow.setInterval(66);
        connect(&m_follow, &QTimer::timeout, this, &NightLightPage::follow);
        const auto start = [this] {
            if (m_follow.isActive())
                return;
            m_sent = -1;
            m_follow.start();
            follow();
        };
        connect(m_strength, &QSlider::sliderPressed, this, start);
        connect(m_strength, &QSlider::valueChanged, this, start);
        followNightLight(this, [this](const NightLight::Plan &p, bool on, const QDateTime &until) { refresh(p, on, until); });
    }

private:
    void refresh(const NightLight::Plan &p, bool on, const QDateTime &until)
    {
        m_on = on;
        m_switch->setText(on ? tr("Turn off now") : tr("Turn on now"));
        m_state->setVisible(until.isValid());
        setAbove(m_switch, until.isValid() ? 15 : 24);
        if (until.isValid())
            m_state->setText((p.place ? on ? tr("On until sunrise (%1)") : tr("Off until sunset (%1)") : on ? tr("On until %1") : tr("Off until %1")).arg(timeText(until)));
        if (!m_follow.isActive()) {
            const QSignalBlocker quiet(m_strength);
            m_strength->setValue(p.strength);
            m_strength->update();
        }

        const auto here = NightLight::here();
        const bool sunset = here && Store::isOn(QStringLiteral("nightlight/sunset"), true);
        m_scheduled->setChecked(p.scheduled);
        m_sunset->setEnabled(here.has_value());
        const auto [from, to] = here ? NightLight::night(*here, QDateTime::currentDateTime()) : std::pair<QDateTime, QDateTime>();
        m_sunset->setText(from.isValid() && to.isValid() ? tr("Sunset to sunrise (%1 – %2)").arg(timeText(from), timeText(to)) : tr("Sunset to sunrise"));
        (sunset ? m_sunset : m_hours)->setChecked(true);
        m_from->setTime(p.from);
        m_to->setTime(p.to);
        for (QWidget *w : {static_cast<QWidget *>(m_sunset), static_cast<QWidget *>(m_hours)})
            w->setVisible(p.scheduled);
        m_noPlace->setVisible(p.scheduled && !here);
        m_from->setVisible(p.scheduled && !sunset);
        m_to->setVisible(p.scheduled && !sunset);
    }

    void schedule()
    {
        NightLight::setSchedule(m_scheduled->isChecked(), m_sunset->isChecked() || !m_sunset->isEnabled(), m_from->time(), m_to->time());
        Q_EMIT Store::instance()->changed();
    }

    // The screens follow the slider, also if the night light is off. The shell forgets it soon after it was told for the last time.
    void follow()
    {
        const int before = std::exchange(m_sent, m_strength->value());
        m_still = before == m_sent ? m_still + 1 : 0;
        if (m_still % 6 == 0) {
            const QString shell = QStringLiteral("org.labw10.Shell");
            QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Run"));
            m << QStringLiteral("night-light-preview %1").arg(m_sent);
            QDBusConnection::sessionBus().send(m);
        }
        if (m_still >= 4 && !m_strength->isSliderDown()) {
            m_follow.stop();
            Store::set(QStringLiteral("nightlight/strength"), m_sent);
        }
    }

    Text *m_state, *m_noPlace;
    Button *m_switch;
    Slider *m_strength;
    Toggle *m_scheduled;
    Radio *m_sunset, *m_hours;
    TimeBox *m_from, *m_to;
    QTimer m_follow;
    int m_sent = -1, m_still = 0;
    bool m_on = false;
};
} // namespace

Page *newNightLightPage() { return new NightLightPage; }

#include "nightlight.moc"

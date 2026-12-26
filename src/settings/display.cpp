// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/backlight.h"
#include "common/screens.h"
#include "dialog.h"
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

namespace {

using States = QHash<QString, ScreenState>;

States now()
{
    States all;
    for (const ScreenInfo &s : Outputs::instance()->screens())
        all.insert(s.name, s.now);
    return all;
}

// Remembers how the screens are now, for the next time and for the login screen
void save()
{
    for (const ScreenInfo &s : Outputs::instance()->screens())
        Store::set(QStringLiteral("screens/") + s.name, Labw10::screenText(s.now));
}

// Asks after a change that could leave the screen black. Without an answer the old settings come back.
void keepOrRevert(QWidget *window, const States &before, const QString &screen)
{
    QScreen *on = QGuiApplication::primaryScreen();
    for (QScreen *s : QGuiApplication::screens())
        if (s->name() == screen)
            on = s;
    auto *text = new Text(QStringLiteral(" "), Text::Body);
    auto *left = new QTimer;
    auto *d = new Dialog(window, QCoreApplication::translate("display", "Keep these display settings?"), text,
                         {QCoreApplication::translate("display", "Keep changes"), QCoreApplication::translate("display", "Revert")}, [before](int button) {
                             if (button == 0)
                                 save();
                             else
                                 Outputs::instance()->apply(before);
                         }, on);
    left->setParent(d);
    const auto seconds = std::make_shared<int>(15);
    const auto count = [text, d, seconds] {
        if (*seconds < 1)
            return d->choose(1);
        text->setText(QCoreApplication::translate("display", "Reverting to previous display settings in %1 seconds.").arg((*seconds)--, 2));
    };
    QObject::connect(left, &QTimer::timeout, d, count);
    count();
    left->start(1000);
    d->setFocusOn(1); // a second Enter too many does no harm
}

// Changes one screen. ask: whether to ask afterwards
void change(QWidget *page, const QString &screen, const ScreenState &to, bool ask, std::function<void()> refresh)
{
    const States before = now();
    if (before.value(screen) == to)
        return;
    Outputs::instance()->apply({{screen, to}}, [window = QPointer(page->window()), before, screen, ask, refresh](bool ok) {
        if (!window)
            return;
        if (!ok)
            refresh(); // shows again what is really set
        else if (ask)
            QTimer::singleShot(200, window, [window, before, screen] { keepOrRevert(window, before, screen); }); // on the changed screen
        else
            QTimer::singleShot(200, window, save); // labwc first reports the new state
    });
}

// The size Windows would choose: letters as large as on a normal screen
int recommendedScale(const ScreenInfo &s)
{
    const ScreenMode *m = s.preferred();
    if (!m || s.millimeters.width() < 100)
        return 100;
    return qBound(100, qRound(m->size.width() / (s.millimeters.width() / 25.4) / 110 * 4) * 25, 300);
}

QString sizeText(const QSize &s) { return QStringLiteral("%1 × %2").arg(s.width()).arg(s.height()); }

class DisplayPage : public Page
{
    Q_OBJECT
public:
    DisplayPage()
    {
        Backlight *light = Backlight::instance();
        if (light->available()) {
            heading(tr("Brightness and color"), 2);
            m_light = add(new Slider(tr("Change brightness for the built-in display")), 20);
            connect(m_light, &QSlider::valueChanged, light, &Backlight::setPercent);
            const auto show = [this, light] {
                const QSignalBlocker quiet(m_light);
                if (!m_light->isSliderDown())
                    m_light->setValue(light->percent());
                m_light->update();
            };
            connect(light, &Backlight::changed, this, show);
            light->refresh();
            show();
        }
        heading(tr("Scale and layout"), m_light ? 31 : 2);
        m_scale = add(new Combo(tr("Change the size of text, apps, and other items")), 20);
        m_size = add(new Combo(tr("Display resolution")), 12);
        m_turn = add(new Combo(tr("Display orientation")), 12);
        link(tr("Advanced display settings"), QStringLiteral("display-advanced"), 28);

        connect(m_scale, &Combo::chosen, this, [this](int i) {
            ScreenState s = state();
            s.scale = m_scales.value(i) / 100.0;
            change(this, m_screen, s, false, [this] { refresh(); });
        });
        connect(m_size, &Combo::chosen, this, [this](int i) {
            ScreenState s = state();
            s.size = m_sizes.value(i);
            if (const ScreenMode *m = screen()->mode(s.size, s.refresh ? s.refresh : 60000))
                s.refresh = m->refresh;
            s.scale = qMin(s.scale, qMax(1.0, most(s.size) / 100.0));
            change(this, m_screen, s, true, [this] { refresh(); });
        });
        connect(m_turn, &Combo::chosen, this, [this](int i) {
            ScreenState s = state();
            s.turn = ScreenState::Turn(i);
            change(this, m_screen, s, true, [this] { refresh(); });
        });
        connect(Outputs::instance(), &Outputs::changed, this, &DisplayPage::refresh);
        refresh();
    }

private:
    const ScreenInfo *screen() const { return Outputs::instance()->find(m_screen); }
    ScreenState state() const { const ScreenInfo *s = screen(); return s ? s->now : ScreenState(); }

    // The largest scale that leaves enough room for windows
    static int most(const QSize &s)
    {
        const int w = qMax(s.width(), s.height()), h = qMin(s.width(), s.height());
        int best = 100;
        for (int percent : steps)
            if (w * 100 / percent >= 1024 && h * 100 / percent >= 576)
                best = percent;
        return best;
    }

    void refresh()
    {
        const auto &all = Outputs::instance()->screens();
        if (!screen())
            m_screen = all.isEmpty() ? QString() : all.first().name;
        const ScreenInfo *s = screen();
        for (Combo *c : {m_scale, m_size, m_turn})
            c->setEnabled(s);
        if (!s)
            return;

        const int percent = qRound(s->now.scale * 100), right = recommendedScale(*s);
        m_scales.clear();
        for (int p : steps)
            if (p <= most(s->now.size) || p == percent)
                m_scales << p;
        if (!m_scales.contains(percent)) {
            m_scales << percent;
            std::sort(m_scales.begin(), m_scales.end());
        }
        QStringList texts;
        for (int p : std::as_const(m_scales))
            texts << (p == right ? tr("%1% (Recommended)") : QStringLiteral("%1%")).arg(p);
        m_scale->setItems(texts, int(m_scales.indexOf(percent)));

        const ScreenMode *best = s->preferred();
        m_sizes = {s->now.size};
        for (const ScreenMode &m : s->modes)
            if (!m_sizes.contains(m.size) && m.size.width() >= 800 && m.size.height() >= 600)
                m_sizes << m.size;
        std::sort(m_sizes.begin(), m_sizes.end(), [](const QSize &a, const QSize &b) { return a.width() != b.width() ? a.width() > b.width() : a.height() > b.height(); });
        texts.clear();
        for (const QSize &z : std::as_const(m_sizes))
            texts << (best && z == best->size ? tr("%1 (Recommended)").arg(sizeText(z)) : sizeText(z));
        m_size->setItems(texts, int(m_sizes.indexOf(s->now.size)));
        m_turn->setItems({tr("Landscape"), tr("Portrait"), tr("Landscape (flipped)"), tr("Portrait (flipped)")}, s->now.turn);
    }

    static constexpr int steps[] = {100, 125, 150, 175, 200, 225, 250, 300, 350};
    QString m_screen;
    QList<int> m_scales;
    QList<QSize> m_sizes;
    Slider *m_light = nullptr;
    Combo *m_scale, *m_size, *m_turn;
};

class AdvancedDisplayPage : public Page
{
    Q_OBJECT
public:
    AdvancedDisplayPage()
    {
        m_choose = heading(tr("Choose display"), 2);
        m_which = add(new Combo(tr("Select a display to view or change the settings for it.")), 20);
        heading(tr("Display information"), 0);
        m_facts = add(new Text({}, Text::Body), 20);
        m_rateHead = heading(tr("Refresh Rate"), 43);
        m_rateText = add(new Text(tr("Choose a refresh rate for your display. A higher rate gives smoother motion, but also uses more power.")), 20);
        m_rate = add(new Combo(tr("Refresh rate")), 20);
        connect(m_which, &Combo::chosen, this, [this](int i) {
            m_screen = Outputs::instance()->screens().value(i).name;
            refresh();
        });
        connect(m_rate, &Combo::chosen, this, [this](int i) {
            if (const ScreenInfo *s = Outputs::instance()->find(m_screen)) {
                ScreenState to = s->now;
                to.refresh = m_rates.value(i);
                change(this, m_screen, to, true, [this] { refresh(); });
            }
        });
        connect(Outputs::instance(), &Outputs::changed, this, &AdvancedDisplayPage::refresh);
        refresh();
    }

private:
    static QString rateText(int mhz) { return tr("%1 Hz").arg(mhz / 1000.0, 0, 'f', mhz % 1000 ? 3 : 0); }

    void refresh()
    {
        const auto &all = Outputs::instance()->screens();
        if (!Outputs::instance()->find(m_screen))
            m_screen = all.isEmpty() ? QString() : all.first().name;
        const ScreenInfo *s = Outputs::instance()->find(m_screen);
        m_choose->setVisible(all.size() > 1);
        m_which->setVisible(all.size() > 1);
        if (!s)
            return;
        QStringList names;
        for (int i = 0; i < all.size(); ++i)
            names << tr("Display %1: %2").arg(i + 1).arg(title(all[i]));
        m_which->setItems(names, int(s - all.constData()));

        QStringList facts{title(*s), tr("Connected to: %1").arg(s->name), tr("Desktop mode: %1").arg(sizeText(s->now.size)) + (s->now.refresh ? QStringLiteral(", ") + rateText(s->now.refresh) : QString())};
        if (s->millimeters.width() > 0)
            facts << tr("Size: %1 inches").arg(std::hypot(s->millimeters.width(), s->millimeters.height()) / 25.4, 0, 'f', 1);
        m_facts->setText(facts.join(u'\n'));

        m_rates.clear();
        for (const ScreenMode &m : s->modes)
            if (m.size == s->now.size && !m_rates.contains(m.refresh))
                m_rates << m.refresh;
        if (!m_rates.contains(s->now.refresh))
            m_rates << s->now.refresh;
        std::sort(m_rates.begin(), m_rates.end());
        QStringList texts;
        for (int r : std::as_const(m_rates))
            texts << rateText(r);
        m_rate->setItems(texts, int(m_rates.indexOf(s->now.refresh)));
        for (QWidget *w : std::initializer_list<QWidget *>{m_rateHead, m_rateText, m_rate})
            w->setVisible(s->now.refresh > 0);
    }

    static QString title(const ScreenInfo &s) { return s.model.isEmpty() || s.model == u"(null)" || s.model == u"Unknown" ? tr("Generic monitor") : s.model; }

    QString m_screen;
    QList<int> m_rates;
    Text *m_choose, *m_facts, *m_rateHead, *m_rateText;
    Combo *m_which, *m_rate;
};
} // namespace

Page *newDisplayPage() { return new DisplayPage; }
Page *newAdvancedDisplayPage() { return new AdvancedDisplayPage; }

#include "display.moc"

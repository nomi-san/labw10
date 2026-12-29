// SPDX-License-Identifier: GPL-2.0-or-later
#include "arrangement.h"
#include "common/backlight.h"
#include "common/displays.h"
#include "common/screenfacts.h"
#include "common/screens.h"
#include "dialog.h"
#include "displayfacts.h"
#include "nightlight.h"
#include "page.h"
#include "pages.h"
#include "store.h"
#include "virtualentry.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

namespace {

using Displays::States;

void save()
{
    Displays::save();
    Q_EMIT Store::instance()->changed();
}

// Where a question stands: on the screen that has changed, but not where nobody sees it
QScreen *placeFor(const QString &changed)
{
    QScreen *best = QGuiApplication::primaryScreen();
    int most = -1;
    for (QScreen *s : QGuiApplication::screens()) {
        const ScreenInfo *i = Outputs::instance()->find(s->name());
        const int points = 2 * (i && !i->isVirtual()) + (s->name() == changed);
        if (points > most)
            best = s, most = points;
    }
    return best;
}

// Asks after a change that could leave the screen black. Without an answer the old settings come back.
void keepOrRevert(QWidget *window, const States &before, const QString &screen)
{
    auto *text = new Text(QStringLiteral(" "), Text::Body);
    auto *left = new QTimer;
    auto *d = new Dialog(window, QCoreApplication::translate("display", "Keep these display settings?"), text,
                         {QCoreApplication::translate("display", "Keep changes"), QCoreApplication::translate("display", "Revert")}, [before](int button) {
                             if (button == 0)
                                 save();
                             else
                                 Outputs::instance()->apply(before);
                         }, placeFor(screen));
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

// Changes screens. ask: whether to ask afterwards, on this screen
void change(QWidget *page, const States &to, const QString &screen, bool ask, std::function<void()> refresh)
{
    const States before = Displays::now();
    if (before == to)
        return;
    Outputs::instance()->apply(to, [window = QPointer(page->window()), before, screen, ask, refresh](bool ok) {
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

// Buttons at the right end of a line
class ButtonRow : public QWidget
{
public:
    ButtonRow() { setProperty("row", true); } // for the frame around the button that has the focus
    Button *button(const QString &text)
    {
        auto *b = new Button(text, this);
        m_all << b;
        return b;
    }
    QSize sizeHint() const override { return {565, 31}; }

protected:
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::Resize || e->type() == QEvent::LayoutRequest) {
            int x = width();
            for (auto it = m_all.crbegin(); it != m_all.crend(); ++it)
                if (!(*it)->isHidden()) {
                    x -= (*it)->sizeHint().width();
                    (*it)->setGeometry(x, 0, (*it)->sizeHint().width(), 31);
                    x -= 20;
                }
        }
        return QWidget::event(e);
    }

private:
    QList<Button *> m_all;
};

class DisplayPage : public Page
{
    Q_OBJECT
public:
    DisplayPage()
    {
        m_several << heading(tr("Rearrange your displays"), 1)
                  << add(new Text(tr("Select a display below to change the settings for it. Press and hold (or select) a display, then drag to rearrange it.")), 20, 565);
        m_layout = add(new Arrangement, 24, 565);
        auto *row = add(new ButtonRow, 4, 565);
        m_several << m_layout << row;
        m_apply = row->button(tr("Apply"));
        m_cancel = row->button(tr("Cancel"));
        connect(row->button(tr("Identify")), &QPushButton::clicked, this, &identifyScreens);
        connect(m_layout, &Arrangement::chosen, this, [this](const QString &name) { m_screen = name; refresh(false); });
        const auto offer = [this] {
            m_apply->setVisible(m_layout->isMoved());
            m_cancel->setVisible(m_layout->isMoved());
        };
        connect(m_layout, &Arrangement::moved, this, offer);
        connect(m_cancel, &QPushButton::clicked, this, [this, offer] { m_layout->reset(); offer(); });
        connect(m_apply, &QPushButton::clicked, this, [this] {
            Store::set(QStringLiteral("taskbar/screen"), mainScreen()); // it stays the main one wherever it goes
            States all = Displays::now();
            const auto places = m_layout->places();
            for (const ScreenInfo &s : Outputs::instance()->screens())
                for (auto it = places.cbegin(); it != places.cend(); ++it)
                    if (s.now.on && all.value(it.key()).at == s.now.at && it.value() != s.now.at)
                        all[s.name].at = it.value();
            change(this, all, m_screen, false, [this] { refresh(); });
        });

        Backlight *light = Backlight::instance();
        const bool tint = NightLight::available();
        if (light->available() || tint)
            m_lightHead = heading(light->available() ? tr("Brightness and color") : tr("Color"), 1);
        if (light->available()) {
            auto *look = new QTimer(this); // a laptop's own keys change it too
            connect(look, &QTimer::timeout, light, &Backlight::refresh);
            look->start(1000);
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
        if (tint) {
            auto *night = add(new Toggle({}), m_light ? 25 : 20);
            night->setAccessibleName(tr("Night light"));
            connect(night, &QCheckBox::clicked, this, [](bool on) {
                NightLight::setOn(on);
                Q_EMIT Store::instance()->changed();
            });
            followNightLight(this, [night](const NightLight::Plan &, bool on, const QDateTime &until) {
                night->setText(!until.isValid() ? tr("Night light") : (on ? tr("Night light (on until %1)") : tr("Night light (off until %1)")).arg(timeText(until)));
                night->setChecked(on);
            });
            link(tr("Night light settings"), QStringLiteral("nightlight"), 10);
        }
        m_scaleHead = heading(tr("Scale and layout"), tint ? 39 : m_light ? 31 : 1);
        m_scale = add(new Combo(tr("Change the size of text, apps, and other items")), 20);
        m_size = add(new Combo(tr("Display resolution")), 12);
        m_turn = add(new Combo(tr("Display orientation")), 12);
        m_several << heading(tr("Multiple displays"), 31);
        m_use = add(new Combo(tr("Multiple displays")), 20);
        m_main = add(new Check(tr("Make this my main display")), 12);
        m_several << m_use << m_main;

        heading(tr("Virtual displays"), 31);
        add(new Text(tr("These displays exist only in memory. Other devices can show them over the network."), Text::Grey), 8);
        m_add = add(new SymbolEntry(QStringLiteral("add"), tr("Add a virtual display"), true), 20);
        connect(m_add, &QPushButton::clicked, this, [this] { tellShell(QStringLiteral("add-display")); });
        for (VirtualEntry *&e : m_virtual) {
            e = add(new VirtualEntry, &e == m_virtual ? 12 : 0);
            connect(e, &QAbstractButton::clicked, this, [this, e](bool on) {
                for (VirtualEntry *other : m_virtual)
                    if (other != e)
                        other->setChecked(false);
                if (on)
                    m_screen = e->objectName(); // its settings are to be seen as well
                refresh(false);
            });
            connect(e, &VirtualEntry::removed, this, [this, e] { tellShell(QStringLiteral("remove-display ") + e->objectName()); });
        }
        link(tr("Advanced display settings"), QStringLiteral("display-advanced"), 28);
        link(tr("Graphics settings"), QStringLiteral("display-graphics"), 20);

        connect(m_use, &Combo::chosen, this, [this](int i) { change(this, m_uses.value(i)(), m_screen, true, [this] { refresh(); }); });
        connect(m_main, &QCheckBox::clicked, this, [this] {
            Store::set(QStringLiteral("taskbar/screen"), m_screen);
            refresh();
        });
        connect(m_scale, &Combo::chosen, this, [this](int i) {
            ScreenState s = state();
            s.scale = m_scales.value(i) / 100.0;
            change(this, Displays::with(m_screen, s), m_screen, false, [this] { refresh(); });
        });
        connect(m_size, &Combo::chosen, this, [this](int i) {
            if (i < m_sizes.size())
                return setScreenSize(m_sizes[i]);
            askForSize(window(), state().size, [this](const QSize &size) { size.isValid() ? setScreenSize(size) : refresh(false); });
        });
        connect(m_turn, &Combo::chosen, this, [this](int i) {
            ScreenState s = state();
            s.turn = ScreenState::Turn(i);
            change(this, Displays::with(m_screen, s), m_screen, !isFree(), [this] { refresh(); });
        });
        connect(Outputs::instance(), &Outputs::changed, this, [this] { refresh(); });
        refresh();
    }

private:
    const ScreenInfo *screen() const { return Outputs::instance()->find(m_screen); }
    ScreenState state() const { const ScreenInfo *s = screen(); return s ? s->now : ScreenState(); }
    // Whether the chosen one is a virtual display with a picture of its own. It can have any size, and no change makes it black.
    bool isFree() const { return screen() && Displays::original(*screen()).isVirtual(); }

    void setScreenSize(const QSize &size)
    {
        ScreenState s = state();
        s.size = size;
        if (const ScreenMode *m = isFree() ? nullptr : Displays::original(*screen()).mode(s.size, s.refresh ? s.refresh : 60000); m && !screen()->isVirtual())
            s.refresh = m->refresh;
        s.scale = qMin(s.scale, qMax(1.0, most(s.size) / 100.0));
        change(this, Displays::with(m_screen, s), m_screen, !isFree(), [this] { refresh(); });
    }

    // The shell adds and removes virtual displays.
    void tellShell(const QString &command)
    {
        const QString shell = QStringLiteral("org.labw10.Shell");
        QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Run"));
        m << command;
        m_add->setEnabled(false);
        for (VirtualEntry *e : m_virtual)
            e->setEnabled(false);
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 5000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            refresh();
            // The map appears or disappears above, but the list stays in sight.
            QTimer::singleShot(50, this, [this] {
                const auto last = std::find_if(std::rbegin(m_virtual), std::rend(m_virtual), [](const VirtualEntry *e) { return !e->isHidden(); });
                reveal(last == std::rend(m_virtual) ? m_add->text() : (*last)->text());
            });
        });
    }

    void showVirtual()
    {
        const auto &all = Outputs::instance()->screens();
        int n = 0;
        for (int i = 0; i < all.size() && n < std::size(m_virtual); ++i) {
            const ScreenInfo &s = all[i];
            if (!s.isVirtual())
                continue;
            VirtualEntry *e = m_virtual[n++];
            if (e->objectName() != s.name) {
                e->setObjectName(s.name);
                e->setChecked(false);
            }
            e->setEnabled(true);
            e->show(tr("Display %1").arg(i + 1), s.now.on ? tr("%1, %2").arg(DisplayFacts::sizeText(s.now.size), DisplayFacts::rateText(s.now.refresh, 0)) : tr("Off"));
        }
        m_add->setEnabled(n < std::size(m_virtual));
        for (; n < std::size(m_virtual); ++n) {
            m_virtual[n]->setObjectName({});
            m_virtual[n]->hide();
        }
    }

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

    // The screen with the main taskbar, by the same rule as in the shell
    static QString mainScreen()
    {
        const QString set = Store::get(QStringLiteral("taskbar/screen")).toString();
        const ScreenInfo *s = Outputs::instance()->find(set);
        if (s && s->now.on)
            return set;
        for (const ScreenInfo &x : Outputs::instance()->screens())
            if (x.now.on && x.now.at.isNull())
                return x.name;
        return {};
    }

    void refresh(bool places = true)
    {
        const auto &all = Outputs::instance()->screens();
        if (!screen() || (places && !screen()->now.on)) // one that has just been switched off is no longer the chosen one
            m_screen = mainScreen().isEmpty() && !all.isEmpty() ? all.first().name : mainScreen();
        const ScreenInfo *s = screen();
        for (Combo *c : {m_scale, m_size, m_turn})
            c->setEnabled(s && s->now.on);
        for (QWidget *w : std::as_const(m_several))
            w->setVisible(all.size() > 1);
        setAbove(m_lightHead ? m_lightHead : m_scaleHead, all.size() > 1 ? 48 : 1);
        showVirtual();
        if (!s)
            return;
        if (all.size() > 1)
            showSeveral(places);
        if (!s->now.on)
            return;

        const ScreenInfo &shape = Displays::original(*s);
        const bool free = shape.isVirtual();
        const int percent = qRound(s->now.scale * 100), right = Labw10::recommendedScale(shape);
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

        const ScreenMode *best = free ? nullptr : shape.preferred();
        m_sizes = {s->now.size};
        for (const ScreenMode &m : free ? QList<ScreenMode>() : shape.modes)
            if (!m_sizes.contains(m.size) && m.size.width() >= 800 && m.size.height() >= 600)
                m_sizes << m.size;
        for (const QSize &z : free ? Displays::virtualSizes() : QList<QSize>())
            if (!m_sizes.contains(z))
                m_sizes << z;
        std::sort(m_sizes.begin(), m_sizes.end(), [](const QSize &a, const QSize &b) { return a.width() != b.width() ? a.width() > b.width() : a.height() > b.height(); });
        texts.clear();
        for (const QSize &z : std::as_const(m_sizes))
            texts << (best && z == best->size ? tr("%1 (Recommended)") : QStringLiteral("%1")).arg(DisplayFacts::sizeText(z));
        if (free)
            texts << tr("Custom size…");
        m_size->setItems(texts, int(m_sizes.indexOf(s->now.size)));
        m_turn->setItems({tr("Landscape"), tr("Portrait"), tr("Landscape (flipped)"), tr("Portrait (flipped)")}, s->now.turn);
    }

    void showSeveral(bool places)
    {
        const auto &all = Outputs::instance()->screens();
        if (places) {
            m_layout->show(all, m_screen);
            m_apply->hide();
            m_cancel->hide();
        } else {
            m_layout->choose(m_screen);
        }
        QStringList texts;
        m_uses.clear();
        int on = 0, use = -1;
        bool copies = true;
        QPoint at;
        for (const ScreenInfo &s : all)
            if (s.now.on) {
                copies &= !on || s.now.at == at;
                at = s.now.at;
                ++on;
            }
        if (Displays::canDuplicate()) {
            texts << tr("Duplicate these displays");
            m_uses << &Displays::duplicated;
        }
        if (on == all.size() && copies)
            use = 0;
        texts << tr("Extend these displays");
        m_uses << &Displays::extended;
        if (on == all.size() && !copies)
            use = int(texts.size()) - 1;
        for (int i = 0; i < all.size(); ++i) {
            texts << tr("Show only on %1").arg(i + 1);
            m_uses << [name = all[i].name] { return Displays::only(name); };
            if (on == 1 && all[i].now.on)
                use = int(texts.size()) - 1;
        }
        m_use->setItems(texts, use);
        const bool main = mainScreen() == m_screen || (screen()->now.on && Outputs::instance()->find(mainScreen()) && Outputs::instance()->find(mainScreen())->now.at == screen()->now.at);
        m_main->setChecked(main);
        m_main->setEnabled(!main && screen()->now.on);
    }

    static constexpr int steps[] = {100, 125, 150, 175, 200, 225, 250, 300, 350};
    QString m_screen;
    QList<int> m_scales;
    QList<QSize> m_sizes;
    Slider *m_light = nullptr;
    Text *m_lightHead = nullptr, *m_scaleHead;
    Combo *m_scale, *m_size, *m_turn, *m_use;
    SymbolEntry *m_add;
    VirtualEntry *m_virtual[2]; // as many as there are names in displays.h
    // for two or more screens
    QList<QWidget *> m_several;
    Arrangement *m_layout;
    Button *m_apply, *m_cancel;
    Check *m_main;
    QList<std::function<States()>> m_uses;
};

class AdvancedDisplayPage : public Page
{
    Q_OBJECT
public:
    AdvancedDisplayPage()
    {
        m_choose = heading(tr("Choose display"), 16);
        m_which = add(new Combo(tr("Select a display to view or change the settings for it.")), 20);
        m_about = heading(tr("Display information"), 16);
        m_facts = add(new DisplayFacts, 32);
        m_rateHead = heading(tr("Refresh Rate"), 19);
        m_rateText = add(new Text(tr("Choose the refresh rate for your display. A higher rate provides smoother motion, but also uses more power.")), 8);
        m_rate = add(new Combo(tr("Refresh rate")), 20);
        connect(m_which, &Combo::chosen, this, [this](int i) {
            m_screen = Outputs::instance()->screens().value(i).name;
            refresh();
        });
        connect(m_rate, &Combo::chosen, this, [this](int i) {
            if (const ScreenInfo *s = Outputs::instance()->find(m_screen)) {
                ScreenState to = s->now;
                to.refresh = m_rates.value(i);
                change(this, Displays::with(m_screen, to), m_screen, !s->isVirtual(), [this] { refresh(); });
            }
        });
        connect(Outputs::instance(), &Outputs::changed, this, &AdvancedDisplayPage::refresh);
        refresh();
    }

private:
    void refresh()
    {
        const auto &all = Outputs::instance()->screens();
        if (!Outputs::instance()->find(m_screen))
            m_screen = all.isEmpty() ? QString() : all.first().name;
        const ScreenInfo *s = Outputs::instance()->find(m_screen);
        m_choose->setVisible(all.size() > 1);
        m_which->setVisible(all.size() > 1);
        setAbove(m_about, all.size() > 1 ? 43 : 16);
        if (!s)
            return;
        QStringList names;
        for (int i = 0; i < all.size(); ++i)
            names << tr("Display %1: %2").arg(i + 1).arg(ScreenFacts(all[i]).name);
        const int own = int(s - all.constData());
        m_which->setItems(names, own);
        m_facts->show(*s, own + 1);

        m_rates.clear();
        for (const ScreenMode &m : s->isVirtual() ? QList<ScreenMode>() : s->modes)
            if (m.size == s->now.size && !m_rates.contains(m.refresh))
                m_rates << m.refresh;
        for (int hertz : s->isVirtual() ? Displays::virtualRates() : QList<int>())
            m_rates << hertz * 1000;
        if (!m_rates.contains(s->now.refresh))
            m_rates << s->now.refresh;
        std::sort(m_rates.begin(), m_rates.end());
        QStringList texts;
        for (int r : std::as_const(m_rates))
            texts << DisplayFacts::rateText(r, r % 1000 ? 3 : 0);
        m_rate->setItems(texts, int(m_rates.indexOf(s->now.refresh)));
        for (QWidget *w : std::initializer_list<QWidget *>{m_rateHead, m_rateText, m_rate})
            w->setVisible(s->now.refresh > 0);
    }

    QString m_screen;
    QList<int> m_rates;
    Text *m_choose, *m_about, *m_rateHead, *m_rateText;
    Combo *m_which, *m_rate;
    DisplayFacts *m_facts;
};
} // namespace

Page *newDisplayPage() { return new DisplayPage; }
Page *newAdvancedDisplayPage() { return new AdvancedDisplayPage; }

#include "display.moc"

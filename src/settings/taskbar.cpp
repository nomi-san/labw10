// SPDX-License-Identifier: GPL-2.0-or-later
// Where the taskbar is, what it shows on several screens, and which icons are next to the clock
#include "common/battery.h"
#include "page.h"
#include "pages.h"
#include "store.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QGuiApplication>
#include <QScreen>
#include <QSignalBlocker>

namespace {

const auto shell = QStringLiteral("org.labw10.Shell");

class TaskbarPage : public Page
{
    Q_OBJECT
public:
    TaskbarPage()
    {
        toggle(tr("Automatically hide the taskbar"), QStringLiteral("taskbar/autoHide"), false, 5);
        toggle(tr("Use small taskbar buttons"), QStringLiteral("taskbar/smallButtons"), false, 10);
        choice(tr("Taskbar location on screen"), 280, QStringLiteral("taskbar/position"), QStringLiteral("bottom"),
               {{QStringLiteral("left"), tr("Left")}, {QStringLiteral("top"), tr("Top")}, {QStringLiteral("right"), tr("Right")}, {QStringLiteral("bottom"), tr("Bottom")}});
        heading(tr("Notification area"), 31);
        link(tr("Select which icons appear on the taskbar"), QStringLiteral("taskbar-icons"), 20);
        link(tr("Turn system icons on or off"), QStringLiteral("taskbar-system"), 20);

        m_several << heading(tr("Multiple displays"), 39);
        m_every = toggle(tr("Show taskbar on all displays"), QStringLiteral("taskbar/everyScreen"), true, 20);
        m_buttons = choice(tr("Show taskbar buttons on"), column, QStringLiteral("taskbar/buttons"), QStringLiteral("all"),
                           {{QStringLiteral("all"), tr("All taskbars")}, {QStringLiteral("mainAndOpen"), tr("Main taskbar and taskbar where window is open")},
                            {QStringLiteral("open"), tr("Taskbar where window is open")}});
        m_several << m_every << m_buttons;
        connect(m_every, &QCheckBox::toggled, m_buttons, &QWidget::setEnabled);
        connect(Store::instance(), &Store::changed, this, [this] { m_buttons->setEnabled(m_every->isChecked()); });
        m_buttons->setEnabled(m_every->isChecked());
        connect(qGuiApp, &QGuiApplication::screenAdded, this, &TaskbarPage::countScreens);
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, &TaskbarPage::countScreens, Qt::QueuedConnection);
        countScreens();
    }

private:
    Combo *choice(const QString &title, int width, const QString &key, const QString &fallback, const QList<std::pair<QString, QString>> &values)
    {
        auto *c = add(new Combo(title, width), 10);
        QStringList names;
        for (const auto &v : values)
            names << v.second;
        c->setItems(names, 0);
        const auto show = [c, key, fallback, values] {
            const QString now = Store::get(key, fallback).toString();
            for (int i = 0; i < values.size(); ++i)
                if (values[i].first == now)
                    c->setCurrent(i);
        };
        show();
        connect(Store::instance(), &Store::changed, c, show);
        connect(c, &Combo::chosen, c, [key, values](int i) { Store::set(key, values[i].first); });
        return c;
    }

    void countScreens()
    {
        for (QWidget *w : std::as_const(m_several))
            w->setVisible(QGuiApplication::screens().size() > 1);
    }

    QList<QWidget *> m_several; // what matters only with several screens
    Toggle *m_every;
    Combo *m_buttons;
};

// The programs that have an icon next to the clock now. The shell knows them.
class TrayIconsPage : public Page
{
    Q_OBJECT
public:
    TrayIconsPage()
    {
        m_all = toggle(tr("Always show all icons in the notification area"), QStringLiteral("tray/showAll"), true, 20);
        m_none = add(new Text(tr("No program with an icon is running."), Text::Grey), 10);
        m_none->hide();
        connect(Store::instance(), &Store::changed, this, &TrayIconsPage::refresh);
        connect(m_all, &QCheckBox::toggled, this, &TrayIconsPage::refresh);
        QDBusConnection::sessionBus().connect(shell, QStringLiteral("/Shell"), shell, QStringLiteral("trayChanged"), this, SLOT(ask()));
        ask();
    }

private Q_SLOTS:
    void ask()
    {
        QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("TrayIcons"));
        m << qRound(16 * devicePixelRatioF());
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            const QDBusPendingReply<QVariantList> all = *w;
            w->deleteLater();
            if (all.isError())
                return;
            QList<QVariantMap> icons;
            QStringList ids;
            for (const QVariant &v : all.value()) {
                icons << qdbus_cast<QVariantMap>(v);
                ids << icons.last().value(QStringLiteral("id")).toString();
            }
            if (std::exchange(m_ids, ids) != ids) {
                for (IconToggle *t : std::exchange(m_rows, {}))
                    remove(t);
                for (int i = 0; i < icons.size(); ++i)
                    m_rows << row(icons[i].value(QStringLiteral("name")).toString(), ids[i], i ? 20 : 10);
            }
            for (int i = 0; i < icons.size(); ++i) {
                QPixmap picture;
                picture.loadFromData(icons[i].value(QStringLiteral("icon")).toByteArray(), "PNG");
                const QString text = icons[i].value(QStringLiteral("text")).toString();
                m_rows[i]->setIcon(picture, text.isEmpty() ? m_rows[i]->text() : text);
            }
            m_none->setVisible(icons.isEmpty());
            refresh();
        });
    }

private:
    static inline const QString key = QStringLiteral("tray/shown");

    IconToggle *row(const QString &name, const QString &id, int above)
    {
        auto *t = add(new IconToggle(name), above);
        connect(t, &QCheckBox::toggled, t, [id](bool on) {
            QStringList shown = Store::list(key);
            shown.removeAll(id);
            if (on)
                shown << id;
            Store::set(key, shown);
        });
        t->show();
        return t;
    }

    void refresh()
    {
        const QStringList shown = Store::list(key);
        for (int i = 0; i < m_rows.size(); ++i) {
            const QSignalBlocker quiet(m_rows[i]);
            m_rows[i]->setChecked(shown.contains(m_ids[i]));
            m_rows[i]->setEnabled(!m_all->isChecked());
            m_rows[i]->update();
        }
    }

    Toggle *m_all;
    Text *m_none;
    QStringList m_ids;
    QList<IconToggle *> m_rows;
};

class SystemIconsPage : public Page
{
public:
    SystemIconsPage()
    {
        entry(TaskbarPage::tr("Clock"), "tray/clock", QStringLiteral("clock"), 16);
        entry(TaskbarPage::tr("Volume"), "tray/volume", QStringLiteral("volume-3"), 16);
        entry(TaskbarPage::tr("Network"), "tray/network", QStringLiteral("globe"), 14);
        if (Battery::instance()->present())
            entry(TaskbarPage::tr("Power"), "tray/power", QStringLiteral("battery-charging-9"), 18);
        if (!QDir(QStringLiteral("/sys/class/bluetooth")).isEmpty())
            entry(TaskbarPage::tr("Bluetooth"), "tray/bluetooth", QStringLiteral("bluetooth"), 16);
        entry(TaskbarPage::tr("Action Center"), "tray/actionCenter", QStringLiteral("notes"), 18);
    }

private:
    void entry(const QString &name, const char *id, const QString &symbol, int size)
    {
        const QString key = QLatin1StringView(id);
        auto *t = add(new IconToggle(name), 20);
        t->setSymbol(symbol, size);
        const auto show = [t, key] {
            const QSignalBlocker quiet(t);
            t->setChecked(Store::isOn(key, true));
            t->update();
        };
        show();
        connect(t, &QCheckBox::toggled, t, [key](bool on) { Store::set(key, on); });
        connect(Store::instance(), &Store::changed, t, show);
    }
};

} // namespace

Page *newTaskbarPage() { return new TaskbarPage; }
Page *newTrayIconsPage() { return new TrayIconsPage; }
Page *newSystemIconsPage() { return new SystemIconsPage; }

#include "taskbar.moc"

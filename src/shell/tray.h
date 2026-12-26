// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"
#include <QDBusContext>
#include <QIcon>
#include <QPointer>
#include <QVariantMap>
#include <QWidget>
#include <functional>

class DBusMenuImporter;
class QMenu;

// The tray icon of another program (StatusNotifierItem).
class TrayItem : public QObject
{
    Q_OBJECT
public:
    TrayItem(const QString &service, const QString &path, QObject *parent);

    QString service, path;
    QString id, title; // the id is the same every time the program runs
    QIcon icon;
    QString tip;
    bool passive = false, attention = false, ready = false;
    bool visible() const { return ready && !passive; }
    bool onTaskbar() const; // and not behind the arrow
    bool menuOnly() const { return m_itemIsMenu || m_noActivate; }

    void activate(const QPoint &pos);
    void middleClick(const QPoint &pos);
    void scroll(int delta);
    // Asks the program for its menu, and then lets "open" show it. Some programs show it themselves: they get the corner,
    // a place in the window of w.
    void showMenu(QWidget *w, const QPoint &corner, std::function<void(QMenu *)> open);
    QMenu *menu() const;

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();

private:
    void call(const QString &method, const QVariantList &args);
    bool m_itemIsMenu = false, m_noActivate = false;
    QString m_program;
    QString m_menuPath;
    QPointer<DBusMenuImporter> m_menu;
};

// Programs announce their icons here.
class Tray : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ registered SCRIPTABLE true)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hostRegistered SCRIPTABLE true)
    Q_PROPERTY(int ProtocolVersion READ protocol SCRIPTABLE true)
public:
    static Tray *instance();
    bool start();
    const QList<TrayItem *> &items() const { return m_items; }

    QVariantList list(int size) const; // of the icons, for the Settings app: id, name, text, icon (as PNG)

    QStringList registered() const;
    bool hostRegistered() const { return true; }
    int protocol() const { return 0; }

public Q_SLOTS:
    Q_SCRIPTABLE void RegisterStatusNotifierItem(const QString &service);
    Q_SCRIPTABLE void RegisterStatusNotifierHost(const QString &) {}

Q_SIGNALS:
    Q_SCRIPTABLE void StatusNotifierItemRegistered(const QString &service);
    Q_SCRIPTABLE void StatusNotifierItemUnregistered(const QString &service);
    Q_SCRIPTABLE void StatusNotifierHostRegistered();
    void changed();

private:
    void remove(const QString &service);
    QList<TrayItem *> m_items;
    class QDBusServiceWatcher *m_watcher = nullptr;
};

// The icons next to the clock: other programs, Bluetooth, battery, network and volume. In an upright taskbar they are in columns.
class TrayArea : public QWidget
{
    Q_OBJECT
public:
    explicit TrayArea(QWidget *bar);

Q_SIGNALS:
    void resized();

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
    void wheelEvent(QWheelEvent *) override;
    bool event(QEvent *) override;

private:
    enum Kind { Chevron, Program, BluetoothIcon, BatteryIcon, NetworkIcon, VolumeIcon };
    struct Cell { Kind kind; QPointer<TrayItem> item; };
    void rebuild();
    QRect rectOf(int i) const;
    int at(const QPoint &p) const;
    QList<Cell> m_cells;
    int m_hover = -1;
    Notches m_notches;
};

// The small popup behind the arrow, with the icons that are not shown in the taskbar
class TrayOverflow : public QWidget
{
    Q_OBJECT
public:
    TrayOverflow();
    QSize sizeHint() const override;
    static QList<TrayItem *> hiddenItems();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    bool event(QEvent *) override;

private:
    QPoint m_mouse{-1, -1};
};

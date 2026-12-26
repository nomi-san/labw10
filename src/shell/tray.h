// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDBusContext>
#include <QIcon>
#include <QPointer>
#include <QVariantMap>
#include <QWidget>

class DBusMenuImporter;
class QMenu;

// The tray icon of another program (StatusNotifierItem).
class TrayItem : public QObject
{
    Q_OBJECT
public:
    TrayItem(const QString &service, const QString &path, QObject *parent);

    QString service, path;
    QIcon icon;
    QString tip;
    bool passive = false, attention = false, ready = false;
    bool menuOnly() const { return m_itemIsMenu || m_noActivate; }

    void activate(const QPoint &pos);
    void middleClick(const QPoint &pos);
    void scroll(int delta);
    // Opens the program's menu with its bottom left corner at x, y in the window of w.
    void showMenu(QWidget *w, int x, int y = 0);
    QMenu *menu() const;

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void refresh();

private:
    void call(const QString &method, const QVariantList &args);
    bool m_itemIsMenu = false, m_noActivate = false;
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

// The icons next to the clock: other programs, battery, network and volume
class TrayArea : public QWidget
{
    Q_OBJECT
public:
    explicit TrayArea(QWidget *bar);

Q_SIGNALS:
    void resized();

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
    void wheelEvent(QWheelEvent *) override;
    bool event(QEvent *) override;

private:
    enum Kind { Chevron, Program, BluetoothIcon, BatteryIcon, NetworkIcon, VolumeIcon };
    struct Cell { Kind kind; QPointer<TrayItem> item; };
    void rebuild();
    int at(int x) const;
    QList<Cell> m_cells;
    int m_hover = -1;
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

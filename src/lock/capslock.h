// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>

struct wl_keyboard;

// Whether Caps Lock is on. Qt has no function for that, so this listens to the keyboard itself.
class CapsLock : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    ~CapsLock() override;
    bool isOn() const { return m_on; }
    void listen(); // does nothing if it listens already or if there is no keyboard yet

Q_SIGNALS:
    void changed();

private:
    wl_keyboard *m_keyboard = nullptr;
    bool m_on = false;
};

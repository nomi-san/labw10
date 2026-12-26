// SPDX-License-Identifier: GPL-2.0-or-later
// The settings file. The shell watches the same file, so what is written here applies at once.
#pragma once
#include <QObject>
#include <QStringList>
#include <QVariant>

class Store : public QObject
{
    Q_OBJECT
public:
    static Store *instance();
    static QVariant get(const QString &key, const QVariant &fallback = {});
    static bool isOn(const QString &key, bool fallback) { return get(key, fallback).toBool(); }
    static QStringList list(const QString &key);
    static void set(const QString &key, const QVariant &value);

Q_SIGNALS:
    void changed(); // here, by the shell or in a text editor

private:
    Store();
};

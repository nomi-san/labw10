// SPDX-License-Identifier: GPL-2.0-or-later
// What polkit wants to know, as labw10-polkit passes it on
#pragma once
#include <QByteArray>
#include <QList>
#include <QString>

struct Question {
    QString action, message;
    QByteArray cookie;  // names this question
    QList<uint> users;  // one of them has to type a password
    int askingProcess = 0;  // wants something
    int servingProcess = 0; // would do it, such as pkexec

    static Question read(const QByteArray &data); // names and values, with a zero byte after each

    QString asker() const; // the name of the program that wants something, if it is known
    QString text() const;

private:
    QStringList rootCommand(QString *user) const;
};

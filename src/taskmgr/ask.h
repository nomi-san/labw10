// SPDX-License-Identifier: GPL-2.0-or-later
// Questions, messages and things that need the password
#pragma once
#include <QString>
#include <functional>

class QObject;
class QWidget;

namespace Ask {

// A question in the style of Windows: a blue line of text, an explanation, and two buttons
bool sure(QWidget *window, const QString &question, const QString &why, const QString &yes);

// That something did not work, such as "Unable to change priority"
void failed(QWidget *window, const QString &what, const QString &why = {});

// Runs a command as root, after Linux has asked for the password. It needs its full path, because another program could put
// something else with the same name into a folder of the user. If the password is not given, nothing is called. The owner must live
// until the command has ended.
void asRoot(QObject *owner, const QStringList &command, std::function<void(bool worked)> then);

// Opens the browser with a search for the name of a program or service.
void online(const QString &words);

} // namespace Ask

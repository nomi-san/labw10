// SPDX-License-Identifier: GPL-2.0-or-later
// Small questions and messages in the words of Windows
#pragma once
#include <QString>

class QWidget;

namespace Messages {

// Yes or No. A headline is blue and larger, and without one there is a warning sign.
bool ask(const QString &title, const QString &headline, const QString &text);
// That something did not work
void tell(const QString &title, const QString &text, QWidget *over = nullptr);
// Whether a shortcut that leads to nothing shall be deleted
bool deleteLost(const QString &item);
QString reason(int error); // of the system, such as EACCES
QString shown(const QString &text); // without letters that hide something, such as the ones that turn the direction of the text

} // namespace Messages

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>

namespace Renaming {

// Gives a file another name, after the questions that Windows asks, and says why if it does not work. back: for Undo, which does not ask
// about the name.
void rename(const QByteArray &file, const QString &name, bool back = false);

} // namespace Renaming

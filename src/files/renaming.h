// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QString>

namespace Renaming {

// Gives a file another name, after the questions that Windows asks, and says why if it does not work.
void rename(const QByteArray &file, const QString &name);

} // namespace Renaming

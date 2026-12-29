// SPDX-License-Identifier: GPL-2.0-or-later
// The last snips. The shell keeps them in memory, and this asks it for them.
#pragma once
#include <QByteArray>
#include <QList>
#include <functional>

namespace Snips {

QList<uint> numbers(); // the newest one last
QByteArray read(uint number); // as PNG, or nothing. In a thread, because it can still be in the making.
// The shell learns at once that there is a newer state, and a program that pastes waits for it. "png" runs in a thread.
void change(uint number, const std::function<QByteArray()> &png);
void finish(); // waits until the shell has everything

} // namespace Snips

// SPDX-License-Identifier: GPL-2.0-or-later
// Adds and removes displays that exist only in memory, for the Settings app and for scripts, and brings them back after signing in.
#pragma once
#include <QString>
#include <functional>

namespace VirtualDisplays {

using Done = std::function<void(bool)>; // once the display is there or gone. false: it did not work

void start(); // those that were there the last time
// wish: such as "1920x1080@60". What is left out comes from the last time, and what is not allowed becomes the closest that is. If all of
// them are there already, one without a picture of its own gets one, and otherwise the last one changes.
void add(const QString &wish, const Done &done);
void remove(const QString &name, const Done &done); // without a name the one that came last

} // namespace VirtualDisplays

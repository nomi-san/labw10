// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
class QString;

namespace FileManager {
void show(const QString &file);       // opens its folder and selects it
void properties(const QString &file); // opens the window with its properties
} // namespace FileManager

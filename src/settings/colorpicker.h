// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QColor>
#include <QWidget>

#include <functional>

// The window behind "Custom color". done is called with the colour that was chosen, and not at all after Cancel.
// preview: show how the colour looks with text
void askForColor(QWidget *window, const QString &title, const QColor &now, bool preview, std::function<void(const QColor &)> done);

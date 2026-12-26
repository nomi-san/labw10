// SPDX-License-Identifier: GPL-2.0-or-later
// Takes the frame that labwc draws around a window away and gives it back, while the window is shown.
// Qt::FramelessWindowHint is no help here: after it, Qt never asks for that frame again.
#pragma once

class QWindow;

namespace Frame {
void take(QWindow *window);
void giveBack();
}

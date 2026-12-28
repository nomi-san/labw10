// SPDX-License-Identifier: GPL-2.0-or-later
// Which motions and shadows the user wants: Settings > Ease of Access > Visual effects
#pragma once

namespace Effects {

// Motion and Shadow are the main switches, the others the boxes below them. What belongs to none of the boxes asks for Motion alone.
enum Effect { Motion, Windows, Popups, Taskbar, Menus, Controls, Shadow, WindowShadow, MenuShadow, PointerShadow, IconShadow };

bool on(Effect effect);
inline int time(Effect motion, int ms) { return on(motion) ? ms : 0; } // for animations, which are over at once then

} // namespace Effects

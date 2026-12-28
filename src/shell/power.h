// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// What the start menu's account and power buttons do.
namespace Power {
void lock();
void signOut();
void sleep();
void sleepUnasked(); // nobody is there who could type a password
void restart();
void shutDown();
bool canSleep();
// Locks the screen before the computer goes to sleep, for example when the lid is closed, and when logind asks for it.
void watchSleep();
} // namespace Power

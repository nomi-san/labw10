// SPDX-License-Identifier: GPL-2.0-only
#pragma once

// What the start menu's account and power buttons do.
namespace Power {
void lock();
void signOut();
void sleep();
void restart();
void shutDown();
bool canSleep();
} // namespace Power

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// The exit code for the right password. It is not 0, so that nothing can be mistaken for it, such as a PAM module that ends the
// process by itself.
constexpr int rightPassword = 77;

// Reads a password from the standard input and asks PAM whether it is this user's. Returns the exit code. Messages from PAM,
// such as "The account is locked", go to the standard output, one per line.
int checkPassword();

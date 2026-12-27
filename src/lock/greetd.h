// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Only for the login screen. Reads a password from the standard input and signs this user in with greetd, the service that
// started the login screen. Returns rightPassword if that worked: the desktop starts as soon as the login screen has ended.
// Messages go to the standard output, one per line. desktop is the id of a Desktop, or empty for labw10.
int signIn(const char *user, const char *desktop);

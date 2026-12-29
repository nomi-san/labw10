// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

class QString;

// Makes labwc run the actions of the window rule with this identifier in rc.xml. It has no other way to ask it for them. For that, a
// window opens that nobody sees and that is gone right after.
void runLabwcRule(const QString &identifier);

// SPDX-License-Identifier: GPL-2.0-or-later
// What the desktop of a user leaves for the login screen, which runs as another user and cannot look into home folders.
#pragma once
#include <QString>

namespace Labw10 {

// The folder of one user. The installer makes it, and it belongs to that user. LABW10_LOGIN overrides where it is, for tests.
inline QString loginFolder(const QString &user) { return qEnvironmentVariable("LABW10_LOGIN", QStringLiteral("/var/lib/labw10/login")) + u'/' + user; }

} // namespace Labw10

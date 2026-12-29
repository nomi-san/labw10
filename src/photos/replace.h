// SPDX-License-Identifier: GPL-2.0-or-later
// New content for a file. The old one stays until the new one is on the drive, so a power cut does not destroy a photo.
#pragma once
#include <QByteArray>

// Returns 0 or the error of the system. The permissions stay, and so does what other programs have noted about the file, such as
// ratings. A link stays a link, and the file behind it changes.
int replaceFile(const QByteArray &file, const QByteArray &content);

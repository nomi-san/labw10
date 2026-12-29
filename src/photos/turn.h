// SPDX-License-Identifier: GPL-2.0-or-later
// Turns the picture in a file, and only where nothing of it gets lost. In JPEG and TIFF files only the note about the direction changes,
// and the picture itself stays as it is, byte by byte. PNG and BMP files are saved again.
#pragma once
#include <QByteArray>
#include <QImage>

namespace Turn {

inline constexpr int Cannot = -1; // Something would get lost, or the file is not understood.
// steps: of 90 degrees, clockwise. Returns 0, an error of the system, or Cannot. Then the file is as it was before.
int turn(const QByteArray &file, int steps);

// The note in the beginning of a JPEG file, from 1 to 8, see the Exif standard. Qt does not find all of them.
int direction(const QByteArray &jpeg);
QImage upright(const QImage &picture, int direction);

// The changed version of a photo gets the notes of the photo, such as when it was taken. The new one is upright. The small picture in the
// notes would show the old state, so it is left out.
QByteArray withNotes(const QByteArray &jpeg, const QByteArray &photo);

} // namespace Turn

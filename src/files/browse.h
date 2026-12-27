// SPDX-License-Identifier: GPL-2.0-or-later
// "Browse for Files or Folders", because Qt's own window can only pick one or the other
#pragma once
#include <QString>

class QWidget;

QString browseForFilesOrFolders(QWidget *parent, const QString &what); // empty if nothing was chosen

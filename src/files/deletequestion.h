// SPDX-License-Identifier: GPL-2.0-or-later
// "Are you sure you want to permanently delete this file?"
#pragma once
#include <QByteArray>
#include <QDialog>

class DeleteQuestion : public QDialog
{
    Q_OBJECT
public:
    explicit DeleteQuestion(const QList<QByteArray> &files);
};

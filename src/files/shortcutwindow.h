// SPDX-License-Identifier: GPL-2.0-or-later
// The properties of a shortcut
#pragma once
#include "common/runnable.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

class ShortcutWindow : public QDialog
{
    Q_OBJECT
public:
    explicit ShortcutWindow(const QByteArray &file);
    void accept() override;

private:
    bool apply();
    void changed();
    void showTarget();
    void showIcon();
    QByteArray targetFile() const; // the file, or the program of the command

    QByteArray m_file;
    Runnable m_runnable;
    bool m_link; // to a file or a folder, and not a .desktop file
    QString m_type, m_iconName;
    QLabel *m_icon, *m_kind, *m_place;
    QLineEdit *m_name, *m_target, *m_folder = nullptr, *m_comment = nullptr;
    QComboBox *m_run = nullptr;
    QPushButton *m_apply;
};

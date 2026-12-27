// SPDX-License-Identifier: GPL-2.0-or-later
// "Create Shortcut", which asks for the target and then for the name
#pragma once
#include "common/shortcut.h"

#include <QDialog>

class QAbstractButton;
class QLabel;
class QLineEdit;
class QPushButton;

class Wizard : public QDialog
{
    Q_OBJECT
public:
    explicit Wizard(const QByteArray &folder);
    const QByteArray &made() const { return m_made; } // the name of the new file

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void turnTo(int page);
    void next();
    void check();

    const QByteArray m_folder;
    QByteArray m_made;
    Shortcut m_target;
    int m_page = 0;
    QAbstractButton *m_back;
    QLabel *m_heading, *m_text, *m_label, *m_hint;
    QLineEdit *m_place, *m_name;
    QPushButton *m_browse, *m_next, *m_cancel;
};

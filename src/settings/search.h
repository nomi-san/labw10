// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/controls.h"

struct PageInfo;

// "Find a setting", with the results below while typing
class SearchBox : public Field
{
    Q_OBJECT
public:
    explicit SearchBox(QWidget *parent = nullptr);

Q_SIGNALS:
    void found(const QString &page, const QString &entry);

protected:
    void keyPressEvent(QKeyEvent *) override;
    void focusOutEvent(QFocusEvent *) override;
    void hideEvent(QHideEvent *) override;

private:
    void look();
    class Results *m_results;
};

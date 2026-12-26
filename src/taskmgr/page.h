// SPDX-License-Identifier: GPL-2.0-or-later
// One tab of Task Manager, or its small view.
#pragma once
#include <QWidget>
#include <functional>

class QMenu;

class Page : public QWidget
{
    Q_OBJECT
public:
    // A button at the bottom right, such as "End task". The text has a & before the letter for the keyboard.
    struct Action {
        QString text;
        bool enabled;
        std::function<void()> run;
    };

    using QWidget::QWidget;
    virtual QList<Action> actions() const { return {}; }
    // Adds the entries of the View menu that belong to this page.
    virtual void fillViewMenu(QMenu *) {}

Q_SIGNALS:
    void actionsChanged();
};

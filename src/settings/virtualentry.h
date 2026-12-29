// SPDX-License-Identifier: GPL-2.0-or-later
// A virtual display in the list of the Display page. A click on it shows the button that removes it.
#pragma once
#include "common/controls.h"

class VirtualEntry : public QAbstractButton
{
    Q_OBJECT
public:
    explicit VirtualEntry(QWidget *parent = nullptr);
    void show(const QString &name, const QString &about);
    QSize sizeHint() const override { return {448, isChecked() ? 120 : 60}; }

Q_SIGNALS:
    void removed();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    QString m_about;
    Button *m_remove;
};

// Asks for a size that is not in the list.
void askForSize(QWidget *window, const QSize &now, std::function<void(QSize)> done);

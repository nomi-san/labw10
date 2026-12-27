// SPDX-License-Identifier: GPL-2.0-or-later
// The small desktop at the top of the Background and Colors pages, and the small lock screen
#pragma once
#include "common/backdrop.h"

#include <QPixmap>
#include <QWidget>

class DesktopPreview : public QWidget
{
    Q_OBJECT
public:
    explicit DesktopPreview(bool withWindow);
    QSize sizeHint() const override;
    void show(const Backdrop::Scene &scene);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    const bool m_withWindow;
    Backdrop::Scene m_scene;
    QPixmap m_picture; // the last one, until the new one is ready
    bool m_new = false;
};

class LockPreview : public QWidget
{
    Q_OBJECT
public:
    LockPreview();
    QSize sizeHint() const override { return {412, 232}; }
    void show(const QString &file);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString m_file;
    QPixmap m_picture; // as above
    bool m_new = false;
};

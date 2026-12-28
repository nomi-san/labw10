// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "common/scroll.h"
#include <PulseAudioQt/Sink>
#include <QPointer>
#include <QWidget>

// The default output device: PipeWire, through its PulseAudio interface.
class Audio : public QObject
{
    Q_OBJECT
public:
    static Audio *instance();

    PulseAudioQt::Sink *output() const { return m_sink; }
    int percent() const;
    bool muted() const;
    bool isPlaying() const; // any program
    void setPercent(int percent);
    void setMuted(bool on);
    QString icon() const; // name for Look::shellIcon()

Q_SIGNALS:
    void changed();

private:
    Audio();
    void pick();
    QPointer<PulseAudioQt::Sink> m_sink;
};

// The volume popup
class VolumePanel : public QWidget
{
    Q_OBJECT
public:
    VolumePanel();
    QSize sizeHint() const override;
    void reset() { m_list = false; updateGeometry(); }

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override { m_drag = false; }
    void leaveEvent(QEvent *) override { m_mouse = {-1, -1}; update(); }
    void wheelEvent(QWheelEvent *) override;

private:
    QList<PulseAudioQt::Sink *> devices() const;
    int listHeight() const;
    void slideTo(int x);
    bool m_list = false, m_drag = false;
    QPoint m_mouse{-1, -1};
    Notches m_notches;
};

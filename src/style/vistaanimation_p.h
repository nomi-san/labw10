// Copyright (C) 2016 The Qt Company Ltd.
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
//
// Taken from Qt 6.8.2, like vistastyle.cpp.
#pragma once
#include <private/qstyleanimation_p.h>
#include <QtWidgets/private/qwindowsstyle_p.h>

class QWindowsVistaAnimation : public QBlendStyleAnimation
{
    Q_OBJECT
public:
    QWindowsVistaAnimation(Type type, QObject *target) : QBlendStyleAnimation(type, target) { }

    void paint(QPainter *painter, const QStyleOption *option) { painter->drawImage(option->rect, currentImage()); }
};

// Handles state transition animations
class QWindowsVistaTransition : public QWindowsVistaAnimation
{
    Q_OBJECT
public:
    QWindowsVistaTransition(QObject *target) : QWindowsVistaAnimation(Transition, target) {}
};

// Handles pulse animations (default buttons)
class QWindowsVistaPulse : public QWindowsVistaAnimation
{
    Q_OBJECT
public:
    QWindowsVistaPulse(QObject *target) : QWindowsVistaAnimation(Pulse, target) {}
};

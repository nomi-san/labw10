// SPDX-License-Identifier: GPL-2.0-or-later
// Puts pictures into the clipboard. Unlike QClipboard, this needs no window that is in use, and a slow program that pastes does not
// hold up the shell.
#pragma once
#include <QByteArray>
#include <QObject>
#include <functional>

struct ext_data_control_device_v1;
struct ext_data_control_manager_v1;
struct ext_data_control_source_v1;

class Clipboard : public QObject
{
public:
    static Clipboard *instance();

    // Each time somebody pastes, "png" is called in another thread. So it may wait, and it can give a newer picture than before.
    void offer(std::function<QByteArray()> png);
    // The same picture has changed. Other programs learn of that only if one of them has read the older state, because some keep what
    // they got and would paste it again. If something else was copied meanwhile, the picture comes on top again.
    void change(std::function<QByteArray()> png);

private:
    Clipboard();
    friend struct ClipboardEvents;
    ext_data_control_manager_v1 *m_manager = nullptr;
    ext_data_control_device_v1 *m_device = nullptr;
    ext_data_control_source_v1 *m_source = nullptr;
    std::function<QByteArray()> m_png;
    bool m_read = false;
};

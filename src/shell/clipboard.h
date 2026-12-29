// SPDX-License-Identifier: GPL-2.0-or-later
// The clipboard. It tells what was copied, puts something there, and keeps the last copy when its program is closed. Unlike QClipboard,
// this needs no window that is in use, and a slow program does not hold up the shell.
#pragma once
#include "copy.h"

#include <QByteArrayList>
#include <QObject>
#include <memory>

struct ext_data_control_device_v1;
struct ext_data_control_manager_v1;
struct ext_data_control_offer_v1;
struct wl_event_queue;

class Clipboard : public QObject
{
    Q_OBJECT
public:
    static Clipboard *instance();

    static constexpr qsizetype most = 50 << 20; // A larger copy is not kept.

    // As if a program had copied it. If it is a snip that is there already, only its newest state counts. Other programs learn of that
    // only if one of them has read the older one, because some keep what they got and would paste it again.
    void copy(const Copy &copy);
    // Puts something there that was copied before.
    void offer(const Copy &copy);
    // For a middle click, and for old terminals
    void offerMarked(const QByteArray &text);
    void clear();

    bool isEmpty() const { return m_empty; }
    const Copy &last() const { return m_last; } // nothing if it is secret, too large or not there yet

Q_SIGNALS:
    void copied(const Copy &copy);
    void emptyChanged();

private:
    Clipboard();
    friend struct ClipboardEvents;
    struct Own;
    void selected(ext_data_control_offer_v1 *offer);
    void read(ext_data_control_offer_v1 *offer);
    void arrived(int run, const Copy &copy);
    void bringBack();

    ext_data_control_manager_v1 *m_manager = nullptr;
    ext_data_control_device_v1 *m_device = nullptr;
    wl_event_queue *m_queue = nullptr;
    QByteArrayList m_kinds; // of what is offered now
    std::shared_ptr<Own> m_own; // what is there from us
    Copy m_last;
    int m_run = 0; // counts what others have copied
    int m_from = 0; // the program that was in use then
    bool m_empty = true, m_gone = false; // Its program has ended while it was read.
};

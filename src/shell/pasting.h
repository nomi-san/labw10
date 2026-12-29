// SPDX-License-Identifier: GPL-2.0-or-later
// What Win+V needs from the program in use: where its text cursor is, and that it pastes.
#pragma once
#include <QList>
#include <QRect>
#include <functional>

class QByteArray;
class Toplevel;
struct labw10_text_cursor_v1;
struct zwp_virtual_keyboard_manager_v1;
struct zwp_virtual_keyboard_v1;

class Pasting
{
public:
    static Pasting *instance();

    // Calls back once, with the place in the layout of all screens. It is null if no text is being entered, or if the program does not
    // tell. Ask before a window of the shell takes the keyboard. With patch 0040 for labwc.
    void findCursor(std::function<void(const QRect &)> answer);
    // Presses the keys that paste there. The window needs to have the keyboard. The text is what is in the clipboard, if it is one.
    void press(const Toplevel *window, const QByteArray &text);

private:
    Pasting();
    friend struct PastingEvents;
    void found(QRect at);
    void press(uint modifiers, uint key);

    labw10_text_cursor_v1 *m_cursor = nullptr;
    zwp_virtual_keyboard_manager_v1 *m_manager = nullptr;
    zwp_virtual_keyboard_v1 *m_keyboard = nullptr;
    QList<std::function<void(const QRect &)>> m_waiting;
};

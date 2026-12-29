// SPDX-License-Identifier: GPL-2.0-or-later
// A picture that is being changed: what was drawn on it, cut off and turned. Every step can be taken back, because the original stays.
#pragma once
#include "stroke.h"

#include <QImage>
#include <QRect>

class Sheet
{
public:
    explicit Sheet(const QImage &original);

    const QImage &picture() const { return m_picture; } // as it is now
    const QList<Stroke> &strokes() const { return now().strokes; }

    void draw(const Stroke &stroke);
    void erase(qsizetype stroke);
    void clear();
    void cut(const QRect &part, int turns); // The part belongs to the picture after it was turned by this many quarters.

    bool canUndo() const { return m_at > 0; }
    bool canRedo() const { return m_at + 1 < m_states.size(); }
    void undo();
    void redo();

    bool isChanged() const { return m_saved != m_at && !(now() == m_states.value(m_saved)); } // since the last call of setSaved()
    int onlyTurned() const { return now().part == m_states.first().part && now().strokes.isEmpty() ? now().turns : 0; } // by so many quarters
    bool isOriginal() const { return now() == m_states.first(); }
    void setSaved() { m_saved = m_at; }

    // Without the pictures it needs only little memory. They have to come back before anything else.
    void putAway() { m_original = m_base = m_picture = {}; }
    void takeOut(const QImage &original);

private:
    struct State {
        QRect part;     // of the original
        int turns = 0;  // by 90 degrees, after that
        QList<Stroke> strokes; // in the picture that results
        bool operator==(const State &o) const;
    };
    const State &now() const { return m_states[m_at]; }
    void add(const State &state);
    void make(); // the picture
    QImage m_original, m_base, m_picture; // base: without the strokes
    QRect m_basePart;
    int m_baseTurns = 0;
    QList<State> m_states;
    qsizetype m_at = 0, m_saved = 0;
};

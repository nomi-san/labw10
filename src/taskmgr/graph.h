// SPDX-License-Identifier: GPL-2.0-or-later
// One graph with a frame, a grid that moves along with time, and lines with a tinted area below them
#pragma once
#include <QColor>
#include <QList>
#include <QString>

class QPainter;
class QRect;

struct GraphColors {
    QColor edge, grid, line, fill, second, mark; // second: for a dashed line, such as what is written to a disk
};

struct Graph {
    struct Line {
        QList<double> values; // the newest one last
        QColor color, fill;
        bool dashed = false;
    };
    QList<Line> lines;
    double most = 100; // at the upper edge
    double mark = 0;   // a marked height with a text, 0: none
    QString markText;
    int round = 0;     // of the newest value

    void paint(QPainter &p, const QRect &r, const GraphColors &c) const;
};

namespace Ui {
extern const GraphColors processorGraph, memoryGraph, diskGraph, networkGraph;
}

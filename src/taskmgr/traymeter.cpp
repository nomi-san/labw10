// SPDX-License-Identifier: GPL-2.0-or-later
#include "traymeter.h"
#include "machine.h"
#include "processes.h"

#include <QPainter>
#include <QtMath>

static constexpr int levels = 11;

// Point by point as in Windows 10, where each level is a picture of 16 x 16
static QPixmap picture(int level, int size)
{
    QPixmap px(size, size);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.scale(size / 16.0, size / 16.0);
    const QColor grey(0x808080), dark(0, 0, 0, 84), light(96, 96, 96, 136);
    for (int y = 2; y < 13 - level; ++y)
        for (int x = 3; x < 13; ++x)
            p.fillRect(QRect(x, y, 1, 1), x % 2 && y % 2 == 0 ? dark : light);
    p.fillRect(QRect(3, 13 - level, 10, level), QColor(0x57c0ff));
    p.fillRect(QRect(2, 1, 11, 1), grey);
    p.fillRect(QRect(2, 1, 1, 13), grey);
    p.fillRect(QRect(13, 1, 1, 13), Qt::white);
    p.fillRect(QRect(3, 13, 11, 1), Qt::white);
    return px;
}

TrayMeter::TrayMeter(QAction *onTop, QObject *parent) : QSystemTrayIcon(parent)
{
    m_menu.setDefaultAction(m_menu.addAction(tr("&Restore"), this, &TrayMeter::restoreWanted));
    m_menu.addAction(tr("&Close"), this, &TrayMeter::closeWanted);
    m_menu.addSeparator();
    m_menu.addAction(onTop);
    setContextMenu(&m_menu);
    connect(this, &QSystemTrayIcon::activated, this, [this](ActivationReason r) {
        if (r == Trigger || r == DoubleClick)
            Q_EMIT restoreWanted();
    });
    connect(Processes::instance(), &Processes::changed, this, &TrayMeter::refresh);
    refresh();
}

void TrayMeter::refresh()
{
    const Machine &m = *Machine::instance();
    const double cpu = m.processor().use.last(), memory = 100.0 * double(m.memory().used()) / double(qMax(quint64(1), m.memory().total));
    if (const int level = qBound(0, qCeil(cpu * levels / 100 - 0.05), levels); level != std::exchange(m_level, level)) {
        QIcon i;
        for (int size : {16, 20, 24, 32, 48})
            i.addPixmap(picture(level, size));
        setIcon(i);
    }
    setToolTip(tr("CPU %1%\nMemory %2%\nDisk %3%\nNetwork %4%").arg(qRound(cpu)).arg(qRound(memory)).arg(qRound(m.diskActive())).arg(qRound(m.networkUse())));
}

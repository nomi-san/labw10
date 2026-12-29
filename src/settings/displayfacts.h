// SPDX-License-Identifier: GPL-2.0-or-later
// A screen with its symbol, its name and a table of everything that is known about it
#pragma once
#include "common/outputs.h"

#include <QWidget>

class DisplayFacts : public QWidget
{
    Q_OBJECT
public:
    static QString sizeText(const QSize &size); // "1920 × 1080"
    static QString rateText(int refresh, int digits); // "59.940 Hz"

    void show(const ScreenInfo &screen, int number);
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(nullptr, width); }
    QSize sizeHint() const override { return {448, heightForWidth(448)}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString place() const;
    int arrange(QPainter *p, int width) const; // without a painter it only measures
    void update();
    QString m_name, m_card;
    int m_number = 0;
    bool m_virtual = false;
    QList<std::pair<QString, QString>> m_lines;
    QHash<QString, QString> m_cards; // the names of the graphics cards
};

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QList>
#include <QWidget>

class Link;
class QPushButton;
class SearchBox;

// "Linux Settings": the search and the categories, in columns or, in a narrow window, as a list
class StartPage : public QWidget
{
    Q_OBJECT
public:
    explicit StartPage(QWidget *parent);
    void setNarrow(bool on);

Q_SIGNALS:
    void open(const QString &page);
    void found(const QString &page, const QString &entry);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    SearchBox *m_search;
    QList<class Tile *> m_tiles;
    Link *m_activate;
    bool m_narrow = false;
};

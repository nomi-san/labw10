// SPDX-License-Identifier: GPL-2.0-or-later
// One page of settings: entries below each other, in the places Windows gives them. Links to other pages and to help stand next to
// them in a wide window, and below them in a narrow one.
#pragma once
#include "common/controls.h"

struct PageInfo;

class Page : public QWidget
{
    Q_OBJECT
public:
    static constexpr int column = 448; // the widest entry, except for pictures

    explicit Page(QWidget *parent = nullptr);

    // Puts an entry below the last one. The room above it differs, so every page names it.
    template<class W> W *add(W *entry, int above, int widest = column)
    {
        insert(entry, above, widest);
        return entry;
    }
    Text *heading(const QString &text, int above) { return add(new Text(text, Text::Heading), above); }
    // A switch or a box for a setting of the settings file
    Toggle *toggle(const QString &title, const QString &key, bool fallback, int above);
    Check *check(const QString &text, const QString &key, bool fallback, int above);
    Link *link(const QString &text, const QString &page, int above);

    // The first link of a group brings the title of the group. Those of one group have to follow each other.
    enum Group { Related, Help };
    Link *aside(Group group, const QString &text);
    void addLinks(const PageInfo &info); // from the list of pages, and the way to more help

    void setAbove(QWidget *entry, int above);
    void remove(QWidget *entry); // and deletes it
    void setEdge(int left); // from the left edge of the window or of the sidebar
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(width, false); }
    QSize sizeHint() const override { return {column + 2 * m_edge, heightForWidth(column + 2 * m_edge)}; }

    // Shows the entry with this title and gives it the focus, for the search
    void reveal(const QString &title);

Q_SIGNALS:
    void open(const QString &page);

protected:
    bool event(QEvent *) override;
    void resizeEvent(QResizeEvent *) override { arrange(width(), true); }

private:
    struct Entry { QWidget *widget; int above, widest; };
    void insert(QWidget *w, int above, int widest);
    static int stack(const QList<Entry> &all, QPoint corner, int room, bool apply);
    static void follow(QCheckBox *box, const QString &key, bool fallback);
    int arrange(int width, bool apply) const;
    QList<Entry> m_entries, m_links;
    Group m_group = Related; // of the last link
    int m_edge = 24;
};

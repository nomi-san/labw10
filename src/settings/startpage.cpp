// SPDX-License-Identifier: GPL-2.0-or-later
#include "startpage.h"
#include "pages.h"
#include "search.h"
#include "store.h"
#include "common/ui.h"

#include <QPainter>

class Tile : public QPushButton
{
    Q_OBJECT
public:
    Tile(const Category &c, QWidget *parent) : QPushButton(c.title, parent), m_category(c)
    {
        setAttribute(Qt::WA_Hover);
        setAccessibleDescription(c.about);
        setShortcut({}); // the & in "Update & Security" is none
    }
    bool narrow = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isDown() || underMouse())
            p.fillRect(rect(), Ui::ink(isDown() ? 20 : 10));
        const int size = narrow ? 24 : 30, x = narrow ? 52 : 65, y = narrow ? 13 : 15;
        p.drawPixmap(narrow ? 16 : 15, narrow ? 20 : 15, Labw10::symbol(m_category.symbol, size, Ui::accent(), devicePixelRatioF()));
        p.setPen(Ui::ink(100));
        p.setFont(Ui::font(Ui::body));
        Ui::line(p, QPointF(x, y), m_category.title);
        p.setPen(Ui::ink(60));
        Ui::paragraph(&p, Ui::small, QRect(x, y + 21, width() - x - 15, 48), m_category.about, 3);
    }

private:
    Category m_category;
};

StartPage::StartPage(QWidget *parent) : QWidget(parent), m_search(new SearchBox(this)), m_activate(new Link(tr("Linux isn’t activated. Activate Linux now."), this))
{
    connect(m_search, &SearchBox::found, this, &StartPage::found);
    for (const Category &c : categories()) {
        const PageInfo *first = nullptr;
        for (const PageInfo &p : pages())
            if (!first && p.category == c.id)
                first = &p;
        if (!first)
            continue;
        auto *t = new Tile(c, this);
        connect(t, &QPushButton::clicked, this, [this, id = first->id] { Q_EMIT open(id); });
        m_tiles << t;
    }
    connect(m_activate, &QPushButton::clicked, this, [this] { Q_EMIT open(QStringLiteral("activation")); });
    const auto watermark = [this] {
        const QString w = Store::get(QStringLiteral("watermark"), QStringLiteral("off")).toString();
        m_activate->setVisible(w == u"linux" || w == u"windows");
    };
    connect(Store::instance(), &Store::changed, this, watermark);
    watermark();
}

void StartPage::setNarrow(bool on)
{
    m_narrow = on;
    for (Tile *t : std::as_const(m_tiles))
        t->narrow = on;
    resizeEvent(nullptr);
    update();
}

void StartPage::resizeEvent(QResizeEvent *)
{
    if (m_narrow) {
        m_search->setGeometry(16, 52, width() - 32, 32);
        for (int i = 0; i < m_tiles.size(); ++i)
            m_tiles[i]->setGeometry(0, 124 + i * 64, width(), 64);
    } else {
        m_search->setGeometry((width() - 336) / 2, 122, 336, 32);
        const int columns = qBound(1, width() / 270, qMin(5, int(m_tiles.size()))), left = (width() - columns * 270) / 2 + 10;
        for (int i = 0; i < m_tiles.size(); ++i)
            m_tiles[i]->setGeometry(left + i % columns * 270, 204 + i / columns * 105, 250, 85);
    }
    const QSize link = m_activate->sizeHint();
    m_activate->setGeometry((width() - link.width()) / 2, height() - link.height() - 24, link.width(), link.height());
}

void StartPage::paintEvent(QPaintEvent *)
{
    if (m_narrow)
        return;
    QPainter p(this);
    const QFont f = Ui::font(24, QFont::Light);
    p.setPen(Ui::ink(100));
    Ui::headline(p, f, QPointF((width() - Ui::widthOf(f, tr("Linux Settings"))) / 2, 55), tr("Linux Settings"));
}

#include "startpage.moc"

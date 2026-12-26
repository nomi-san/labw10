// SPDX-License-Identifier: GPL-2.0-or-later
// The font of the desktop. Every font on the computer has a tile with a sample, as in Windows.
#include "page.h"
#include "pages.h"
#include "store.h"
#include "common/ui.h"

#include <QFontDatabase>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace {
class FontGrid : public QWidget
{
    Q_OBJECT
public:
    static constexpr int tileWidth = 178, tileHeight = 200;

    FontGrid()
    {
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setProperty("noRing", true); // the tile in use has a frame of its own
        setAccessibleName(tr("Fonts"));
        QSizePolicy s = sizePolicy();
        s.setHeightForWidth(true);
        setSizePolicy(s);
        filter({});
    }

    void filter(const QString &words)
    {
        m_fonts.clear();
        for (const QString &full : QFontDatabase::families(QFontDatabase::Latin)) {
            const QString f = full.section(QStringLiteral(" ["), 0, 0); // the name of the maker, if a font is there twice
            if (!m_fonts.contains(f) && f.contains(words, Qt::CaseInsensitive) && !QFontDatabase::isPrivateFamily(full) && QFontDatabase::isSmoothlyScalable(full)
                && !QFontDatabase::writingSystems(full).contains(QFontDatabase::Symbol) && !f.endsWith(u" Light") && !f.endsWith(u" Semilight")
                && !f.endsWith(u" Semibold") && !f.endsWith(u" Black"))
                m_fonts << f;
        }
        // the two fonts that were made for this look come first
        for (const QString &f : {QStringLiteral("Segoe UI"), QStringLiteral("Selawik")})
            if (m_fonts.removeOne(f))
                m_fonts.prepend(f);
        updateGeometry();
        update();
    }

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return int((m_fonts.size() + columns(w) - 1) / columns(w)) * tileHeight; }
    QSize sizeHint() const override { return {3 * tileWidth, heightForWidth(3 * tileWidth)}; }

protected:
    void paintEvent(QPaintEvent *e) override
    {
        QPainter p(this);
        const QString used = Labw10::fontName();
        for (int i = 0; i < m_fonts.size(); ++i) {
            const QRect r = tile(i);
            if (!r.intersects(e->rect()))
                continue;
            if (i == m_hover)
                p.fillRect(r, Ui::ink(m_down ? 20 : 10));
            QFont f(m_fonts[i]);
            f.setPixelSize(20);
            f.setStyleStrategy(QFont::NoSubpixelAntialias);
            p.setPen(Ui::ink(100));
            p.setFont(f);
            p.drawText(r.adjusted(8, 10, -8, -60), Qt::TextWordWrap, tr("The quick brown fox jumps over the lazy dog"));
            p.setPen(Ui::accent());
            p.setFont(Ui::font(Ui::body));
            Ui::line(p, r.topLeft() + QPointF(8, 132), QFontMetrics(p.font()).elidedText(m_fonts[i], Qt::ElideRight, r.width() - 16));
            const int faces = int(QFontDatabase::styles(m_fonts[i]).size());
            p.setPen(Ui::ink(60));
            Ui::line(p, r.topLeft() + QPointF(8, 152), faces == 1 ? tr("1 font face") : tr("%1 font faces").arg(faces));
            if (m_fonts[i].compare(used, Qt::CaseInsensitive) == 0) {
                p.setPen(QPen(Ui::accent(), 2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
                p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
                const QRect corner(r.right() - 21, r.y(), 22, 22);
                p.fillRect(corner, Ui::accent());
                p.drawPixmap(corner.topLeft() + QPoint(5, 5), Labw10::symbol(QStringLiteral("check"), 12, Qt::white, devicePixelRatioF()));
            }
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (const int i = at(e->position().toPoint()); std::exchange(m_hover, i) != i)
            update();
    }
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
    void mousePressEvent(QMouseEvent *e) override { m_down = e->button() == Qt::LeftButton; update(); }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (const int i = at(e->position().toPoint()); std::exchange(m_down, false) && i >= 0 && i == m_hover)
            Store::set(QStringLiteral("font"), m_fonts[i]);
        update();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        const int now = qMax(0, int(m_fonts.indexOf(Labw10::fontName()))), c = columns(width());
        const int step = e->key() == Qt::Key_Right ? 1 : e->key() == Qt::Key_Left ? -1 : e->key() == Qt::Key_Down ? c : e->key() == Qt::Key_Up ? -c : 0;
        if (!step)
            return QWidget::keyPressEvent(e);
        if (now + step >= 0 && now + step < m_fonts.size())
            Store::set(QStringLiteral("font"), m_fonts[now + step]);
    }

private:
    static int columns(int w) { return qMax(1, w / tileWidth); }
    QRect tile(int i) const { return {i % columns(width()) * tileWidth, i / columns(width()) * tileHeight, tileWidth - 6, tileHeight - 16}; }
    int at(const QPoint &p) const
    {
        for (int i = 0; i < m_fonts.size(); ++i)
            if (tile(i).contains(p))
                return i;
        return -1;
    }
    QStringList m_fonts;
    int m_hover = -1;
    bool m_down = false;
};

class FontsPage : public Page
{
    Q_OBJECT
public:
    FontsPage()
    {
        heading(tr("Desktop font"), 2);
        add(new Text(tr("The font you choose here is used for the taskbar, menus and window titles at once. Apps use it when you open them the next time.")), 20);
        heading(tr("Available fonts"), 43);
        auto *search = add(new Field(tr("Type here to search."), QStringLiteral("search")), 20);
        auto *grid = add(new FontGrid, 20, 3 * FontGrid::tileWidth);
        connect(search, &QLineEdit::textChanged, grid, &FontGrid::filter);
        connect(Store::instance(), &Store::changed, grid, qOverload<>(&QWidget::update));
    }
};
} // namespace

Page *newFontsPage() { return new FontsPage; }

#include "fonts.moc"

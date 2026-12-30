// SPDX-License-Identifier: GPL-2.0-or-later
#include "search.h"
#include "common/apps.h"
#include "common/data.h"
#include "flyout.h"
#include "look.h"
#include "searchbox.h"
#include "shell.h"
#include "start.h"
#include "tasklist.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QToolTip>

static constexpr int fullWidth = 640, fullHeight = 520, boxHeight = 40, leftWidth = 300, headerHeight = 34, bestHeight = 58, rowHeight = 36, arrowWidth = 49;

SearchPanel::SearchPanel() : m_input(new QLineEdit(this)), m_box(new SearchBox({fullWidth, boxHeight}, this))
{
    setMouseTracking(true);
    m_box->setFocusPolicy(Qt::NoFocus);
    m_box->hide();
    m_input->setGeometry(0, 0, 1, 1); // only there to receive the keyboard
    m_input->setFrame(false);
    m_input->setStyleSheet(QStringLiteral("background: transparent; color: transparent"));
    m_input->installEventFilter(this);
    setFocusProxy(m_input);
    connect(m_input, &QLineEdit::textChanged, this, [this](const QString &t) {
        Shell::instance()->setSearchText(t);
        refresh();
    });
    connect(m_input, &QLineEdit::cursorPositionChanged, Shell::instance(), &Shell::searchTextChanged);
    connect(m_input, &QLineEdit::selectionChanged, Shell::instance(), &Shell::searchTextChanged);
    connect(m_input, &QLineEdit::returnPressed, this, [this] { run(0); });
    connect(Apps::instance(), &Apps::changed, this, &SearchPanel::refresh);
    refresh();
}

QSize SearchPanel::sizeHint() const { return {fullWidth, fullHeight + (m_box->isHidden() ? 0 : boxHeight)}; }
int SearchPanel::top() const { return m_box->isHidden() || Look::dock.edge == Look::Edge::Bottom ? 0 : boxHeight; }

void SearchPanel::reset(bool ownBox)
{
    m_box->setVisible(ownBox);
    m_box->move(0, top() ? 0 : fullHeight);
    updateGeometry();
    m_input->setFocus();
    refresh();
}

void SearchPanel::refresh()
{
    m_results = m_input->text().trimmed().isEmpty() ? Apps::instance()->mostUsed(8) : Apps::instance()->search(m_input->text(), 11);
    select(0);
}

void SearchPanel::select(int i)
{
    m_selected = i;
    m_entries.clear();
    if (const App *a = m_results.value(i)) {
        const auto close = [](auto f) { return [f] { Flyout::dismissAll(); f(); }; };
        m_entries.append({QStringLiteral("run"), tr("Open"), close([a] { Apps::launch(a); })});
        const QString id = a->id;
        const bool start = TileArea::instance() && TileArea::instance()->isPinned(id), bar = TaskList::isPinned(id);
        m_entries.append({start ? QStringLiteral("unpin") : QStringLiteral("pin"), start ? tr("Unpin from Start") : tr("Pin to Start"),
                          [this, id, start] { TileArea::instance()->setPinned(id, !start); select(m_selected); }});
        m_entries.append({bar ? QStringLiteral("unpin") : QStringLiteral("pin"), bar ? tr("Unpin from taskbar") : tr("Pin to taskbar"),
                          [this, id, bar] { TaskList::setPinned(id, !bar); select(m_selected); }});
        for (const App::Action &act : a->actions)
            m_entries.append({QString(), act.name, close([a, act] { Apps::launchAction(a, act); })});
    }
    update();
}

// From a copy, because closing the search empties its text, and that fills the lists with other programs.
void SearchPanel::run(int entry)
{
    if (const auto action = m_entries.value(entry).action)
        action();
}

QRect SearchPanel::resultRect(int i) const
{
    const bool searching = !m_input->text().trimmed().isEmpty();
    if (!searching)
        return {0, top() + headerHeight + i * rowHeight + 8, leftWidth, rowHeight};
    return i == 0 ? QRect(0, top() + headerHeight + 8, leftWidth, bestHeight)
                  : QRect(0, top() + headerHeight * 2 + bestHeight + 12 + (i - 1) * rowHeight, leftWidth, rowHeight);
}

QRect SearchPanel::arrowRect(int i) const { return resultRect(i).adjusted(leftWidth - 1 - arrowWidth, 1, -1, -1); }
QRect SearchPanel::entryRect(int i) const { return {leftWidth, top() + 206 + i * rowHeight, width() - leftWidth, rowHeight}; }

int SearchPanel::at(const QPoint &p) const
{
    for (int i = 0; i < m_results.size(); ++i)
        if (resultRect(i).contains(p))
            return i != m_selected && p.x() >= arrowRect(i).x() ? 500 + i : i;
    for (int i = 0; i < m_entries.size(); ++i)
        if (entryRect(i).contains(p))
            return 1000 + i;
    return -1;
}

void SearchPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const qreal dpr = devicePixelRatioF();
    p.fillRect(rect(), Look::searchPanel);
    p.fillRect(leftWidth, 0, width() - leftWidth, height(), QColor(0x2b, 0x2b, 0x2b));
    const QFont normal = Labw10::uiFont(), bold = Labw10::uiFont(9, QFont::DemiBold);
    const bool searching = !m_input->text().trimmed().isEmpty();
    const int top = this->top();

    p.setPen(Qt::white);
    p.setFont(bold);
    const auto heading = [&](int y, const QString &t) { Look::text(p, QRect(16, top + y, leftWidth - 16, headerHeight), Qt::AlignLeft, t); };
    if (m_results.isEmpty()) {
        heading(8, searching ? tr("No apps found") : tr("Type to search for apps"));
        return;
    }
    heading(6, searching ? tr("Best match") : tr("Top apps"));
    if (searching && m_results.size() > 1)
        heading(headerHeight + bestHeight + 10, tr("Apps"));

    for (int i = 0; i < m_results.size(); ++i) {
        const App *a = m_results[i];
        const QRect r = resultRect(i);
        if (r.bottom() > top + fullHeight)
            break;
        // As in Windows, the part under the pointer is lighter than the rest, with a line between them. The chosen one has no arrow.
        const bool chosen = i == m_selected, onArrow = m_hover == 500 + i, hovered = !chosen && (onArrow || m_hover == i);
        const QRect arrow = arrowRect(i);
        const QColor light(0xff, 0xff, 0xff, 0x33);
        if (chosen || hovered)
            p.fillRect(r, light);
        if (hovered) {
            p.fillRect(onArrow ? arrow : arrow.adjusted(1 - arrow.x(), 0, -arrowWidth, 0), light);
            p.fillRect(arrow.x(), arrow.y(), 1, arrow.height(), Qt::black);
        }
        if (!chosen)
            p.drawPixmap(arrow.x() + 19, r.y() + (r.height() - 12) / 2, Labw10::symbol(QStringLiteral("chevron-right-bold"), 12, QColor(0xff, 0xff, 0xff, 0xcc), dpr));
        const bool best = searching && i == 0;
        const int size = best ? 32 : 24;
        p.drawPixmap(16, r.y() + (r.height() - size) / 2, Look::pixmap(Look::appIcon(a->icon), size, dpr));
        p.setPen(Qt::white);
        p.setFont(best ? bold : normal);
        const QRect text = r.adjusted(size + 28, best ? -18 : -1, -arrowWidth - 9, -1);
        Look::text(p, text, Qt::AlignLeft, p.fontMetrics().elidedText(a->name, Qt::ElideRight, text.width()));
        if (best) {
            p.setFont(normal);
            p.setPen(Look::dim);
            Look::text(p, text.translated(0, 18), Qt::AlignLeft, tr("App"));
        }
    }

    const App *a = m_results.value(m_selected);
    if (!a)
        return;
    const QRect right(leftWidth, 0, width() - leftWidth, 190);
    p.drawPixmap(right.center().x() - 32, top + 34, Look::pixmap(Look::appIcon(a->icon), 64, dpr));
    p.setPen(Qt::white);
    p.setFont(Labw10::uiFont(13));
    Look::text(p, QRect(right.x() + 16, top + 108, right.width() - 32, 21), Qt::AlignHCenter, p.fontMetrics().elidedText(a->name, Qt::ElideRight, right.width() - 32));
    p.setFont(normal);
    p.setPen(Look::dim);
    Look::text(p, QRect(right.x() + 16, top + 136, right.width() - 32, 15), Qt::AlignHCenter,
               p.fontMetrics().elidedText(a->generic.isEmpty() ? tr("App") : a->generic, Qt::ElideRight, right.width() - 32));
    p.fillRect(leftWidth + 24, top + 190, right.width() - 48, 1, Look::flyoutLine);
    for (int i = 0; i < m_entries.size(); ++i) {
        const QRect r = entryRect(i);
        if (m_hover == 1000 + i)
            p.fillRect(r, QColor(0x41, 0x41, 0x41));
        if (!m_entries[i].symbol.isEmpty())
            p.drawPixmap(r.x() + 24, r.y() + 10, Labw10::symbol(m_entries[i].symbol, 16, Qt::white, dpr));
        p.setPen(Qt::white);
        Look::text(p, r.adjusted(54, -1, -8, -1), Qt::AlignLeft, p.fontMetrics().elidedText(m_entries[i].text, Qt::ElideRight, r.width() - 62));
    }
}

void SearchPanel::mouseMoveEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    if (std::exchange(m_hover, i) != i)
        update();
}

void SearchPanel::mousePressEvent(QMouseEvent *e)
{
    const int i = at(e->position().toPoint());
    if (e->button() == Qt::RightButton) {
        if (i >= 0 && i < 1000) // look at it first
            select(i % 500);
    } else if (i >= 1000) {
        run(i - 1000);
    } else if (i >= 500) {
        select(i - 500);
    } else if (i >= 0) {
        select(i);
        run(0); // "Open"
    }
}

bool SearchPanel::event(QEvent *e)
{
    if (e->type() != QEvent::ToolTip)
        return QWidget::event(e);
    const auto *h = static_cast<QHelpEvent *>(e);
    if (const int i = at(h->pos()) - 500; i >= 0 && i < m_results.size())
        QToolTip::showText(h->globalPos(), tr("See more information"), this, arrowRect(i));
    else
        QToolTip::hideText();
    return true;
}

bool SearchPanel::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_input && e->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(e)->key();
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            if (!m_results.isEmpty())
                select(qBound(0, m_selected + (key == Qt::Key_Down ? 1 : -1), int(m_results.size()) - 1));
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

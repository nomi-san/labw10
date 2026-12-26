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

static constexpr int fullWidth = 640, fullHeight = 520, boxHeight = 40, leftWidth = 300, headerHeight = 34, bestHeight = 58, rowHeight = 36;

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
    connect(m_input, &QLineEdit::returnPressed, this, [this] {
        if (!m_entries.isEmpty())
            m_entries.first().action();
    });
    connect(Apps::instance(), &Apps::changed, this, &SearchPanel::refresh);
    refresh();
}

QSize SearchPanel::sizeHint() const { return {fullWidth, fullHeight + (m_box->isHidden() ? 0 : boxHeight)}; }
int SearchPanel::top() const { return m_box->isHidden() || Look::dock.edge == Look::Edge::Bottom ? 0 : boxHeight; }

void SearchPanel::reset(const QString &text, bool ownBox)
{
    m_box->setVisible(ownBox);
    m_box->move(0, top() ? 0 : fullHeight);
    updateGeometry();
    m_input->setText(text);
    m_input->setFocus();
    refresh();
}

void SearchPanel::append(const QString &text) { m_input->insert(text); }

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

QRect SearchPanel::resultRect(int i) const
{
    const bool searching = !m_input->text().trimmed().isEmpty();
    if (!searching)
        return {0, top() + headerHeight + i * rowHeight + 8, leftWidth, rowHeight};
    return i == 0 ? QRect(0, top() + headerHeight + 8, leftWidth, bestHeight)
                  : QRect(0, top() + headerHeight * 2 + bestHeight + 12 + (i - 1) * rowHeight, leftWidth, rowHeight);
}

QRect SearchPanel::entryRect(int i) const { return {leftWidth, top() + 206 + i * rowHeight, width() - leftWidth, rowHeight}; }

int SearchPanel::at(const QPoint &p) const
{
    for (int i = 0; i < m_results.size(); ++i)
        if (resultRect(i).contains(p))
            return i;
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
        if (i == m_selected || i == m_hover)
            p.fillRect(r, Look::over(Look::searchPanel, i == m_selected ? 0x30 : 0x1c));
        const bool best = searching && i == 0;
        const int size = best ? 32 : 24;
        p.drawPixmap(16, r.y() + (r.height() - size) / 2, Look::pixmap(Look::appIcon(a->icon), size, dpr));
        p.setPen(Qt::white);
        p.setFont(best ? bold : normal);
        const QRect text = r.adjusted(size + 28, best ? -18 : -1, -8, -1);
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
    if (i >= 1000) {
        m_entries[i - 1000].action();
    } else if (i >= 0) {
        if (e->button() == Qt::RightButton) { // look at it first
            select(i);
            return;
        }
        Flyout::dismissAll();
        Apps::launch(m_results[i]);
    }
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

// SPDX-License-Identifier: GPL-2.0-or-later
#include "searchbox.h"
#include "common/data.h"
#include "look.h"
#include "shell.h"

#include <QApplication>
#include <QFile>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QStyleHints>

static constexpr int textLeft = 40;

// While nothing is typed there: the only text here that Windows smooths with colour
static QFont restingFont()
{
    QFont f = Labw10::uiFont();
    f.setPixelSize(15);
    f.setStyleStrategy(QFont::PreferDefault);
    return f;
}

SearchBox::SearchBox(const QSize &size, QWidget *parent) : QWidget(parent)
{
    setFixedSize(size);
    setCursor(Qt::IBeamCursor);
    setFocusPolicy(Qt::ClickFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    setAttribute(Qt::WA_Hover);
    m_blink.setInterval(QGuiApplication::styleHints()->cursorFlashTime() / 2);
    connect(&m_blink, &QTimer::timeout, this, [this] { m_caret = !m_caret; update(); });
    connect(Shell::instance(), &Shell::searchTextChanged, this, &SearchBox::blink);
    connect(Shell::instance(), &Shell::openStateChanged, this, &SearchBox::blink);
    connect(qApp, &QApplication::focusChanged, this, &SearchBox::blink);
    // The panel that opens gives the pointer its normal shape again.
    connect(qApp, &QGuiApplication::focusWindowChanged, this, [this] {
        if (underMouse()) {
            unsetCursor();
            setCursor(Qt::IBeamCursor);
        }
    });
}

bool SearchBox::isOpen() const { return Shell::instance()->isOpen(Shell::Search, screen()); }
bool SearchBox::isActive() const { return isOpen() || Shell::instance()->isOpen(Shell::Start, screen()); }

// The caret can be seen right after a change, and blinks from then on.
void SearchBox::blink()
{
    m_caret = true;
    isActive() && !isHidden() && m_blink.interval() > 0 ? m_blink.start() : m_blink.stop();
    update();
}

// In the start menu, the name of a group of tiles can have the caret instead.
static bool typingElsewhere()
{
    const auto *field = qobject_cast<const QLineEdit *>(QApplication::focusWidget());
    return field && field != Shell::instance()->searchInput();
}

// The "search highlights" picture, if there is one. taskbar/searchPicture can name another SVG file or be off.
QSvgRenderer &SearchBox::picture()
{
    const QString want = Labw10::settings().value(QStringLiteral("taskbar/searchPicture"), Labw10::dataPath(QStringLiteral("search-highlight.svg"))).toString();
    if (want != m_file) {
        m_file = want;
        m_picture.load(QFile::exists(want) ? want : QString());
    }
    return m_picture;
}

int SearchBox::xOf(int index) const { return qRound(QFontMetricsF(Look::fieldFont(15)).horizontalAdvance(Shell::instance()->searchText().left(index))); }

int SearchBox::indexAt(double x) const
{
    int i = 0;
    for (const int n = int(Shell::instance()->searchText().size()); i < n && (xOf(i) + xOf(i + 1)) / 2.0 < x - textLeft + m_shift; ++i) { }
    return i;
}

void SearchBox::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool active = isActive(), hot = underMouse(), caret = active && m_caret && !typingElsewhere();
    const QString typed = active ? Shell::instance()->searchText() : QString(); // not that of a search on another screen
    const int h = height(), caretHeight = 20, caretTop = (h - caretHeight) / 2, frame = active || hot ? 2 : 1;
    p.fillRect(rect(), active ? Labw10::accent() : hot ? Look::searchLineHot : Look::searchLine);
    p.fillRect(rect().adjusted(frame, frame, -frame, -frame), active || hot ? QColor(Qt::white) : Look::searchBox);
    // today's picture at the right end, until something is typed
    if (typed.isEmpty() && picture().isValid()) {
        p.setClipRect(rect().adjusted(frame, frame, -frame, -frame));
        picture().render(&p, QRectF(width() - 2 * h, 0, 2 * h, h));
        p.setClipping(false);
    }
    p.drawPixmap(12, (h - 16) / 2, Labw10::symbol(QStringLiteral("search"), 16, Qt::black, devicePixelRatioF()));
    p.setFont(active ? Look::fieldFont(15) : restingFont());
    p.setPen(active ? QColor(Qt::black) : Look::searchText);
    const QRect area(textLeft, 0, width() - 52, h + 1);
    if (typed.isEmpty()) {
        Look::text(p, area, Qt::AlignLeft, h < 40 ? tr("Search") : tr("Type here to search"), Look::Ink::Field);
        if (caret)
            p.fillRect(textLeft, caretTop, 1, caretHeight, Qt::black);
        return;
    }
    // A long text moves so that the caret stays visible.
    const QLineEdit *in = Shell::instance()->searchInput();
    const int at = xOf(in->cursorPosition());
    m_shift = qBound(qMax(0, at - area.width() + 1), m_shift, qMin(at, qMax(0, xOf(int(typed.size())) - area.width() + 1)));
    const QRect line = area.adjusted(-m_shift, 0, 0, 0);
    p.setClipRect(area);
    Look::text(p, line, Qt::AlignLeft, typed, Look::Ink::Field);
    if (in->hasSelectedText()) {
        const int from = xOf(in->selectionStart()), to = xOf(in->selectionEnd());
        const QRect marked = QRect(line.x() + from, (h - 20) / 2, to - from, 20) & area;
        p.fillRect(marked, Look::selection);
        p.setClipRect(marked);
        p.setPen(Qt::white);
        Look::text(p, line, Qt::AlignLeft, typed, Look::Ink::Field);
    } else if (caret) {
        p.fillRect(line.x() + at, caretTop, 1, caretHeight, Qt::black);
    }
}

void SearchBox::mousePressEvent(QMouseEvent *e)
{
    QLineEdit *in = Shell::instance()->searchInput();
    const int at = indexAt(e->position().x());
    if (e->button() == Qt::RightButton && isActive()) {
        if (at < in->selectionStart() || at > in->selectionEnd()) // -1 without a selection
            in->setCursorPosition(at);
        Shell::instance()->searchBoxMenu(e->globalPosition().toPoint());
    } else if (e->button() != Qt::LeftButton) {
        e->ignore(); // the menu of the taskbar
    } else if (!isOpen()) {
        Shell::instance()->toggle(Shell::Search, screen());
    } else if (m_doubleClick.isValid() && !m_doubleClick.hasExpired(QApplication::doubleClickInterval())) { // the third click
        in->selectAll();
    } else {
        m_anchor = !(e->modifiers() & Qt::ShiftModifier) ? at : !in->hasSelectedText() ? in->cursorPosition()
                 : in->cursorPosition() == in->selectionStart() ? in->selectionEnd() : in->selectionStart();
        in->setSelection(m_anchor, at - m_anchor);
    }
}

void SearchBox::mouseMoveEvent(QMouseEvent *e)
{
    if (m_anchor >= 0 && isOpen())
        Shell::instance()->searchInput()->setSelection(m_anchor, indexAt(e->position().x()) - m_anchor);
}

void SearchBox::mouseDoubleClickEvent(QMouseEvent *e) // selects the word
{
    if (e->button() != Qt::LeftButton || !isOpen())
        return;
    const QString t = Shell::instance()->searchText();
    int from = indexAt(e->position().x()), to = from;
    while (from > 0 && !t[from - 1].isSpace())
        --from;
    while (to < t.size() && !t[to].isSpace())
        ++to;
    Shell::instance()->searchInput()->setSelection(from, to - from);
    m_doubleClick.start();
}

// A click here gives the keyboard to the taskbar. What is typed still belongs to the search panel.
void SearchBox::keyPressEvent(QKeyEvent *e)
{
    if (isOpen())
        QCoreApplication::sendEvent(Shell::instance()->searchInput(), e);
    else if (!isActive() || !Shell::instance()->takeTyping(e))
        e->ignore();
}

void SearchBox::inputMethodEvent(QInputMethodEvent *e)
{
    if (isOpen())
        QCoreApplication::sendEvent(Shell::instance()->searchInput(), e);
}

QVariant SearchBox::inputMethodQuery(Qt::InputMethodQuery q) const
{
    return isOpen() ? Shell::instance()->searchInput()->inputMethodQuery(q) : QWidget::inputMethodQuery(q);
}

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

static constexpr int textLeft = 40;

static QFont textFont()
{
    QFont f = Labw10::uiFont();
    f.setPixelSize(15);
    f.setStyleStrategy(QFont::PreferDefault); // the only text here that Windows smooths with colour
    return f;
}

SearchBox::SearchBox(const QSize &size, QWidget *parent) : QWidget(parent)
{
    setFixedSize(size);
    setCursor(Qt::IBeamCursor);
    setFocusPolicy(Qt::ClickFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    connect(Shell::instance(), &Shell::searchTextChanged, this, qOverload<>(&QWidget::update));
    // The panel that opens gives the pointer its normal shape again.
    connect(qApp, &QGuiApplication::focusWindowChanged, this, [this] {
        if (underMouse()) {
            unsetCursor();
            setCursor(Qt::IBeamCursor);
        }
    });
}

bool SearchBox::isOpen() const { return Shell::instance()->isOpen(Shell::Search, screen()); }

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

int SearchBox::xOf(int index) const { return QFontMetrics(textFont()).horizontalAdvance(Shell::instance()->searchText().left(index)); }

int SearchBox::indexAt(double x) const
{
    int i = 0;
    for (const int n = int(Shell::instance()->searchText().size()); i < n && (xOf(i) + xOf(i + 1)) / 2.0 < x - textLeft + m_shift; ++i) { }
    return i;
}

void SearchBox::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QString typed = Shell::instance()->searchText();
    const bool open = isOpen();
    const int h = height(), caretTop = (h - 18) / 2;
    p.fillRect(rect(), Look::searchBox);
    for (const QRect &line : {QRect(0, 0, width(), 1), QRect(0, h - 1, width(), 1), QRect(0, 0, 1, h), QRect(width() - 1, 0, 1, h)})
        p.fillRect(line, open ? Labw10::accent() : Look::searchLine);
    // today's picture at the right end, until something is typed
    if (!open && typed.isEmpty() && picture().isValid()) {
        p.setClipRect(1, 1, width() - 2, h - 2);
        picture().render(&p, QRectF(width() - 2 * h, 0, 2 * h, h));
        p.setClipping(false);
    }
    p.drawPixmap(12, (h - 16) / 2, Labw10::symbol(QStringLiteral("search"), 16, Qt::black, devicePixelRatioF()));
    p.setFont(textFont());
    p.setPen(Look::searchText);
    const QRect area(textLeft, 0, width() - 52, h + 1);
    if (typed.isEmpty()) {
        Look::text(p, area, Qt::AlignLeft, h < 40 ? tr("Search") : tr("Type here to search"));
        if (open)
            p.fillRect(textLeft, caretTop, 1, 18, Look::searchText);
        return;
    }
    // A long text moves so that the caret stays visible.
    const QLineEdit *in = Shell::instance()->searchInput();
    const int caret = xOf(in->cursorPosition());
    m_shift = qBound(qMax(0, caret - area.width() + 1), m_shift, qMin(caret, qMax(0, xOf(int(typed.size())) - area.width() + 1)));
    const QRect line = area.adjusted(-m_shift, 0, 0, 0);
    p.setClipRect(area);
    Look::text(p, line, Qt::AlignLeft, typed);
    if (in->hasSelectedText()) {
        const int from = xOf(in->selectionStart()), to = xOf(in->selectionEnd());
        const QRect marked = QRect(line.x() + from, (h - 20) / 2, to - from, 20) & area;
        p.fillRect(marked, Look::selection);
        p.setClipRect(marked);
        p.setPen(Qt::white);
        Look::text(p, line, Qt::AlignLeft, typed);
    } else if (open) {
        p.fillRect(line.x() + caret, caretTop, 1, 18, Look::searchText);
    }
}

void SearchBox::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) {
        e->ignore();
    } else if (!isOpen()) {
        Shell::instance()->toggle(Shell::Search, screen());
    } else if (m_doubleClick.isValid() && !m_doubleClick.hasExpired(QApplication::doubleClickInterval())) { // the third click
        Shell::instance()->searchInput()->selectAll();
    } else {
        QLineEdit *in = Shell::instance()->searchInput();
        const int at = indexAt(e->position().x());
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
    else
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

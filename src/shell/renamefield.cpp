// SPDX-License-Identifier: GPL-2.0-or-later
#include "renamefield.h"
#include "common/data.h"
#include "look.h"

#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QScreen>
#include <QTextBlock>
#include <QTextEdit>
#include <QTextLayout>
#include <QtMath>

static constexpr int line = 15, sides = 6, pad = 2; // sides: room beside the text with the border, pad: of that inside the text field

namespace {
class NameEdit : public QTextEdit
{
public:
    using QTextEdit::QTextEdit;

protected:
    // A name is one line and has no slash.
    void insertFromMimeData(const QMimeData *d) override { insertPlainText(d->text().remove(u'/').simplified()); }
};
} // namespace

RenameField::RenameField(QWidget *view, const QString &name, qsizetype marked, const QRect &under)
    : QWidget(view, Qt::Popup | Qt::FramelessWindowHint), m_text(new NameEdit(this)), m_before(name)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    const QRect screen = view->screen()->geometry();
    setGeometry(QRect(under.x() - 2, under.y(), under.width() + 4, screen.bottom() + 1 - under.y()) & screen);
    m_under = under.translated(-pos());

    m_text->setFrameShape(QFrame::NoFrame);
    m_text->setAcceptRichText(false);
    m_text->setTabChangesFocus(false);
    m_text->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_text->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_text->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QFont f = Labw10::uiFont();
    f.setPixelSize(12);
    f.setStyleStrategy(QFont::PreferDefault);
    f.setHintingPreference(QFont::PreferFullHinting); // like the name below it
    m_text->setFont(f);
    QPalette p = m_text->palette();
    for (const auto &[role, color] : {std::pair(QPalette::Base, QColor(Qt::white)), std::pair(QPalette::Text, QColor(Qt::black)), std::pair(QPalette::Highlight, QColor(0x00, 0x78, 0xd7)),
                                      std::pair(QPalette::HighlightedText, QColor(Qt::white))})
        p.setColor(role, color);
    m_text->setPalette(p);
    m_text->document()->setDocumentMargin(pad);
    m_text->setPlainText(name);
    QTextCursor c = m_text->textCursor();
    c.select(QTextCursor::Document);
    QTextBlockFormat b;
    b.setAlignment(Qt::AlignHCenter);
    b.setLineHeight(line, QTextBlockFormat::FixedHeight);
    c.setBlockFormat(b);
    m_text->document()->clearUndoRedoStacks();
    c.setPosition(0);
    c.setPosition(int(marked), QTextCursor::KeepAnchor);
    m_text->setTextCursor(c);
    m_text->installEventFilter(this);
    connect(m_text, &QTextEdit::textChanged, this, &RenameField::fit);
    fit();
    setFocusProxy(m_text);
    show();
    m_text->setFocus();
}

void RenameField::fit()
{
    const int widest = m_under.width() + 4;
    QTextLayout l(m_text->toPlainText(), m_text->font());
    QTextOption o;
    o.setWrapMode(m_text->wordWrapMode());
    l.setTextOption(o);
    qreal wide = 0;
    int lines = 0;
    l.beginLayout();
    for (QTextLine t = l.createLine(); t.isValid(); t = l.createLine(), ++lines) {
        t.setLineWidth(widest - 2 - 2 * pad);
        wide = qMax(wide, t.naturalTextWidth());
    }
    l.endLayout();
    const int w = qMin(widest, qCeil(wide) + 2 * sides);
    const QRect box(m_under.x() + qFloor((m_under.width() + 2 - w) / 2.0), 0, w, qMin(height(), qMax(1, lines) * line + 4));
    if (box == m_box)
        return;
    m_box = box;
    m_text->setGeometry(m_box.adjusted(1, 1, -1, -1));
    setMask(m_box);
    update();
}

void RenameField::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    Look::clear(p, rect());
    p.fillRect(m_box, QColor(0x64, 0x64, 0x64));
    p.fillRect(m_box.adjusted(1, 1, -1, -1), Qt::white);
}

void RenameField::finish(bool keep, int next)
{
    if (std::exchange(m_done, true))
        return;
    const QString name = m_text->toPlainText().trimmed();
    hide();
    Q_EMIT ended(keep && name != m_before ? name : QString(), next);
    close();
}

// A click beside the field keeps the new name, and does what it does there otherwise.
void RenameField::mousePressEvent(QMouseEvent *e)
{
    if (m_box.contains(e->position().toPoint()))
        return;
    finish(true);
    Look::clickBelow(e->globalPosition().toPoint(), e->button(), e->modifiers());
}

void RenameField::closeEvent(QCloseEvent *e)
{
    finish(true); // another program was clicked
    QWidget::closeEvent(e);
}

bool RenameField::eventFilter(QObject *o, QEvent *e)
{
    if (o != m_text || (e->type() != QEvent::KeyPress && e->type() != QEvent::ShortcutOverride))
        return false;
    auto *k = static_cast<QKeyEvent *>(e);
    switch (k->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Escape:
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
    case Qt::Key_Slash:
        break;
    default:
        return false;
    }
    if (e->type() == QEvent::ShortcutOverride) {
        e->accept();
        return true;
    }
    if (k->key() == Qt::Key_Slash) { // the only letter that no name can have
        Look::tip(m_text, m_text->cursorRect().topLeft(), {}, tr("A file name can't contain the following character:\n    /"), true);
        return true;
    }
    finish(k->key() != Qt::Key_Escape, k->key() == Qt::Key_Tab ? 1 : k->key() == Qt::Key_Backtab ? -1 : 0);
    return true;
}

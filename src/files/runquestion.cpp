// SPDX-License-Identifier: GPL-2.0-or-later
#include "runquestion.h"
#include "common/apps.h"
#include "common/desktopfile.h"
#include "common/filetype.h"
#include "messages.h"

#include <QLabel>
#include <QMimeDatabase>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextDocument>

static constexpr int wide = 464, values = 142, room = 301;

RunQuestion::RunQuestion(const Runnable &what)
{
    using Messages::shown;
    const QString file = FileType::nameOf(what.file);
    const QMimeType type = QMimeDatabase().mimeTypeForName(what.type);
    setWindowTitle(tr("Open File - Security Warning"));
    auto *question = new QLabel(what.kind == Runnable::Place ? tr("Do you want to open this address?") : tr("Do you want to run this file?"), this);
    QFont bold = font();
    bold.setBold(true);
    question->setFont(bold);
    question->setGeometry(18, 19, 429, 16);

    QIcon icon;
    if (what.isStarter())
        icon = Apps::icon(what.icon);
    for (const QString &name : FileType::icons(type).split(u';') + QStringList{QStringLiteral("application-x-executable"), QStringLiteral("text-x-generic")})
        if (icon.isNull() && QIcon::hasThemeIcon(name))
            icon = QIcon::fromTheme(name);
    auto *picture = new QLabel(this);
    picture->setGeometry(18, 41, 32, 32);
    picture->setPixmap(icon.pixmap(QSize(32, 32), devicePixelRatio()));

    int y = row(41, tr("Name:"), what.isStarter() ? what.name : file);
    if (what.kind == Runnable::Place) {
        y = row(y, tr("Address:"), what.command);
    } else if (what.kind == Runnable::Starter) {
        QStringList command = DesktopFile::splitCommand(what.command);
        command.removeIf([](const QString &part) { return part.size() == 2 && part[0] == u'%'; }); // stands for files that are not passed
        y = row(y, tr("Command:"), command.join(u' '));
    }
    y = row(y, tr("Type:"), FileType::words(type, file));
    y = row(y, tr("From:"), QString::fromUtf8(what.file.left(qMax(qsizetype(1), what.file.lastIndexOf('/')))));

    y += 15;
    auto *cancel = new QPushButton(tr("Cancel"), this);
    auto *run = new QPushButton(what.kind == Runnable::Place ? tr("&Open") : tr("&Run"), this);
    cancel->setGeometry(352, y, 91, 26);
    if (what.kind == Runnable::Script) {
        auto *edit = new QPushButton(tr("&Edit"), this);
        edit->setGeometry(252, y, 91, 26);
        connect(edit, &QPushButton::clicked, this, [this] { done(Edit); });
        setTabOrder(run, edit);
        setTabOrder(edit, cancel);
        run->setGeometry(152, y, 91, 26);
    } else {
        run->setGeometry(252, y, 91, 26);
        setTabOrder(run, cancel);
    }
    connect(run, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    cancel->setDefault(true);
    cancel->setFocus();

    m_line = y + 54;
    auto *shield = new QLabel(this);
    shield->setGeometry(18, m_line + 25, 32, 32);
    shield->setPixmap(QIcon::fromTheme(QStringLiteral("security-medium"), QIcon::fromTheme(QStringLiteral("dialog-warning"))).pixmap(QSize(32, 32), devicePixelRatio()));
    auto *why = new QLabel(tr("While files from the Internet can be useful, this file can potentially harm your computer. If you do not trust the source, do not run it. You will be asked again only if the file changes."), this);
    why->setWordWrap(true);
    why->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    const int high = why->heightForWidth(375);
    why->setGeometry(70, m_line + 19, 375, high);
    setFixedSize(wide, m_line + 19 + high + 12);
}

// The text can be selected, and nothing of it is hidden: a long one wraps at any letter, and a very long one can be scrolled.
int RunQuestion::row(int y, const QString &label, const QString &text)
{
    auto *name = new QLabel(label, this);
    name->setAlignment(Qt::AlignRight | Qt::AlignTop);
    name->setGeometry(50, y, 82, 16);
    auto *value = new QPlainTextEdit(Messages::shown(text), this);
    value->setReadOnly(true);
    value->setFrameShape(QFrame::NoFrame);
    value->viewport()->setAutoFillBackground(false);
    value->document()->setDocumentMargin(0);
    value->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    value->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    value->setFocusPolicy(Qt::ClickFocus);
    value->setAccessibleName(label);
    const int line = fontMetrics().lineSpacing();
    const int lines = qMax(1, fontMetrics().boundingRect(QRect(0, 0, room, 1 << 20), Qt::TextWordWrap | Qt::TextWrapAnywhere, value->toPlainText()).height() / line);
    value->setVerticalScrollBarPolicy(lines > 6 ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
    const int high = qMin(lines, 6) * line + 1;
    value->setGeometry(values, y, room, high);
    return y + high + 6;
}

void RunQuestion::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Window));
    p.fillRect(0, m_line, width(), 1, QColor(0xa0, 0xa0, 0xa0));
    p.fillRect(0, m_line + 1, width(), 1, Qt::white);
}

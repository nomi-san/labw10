// SPDX-License-Identifier: GPL-2.0-or-later
#include "messages.h"

#include <QCoreApplication>
#include <QDialog>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <cerrno>
#include <cstring>

namespace Messages {

static QString tr(const char *text) { return QCoreApplication::translate("Messages", text); }

bool ask(const QString &title, const QString &headline, const QString &text)
{
    const QString blue = headline.isEmpty() ? QString() : QStringLiteral("<span style='font-size:12pt; color:#003399'>%1</span>").arg(headline.toHtmlEscaped());
    QMessageBox b(blue.isEmpty() ? QMessageBox::Warning : QMessageBox::NoIcon, title, blue.isEmpty() ? text : blue, QMessageBox::Yes | QMessageBox::No);
    if (blue.isEmpty()) {
        b.setTextFormat(Qt::PlainText);
    } else {
        b.setInformativeText(text);
        if (auto *g = qobject_cast<QGridLayout *>(b.layout()); g && g->itemAtPosition(0, 0) && g->itemAtPosition(0, 0)->spacerItem()) { // Windows does not indent it.
            g->itemAtPosition(0, 0)->spacerItem()->changeSize(0, 0);
            g->setHorizontalSpacing(0);
        }
    }
    b.setDefaultButton(QMessageBox::Yes);
    return b.exec() == QMessageBox::Yes;
}

void tell(const QString &title, const QString &text, QWidget *over)
{
    QMessageBox b(QMessageBox::Critical, title, text, QMessageBox::Ok, over);
    b.setTextFormat(Qt::PlainText);
    b.exec();
}

bool deleteLost(const QString &item)
{
    QDialog d; // The places are those of Windows.
    d.setWindowTitle(tr("Problem with Shortcut"));
    d.setFixedSize(371, 179);
    auto *picture = new QLabel(&d);
    picture->setGeometry(11, 11, 32, 32);
    picture->setPixmap(QIcon::fromTheme(QStringLiteral("document-preview"), QIcon::fromTheme(QStringLiteral("edit-find"))).pixmap(QSize(32, 32), d.devicePixelRatio()));
    auto *text = new QLabel(tr("The item '%1' that this shortcut refers to has been changed or moved, so this shortcut will no longer work properly.\n\nDo you want to delete this shortcut?").arg(shown(item)), &d);
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    text->setGeometry(53, 11, 308, 122);
    auto *yes = new QPushButton(tr("&Yes"), &d), *no = new QPushButton(tr("&No"), &d);
    yes->setGeometry(203, 143, 75, 23);
    no->setGeometry(285, 143, 75, 23);
    yes->setDefault(true);
    QObject::connect(yes, &QPushButton::clicked, &d, &QDialog::accept);
    QObject::connect(no, &QPushButton::clicked, &d, &QDialog::reject);
    return d.exec() == QDialog::Accepted;
}

QString reason(int error)
{
    switch (error) {
    case EACCES:
    case EPERM: return tr("You do not have permission to do this.");
    case EROFS: return tr("The drive is write-protected.");
    case ENOENT: return tr("It is no longer there. Check where it is and try again.");
    case ENAMETOOLONG: return tr("The name is too long. Try again with a shorter one.");
    case ENOSPC:
    case EDQUOT: return tr("There is not enough space on the drive.");
    case EINVAL:
    case EILSEQ: return tr("This drive does not allow such a name. It can't contain any of the following characters:\n\\ / : * ? \" < > |");
    default: return QString::fromLocal8Bit(std::strerror(error));
    }
}

QString shown(const QString &text)
{
    QString s = text;
    for (QChar &c : s)
        if (const auto k = c.category(); k == QChar::Other_Control || k == QChar::Other_Format || k == QChar::Separator_Line || k == QChar::Separator_Paragraph)
            c = QChar::ReplacementCharacter;
    return s;
}

} // namespace Messages

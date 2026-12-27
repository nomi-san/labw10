// SPDX-License-Identifier: GPL-2.0-or-later
#include "wizard.h"
#include "browse.h"
#include "common/data.h"
#include "messages.h"

#include <QAbstractButton>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <sys/stat.h>

namespace {
class BackButton : public QAbstractButton
{
public:
    explicit BackButton(QWidget *parent) : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setShortcut(Qt::ALT | Qt::Key_Left);
        setAccessibleName(Wizard::tr("Back"));
        setToolTip(Wizard::tr("Back"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QColor c = !isEnabled() ? QColor(0xc4, 0xc4, 0xc4) : isDown() ? QColor(0x00, 0x4e, 0x8c) : underMouse() ? QColor(0x00, 0x78, 0xd7) : QColor(Qt::black);
        QPainter(this).drawPixmap(6, 6, Labw10::symbol(QStringLiteral("arrow-left"), 16, c, devicePixelRatioF()));
    }
};
} // namespace

// The places are those of Windows. There the window can get larger too, with the buttons in the corner.
Wizard::Wizard(const QByteArray &folder) : m_folder(folder), m_back(new BackButton(this)), m_heading(new QLabel(this)), m_text(new QLabel(this)), m_label(new QLabel(this)), m_hint(new QLabel(this)),
    m_place(new QLineEdit(this)), m_name(new QLineEdit(this)), m_browse(new QPushButton(tr("B&rowse..."), this)), m_next(new QPushButton(this)), m_cancel(new QPushButton(tr("Cancel"), this))
{
    setWindowTitle(tr("Create Shortcut"));
    m_back->setGeometry(0, 0, 28, 28);
    QFont large = font();
    large.setPointSizeF(12);
    m_heading->setFont(large);
    QPalette blue = m_heading->palette();
    blue.setColor(QPalette::WindowText, QColor(0x00, 0x33, 0x99));
    m_heading->setPalette(blue);
    m_heading->setGeometry(38, 53, 700, 24);
    m_text->setText(tr("This wizard helps you to create shortcuts to local programs, files, folders, or Internet addresses."));
    m_text->setWordWrap(true);
    m_text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_text->setGeometry(38, 106, 543, 53);
    m_place->setGeometry(38, 181, 408, 26);
    m_browse->setGeometry(453, 181, 88, 26);
    m_name->setGeometry(38, 125, 327, 26);
    m_next->setDefault(true);
    setMinimumSize(600, 330);
    resize(784, 561);
    connect(m_back, &QAbstractButton::clicked, this, [this] { turnTo(0); });
    connect(m_place, &QLineEdit::textChanged, this, &Wizard::check);
    connect(m_name, &QLineEdit::textChanged, this, &Wizard::check);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        if (const QString file = browseForFilesOrFolders(this, tr("Select the target of the shortcut below:")); !file.isEmpty()) {
            m_place->setText(file.contains(u' ') ? u'"' + file + u'"' : file);
            m_place->setFocus();
        }
    });
    connect(m_next, &QPushButton::clicked, this, &Wizard::next);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    turnTo(0);
}

void Wizard::turnTo(int page)
{
    m_page = page;
    m_back->setEnabled(page);
    m_heading->setText(page ? tr("What would you like to name the shortcut?") : tr("What item would you like to create a shortcut for?"));
    m_text->setVisible(!page);
    m_label->setText(page ? tr("&Type a name for this shortcut:") : tr("&Type the location of the item:"));
    m_label->setBuddy(page ? m_name : m_place);
    m_label->setGeometry(38, page ? 105 : 161, 543, 18);
    m_place->setVisible(!page);
    m_browse->setVisible(!page);
    m_name->setVisible(page);
    m_hint->setText(page ? tr("Click Finish to create the shortcut.") : tr("Click Next to continue."));
    m_hint->setGeometry(38, page ? 182 : 236, 543, 18);
    m_next->setText(page ? tr("&Finish") : tr("&Next"));
    (page ? m_name : m_place)->setFocus();
    (page ? m_name : m_place)->selectAll();
    check();
}

void Wizard::check() { m_next->setEnabled(!(m_page ? m_name : m_place)->text().trimmed().isEmpty()); }

void Wizard::next()
{
    if (!m_page) {
        const Shortcut before = m_target;
        m_target = Shortcut::to(m_place->text());
        if (m_target.kind == Shortcut::Nothing) {
            Messages::tell(tr("Create Shortcut"), tr("The file %1 cannot be found.").arg(Messages::shown(m_place->text().trimmed())), this);
            m_place->setFocus();
            m_place->selectAll();
            return;
        }
        if (struct stat s; m_target.kind == Shortcut::File && !lstat((m_folder + '/' + m_target.name.toUtf8()).constData(), &s)) // The target itself can lie there.
            m_target.name.insert(FileOps::stem(m_target.name, !stat(m_target.file.constData(), &s) && S_ISDIR(s.st_mode)), tr(" - Shortcut"));
        if (m_target.name != before.name || m_name->text().isEmpty()) // Going back keeps what was typed.
            m_name->setText(m_target.name);
        return turnTo(1);
    }
    m_target.name = m_name->text();
    const FileOps::Made made = m_target.make(m_folder);
    if (made.error) {
        Messages::tell(tr("Create Shortcut"), tr("Unable to create shortcut.") + QStringLiteral("\n\n") + Messages::reason(made.error), this);
        return;
    }
    m_made = made.name;
    accept();
}

void Wizard::resizeEvent(QResizeEvent *)
{
    m_next->setGeometry(width() - 161, height() - 32, 72, 23);
    m_cancel->setGeometry(width() - 82, height() - 32, 72, 23);
}

void Wizard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    p.fillRect(0, height() - 41, width(), 41, QColor(0xdf, 0xdf, 0xdf));
    p.fillRect(0, height() - 40, width(), 40, QColor(0xf0, 0xf0, 0xf0));
}

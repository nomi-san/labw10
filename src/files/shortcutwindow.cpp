// SPDX-License-Identifier: GPL-2.0-or-later
#include "shortcutwindow.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/desktopfile.h"
#include "common/filemanager.h"
#include "common/fileops.h"
#include "common/filetype.h"
#include "common/shortcut.h"
#include "iconchoice.h"
#include "messages.h"

#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <climits>
#include <unistd.h>

static QByteArray targetOf(const QByteArray &link)
{
    char to[PATH_MAX];
    const ssize_t n = readlink(link.constData(), to, sizeof to);
    return n <= 0 ? QByteArray() : to[0] == '/' ? QByteArray(to, n) : link.left(link.lastIndexOf('/') + 1) + QByteArray(to, n);
}

// The places are those of Windows, without the lines that mean nothing here, and so the window is less high.
ShortcutWindow::ShortcutWindow(const QByteArray &file) : m_file(file)
{
    m_type = FileType::of(file).name();
    m_runnable = Runnable::of(file, m_type);
    m_link = !m_runnable.isStarter();
    const bool address = m_runnable.kind == Runnable::Place, command = m_runnable.kind == Runnable::Starter;
    const int page = m_link ? 236 : address ? 266 : 358; // how high it is

    auto *tabs = new QTabWidget(this);
    tabs->setGeometry(6, 7, 349, page + 26);
    auto *in = new QWidget;
    tabs->addTab(in, tr("Shortcut"));
    m_icon = new QLabel(in);
    m_icon->setGeometry(11, 11, 32, 32);
    m_name = new QLineEdit(m_link ? FileType::nameOf(file) : m_runnable.name, in);
    m_name->setGeometry(102, 16, 220, 23);
    m_name->setAccessibleName(tr("Name"));
    setWindowTitle(tr("%1 Properties").arg(Messages::shown(m_name->text())));

    const auto line = [in](int y) {
        auto *f = new QFrame(in);
        f->setFrameShape(QFrame::HLine);
        f->setFrameShadow(QFrame::Sunken);
        f->setGeometry(11, y, 311, 2);
    };
    const auto row = [in](int y, const QString &label, QWidget *value, int high) {
        auto *l = new QLabel(label, in);
        l->setGeometry(11, y + (high - 16) / 2, 90, 16);
        l->setBuddy(value);
        value->setGeometry(102, y, 220, high);
    };
    line(54);
    m_kind = new QLabel(in);
    m_place = new QLabel(in);
    for (QLabel *l : {m_kind, m_place})
        l->setTextFormat(Qt::PlainText);
    row(65, tr("Target type:"), m_kind, 16);
    row(91, tr("Target location:"), m_place, 16);
    const QByteArray to = targetOf(file);
    m_target = new QLineEdit(m_link ? QString::fromUtf8(to) : address ? m_runnable.command : DesktopFile::unescaped(m_runnable.command), in);
    m_target->setCursorPosition(0);
    row(115, address ? tr("&Address:") : tr("&Target:"), m_target, 23);
    int y = 150;
    if (command) {
        line(148);
        m_folder = new QLineEdit(m_runnable.folder, in);
        row(159, tr("&Start in:"), m_folder, 23);
        m_run = new QComboBox(in);
        m_run->addItems({tr("Normal window"), tr("Terminal window")});
        m_run->setCurrentIndex(m_runnable.terminal);
        row(190, tr("&Run:"), m_run, 21);
        connect(m_run, &QComboBox::currentIndexChanged, this, &ShortcutWindow::changed);
        y = 250;
    } else if (address) {
        y = 181;
    }
    if (!m_link) {
        m_comment = new QLineEdit(DesktopFile::text(DesktopFile::read(QFile::decodeName(file)).value(QStringLiteral("Desktop Entry")), QStringLiteral("Comment")), in);
        row(y - 31, tr("C&omment:"), m_comment, 23);
        y += 2;
    }
    m_iconName = m_runnable.icon;
    if (!address) {
        auto *open = new QPushButton(tr("Open &File Location"), in);
        open->setGeometry(14, y, 120, 23);
        connect(open, &QPushButton::clicked, this, [this] {
            if (const QByteArray f = targetFile(); !f.isEmpty())
                FileManager::show({f});
        });
    }
    if (!m_link) {
        auto *change = new QPushButton(tr("&Change Icon..."), in);
        change->setGeometry(address ? 14 : 140, y, 93, 23);
        connect(change, &QPushButton::clicked, this, [this] {
            IconChoice choice(m_iconName, this);
            if (choice.exec() != QDialog::Accepted || choice.icon() == m_iconName)
                return;
            m_iconName = choice.icon();
            showIcon();
            changed();
        });
    }

    auto *ok = new QPushButton(tr("OK"), this), *cancel = new QPushButton(tr("Cancel"), this);
    m_apply = new QPushButton(tr("&Apply"), this);
    const int buttons = page + 40;
    ok->setGeometry(118, buttons, 75, 23);
    cancel->setGeometry(199, buttons, 75, 23);
    m_apply->setGeometry(280, buttons, 75, 23);
    ok->setDefault(true);
    m_apply->setEnabled(false);
    connect(ok, &QPushButton::clicked, this, &ShortcutWindow::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &ShortcutWindow::apply);
    for (QLineEdit *e : {m_name, m_target, m_folder, m_comment})
        if (e)
            connect(e, &QLineEdit::textEdited, this, &ShortcutWindow::changed);
    setFixedSize(361, page + 70);
    showTarget();
    showIcon();
    m_target->setFocus();
    m_target->selectAll();
}

void ShortcutWindow::changed() { m_apply->setEnabled(true); }

QByteArray ShortcutWindow::targetFile() const
{
    if (m_link)
        return targetOf(m_file);
    const QString program = DesktopFile::splitCommand(m_runnable.command).value(0);
    return QFile::encodeName(program.contains(u'/') ? program : QStandardPaths::findExecutable(program));
}

void ShortcutWindow::showTarget()
{
    const QByteArray f = targetFile();
    const QMimeType type = m_link ? FileType::of(f) : QMimeType();
    m_kind->setText(m_runnable.kind == Runnable::Place ? tr("Internet address") : !m_link ? tr("Application") : type.isValid() ? FileType::words(type, FileType::nameOf(f)) : tr("(not found)"));
    const QString place = Messages::shown(FileType::nameOf(f.left(f.lastIndexOf('/'))));
    m_place->setText(m_runnable.kind == Runnable::Place ? QUrl(m_runnable.command).host() : place.isEmpty() && !f.isEmpty() ? QStringLiteral("/") : place);
}

void ShortcutWindow::showIcon()
{
    QIcon icon = m_link ? QIcon() : Apps::icon(m_iconName);
    for (const QString &name : (m_link ? FileType::icons(FileType::of(m_file)) : QString()).split(u';') + QStringList{QStringLiteral("text-x-generic")})
        if (icon.isNull() && QIcon::hasThemeIcon(name))
            icon = QIcon::fromTheme(name);
    m_icon->setPixmap(Apps::picture(icon, 32, devicePixelRatioF()));
}

bool ShortcutWindow::apply()
{
    const QString name = m_name->text().trimmed(), target = m_target->text().trimmed(), title = tr("Problem with Shortcut");
    const auto wrong = [this, title](const QString &text, QLineEdit *where) {
        Messages::tell(title, text, this);
        where->setFocus();
        where->selectAll();
        return false;
    };
    if (name.isEmpty())
        return wrong(tr("You must type a file name."), m_name);
    const QString missing = tr("The name '%1' specified in the Target box is not valid. Make sure the path and file name are correct.").arg(Messages::shown(target));
    int error = 0;
    if (m_link) {
        const QString before = QString::fromUtf8(targetOf(m_file));
        if (target != before) {
            const QFileInfo to(QDir::home(), Labw10::typed(target));
            if (target.isEmpty() || !to.exists())
                return wrong(missing, m_target);
            error = FileOps::setLink(m_file, QFile::encodeName(QDir::cleanPath(to.absoluteFilePath())));
        }
        if (!error && name != FileType::nameOf(m_file)) {
            error = name.contains(u'/') ? EINVAL : Runnable::setName(m_file, m_type, name);
            if (error == EEXIST)
                return wrong(tr("There is already a file with the same name in this location."), m_name);
            if (!error)
                m_file = m_file.left(m_file.lastIndexOf('/') + 1) + name.toUtf8();
        }
    } else {
        QList<std::pair<QString, QString>> values{{QStringLiteral("Name"), DesktopFile::escaped(name)}, {QStringLiteral("Comment"), DesktopFile::escaped(m_comment->text().trimmed())}, {QStringLiteral("Icon"), DesktopFile::escaped(m_iconName)}};
        if (m_runnable.kind == Runnable::Place) {
            const Shortcut to = Shortcut::to(target);
            if (to.kind != Shortcut::Address && target != m_runnable.command)
                return wrong(missing, m_target);
            values << std::pair(QStringLiteral("URL"), to.kind == Shortcut::Address ? to.command : target);
        } else {
            const QString command = DesktopFile::escaped(target), program = DesktopFile::splitCommand(command).value(0), folder = Labw10::typed(m_folder->text().trimmed());
            if (command != m_runnable.command && (program.isEmpty() || (program.contains(u'/') ? !QFileInfo(program).isExecutable() : QStandardPaths::findExecutable(program).isEmpty())))
                return wrong(missing, m_target);
            if (!folder.isEmpty() && folder != m_runnable.folder && !QFileInfo(folder).isDir())
                return wrong(tr("The folder '%1' specified in the Start In box is not valid. Make sure that the folder exists and that the path is correct.").arg(Messages::shown(folder)), m_folder);
            values << std::pair(QStringLiteral("Exec"), command) << std::pair(QStringLiteral("Path"), DesktopFile::escaped(folder))
                   << std::pair(QStringLiteral("Terminal"), m_run->currentIndex() ? QStringLiteral("true") : QString());
        }
        const bool allowed = m_runnable.allowed; // It asks before the first time if it did so before.
        error = DesktopFile::change(m_file, values);
        m_runnable = Runnable::of(m_file, m_type);
        if (!error && allowed && !m_runnable.allowed)
            m_runnable.allow();
    }
    if (error) {
        Messages::tell(title, tr("Unable to save changes to '%1'.").arg(Messages::shown(FileType::nameOf(m_file))) + QStringLiteral("\n\n") + Messages::reason(error), this);
        return false;
    }
    setWindowTitle(tr("%1 Properties").arg(Messages::shown(name)));
    showTarget();
    showIcon();
    m_apply->setEnabled(false);
    return true;
}

void ShortcutWindow::accept()
{
    if (!m_apply->isEnabled() || apply())
        QDialog::accept();
}

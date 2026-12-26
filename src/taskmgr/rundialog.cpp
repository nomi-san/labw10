// SPDX-License-Identifier: GPL-2.0-or-later
#include "rundialog.h"
#include "ask.h"
#include "common/apps.h"
#include "common/data.h"
#include "state.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

static const auto historyKey = QStringLiteral("run/history");

// "~" and variables such as $HOME
static QString expanded(QString t)
{
    if (t == u"~" || t.startsWith(u"~/"))
        t.replace(0, 1, QDir::homePath());
    static const QRegularExpression variable(QStringLiteral("\\$(?:\\{(\\w+)\\}|(\\w+))"));
    for (auto m = variable.match(t); m.hasMatch(); m = variable.match(t, m.capturedStart() + 1))
        if (const QString name = m.captured(1) + m.captured(2); qEnvironmentVariableIsSet(name.toLatin1()))
            t.replace(m.capturedStart(), m.capturedLength(), qEnvironmentVariable(name.toLatin1()));
    return t;
}

// A program by the name that Start shows, or by the one that it has in Windows
static QStringList commandNamed(const QString &name)
{
    for (const App *a : Apps::instance()->all())
        if (a->name.compare(name, Qt::CaseInsensitive) == 0 || a->id.compare(name, Qt::CaseInsensitive) == 0) {
            static const QRegularExpression files(QStringLiteral("%[a-zA-Z]")); // stand for files that are not passed
            return QProcess::splitCommand(QString(a->exec).remove(files));
        }
    const std::pair<const char *, QString> others[] = {
        {"cmd", Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString()}, {"explorer", QStringLiteral("pcmanfm-qt")},
        {"notepad", QStringLiteral("featherpad")}, {"control", QStringLiteral("labw10-settings")}, {"taskmgr", QStringLiteral("labw10-taskmgr")},
    };
    for (const auto &[windows, ours] : others)
        if (name.compare(QLatin1StringView(windows), Qt::CaseInsensitive) == 0 && !QStandardPaths::findExecutable(ours).isEmpty())
            return {ours};
    return {};
}

// Not with QDesktopServices: that waits for an answer to this window, which closes now.
static bool openInProgram(const QString &address) { return Apps::start({QStringLiteral("xdg-open"), address}); }

// Whether something of that name exists and was opened
static bool openTyped(const QString &typed, bool asRoot)
{
    const QString t = expanded(typed);
    static const QRegularExpression address(QStringLiteral("^(?:[a-z][a-z0-9+.-]*://|mailto:|www\\.)"), QRegularExpression::CaseInsensitiveOption);
    if (address.match(t).hasMatch())
        return openInProgram(QUrl::fromUserInput(t).toString(QUrl::FullyEncoded));

    QStringList command = QProcess::splitCommand(t);
    if (command.isEmpty())
        return false;
    if (command.first().contains(u'/') ? !QFileInfo(command.first()).isExecutable() || QFileInfo(command.first()).isDir() : QStandardPaths::findExecutable(command.first()).isEmpty()) {
        // Not a program. A folder or a document, whose name may have spaces? Without a path it is looked for in one's own folder.
        const QString name = t.size() > 1 && t.startsWith(u'"') && t.endsWith(u'"') ? t.mid(1, t.size() - 2) : t;
        if (const QFileInfo f(QDir::home(), name); f.exists()) {
            if (f.isDir() || !f.isExecutable())
                return openInProgram(f.absoluteFilePath());
            command = {f.absoluteFilePath()};
        } else {
            command = commandNamed(t);
            if (command.isEmpty())
                return false;
        }
    }
    const App *known = Apps::instance()->byAppId(command.first().section(u'/', -1));
    if (known && known->terminal)
        command = QStringList{Labw10::settings().value(QStringLiteral("terminal"), QStringLiteral("qterminal")).toString(), QStringLiteral("-e")} + command;
    if (asRoot) {
        const QString display = qEnvironmentVariable("WAYLAND_DISPLAY"), socket = display.startsWith(u'/') ? display : qEnvironmentVariable("XDG_RUNTIME_DIR") + u'/' + display;
        Ask::asRoot(qApp, QStringList{QStringLiteral(LABW10_LIBEXEC "/labw10-as-root"), socket} + command, [](bool) {});
        return true;
    }
    return Apps::start(command);
}

RunDialog::RunDialog(QWidget *parent) : QDialog(parent), m_open(new QComboBox(this)), m_asRoot(new QCheckBox(tr("Create this task with sudo &privileges."), this))
{
    // The places are those of Windows, whose buttons and texts have fixed sizes.
    setWindowTitle(parent ? tr("Create new task") : tr("Run"));
    setFixedSize(411, 197);
    auto *picture = new QLabel(this);
    picture->setGeometry(12, 21, 32, 32);
    picture->setPixmap(QIcon::fromTheme(parent ? QStringLiteral("utilities-system-monitor") : QStringLiteral("labw10-run")).pixmap(QSize(32, 32), devicePixelRatio()));
    auto *text = new QLabel(tr("Type the name of a program, folder, document, or Internet resource, and Linux will open it for you."), this);
    text->setWordWrap(true);
    text->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    text->setGeometry(63, 21, 319, 41);
    auto *label = new QLabel(tr("&Open:"), this);
    label->setGeometry(12, 73, 49, 19);
    label->setBuddy(m_open);
    m_open->setGeometry(63, 69, 320, 23);
    m_open->setEditable(true);
    m_open->setMaxVisibleItems(12);
    m_open->addItems(state().value(historyKey).toStringList());
    m_open->lineEdit()->selectAll();
    m_asRoot->setGeometry(70, 94, 315, 19);
    auto *ok = new QPushButton(tr("OK"), this), *cancel = new QPushButton(tr("Cancel"), this), *browse = new QPushButton(tr("&Browse..."), this);
    ok->setGeometry(109, 154, 88, 26);
    cancel->setGeometry(203, 154, 88, 26);
    browse->setGeometry(298, 154, 88, 26);
    ok->setDefault(true);
    ok->setEnabled(!m_open->currentText().trimmed().isEmpty());
    connect(m_open, &QComboBox::editTextChanged, ok, [ok](const QString &t) { ok->setEnabled(!t.trimmed().isEmpty()); });
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(browse, &QPushButton::clicked, this, &RunDialog::browse);
    m_open->setFocus();
}

void RunDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(0, 0, width(), 136, Qt::white);
    p.fillRect(0, 136, width(), height() - 136, palette().color(QPalette::Window));
}

void RunDialog::browse()
{
    const QString file = QFileDialog::getOpenFileName(this, tr("Browse"), QDir::homePath());
    if (file.isEmpty())
        return;
    m_open->setEditText(file.contains(u' ') ? u'"' + file + u'"' : file);
    m_open->setFocus();
}

void RunDialog::accept()
{
    const QString typed = m_open->currentText().trimmed();
    if (typed.isEmpty())
        return;
    if (!openTyped(typed, m_asRoot->isChecked())) {
        QMessageBox::critical(this, typed, tr("Linux cannot find '%1'. Make sure you typed the name correctly, and then try again.").arg(typed));
        m_open->lineEdit()->selectAll();
        m_open->setFocus();
        return;
    }
    QStringList l = state().value(historyKey).toStringList();
    l.removeAll(typed);
    l.prepend(typed);
    state().setValue(historyKey, QStringList(l.mid(0, 26)));
    QDialog::accept();
}

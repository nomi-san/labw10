// SPDX-License-Identifier: GPL-2.0-or-later
#include "openwith.h"
#include "common/apps.h"
#include "common/controls.h"
#include "common/desktopfile.h"
#include "common/filetype.h"
#include "common/mimeapps.h"
#include "common/scroll.h"
#include "common/ui.h"
#include "messages.h"

#include <QButtonGroup>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QPainter>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QVBoxLayout>

using Ui::ink;

static constexpr int wide = 392, top = 47, letters = 15; // px

namespace {
// The title of a part of the list, with a line below
class Section : public QWidget
{
public:
    Section(const QString &title, int before, QWidget *parent) : QWidget(parent), m_title(title), m_before(before) { setFixedHeight(before + 30); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(ink(100));
        p.setFont(Ui::font(letters));
        Ui::line(p, QPointF(23, m_before), m_title);
        p.fillRect(17, m_before + 27, width() - 34, 1, QColor(0xc2, 0xc2, 0xc2));
    }

private:
    const QString m_title;
    const int m_before;
};

// A program
class Choice : public QAbstractButton
{
public:
    static constexpr int high = 50;
    Choice(const App *app, QWidget *parent) : QAbstractButton(parent), m_icon(Apps::icon(app->icon))
    {
        setText(app->name);
        setCheckable(true);
        setAutoExclusive(true);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setFixedHeight(high);
        setProperty("ringInside", true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isChecked()) {
            p.fillRect(rect(), Ui::accent());
            p.fillRect(rect(), isDown() ? QColor(0, 0, 0, 40) : underMouse() ? QColor(255, 255, 255, 20) : QColor(Qt::transparent));
        } else if (isDown() || underMouse()) {
            p.fillRect(rect(), ink(isDown() ? 20 : 10));
        }
        p.fillRect(24, 5, 40, 40, Ui::accent());
        p.drawPixmap(28, 9, Apps::picture(m_icon, 32, devicePixelRatioF()));
        p.setPen(isChecked() ? QColor(Qt::white) : ink(100));
        p.setFont(Ui::font(letters));
        Ui::line(p, QPointF(75, 4), QFontMetricsF(p.font()).elidedText(this->text(), Qt::ElideRight, width() - 90));
    }

private:
    const QIcon m_icon;
};

// Blue text, with an arrow down if the list gets longer by it
class More : public QAbstractButton
{
public:
    More(const QString &title, bool arrow, QWidget *parent) : QAbstractButton(parent), m_arrow(arrow)
    {
        setText(title);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setFixedHeight(38);
        setProperty("ringInside", true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QColor c = isDown() ? ink(40) : underMouse() ? ink(60) : Ui::accent();
        p.setPen(c);
        p.setFont(Ui::font(letters));
        Ui::line(p, QPointF(23, 9), text());
        if (!m_arrow)
            return;
        const QPixmap right = Labw10::symbol(QStringLiteral("arrow-right"), 14, c, devicePixelRatioF());
        p.translate(23 + Ui::widthOf(p.font(), text()) + 7 + 7, 9 + 11);
        p.rotate(90);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawPixmap(-7, -7, right);
    }

private:
    const bool m_arrow;
};
} // namespace

OpenWith::OpenWith(const QByteArrayList &files, const QMimeType &type) : m_files(files), m_type(type), m_list(new QWidget), m_rows(new QVBoxLayout(m_list)), m_choices(new QButtonGroup(this))
{
    // ".txt", if the name of the file ends like that
    const QString name = FileType::nameOf(files.first()), ending = name.contains(u'.') && !name.startsWith(u'.') && type.name() != u"inode/directory" ? Messages::shown(name.mid(name.lastIndexOf(u'.'))) : QString();
    m_title = type.name() == u"inode/directory" ? tr("How do you want to open this?") : ending.isEmpty() || ending.size() > 12 ? tr("How do you want to open this file?") : tr("How do you want to open this %1 file?").arg(ending);
    setWindowTitle(m_title);
    setWindowFlag(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_OpaquePaintEvent);
    FocusRing::install();
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(0);
    m_view = new ThinScroll(m_list, this, OverlayBar::light);

    const App *usual = MimeApps::usual(type.name());
    QList<const App *> others = MimeApps::all(type.name());
    others.removeAll(usual);
    if (usual) {
        section(tr("Keep using this app"), 9);
        add({usual});
        if (!others.isEmpty())
            section(tr("Other options"), 9);
    }
    add(others);
    m_more = new More(tr("More apps"), true, m_list);
    m_rows->addWidget(m_more);
    connect(m_more, &QAbstractButton::clicked, this, &OpenWith::showAll);
    m_always = new Check(ending.isEmpty() || ending.size() > 12 ? tr("Always use this app") : tr("Always use this app to open %1 files").arg(ending), this);
    m_ok = new Button(tr("OK"), this);
    m_ok->setStrong();
    connect(m_ok, &QAbstractButton::clicked, this, &OpenWith::open);
    connect(m_choices, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *b, bool on) {
        m_ok->setEnabled(true);
        if (on)
            m_view->ensureWidgetVisible(b, 0, 0);
    });
    if (m_shown.isEmpty()) // nothing to offer yet
        showAll();
    else
        layOut();
    m_ok->setEnabled(usual);
    if (!m_choices->buttons().isEmpty()) {
        m_choices->buttons().constFirst()->setChecked(usual);
        m_choices->buttons().constFirst()->setFocus();
    }
}

void OpenWith::section(const QString &title, int before) { m_rows->addWidget(new Section(title, before, m_list)); }

void OpenWith::add(const QList<const App *> &apps)
{
    for (const App *a : apps) {
        if (m_shown.contains(a->id))
            continue;
        m_shown << a->id;
        auto *c = new Choice(a, m_list);
        c->setProperty("app", a->id);
        c->installEventFilter(this);
        m_choices->addButton(c);
        m_rows->addWidget(c);
        c->show(); // or it would not count yet
    }
}

// All programs that Start shows
void OpenWith::showAll()
{
    m_more->hide();
    m_rows->removeWidget(m_more);
    const qsizetype before = m_choices->buttons().size();
    add(Apps::instance()->all());
    // and those that were chosen by their files before
    QList<const App *> own;
    for (const QString &file : QDir(QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation)).entryList({QStringLiteral("userapp-*.desktop")}, QDir::Files))
        if (const App *a = Apps::instance()->byId(file.chopped(8)); a && a->usable)
            own << a;
    add(own);
    auto *look = new More(tr("Look for another app on this PC"), false, m_list);
    m_rows->addWidget(look);
    look->show();
    connect(look, &QAbstractButton::clicked, this, &OpenWith::browse);
    layOut();
    if (const auto buttons = m_choices->buttons(); before && before < buttons.size()) // The keys go on at the first new one.
        buttons[before]->setFocus();
}

bool OpenWith::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton) {
        open();
        return true;
    }
    if (e->type() != QEvent::KeyPress)
        return false;
    const auto all = m_choices->buttons();
    const qsizetype now = all.indexOf(static_cast<QAbstractButton *>(o)), page = qMax(1, m_view->height() / Choice::high - 1);
    qsizetype next = now;
    switch (static_cast<QKeyEvent *>(e)->key()) {
    case Qt::Key_Up: next = now - 1; break;
    case Qt::Key_Down: next = m_choices->checkedButton() ? now + 1 : now; break; // The first one begins at the top.
    case Qt::Key_PageUp: next = now - page; break;
    case Qt::Key_PageDown: next = now + page; break;
    case Qt::Key_Home: next = 0; break;
    case Qt::Key_End: next = all.size() - 1; break;
    default: return false;
    }
    QAbstractButton *b = all[qBound(qsizetype(0), next, all.size() - 1)];
    b->setChecked(true);
    b->setFocus(Qt::TabFocusReason);
    return true;
}

void OpenWith::layOut()
{
    m_rows->activate();
    const int list = m_list->sizeHint().height(), below = 8 + 32 + 21 + 32 + 26; // the box, the button and the space around them
    const int whole = 1 + top + list + below, high = screen()->size().height() - 40; // without the taskbar
    if (!m_most) // It opens in the middle and grows downwards.
        m_most = qMin((high + qMin(whole, 560)) / 2 - 12, 720);
    const int now = qMin(whole, m_most);
    m_view->setGeometry(1, 1 + top, wide - 2, now - 1 - top - below);
    m_list->setMinimumHeight(list);
    m_always->setGeometry(25, now - 26 - 32 - 21 - 32, wide - 50, 32);
    m_ok->setGeometry(167, now - 26 - 32, 200, 32);
    setFixedSize(wide, now);
}

void OpenWith::browse()
{
    m_browsing = true;
    const QString file = QFileDialog::getOpenFileName(this, tr("Open with..."), QStringLiteral("/usr/bin"));
    m_browsing = false;
    if (file.isEmpty())
        return;
    if (const QFileInfo f(file); !f.isFile() || !f.isExecutable())
        return Messages::tell(tr("Open with..."), tr("\"%1\" is not a program.").arg(Messages::shown(f.fileName())), this);
    // Every program needs a .desktop file, so that others know it too.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation), base = QFileInfo(file).fileName();
    const QString line = DesktopFile::joinCommand({file}) + QStringLiteral(" %f");
    QString id;
    for (int n = 1; id.isEmpty(); ++n) {
        const QString name = QStringLiteral("userapp-%1%2").arg(base, n > 1 ? QStringLiteral("-%1").arg(n) : QString());
        const QString path = dir + u'/' + name + QStringLiteral(".desktop");
        if (QFile::exists(path) && DesktopFile::read(path).value(QStringLiteral("Desktop Entry")).value(QStringLiteral("Exec")) != line)
            continue;
        QDir().mkpath(dir);
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=%2\nIcon=application-x-executable\nNoDisplay=true\n").arg(DesktopFile::escaped(base), line).toUtf8()) < 0 || !f.commit())
            return Messages::tell(tr("Open with..."), tr("The program could not be added.") + QStringLiteral("\n\n") + f.errorString(), this);
        id = name;
    }
    App a;
    a.id = id;
    a.name = base;
    a.exec = line;
    openWith(&a);
}

void OpenWith::open()
{
    if (const QAbstractButton *b = m_choices->checkedButton())
        if (const App *a = Apps::instance()->byId(b->property("app").toString()))
            openWith(a);
}

void OpenWith::openWith(const App *app)
{
    const QString type = m_type.name();
    if (m_always->isChecked()) {
        MimeApps::setUsual(type, app);
    } else if (const App *usual = MimeApps::usual(type); usual && !MimeApps::all(type).contains(app)) {
        // It is offered the next time, but does not take the place of the usual one. Without a usual one the question comes again.
        MimeApps::add(type, app);
        if (MimeApps::usual(type) != usual)
            MimeApps::setUsual(type, usual);
    }
    Apps::open(app, m_files);
    close();
}

void OpenWith::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        close();
    else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        open();
}

// As in Windows it goes away when something else is clicked.
void OpenWith::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::ActivationChange) {
        if (isActiveWindow())
            m_wasActive = true;
        else if (m_wasActive && !m_browsing)
            close();
    }
    QWidget::changeEvent(e);
}

void OpenWith::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0xcc, 0xcc, 0xcc));
    p.fillRect(rect().adjusted(1, 1, -1, -1), Qt::white);
    p.setPen(ink(100));
    p.setFont(Ui::font(17));
    Ui::line(p, QPointF(24, 16), QFontMetricsF(p.font()).elidedText(m_title, Qt::ElideMiddle, wide - 48));
}

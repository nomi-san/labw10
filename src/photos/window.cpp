// SPDX-License-Identifier: GPL-2.0-or-later
#include "window.h"
#include "album.h"
#include "bar.h"
#include "common/apps.h"
#include "common/controls.h"
#include "common/data.h"
#include "common/fileclip.h"
#include "common/fileops.h"
#include "common/filemanager.h"
#include "common/filetype.h"
#include "common/mimeapps.h"
#include "common/ui.h"
#include "common/undo.h"
#include "turn.h"
#include "view.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QImageWriter>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QWindow>

#include <chrono>
#include <unistd.h>

static const QColor ground(0xee, 0xf3, 0xfa); // of the old viewer

static QSettings &state()
{
    static QSettings s(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/labw10/photos.ini"), QSettings::IniFormat);
    return s;
}

static QString address(const QByteArray &file) { return QString::fromLatin1(FileClip::addressOf(file)); }
static void inFiles(const QString &what, const QByteArray &file) { Apps::start({QStringLiteral("labw10-files"), what, address(file)}); }

QAction *Window::action(const QString &name, const QList<QKeySequence> &keys, auto run)
{
    auto *a = new QAction(name, this);
    a->setShortcuts(keys);
    a->setShortcutVisibleInContextMenu(true);
    connect(a, &QAction::triggered, this, run);
    addAction(a);
    return a;
}

Window::Window()
    : m_view(new View(this)), m_bar(new LowerBar(this)), m_before(new OverButton(QStringLiteral("chevron-left"), tr("Previous (Left arrow)"), this)),
      m_after(new OverButton(QStringLiteral("chevron-right"), tr("Next (Right arrow)"), this)), m_small(new OverButton(QStringLiteral("fullscreen-end"), tr("Exit full screen (F11)"), this, 16)),
      m_album(new Album(this)), m_reader(new Reader(this))
{
    setMinimumSize(424, 370);
    setWindowTitle(tr("Photo Viewer"));
    FocusRing::install();
    m_writer.setMaxThreadCount(1);
    m_before->resize(24, 48);
    m_after->resize(24, 48);

    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &Window::leave);
    connect(m_reader, &Reader::ready, this, &Window::take);
    connect(m_album, &Album::changed, this, [this] {
        if (!m_awaited.isEmpty() && !access(m_awaited.constData(), F_OK))
            return go(std::exchange(m_awaited, {}));
        const bool others = !m_album->at(1).isEmpty();
        m_before->setOffered(others);
        m_after->setOffered(others);
        if (!m_picture.file.isEmpty())
            m_reader->prepare(m_album->at(m_step));
    });
    connect(m_album, &Album::gone, this, [this] { go(m_album->at(1)); });
    connect(m_album, &Album::written, this, &Window::written);

    connect(m_view, &View::zoomed, this, [this] { m_bar->setZoom(m_view->picture().isNull() ? 0 : m_view->zoom(), m_view->least(), m_view->most(), m_view->isFitted()); });
    connect(m_view, &View::pointed, this, [this] {
        for (OverButton *b : {m_before, m_after, m_small})
            b->come();
        m_still.start();
    });
    connect(m_bar, &LowerBar::zoomChosen, m_view, &View::setZoom);
    connect(m_before, &QPushButton::clicked, this, [this] { go(-1); });
    connect(m_after, &QPushButton::clicked, this, [this] { go(1); });
    connect(m_bar->fit, &QPushButton::clicked, this, [this] { m_view->toggle(m_view->middle()); });
    connect(m_bar->smaller, &QPushButton::clicked, this, [this] { m_view->step(-1, m_view->middle()); });
    connect(m_bar->larger, &QPushButton::clicked, this, [this] { m_view->step(1, m_view->middle()); });

    const auto keys = [](std::initializer_list<QKeySequence> l) { return QList<QKeySequence>(l); };
    m_rightTurn = action(tr("Rotate righ&t"), keys({Qt::CTRL | Qt::Key_Period, Qt::CTRL | Qt::Key_R}), [this] { turn(1); });
    m_leftTurn = action(tr("Rotate &left"), keys({Qt::CTRL | Qt::Key_Comma, Qt::CTRL | Qt::SHIFT | Qt::Key_R}), [this] { turn(3); });
    m_copy = action(tr("&Copy"), keys({Qt::CTRL | Qt::Key_C, Qt::CTRL | Qt::Key_Insert}), [this] { copy(); });
    m_delete = action(tr("&Delete"), keys({Qt::Key_Delete}), [this] { remove(false); });
    m_properties = action(tr("P&roperties"), keys({Qt::ALT | Qt::Key_Enter, Qt::ALT | Qt::Key_Return}), [this] { FileManager::properties({m_picture.file}); });
    action({}, keys({Qt::SHIFT | Qt::Key_Delete}), [this] { remove(true); });
    action({}, keys({Qt::CTRL | Qt::Key_Z}), [this] { undo(); });
    action({}, keys({Qt::CTRL | Qt::Key_0}), [this] { m_view->fit(); });
    action({}, keys({Qt::CTRL | Qt::ALT | Qt::Key_0, Qt::CTRL | Qt::Key_1}), [this] { m_view->setZoom(1); });
    action({}, keys({Qt::CTRL | Qt::Key_Plus, Qt::CTRL | Qt::Key_Equal, Qt::Key_Plus}), [this] { m_view->step(1, m_view->middle()); });
    action({}, keys({Qt::CTRL | Qt::Key_Minus, Qt::Key_Minus}), [this] { m_view->step(-1, m_view->middle()); });
    QAction *full = action({}, keys({Qt::Key_F11}), [this] { isFullScreen() ? setWindowState(windowState() & ~Qt::WindowFullScreen) : setWindowState(windowState() | Qt::WindowFullScreen); });
    connect(m_bar->full, &QPushButton::clicked, full, &QAction::trigger);
    connect(m_small, &QPushButton::clicked, full, &QAction::trigger);
    connect(m_bar->right, &QPushButton::clicked, m_rightTurn, &QAction::trigger);
    connect(m_bar->left, &QPushButton::clicked, m_leftTurn, &QAction::trigger);
    connect(m_bar->remove, &QPushButton::clicked, m_delete, &QAction::trigger);

    m_slow.setSingleShot(true);
    m_slow.setInterval(400);
    connect(&m_slow, &QTimer::timeout, this, [this] { m_view->setText(tr("Loading...")); });
    m_still.setSingleShot(true);
    m_still.setInterval(2000);
    connect(&m_still, &QTimer::timeout, this, [this] {
        if (isFullScreen())
            m_view->hidePointer();
    });

    const QSize room = screen()->availableSize();
    resize(state().value(QStringLiteral("window/size"), QSize(984, 681)).toSize().boundedTo(QSize(room.width() - 40, room.height() - 70)));
    if (state().value(QStringLiteral("window/maximized")).toBool())
        setWindowState(Qt::WindowMaximized);
    layOut();
    m_view->setFocus();
}

void Window::layOut()
{
    const bool full = isFullScreen();
    const int below = full ? 0 : LowerBar::height;
    m_view->setGeometry(rect());
    m_view->setRoom({0, 0, width(), height() - below}, full ? QColor(Qt::black) : ground);
    m_bar->setGeometry(0, height() - below, width(), LowerBar::height);
    m_bar->setVisible(!full);
    const int y = (height() - below - m_before->height()) / 2;
    m_before->move(8, y);
    m_after->move(width() - 8 - m_after->width(), y);
    m_small->move(width() - 8 - m_small->width(), height() - 8 - m_small->height());
    m_small->setOffered(full);
    m_reader->setRoom(m_view->room());
}

void Window::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::WindowStateChange)
        layOut();
    QWidget::changeEvent(e);
}

void Window::closeEvent(QCloseEvent *e)
{
    if (!isFullScreen()) {
        state().setValue(QStringLiteral("window/maximized"), isMaximized());
        if (!isMaximized())
            state().setValue(QStringLiteral("window/size"), size());
    }
    QWidget::closeEvent(e);
    m_closed = true;
    leave();
}

// What was copied can still be pasted, so the program stays without a window until something else is copied.
void Window::leave()
{
    if (!m_closed)
        return;
    if (!QGuiApplication::clipboard()->ownsClipboard())
        return QCoreApplication::quit();
    go(QByteArray());
    m_reader->want({});
    m_reader->prepare({});
}

// --- which picture ---

void Window::Open(const QStringList &addresses)
{
    QByteArrayList files;
    for (const QString &a : addresses)
        if (const QByteArray file = FileClip::fileOf(a.toLatin1()); !file.isEmpty())
            files << file;
    m_closed = false;
    open(files);
    if (!isVisible())
        show();
    // Only the taskbar may bring windows to the front.
    const auto shell = QStringLiteral("org.labw10.Shell");
    QDBusMessage m = QDBusMessage::createMethodCall(shell, QStringLiteral("/Shell"), shell, QStringLiteral("Run"));
    m << QStringLiteral("activate labw10-photos");
    QDBusConnection::sessionBus().asyncCall(m);
}

void Window::open(const QByteArrayList &files)
{
    if (files.isEmpty())
        return;
    m_step = 1;
    m_reader->forget(files.first());
    go(files.first());
    m_album->open(files);
}

void Window::go(int step)
{
    m_step = step;
    if (const QByteArray file = m_album->at(step); !file.isEmpty())
        go(file);
}

void Window::go(const QByteArray &file)
{
    ++m_film;
    m_album->setCurrent(file);
    m_picture = {};
    m_note.clear();
    m_turned = false;
    setWindowTitle(file.isEmpty() ? tr("Photo Viewer") : tr("%1 - Photo Viewer").arg(FileType::nameOf(file)));
    if (file.isEmpty()) {
        m_slow.stop();
        m_view->setText(tr("There are no more pictures here."));
        return tellFacts();
    }
    m_slow.start(); // The picture before stays until this one is there, unless that takes long.
    m_reader->want(file);
}

void Window::take(const Picture &picture)
{
    if (picture.file != m_album->current())
        return;
    // It can have changed since it was read ahead.
    if (m_picture.file != picture.file && Picture::stateOf(picture.file) != std::pair(picture.bytes, picture.changed) && picture.trouble.isEmpty()) {
        m_reader->forget(picture.file);
        return m_reader->want(picture.file);
    }
    m_slow.stop();
    m_picture = picture;
    if (picture.image.isNull())
        m_view->setText(picture.trouble);
    else
        m_view->setPicture(picture.image, picture.copy);
    tellFacts();
    if (picture.film)
        play();
    m_reader->prepare(m_album->at(m_step));
}

// The next picture of a moving one is read while this one can be seen.
void Window::play()
{
    const int run = ++m_film;
    const auto more = [this, run](auto &&self, int time) -> void {
        const auto since = std::chrono::steady_clock::now();
        QThreadPool::globalInstance()->start([this, run, self, time, since, film = m_picture.film] {
            const Film::Frame f = film->next();
            QMetaObject::invokeMethod(this, [this, run, self, time, since, f] {
                const auto gone = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - since).count();
                QTimer::singleShot(qMax<qint64>(0, time - gone), Qt::PreciseTimer, this, [this, run, self, f] {
                    if (run != m_film || f.picture.isNull())
                        return;
                    m_view->change(f.picture);
                    self(self, f.time);
                });
            });
        });
    };
    more(more, 0);
}

void Window::tellFacts()
{
    QString facts;
    if (const QSize s = m_picture.image.size(); !s.isEmpty())
        facts = QStringLiteral("%1 × %2     %3").arg(s.width()).arg(s.height()).arg(Labw10::inBytes(m_picture.bytes));
    if (m_turned)
        facts += QStringLiteral("     ") + (m_note.isEmpty() ? tr("Not saved") : m_note);
    m_bar->setFacts(facts);
    m_bar->remove->setEnabled(!m_picture.file.isEmpty());
    for (QAction *a : {m_rightTurn, m_leftTurn, m_copy})
        a->setEnabled(!m_picture.image.isNull());
    for (QAction *a : {m_delete, m_properties})
        a->setEnabled(!m_picture.file.isEmpty());
}

// Another program has saved it, or we have.
void Window::written()
{
    if (m_picture.file.isEmpty() || Picture::stateOf(m_picture.file) == std::pair(m_picture.bytes, m_picture.changed))
        return;
    m_reader->forget(m_picture.file);
    go(QByteArray(m_picture.file));
}

// --- what can be done with it ---

// It turns in the window at once, and in the file in the background, if nothing gets lost there.
void Window::turn(int steps)
{
    if (m_picture.image.isNull())
        return;
    const QByteArray file = m_picture.file;
    const auto turned = [steps](const QImage &i) { return i.isNull() ? i : i.transformed(QTransform().rotate(90 * steps)); };
    m_picture.image = turned(m_picture.image);
    m_picture.copy = {};
    if (m_picture.film) {
        m_picture.film->turns += steps;
        m_view->change(turned(m_view->picture()));
        m_turned = m_picture.film->turns & 3;
        return tellFacts();
    }
    m_view->setPicture(m_picture.image);
    m_reader->keep(m_picture);

    const auto done = std::make_shared<std::promise<void>>();
    m_reader->wait(file, done->get_future().share());
    m_writer.start([this, file, steps, done] {
        const int error = Turn::turn(file, steps);
        const auto state = Picture::stateOf(file);
        done->set_value();
        QMetaObject::invokeMethod(this, [this, file, error, state] {
            if (m_picture.file != file)
                return;
            std::tie(m_picture.bytes, m_picture.changed) = state;
            m_turned = error || m_turned;
            m_note = error == EACCES || error == EPERM || error == EROFS ? tr("Not saved, because the file is read-only") : QString();
            m_reader->keep(m_picture);
            tellFacts();
        });
    });
}

void Window::remove(bool forGood)
{
    const QByteArray file = m_picture.file;
    if (file.isEmpty())
        return;
    if (forGood)
        return inFiles(QStringLiteral("delete"), file); // It asks first.
    const auto [name, error] = FileOps::toBin(file);
    if (error)
        return inFiles(QStringLiteral("bin"), file); // It says why not, and what else can be done.
    Undo::add(Undo::Bin, {{file, name}});
    m_deleted << file;
    const QByteArray next = m_album->at(m_step);
    m_reader->forget(file);
    go(next == file ? QByteArray() : next);
}

void Window::undo()
{
    if (m_deleted.isEmpty() || Undo::last() != Undo::Bin)
        return;
    m_awaited = m_deleted.takeLast();
    Apps::start({QStringLiteral("labw10-files"), QStringLiteral("undo")});
}

// The picture as a file for file managers, and as PNG for everything else. That is made in the background, and who pastes earlier waits.
class PictureData : public QMimeData
{
public:
    PictureData(const QByteArray &file, const QImage &picture)
    {
        if (!file.isEmpty()) {
            const std::unique_ptr<QMimeData> files(FileClip::data({{FileClip::addressOf(file)}}));
            for (const QString &f : files->formats())
                setData(f, files->data(f));
        }
        const auto done = std::make_shared<std::promise<QByteArray>>();
        m_png = done->get_future().share();
        QThreadPool::globalInstance()->start([done, picture] {
            QBuffer b;
            b.open(QIODevice::WriteOnly);
            QImageWriter w(&b, "png");
            w.setCompression(20);
            w.write(picture);
            done->set_value(b.data());
        });
    }
    QStringList formats() const override { return QMimeData::formats() << QStringLiteral("image/png"); }
    bool hasFormat(const QString &f) const override { return f == u"image/png" || QMimeData::hasFormat(f); }

protected:
    QVariant retrieveData(const QString &f, QMetaType type) const override { return f == u"image/png" ? QVariant(m_png.get()) : QMimeData::retrieveData(f, type); }

private:
    std::shared_future<QByteArray> m_png;
};

void Window::copy()
{
    if (!m_view->picture().isNull())
        QGuiApplication::clipboard()->setMimeData(new PictureData(m_picture.file, m_view->picture()));
}

void Window::setAs(bool lockScreen)
{
    QSettings &s = Labw10::settings();
    const QString file = QString::fromUtf8(m_picture.file);
    s.setValue(lockScreen ? QStringLiteral("lock/wallpaper") : QStringLiteral("wallpaper"), file);
    s.setValue(lockScreen ? QStringLiteral("lock/kind") : QStringLiteral("background/kind"), QStringLiteral("picture"));
    s.sync();
}

// --- keys and the menu ---

void Window::keyPressEvent(QKeyEvent *e)
{
    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_PageUp: return go(-1);
    case Qt::Key_Right:
    case Qt::Key_PageDown: return go(1);
    case Qt::Key_Escape:
        if (isFullScreen())
            return setWindowState(windowState() & ~Qt::WindowFullScreen);
    }
    QWidget::keyPressEvent(e);
}

void Window::addPrograms(QMenu *menu)
{
    const QByteArray file = m_picture.file;
    for (const App *a : MimeApps::all(FileType::of(file).name()))
        if (a->id != u"labw10-photos")
            menu->addAction(Apps::icon(a->icon), QString(a->name).replace(u'&', QStringLiteral("&&")), this, [id = a->id, file] {
                if (const App *a = Apps::instance()->byId(id))
                    Apps::open(a, {file});
            });
    if (!menu->isEmpty())
        menu->addSeparator();
    menu->addAction(tr("&Choose another app"), this, [file] { inFiles(QStringLiteral("open-with"), file); });
}

void Window::contextMenuEvent(QContextMenuEvent *e)
{
    if (m_picture.file.isEmpty() || (!isFullScreen() && e->pos().y() >= m_bar->y()))
        return;
    QMenu m(this);
    addPrograms(m.addMenu(tr("Open wit&h")));
    m.addAction(tr("Open f&ile location"), this, [this] { FileManager::show({m_picture.file}); });
    m.addSeparator();
    m.addActions({m_rightTurn, m_leftTurn});
    m.addSeparator();
    QMenu *as = m.addMenu(tr("&Set as"));
    as->addAction(tr("Desktop &background"), this, [this] { setAs(false); });
    as->addAction(tr("&Lock screen"), this, [this] { setAs(true); });
    as->setEnabled(!m_picture.image.isNull());
    m.addSeparator();
    m.addAction(m_copy);
    m.addSeparator();
    m.addActions({m_delete, m_properties});
    m.exec(e->globalPos());
}

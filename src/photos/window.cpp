// SPDX-License-Identifier: GPL-2.0-or-later
#include "window.h"
#include "album.h"
#include "bar.h"
#include "common/apps.h"
#include "common/controls.h"
#include "common/data.h"
#include "common/dialog.h"
#include "common/fileclip.h"
#include "common/fileops.h"
#include "common/filemanager.h"
#include "common/filetype.h"
#include "common/mimeapps.h"
#include "common/pipes.h"
#include "common/ui.h"
#include "common/undo.h"
#include "editor.h"
#include "save.h"
#include "snips.h"
#include "turn.h"
#include "view.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QWindow>

#include <chrono>
#include <future>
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
    connect(a, &QAction::triggered, this, [this, run] {
        if (!m_asking && !m_saving)
            run();
    });
    addAction(a);
    return a;
}

Window::Window()
    : m_view(new View(this)), m_bar(new LowerBar(this)), m_editor(new Editor(m_view, this)), m_before(new OverButton(QStringLiteral("chevron-left"), tr("Previous (Left arrow)"), this)),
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
        offerOthers();
        if (!m_picture.file.isEmpty())
            m_reader->prepare(m_album->at(m_step));
    });
    connect(m_album, &Album::gone, this, [this] {
        // While it is edited, it can still be saved. For one that has never been there, a text says so.
        if (!isEditing() && isFile())
            go(m_album->at(1));
    });
    connect(m_album, &Album::written, this, &Window::written);

    connect(m_view, &View::zoomed, this, [this] { m_bar->setZoom(m_view->picture().isNull() ? 0 : m_view->zoom(), m_view->least(), m_view->most(), m_view->isFitted()); });
    connect(m_view, &View::pointed, this, [this] {
        for (OverButton *b : {m_before, m_after, m_small})
            b->come();
        m_still.start();
    });
    connect(m_bar, &LowerBar::zoomChosen, m_view, &View::setZoom);
    connect(m_editor, &Editor::changed, this, &Window::changed);
    connect(m_editor, &Editor::shapeChanged, this, [this] {
        layOut();
        offerOthers();
    });
    connect(m_editor, &Editor::copied, this, [this] { m_copy->trigger(); });
    connect(m_editor, &Editor::saved, this, [this] { m_save->trigger(); });
    connect(m_editor, &Editor::left, this, [this] { safely([this] { endEditing(); }); });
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
    m_edit = action(tr("&Edit"), keys({Qt::CTRL | Qt::Key_E}), [this] { edit(); });
    m_save = action(tr("&Save"), keys({Qt::CTRL | Qt::Key_S}), [this] { save(); });
    m_saveAs = action(tr("Save &as..."), keys({Qt::CTRL | Qt::SHIFT | Qt::Key_S}), [this] { saveAs(); });
    action({}, keys({Qt::CTRL | Qt::Key_Z}), [this] { isEditing() ? m_editor->undo() : undo(); });
    action({}, keys({Qt::CTRL | Qt::Key_Y, Qt::CTRL | Qt::SHIFT | Qt::Key_Z}), [this] { m_editor->redo(); });
    action({}, keys({Qt::CTRL | Qt::Key_0}), [this] { m_view->fit(); });
    action({}, keys({Qt::CTRL | Qt::ALT | Qt::Key_0, Qt::CTRL | Qt::Key_1}), [this] { m_view->setZoom(1); });
    action({}, keys({Qt::CTRL | Qt::Key_Plus, Qt::CTRL | Qt::Key_Equal, Qt::Key_Plus}), [this] { m_view->step(1, m_view->middle()); });
    action({}, keys({Qt::CTRL | Qt::Key_Minus, Qt::Key_Minus}), [this] { m_view->step(-1, m_view->middle()); });
    QAction *full = action({}, keys({Qt::Key_F11}), [this] { isFullScreen() ? setWindowState(windowState() & ~Qt::WindowFullScreen) : setWindowState(windowState() | Qt::WindowFullScreen); });
    connect(m_bar->full, &QPushButton::clicked, full, &QAction::trigger);
    connect(m_small, &QPushButton::clicked, full, &QAction::trigger);
    connect(m_bar->right, &QPushButton::clicked, m_rightTurn, &QAction::trigger);
    connect(m_bar->left, &QPushButton::clicked, m_leftTurn, &QAction::trigger);
    connect(m_bar->edit, &QPushButton::clicked, m_edit, &QAction::trigger);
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
    const bool full = isFullScreen(), editing = isEditing() && !full;
    const int above = editing ? m_editor->heightFor(width()) : 0, below = full ? 0 : LowerBar::height;
    m_view->setGeometry(rect());
    m_view->setRoom({0, above, width(), height() - above - below}, full ? QColor(Qt::black) : editing ? m_editor->ground() : ground, editing ? m_editor->margin() : 0);
    m_editor->setGeometry(0, 0, width(), above);
    m_editor->setVisible(editing);
    m_bar->setGeometry(0, height() - below, width(), LowerBar::height);
    m_bar->setVisible(!full);
    m_bar->setPlain(isEditing());
    const int y = above + (height() - above - below - m_before->height()) / 2;
    m_before->move(8, y);
    m_after->move(width() - 8 - m_after->width(), y);
    m_small->move(width() - 8 - m_small->width(), height() - 8 - m_small->height());
    m_small->setOffered(full);
    if (!isEditing())
        m_reader->setRoom(m_view->room());
}

void Window::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::WindowStateChange) {
        m_editor->rest(isFullScreen());
        layOut();
    }
    QWidget::changeEvent(e);
}

void Window::closeEvent(QCloseEvent *e)
{
    if (m_asking || m_saving) {
        m_closing = m_saving;
        if (m_saving)
            m_next = {};
        return e->ignore();
    }
    if (!m_snip && m_sheet && m_sheet->isChanged()) {
        e->ignore();
        return safely([this] { close(); });
    }
    if (!isFullScreen()) {
        state().setValue(QStringLiteral("window/maximized"), isMaximized());
        if (!isMaximized())
            state().setValue(QStringLiteral("window/size"), size());
    }
    QWidget::closeEvent(e);
    m_closed = true;
    putAway();
    m_kept.clear();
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
    come([this, files] { open(files); });
}

void Window::OpenSnip(uint number)
{
    come([this, number] { openSnip(number); });
}

void Window::come(const std::function<void()> &then)
{
    if (std::exchange(m_closed, false))
        m_view->setText({}); // It still has the one of an empty folder.
    m_closing = false;
    raise();
    m_next = then;
    goOn();
}

// Called whenever a question is answered or a file is saved.
void Window::goOn()
{
    if (m_next && !m_asking && !m_saving)
        safely(std::exchange(m_next, {}));
}

void Window::raise()
{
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
    putAway();
    m_reader->forget(files.first());
    go(files.first());
    m_album->open(files);
}

void Window::openSnip(uint number)
{
    if (number == m_snip && m_sheet)
        return;
    ++m_film;
    m_album->open({});
    m_reader->want({});
    m_reader->prepare({});
    m_picture = {};
    showSnip(number);
}

// The arrows at the edges of the picture
void Window::offerOthers()
{
    const bool others = m_snip ? !m_editor->isCropping() && Snips::numbers().size() > 1 : !isEditing() && !m_album->at(1).isEmpty();
    m_before->setOffered(others);
    m_after->setOffered(others);
}

void Window::go(int step)
{
    if (m_asking || m_saving || m_editor->isCropping())
        return;
    if (m_snip) {
        const QList<uint> all = Snips::numbers();
        const qsizetype n = all.indexOf(m_snip), size = all.size();
        if (n < 0 ? size > 0 : size > 1)
            showSnip(n < 0 ? all.last() : all[(n + step + size) % size]);
        return;
    }
    if (isEditing())
        return;
    m_step = step;
    if (const QByteArray file = m_album->at(step); !file.isEmpty())
        go(file);
}

void Window::go(const QByteArray &file)
{
    ++m_film;
    m_album->setCurrent(file);
    if (m_picture.film)
        m_picture.film->turns = 0; // It can be read ahead already.
    m_picture = {};
    m_note.clear();
    m_turns = 0;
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
    const QSize s = m_view->picture().size();
    const bool there = !s.isEmpty(), changed = m_sheet && (m_snip || m_turns || m_sheet->isChanged()), photo = isFile();
    QStringList facts;
    if (there)
        facts << QStringLiteral("%1 × %2").arg(s.width()).arg(s.height());
    if (there && !changed)
        facts << Labw10::inBytes(m_picture.bytes);
    if (m_saving)
        facts << tr("Saving...");
    else if (changed)
        facts << (m_snip && !m_sheet->isChanged() && !m_note.isEmpty() ? m_note : tr("Not saved"));
    m_bar->setFacts(facts.join(QStringLiteral("     ")));
    m_bar->remove->setEnabled(photo);
    m_bar->edit->setEnabled(there && !isEditing());
    for (QAction *a : {m_rightTurn, m_leftTurn, m_copy, m_save, m_saveAs})
        a->setEnabled(there);
    m_edit->setEnabled(there && !isEditing());
    m_properties->setEnabled(photo);
    m_delete->setEnabled(photo && !isEditing());
    m_editor->setSaving(canSave() ? tr("Save (Ctrl+S)") : tr("Save as (Ctrl+S)"));
}

// Another program has saved it, or we have.
void Window::written()
{
    if (isEditing() || m_picture.file.isEmpty() || Picture::stateOf(m_picture.file) == std::pair(m_picture.bytes, m_picture.changed))
        return;
    m_reader->forget(m_picture.file);
    go(QByteArray(m_picture.file));
}

// --- snips ---

void Window::showSnip(uint number)
{
    putAway();
    m_snip = number;
    m_note.clear();
    m_turns = 0;
    setWindowTitle(tr("%1 - Photo Viewer").arg(tr("Snip")));
    m_slow.start();
    QThreadPool::globalInstance()->start([this, number, known = m_kept.value(number).png] {
        const QByteArray png = known.isEmpty() ? Snips::read(number) : known;
        const QImage i = Reader::forScreen(QImage::fromData(png, "png"));
        QMetaObject::invokeMethod(this, [this, number, png, i] { takeSnip(number, png, i); });
    });
}

void Window::takeSnip(uint number, const QByteArray &png, const QImage &picture)
{
    if (m_snip != number || m_sheet) // Another one was opened meanwhile.
        return;
    m_slow.stop();
    if (picture.isNull()) {
        m_view->setText(tr("This snip is no longer there."));
        tellFacts();
        return offerOthers();
    }
    Kept &k = m_kept[number];
    if (k.sheet)
        k.sheet->takeOut(picture);
    else
        k = {png, std::make_shared<Sheet>(picture)};
    m_sheet = k.sheet;
    layOut();
    m_view->setPicture(m_sheet->picture());
    m_editor->begin(m_sheet.get(), false);
    m_view->setFocus();
    tellFacts();
}

// The snip in the window makes room for something else. What was done with it can still be taken back later.
void Window::putAway()
{
    if (m_snip && m_sheet) {
        if (m_sheet->canUndo() || m_sheet->canRedo())
            m_sheet->putAway();
        else
            m_kept.remove(m_snip);
    }
    m_snip = 0;
    if (!m_sheet)
        return;
    m_sheet.reset();
    m_editor->end();
}

void Window::changed()
{
    if (m_snip)
        Snips::change(m_snip, [picture = m_sheet->picture()] { return Pipes::png(picture); });
    tellFacts();
}

// --- editing and saving ---

void Window::edit()
{
    if (isEditing() || m_view->picture().isNull() || isFullScreen())
        return;
    ++m_film; // It stops at this picture.
    m_sheet = std::make_shared<Sheet>(m_view->picture());
    layOut();
    m_view->revise(m_sheet->picture());
    m_editor->begin(m_sheet.get(), true);
    m_view->setFocus();
    tellFacts();
}

void Window::endEditing()
{
    if (!m_sheet || m_snip)
        return;
    m_sheet.reset();
    m_editor->end();
    m_view->setPicture(m_picture.image, m_picture.copy);
    if (m_picture.film)
        play();
    tellFacts();
    written(); // Somebody else may have changed it meanwhile.
}

bool Window::canSave() const
{
    const QByteArray &f = m_picture.file;
    const bool possible = Save::canWrite(m_picture.format) || (m_picture.format == "tiff" && difference() >= 0);
    return !f.isEmpty() && !m_picture.film && possible && !access(f.constData(), W_OK) && !access(f.left(f.lastIndexOf('/') + 1).constData(), W_OK);
}

void Window::tell(const QString &title, const QString &text)
{
    m_asking = true;
    new Dialog(this, title, new Text(text), {tr("OK")}, [this](int) {
        m_asking = false;
        goOn();
    });
}

void Window::safely(const std::function<void()> &then)
{
    if (m_asking || m_saving)
        return;
    if (m_snip || !m_sheet || !m_sheet->isChanged())
        return then();
    m_asking = true;
    new Dialog(this, tr("Save changes?"), new Text(tr("Do you want to save your changes to %1?").arg(FileType::nameOf(m_picture.file))), {tr("Save"), tr("Don't save"), tr("Cancel")}, [this, then](int button) {
        m_asking = false;
        const auto next = m_next ? std::exchange(m_next, {}) : then; // The newer wish counts.
        if (button == 0)
            return save(next);
        if (button == 1) {
            endEditing();
            next();
        }
    });
}

// By how many quarters the picture in the window is turned against its file, or -1 if there are other changes too
int Window::difference() const
{
    const int turns = m_sheet ? m_sheet->onlyTurned() : 0;
    return m_sheet && !m_sheet->isOriginal() && !turns ? -1 : (m_turns + turns) & 3;
}

// In the background. done gets whether it worked.
void Window::write(const QByteArray &file, const QByteArray &format, const std::function<void(bool)> &done)
{
    m_saving = true;
    tellFacts();
    const int turns = file == m_picture.file && format == m_picture.format ? difference() : -1;
    m_writer.start([this, file, format, done, turns, picture = m_view->picture(), from = m_picture.file] {
        // A photo that was only turned keeps its quality.
        int error = turns > 0 ? Turn::turn(file, turns) : turns ? Turn::Cannot : 0;
        if (error == Turn::Cannot && Save::canWrite(format))
            error = Save::write(picture, file, format, from);
        QMetaObject::invokeMethod(this, [this, done, error] {
            m_saving = false;
            tellFacts();
            const bool closing = std::exchange(m_closing, false);
            if (error)
                tell(tr("The picture could not be saved"), tr("Make sure that the file is not write-protected and that there is enough space on the drive.")
                     + (error > 0 ? QStringLiteral("\n\n") + QString::fromLocal8Bit(std::strerror(error)) : QString()));
            done(!error);
            if (closing && !error)
                close();
            goOn();
        });
    });
}

void Window::save(const std::function<void()> &then)
{
    if (m_view->picture().isNull())
        return;
    if (!isEditing() || !canSave())
        return saveAs(then);
    m_editor->escape(); // A part that is only chosen so far does not count.
    if (!m_sheet->isChanged() && !m_turns)
        return then ? then() : endEditing();
    const QByteArray file = m_picture.file;
    write(file, m_picture.format, [this, file, then](bool ok) {
        if (!ok)
            return;
        m_sheet.reset();
        m_editor->end();
        m_reader->forget(file);
        if (then)
            then();
        else
            go(file);
    });
}

void Window::saveAs(const std::function<void()> &then)
{
    if (m_view->picture().isNull())
        return;
    m_editor->escape();
    const QStringList filters = Save::filters();
    const Save::Format *format = m_snip ? &Save::formats().first() : Save::formatOf(QString::fromUtf8(m_picture.file));
    QString chosen = filters.value(format ? format - &Save::formats().first() : 1), name;
    if (m_snip) {
        const QString folder = state().value(QStringLiteral("folder")).toString();
        name = (QFileInfo(folder).isDir() ? folder : QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)) + QDateTime::currentDateTime().toString(QStringLiteral("'/Annotation 'yyyy-MM-dd HHmmss'.png'"));
    } else {
        name = QString::fromUtf8(m_picture.file);
        if (!format)
            name = name.left(name.size() - QFileInfo(name).suffix().size()) + QStringLiteral("jpg");
    }
    m_asking = true;
    for (bool again = true; again;) {
        name = QFileDialog::getSaveFileName(this, tr("Save As"), name, filters.join(QStringLiteral(";;")), &chosen);
        again = !name.isEmpty() && !(format = Save::formatOf(name));
        if (!again)
            break;
        // A name without an ending gets the one of the chosen format. If there is such a file already, the question comes again.
        name += u'.' + Save::formats()[qMax<qsizetype>(0, filters.indexOf(chosen))].endings.first();
        format = Save::formatOf(name);
        again = QFileInfo::exists(name);
    }
    m_asking = false;
    if (name.isEmpty())
        return goOn();
    const QByteArray file = QFile::encodeName(name);
    if (m_snip)
        state().setValue(QStringLiteral("folder"), QFileInfo(name).path());
    write(file, format->name, [this, file, then](bool ok) {
        if (!ok)
            return;
        if (m_snip) {
            m_sheet->setSaved();
            m_note = tr("Saved");
        } else if (isEditing()) { // The new one is shown from now on.
            m_sheet.reset();
            m_editor->end();
            if (!then)
                open({file});
        } else {
            written(); // It can be the same file.
        }
        tellFacts();
        if (then)
            then();
    });
}

// --- what can be done with it ---

// Only in the window, until another picture comes. Editing is there for changing the file.
void Window::turn(int steps)
{
    if (isEditing())
        return m_editor->turn(steps);
    if (m_picture.image.isNull())
        return;
    const auto turned = [steps](const QImage &i) { return i.transformed(QTransform().rotate(90 * steps)); };
    m_turns = (m_turns + steps) & 3;
    m_picture.image = turned(m_picture.image);
    m_picture.copy = {};
    if (m_picture.film) {
        m_picture.film->turns = m_turns;
        m_view->change(turned(m_view->picture()));
    } else {
        m_view->setPicture(m_picture.image);
    }
    tellFacts();
}

void Window::remove(bool forGood)
{
    const QByteArray file = m_picture.file;
    if (file.isEmpty() || isEditing())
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
        QThreadPool::globalInstance()->start([done, picture] { done->set_value(Pipes::png(picture)); });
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
    if (m_view->picture().isNull())
        return;
    if (m_snip) // It is there already, unless something else was copied meanwhile.
        return Snips::change(m_snip, [picture = m_sheet->picture()] { return Pipes::png(picture); });
    const bool same = !m_turns && !(m_sheet && m_sheet->isChanged()); // as in the file
    QGuiApplication::clipboard()->setMimeData(new PictureData(same ? m_picture.file : QByteArray(), m_view->picture()));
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
    if (m_asking || m_saving)
        return;
    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_PageUp: return go(-1);
    case Qt::Key_Right:
    case Qt::Key_PageDown: return go(1);
    case Qt::Key_Return:
    case Qt::Key_Enter: return m_editor->apply();
    case Qt::Key_Escape:
        if (isFullScreen())
            return setWindowState(windowState() & ~Qt::WindowFullScreen);
        if (!m_editor->escape() && isEditing() && !m_snip)
            safely([this] { endEditing(); });
        return;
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
    const QRect bars[] = {m_bar->geometry(), m_editor->geometry()};
    if (m_asking || m_saving || m_editor->isCropping() || (!isFullScreen() && (bars[0].contains(e->pos()) || (isEditing() && bars[1].contains(e->pos())))))
        return;
    QMenu m(this);
    // Ctrl+S saves the changes to a photo. Everywhere else it asks for a name.
    const bool over = isEditing() && canSave();
    QAction *as = over ? m_saveAs : m_save;
    const QString text = as->text();
    as->setText(tr("Save &as..."));
    if (isEditing() || m_snip) {
        if (m_view->picture().isNull())
            return;
        m.addAction(m_copy);
        if (over)
            m.addAction(m_save);
        m.addAction(as);
    } else if (isFile()) {
        m.addAction(m_edit);
        m.addSeparator();
        addPrograms(m.addMenu(tr("Open wit&h")));
        m.addAction(tr("Open f&ile location"), this, [this] { FileManager::show({m_picture.file}); });
        m.addSeparator();
        m.addActions({m_rightTurn, m_leftTurn});
        m.addSeparator();
        QMenu *set = m.addMenu(tr("Set &as"));
        set->addAction(tr("Desktop &background"), this, [this] { setAs(false); });
        set->addAction(tr("&Lock screen"), this, [this] { setAs(true); });
        set->setEnabled(!m_picture.image.isNull());
        m.addSeparator();
        m.addActions({m_copy, as});
        m.addSeparator();
        m.addActions({m_delete, m_properties});
    }
    if (!m.isEmpty())
        m.exec(e->globalPos());
    as->setText(text);
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "jobwindow.h"
#include "about.h"
#include "common/apps.h"
#include "common/data.h"
#include "common/filemanager.h"
#include "common/filetype.h"
#include "comparewindow.h"
#include "messages.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QFontMetricsF>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QThread>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <unistd.h>

static constexpr int wide = 447, side = 26, inner = 395, foot = 44, low = 133, high = 255;
static QByteArray folderOf(const QByteArray &file) { return file.left(qMax(qsizetype(1), file.lastIndexOf('/'))); }
static bool isBin(const QByteArray &folder) { return folder.endsWith("/files") && (folder.endsWith("/Trash/files") || folder.contains("/.Trash")); }
static QString number(qint64 n) { return QLocale().toString(n); }

// --- parts ---------------------------------------------------------------------------------------

namespace {
QPen dotted()
{
    QPen p(Qt::black, 1, Qt::CustomDashLine);
    p.setDashPattern({1, 1});
    return p;
}

// Pause and Cancel, which have no border
class Sign : public QAbstractButton
{
public:
    enum Kind { Pause, Go, Cancel };
    Sign(Kind kind, int x, const QString &name, QWidget *parent) : QAbstractButton(parent), m_kind(kind)
    {
        setGeometry(x, 33, 19, 19);
        setAttribute(Qt::WA_Hover);
        setName(name);
    }
    void setKind(Kind kind, const QString &name)
    {
        m_kind = kind;
        setName(name);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (isEnabled() && (underMouse() || isDown())) {
            p.fillRect(rect(), isDown() ? QColor(0x99, 0xd1, 0xff) : QColor(0xcc, 0xe8, 0xff));
            p.fillRect(rect().adjusted(1, 1, -1, -1), isDown() ? QColor(0xcc, 0xe8, 0xff) : QColor(0xe5, 0xf3, 0xff));
        }
        const QColor c = isEnabled() ? Qt::black : QColor(0xc4, 0xc4, 0xc4);
        if (m_kind == Pause) {
            p.fillRect(6, 5, 2, 8, c);
            p.fillRect(11, 5, 2, 8, c);
        } else {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(m_kind == Cancel ? QPen(c, 2, Qt::SolidLine, Qt::FlatCap) : Qt::NoPen);
            p.setBrush(m_kind == Cancel ? Qt::NoBrush : QBrush(c));
            if (m_kind == Cancel) {
                p.setClipRect(5, 5, 9, 8);
                p.drawLines({QLineF(5.5, 5, 13.5, 13), QLineF(13.5, 5, 5.5, 13)});
                p.setClipping(false);
            } else {
                p.drawPolygon(QPolygonF{{6, 5}, {8, 5}, {15, 9}, {8, 13}, {6, 13}});
            }
        }
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(dotted());
            p.setBrush(Qt::NoBrush);
            p.drawRect(0, 0, 18, 18);
        }
    }

private:
    void setName(const QString &name)
    {
        setToolTip(name);
        setAccessibleName(name);
    }
    Kind m_kind;
};

// "More details"
class More : public QAbstractButton
{
public:
    More(bool more, QWidget *parent) : QAbstractButton(parent)
    {
        setCheckable(true);
        setChecked(more);
        setAttribute(Qt::WA_Hover);
        resize(120, 21);
    }

protected:
    void nextCheckState() override {}
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QString text = isChecked() ? JobWindow::tr("Fewer details") : JobWindow::tr("More details");
        const bool strong = isEnabled() && (underMouse() || hasFocus());
        const QColor c = !isEnabled() ? QColor(0xc4, 0xc4, 0xc4) : strong ? Qt::black : QColor(0x9b, 0x9b, 0x9b);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(c, 1.2));
        p.drawEllipse(QRectF(0.6, 1.6, 17.8, 17.8));
        p.setPen(QPen(c, 1.6));
        const double y = isChecked() ? 12.5 : 8.5, tip = isChecked() ? 8.5 : 12.5;
        p.drawPolyline(QPolygonF{{5.5, y}, {9.5, tip}, {13.5, y}});
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(isEnabled() ? QColor(Qt::black) : QColor(0x6d, 0x6d, 0x6d));
        p.drawText(QPointF(24, 15), text);
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            p.setPen(dotted());
            p.drawRect(21, 0, qCeil(QFontMetricsF(font()).horizontalAdvance(text)) + 5, 20);
        }
    }
};

// One of the answers to "Replace or Skip Files"
class Option : public QAbstractButton
{
public:
    Option(const QString &icon, const QString &other, const QString &text, int y, QWidget *parent) : QAbstractButton(parent), m_icon(QIcon::fromTheme(icon, QIcon::fromTheme(other)))
    {
        setText(text);
        setGeometry(side, y, inner, 41);
        setAttribute(Qt::WA_Hover);
        QFont f = font();
        f.setPointSizeF(12);
        setFont(f);
    }

protected:
    void enterEvent(QEnterEvent *e) override
    {
        setFocus(Qt::MouseFocusReason);
        QAbstractButton::enterEvent(e);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (hasFocus() || isDown()) {
            p.fillRect(rect(), QColor(0x99, 0xd1, 0xff));
            p.fillRect(rect().adjusted(1, 1, -1, -1), isDown() ? QColor(0xb3, 0xdc, 0xff) : QColor(0xcc, 0xe8, 0xff));
        }
        p.drawPixmap(10, 12, m_icon.pixmap(QSize(16, 16), devicePixelRatio()));
        p.setPen(QColor(0x15, 0x1c, 0x55));
        p.setFont(font());
        QRectF r(31, 0, width() - 36, height());
        p.drawText(r, Qt::AlignVCenter | Qt::TextHideMnemonic, text());
    }

private:
    const QIcon m_icon;
};
} // namespace

// How fast it was at each part of the way
class Chart : public QWidget
{
public:
    explicit Chart(QWidget *parent) : QWidget(parent) { setGeometry(side, 59, inner, 80); }
    void add(double part, double speed, const QString &text)
    {
        const int to = qBound(0, int(std::lround(part * columns)), columns);
        while (m_speeds.size() < to)
            m_speeds << speed;
        m_now = speed;
        m_text = text;
        m_sum += speed;
        ++m_count;
        const double most = m_speeds.isEmpty() ? speed : qMax(speed, *std::max_element(m_speeds.cbegin(), m_speeds.cend())), top = qMax(2 * m_sum / m_count, 1.15 * most);
        m_top = m_top > 0 ? m_top + (top - m_top) * (top > m_top ? 0.5 : 0.1) : top; // It does not jump.
        update();
    }
    void setPaused(bool on)
    {
        m_paused = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QColor light(m_paused ? 0xf1e997 : 0xa7e591), lightLine(m_paused ? 0xebe183 : 0x8edd7b), dark(m_paused ? 0xb09800 : 0x06b025), line(m_paused ? 0xefeacc : 0xcdefd3);
        p.fillRect(rect(), QColor(0xbc, 0xbc, 0xbc));
        p.fillRect(rect().adjusted(1, 1, -1, -1), QColor(0xe6, 0xe6, 0xe6));
        p.translate(2, 2);
        const int done = int(m_speeds.size());
        p.fillRect(0, 0, columns, rows, Qt::white);
        p.fillRect(0, 0, done, rows, light);
        for (int x : {38, 77, 117, 156, 195, 234, 273, 313, 352})
            p.fillRect(x, 0, 1, rows, x < done ? lightLine : line);
        for (int y : {15, 30, 46, 61}) {
            p.fillRect(0, y, done, 1, lightLine);
            p.fillRect(done, y, columns - done, 1, line);
        }
        const auto height = [this](double speed) { return m_top > 0 ? qBound(0, int(std::lround(speed / m_top * rows)), rows - 1) : 0; };
        for (int x = 0; x < done; ++x)
            if (const int h = height(m_speeds[x]))
                p.fillRect(x, rows - h, 1, h, dark);
        if (m_paused || m_text.isEmpty())
            return;
        const int y = rows - 1 - height(m_now);
        p.fillRect(0, y, columns, 1, Qt::black);
        p.setPen(Qt::black);
        p.drawText(QPointF(columns - 5 - QFontMetricsF(font()).horizontalAdvance(m_text), y > 18 ? y - 4 : y + 14), m_text);
    }

private:
    static constexpr int columns = 391, rows = 76;
    QList<double> m_speeds;
    double m_now = 0, m_top = 0, m_sum = 0;
    int m_count = 0;
    QString m_text;
    bool m_paused = false;
};

// The bar of the small window
namespace {
class Bar : public QWidget
{
public:
    explicit Bar(QWidget *parent) : QWidget(parent) { setGeometry(side, 59, inner, 15); }
    void set(double part, bool paused) // below zero: nobody knows yet
    {
        m_part = part;
        m_paused = paused;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(0xbc, 0xbc, 0xbc));
        p.fillRect(rect().adjusted(1, 1, -1, -1), QColor(0xe6, 0xe6, 0xe6));
        const QRectF full(0, 1, width(), height() - 2);
        const QColor c = m_paused ? QColor(0xda, 0xda, 0x00) : QColor(0x06, 0xb0, 0x25);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const auto glow = [&](const QRectF &r, const QColor &of, double at, double size) {
            QLinearGradient g(at - size, 0, at + size, 0);
            g.setColorAt(0, QColor(of.red(), of.green(), of.blue(), 0));
            g.setColorAt(0.5, of);
            g.setColorAt(1, QColor(of.red(), of.green(), of.blue(), 0));
            p.fillRect(r, g);
        };
        if (m_part < 0) {
            glow(full, c, (now % 2200) / 2200. * (width() + 240) - 120, 60);
            return;
        }
        const QRectF done(0, 1, std::lround(m_part * width()), height() - 2);
        p.fillRect(done, c);
        if (!m_paused)
            glow(done, QColor(255, 255, 255, 110), (now % 3000) / 1400. * (width() + 200) - 100, 60);
    }

private:
    double m_part = -1;
    bool m_paused = false;
};
} // namespace

// --- the window ----------------------------------------------------------------------------------

JobWindow::JobWindow(FileJob::Kind kind, const QList<FileJob::Task> &tasks) :
    m_kind(kind), m_from(tasks.isEmpty() ? QByteArray() : folderOf(tasks.first().from)), m_to(tasks.isEmpty() || tasks.first().to.isEmpty() ? QByteArray() : folderOf(tasks.first().to)), m_job(kind, tasks),
    m_together(std::all_of(tasks.cbegin(), tasks.cend(), [this](const FileJob::Task &t) { return folderOf(t.to) == m_to; })), m_details(Labw10::settings().value(QStringLiteral("files/details")).toBool())
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    const auto there = [this](const auto &question) { // The job waits in its own thread.
        std::invoke_result_t<decltype(question)> answer{};
        QMetaObject::invokeMethod(this, [&] { answer = question(); }, Qt::BlockingQueuedConnection);
        return answer;
    };
    m_job.conflicts = [this, there](QList<FileJob::Conflict> &all) { return there([this, &all] { return decide(all); }); };
    m_job.trouble = [this, there](const FileJob::Trouble &t) { return there([this, &t] { return solve(t); }); };
    m_thread.reset(QThread::create([this] { m_job.run(); }));
    m_thread->setStackSize(FileJob::stack);
    connect(m_thread.get(), &QThread::finished, this, [this] {
        m_tick.stop();
        hide();
        Q_EMIT finished();
    });
    connect(&m_tick, &QTimer::timeout, this, &JobWindow::tick);
    m_clock.start();
    m_tick.start(100);
    m_thread->start();
}

JobWindow::~JobWindow()
{
    m_job.cancel();
    while (!m_thread->wait(20)) // It could just have a question.
        QCoreApplication::processEvents();
}

QLabel *JobWindow::line(const QString &text, int x, int baseline, int width, bool large)
{
    auto *l = new QLabel(text, this);
    if (large) {
        QFont f = font();
        f.setPointSizeF(12);
        l->setFont(f);
    }
    l->setTextFormat(Qt::PlainText);
    const QFontMetrics m(l->font());
    l->setGeometry(x, baseline - m.ascent(), width, m.height());
    l->show();
    return l;
}

// "Copying 3 items from Letters to Desktop", with links to the folders
void JobWindow::setHeadline(const QString &preparing)
{
    const QString all = number(qMax(qint64(1), m_state.allItems));
    const bool one = m_state.allItems == 1;
    QString text = preparing;
    if (text.isEmpty()) {
        switch (m_kind) {
        case FileJob::Copy: text = one ? tr("Copying 1 item from %2 to %3") : tr("Copying %1 items from %2 to %3"); break;
        case FileJob::Move: text = one ? tr("Moving 1 item from %2 to %3") : tr("Moving %1 items from %2 to %3"); break;
        case FileJob::Bin: text = one ? tr("Recycling 1 item from %2") : tr("Recycling %1 items from %2"); break;
        case FileJob::Delete: text = one ? tr("Deleting 1 item from %2") : tr("Deleting %1 items from %2"); break;
        }
    }
    const auto link = [this](const QByteArray &folder, const char *id) {
        const QString name = isBin(folder) ? tr("Recycle Bin") : folder == "/" ? tr("Computer") : FileType::nameOf(folder);
        return QStringLiteral("<a href='%1' style='color:#0066cc; text-decoration:none'>%2</a>").arg(QLatin1StringView(id), fontMetrics().elidedText(Messages::shown(name), Qt::ElideMiddle, 130).toHtmlEscaped());
    };
    text.replace(QStringLiteral("%1"), all).replace(QStringLiteral("%2"), link(m_from, "from")).replace(QStringLiteral("%3"), link(m_to, "to"));
    if (!m_headline) {
        m_headline = line({}, side, 24, inner);
        m_headline->setTextFormat(Qt::RichText);
        m_headline->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
        connect(m_headline, &QLabel::linkActivated, this, [this](const QString &id) {
            const QByteArray folder = id == u"from" ? m_from : m_to;
            isBin(folder) ? (void)Apps::start({QStringLiteral("pcmanfm-qt"), QStringLiteral("trash:///")}) : FileManager::open({folder});
        });
    }
    if (m_headline->text() != text)
        m_headline->setText(text);
}

void JobWindow::clear()
{
    for (QWidget *w : std::as_const(m_parts)) {
        w->hide(); // The next question can come before they are gone.
        w->deleteLater();
    }
    m_parts.clear();
    for (QWidget *w : std::initializer_list<QWidget *>{m_headline, m_percent, m_name, m_time, m_items, m_pause, m_stop, m_more, m_chart, m_bar})
        if (w)
            w->hide();
}

void JobWindow::turnTo(Page page, int height)
{
    clear();
    m_page = page;
    setFixedSize(wide, height);
    if (!m_more) {
        m_more = new More(m_details, this);
        connect(m_more, &QAbstractButton::clicked, this, [this] {
            m_details = !m_details;
            Labw10::settings().setValue(QStringLiteral("files/details"), m_details);
            m_more->setChecked(m_details);
            showProgress();
            m_more->setFocus();
        });
    }
    m_more->move(side, height - 32);
    m_more->setEnabled(page == Progress);
    m_more->show();
    if (m_headline)
        m_headline->show();
    update();
}

void JobWindow::showProgress()
{
    turnTo(Progress, m_details ? high : low);
    if (!m_percent) {
        m_percent = line({}, side, 46, 320, true);
        m_pause = new Sign(Sign::Pause, 356, tr("Pause the operation"), this);
        m_stop = new Sign(Sign::Cancel, 403, tr("Cancel the operation"), this);
        connect(m_pause, &QAbstractButton::clicked, this, [this] {
            m_paused = !m_paused;
            m_job.pause(m_paused);
            static_cast<Sign *>(m_pause)->setKind(m_paused ? Sign::Go : Sign::Pause, m_paused ? tr("Resume the operation") : tr("Pause the operation"));
            m_speeds.clear();
            m_lastText = 0;
            tick();
        });
        connect(m_stop, &QAbstractButton::clicked, this, &JobWindow::stop);
        m_chart = new Chart(this);
        m_bar = new Bar(this);
        m_name = line({}, side, 161, inner);
        m_time = line({}, side, 177, inner);
        m_items = line({}, side, 193, inner);
    }
    for (QWidget *w : std::initializer_list<QWidget *>{m_percent, m_pause, m_stop})
        w->show();
    for (QWidget *w : std::initializer_list<QWidget *>{m_chart, m_name, m_time, m_items})
        w->setVisible(m_details);
    m_bar->setVisible(!m_details);
    m_lastText = 0;
    tick();
}

void JobWindow::appear()
{
    show();
    raise();
    activateWindow();
}

// "1 minute and 20 seconds"
static QString span(double seconds)
{
    const auto tr = [](const char *text) { return JobWindow::tr(text); };
    qint64 s = qMax(5, int(std::ceil(seconds / 5)) * 5);
    if (s < 60)
        return tr("%1 seconds").arg(s);
    if (s < 3600) {
        const qint64 m = s / 60;
        s %= 60;
        return m == 1 ? (s ? tr("1 minute and %1 seconds").arg(s) : tr("60 seconds")) : s ? tr("%1 minutes and %2 seconds").arg(m).arg(s) : tr("%1 minutes").arg(m);
    }
    const qint64 h = s / 3600, m = s % 3600 / 60;
    if (h >= 24)
        return tr("More than 1 day");
    return h == 1 ? (m ? tr("1 hour and %1 minutes").arg(m) : tr("1 hour")) : m ? tr("%1 hours and %2 minutes").arg(h).arg(m) : tr("%1 hours").arg(h);
}

void JobWindow::tick()
{
    if (m_page != Progress)
        return;
    m_state = m_job.state();
    const qint64 now = m_clock.elapsed();
    // A small file takes about as long as this much of a large one.
    const double each = byBytes() ? 100e3 : 1, all = (byBytes() ? m_state.allBytes : 0) + each * m_state.allItems, work = (byBytes() ? m_state.bytes : 0) + each * m_state.items;
    const double part = m_state.counting || all <= 0 ? 0 : qBound(0., work / all, 1.);
    if (!m_shown) { // not for something that is done in a moment
        if (now > 600 && (m_state.counting || part <= 0 || now * (1 - part) / part > 400)) {
            m_shown = true;
            showProgress();
            appear();
        }
        return;
    }

    const bool stopping = m_job.isCancelled();
    if (!m_paused && !m_state.counting) {
        m_speeds << Speed{now, m_state.items, m_state.bytes, work};
        while (m_speeds.size() > 2 && m_speeds.first().ms < now - 10000)
            m_speeds.removeFirst();
    }
    double speed = 0, rate = 0;
    if (m_speeds.size() > 1) {
        const Speed &last = m_speeds.last(), &first = m_speeds.first(), &near = *std::find_if(m_speeds.cbegin(), m_speeds.cend(), [&](const Speed &s) { return s.ms > now - 3000; });
        if (last.ms > near.ms)
            speed = double(byBytes() ? last.bytes - near.bytes : last.items - near.items) * 1000 / (last.ms - near.ms);
        if (last.ms > first.ms + 2500)
            rate = (last.work - first.work) / (last.ms - first.ms);
    }
    if (!m_paused && !stopping && !m_state.counting && m_speeds.size() > 1)
        m_chart->add(part, speed, byBytes() ? tr("Speed: %1/s").arg(Labw10::inBytes(qint64(speed))) : tr("Speed: %1 items/s").arg(number(qint64(speed))));
    m_chart->setPaused(m_paused);
    static_cast<Bar *>(m_bar)->set(m_state.counting ? -1 : part, m_paused);
    if (now - m_lastText < 250 && m_lastText)
        return;
    m_lastText = now;

    QString text;
    if (m_state.counting) {
        setHeadline(m_kind == FileJob::Copy ? tr("Preparing to copy from %2 to %3") : m_kind == FileJob::Move ? tr("Preparing to move from %2 to %3") : m_kind == FileJob::Bin ? tr("Preparing to recycle from %2") : tr("Preparing to delete from %2"));
        text = m_state.allItems ? tr("Discovered %1 items (%2)...").arg(number(m_state.allItems), Labw10::inBytes(m_state.allBytes)) : tr("Calculating...");
    } else {
        setHeadline();
        text = tr("%1% complete").arg(int(part * 100));
    }
    if (stopping)
        text = tr("Canceling - %1").arg(text);
    else if (m_paused)
        text = tr("Paused - %1").arg(text);
    m_percent->setText(text);
    setWindowTitle(text);
    m_pause->setEnabled(!stopping);
    m_stop->setEnabled(!stopping);
    if (!m_details)
        return;
    const QString name = FileType::nameOf(m_state.name);
    m_name->setText(tr("Name:") + QStringLiteral("  ") + fontMetrics().elidedText(Messages::shown(name), Qt::ElideMiddle, inner - 50));
    if (rate > 0)
        m_left = tr("About %1").arg(span((all - work) / rate / 1000));
    m_time->setText(tr("Time remaining:") + QStringLiteral("  ") + (stopping ? QString() : m_left.isEmpty() ? tr("Calculating...") : m_left));
    const qint64 items = m_state.allItems - m_state.items, bytes = m_state.allBytes - m_state.bytes;
    m_items->setText(tr("Items remaining:") + QStringLiteral("  ") + (m_state.allBytes ? tr("%1 (%2)").arg(number(items), Labw10::inBytes(bytes)) : number(items)));
}

void JobWindow::stop()
{
    m_job.cancel();
    if (m_question.isRunning())
        m_question.exit(-1);
    m_lastText = 0;
    if (m_page == Progress && m_shown)
        tick();
}

void JobWindow::closeEvent(QCloseEvent *e)
{
    // The second time it goes away, even if a drive does not answer any more.
    if (m_job.isCancelled())
        return;
    e->ignore();
    stop();
}

void JobWindow::keyPressEvent(QKeyEvent *e)
{
    if (auto *b = qobject_cast<QAbstractButton *>(focusWidget()); b && !qobject_cast<QCheckBox *>(b) && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter))
        b->click();
    else if (m_page == Progress)
        QWidget::keyPressEvent(e);
    else if (e->key() == Qt::Key_Escape)
        stop();
    else if (e->key() == Qt::Key_Down || e->key() == Qt::Key_Up)
        focusNextPrevChild(e->key() == Qt::Key_Down);
}

void JobWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    p.fillRect(0, height() - foot, width(), 1, QColor(0xe3, 0xe3, 0xe3));
}

// --- questions -----------------------------------------------------------------------------------

int JobWindow::wait(const QString &title)
{
    setWindowTitle(title);
    m_shown = true;
    appear();
    const int answer = m_question.exec();
    m_speeds.clear();
    for (QWidget *w : std::as_const(m_parts))
        w->setEnabled(false);
    QTimer::singleShot(300, this, [this] { // Often it is done by then.
        if (!m_question.isRunning() && m_page != Progress)
            showProgress();
    });
    return m_job.isCancelled() ? -1 : answer;
}

bool JobWindow::decide(QList<FileJob::Conflict> &all)
{
    using Choice = FileJob::Conflict::Choice;
    if (m_job.isCancelled())
        return false;
    m_state = m_job.state();
    turnTo(Names, 253);
    setHeadline();
    m_headline->show();
    const bool one = all.size() == 1;
    const QString name = FileType::nameOf(all.first().to);
    QLabel *question = line({}, side, 53, inner, true);
    question->setText(one ? tr("The destination already has a file named \"%1\"").arg(QFontMetrics(question->font()).elidedText(Messages::shown(name), Qt::ElideMiddle, 110)) : tr("The destination has %1 files with the same names").arg(number(all.size())));
    m_parts << question;
    auto *replace = new Option(QStringLiteral("labw10-replace"), QStringLiteral("dialog-ok-apply"), one ? tr("&Replace the file in the destination") : tr("&Replace the files in the destination"), 71, this);
    auto *skip = new Option(QStringLiteral("labw10-skip"), QStringLiteral("edit-undo"), one ? tr("&Skip this file") : tr("&Skip these files"), 112, this);
    auto *compare = new Option(QStringLiteral("labw10-compare"), QStringLiteral("edit-copy"), one ? tr("&Compare info for both files") : tr("&Let me decide for each file"), 153, this);
    connect(replace, &QAbstractButton::clicked, this, [this] { m_question.exit(Choice::Replace); });
    connect(skip, &QAbstractButton::clicked, this, [this] { m_question.exit(Choice::Skip); });
    connect(compare, &QAbstractButton::clicked, this, [this, &all] {
        if (CompareWindow(all, m_kind == FileJob::Move, this).exec() == QDialog::Accepted)
            m_question.exit(Choice::Both); // Each one has its choice.
    });
    for (Option *o : {replace, skip, compare}) {
        o->show();
        m_parts << o;
    }
    replace->setFocus();
    const int answer = wait(tr("Replace or Skip Files"));
    if (answer < 0)
        return false;
    if (answer != Choice::Both)
        for (FileJob::Conflict &c : all)
            c.choice = Choice(answer);
    return true;
}

FileJob::Answer JobWindow::solve(const FileJob::Trouble &t)
{
    if (m_job.isCancelled())
        return FileJob::Cancel;
    m_state = m_job.state();
    const bool folder = S_ISDIR(t.stat.st_mode), arrives = m_kind == FileJob::Copy || m_kind == FileJob::Move;
    const QString name = Messages::shown(FileType::nameOf(t.file));
    const QByteArray target = folderOf(t.to);
    const bool denied = arrives && (t.error == EACCES || t.error == EPERM || t.error == EROFS) && access(target.constData(), W_OK);
    QString title = tr("1 Interrupted Action"), text;
    bool again = true, forGood = false;
    switch (t.error) {
    case EACCES:
    case EPERM:
        title = denied ? tr("Destination Folder Access Denied") : folder ? tr("Folder Access Denied") : tr("File Access Denied");
        text = tr("You need permission to perform this action");
        break;
    case EROFS: text = tr("The drive is write-protected."); break;
    case ENOENT:
        title = tr("Item Not Found");
        text = tr("Could not find this item. It is no longer there. Verify the item's location and try again.");
        break;
    case ENOSPC:
    case EDQUOT:
        text = tr("There is not enough space on %1. You need an additional %2 to copy these files.").arg(About::driveName(target), Labw10::inBytes(t.missing));
        break;
    case EFBIG:
        title = tr("File Too Large");
        text = tr("The file '%1' is too large for the destination file system.").arg(fontMetrics().elidedText(name, Qt::ElideMiddle, 120));
        again = false;
        break;
    case ENAMETOOLONG: text = tr("The file name would be too long for the destination folder."); again = false; break;
    case EINVAL:
    case EILSEQ: text = tr("The destination drive does not allow this name."); again = false; break;
    case EBUSY: text = tr("The action can't be completed because another drive is connected to this folder, or it is in use."); break;
    case FileJob::IntoItself: text = tr("The destination folder is a subfolder of the source folder."); again = false; break;
    case FileJob::SamePlace: text = tr("The source and destination file names are the same."); again = false; break;
    case FileJob::FileThere: text = tr("There is already a file with the same name as the folder name you specified. Specify a different name."); break;
    case FileJob::FolderThere: text = tr("There is already a folder with the same name as the file name you specified. Specify a different name."); break;
    case FileJob::WrongKind: text = tr("This is not a real file, but a connection between programs. It cannot be copied."); again = false; break;
    case FileJob::Unwritten: text = tr("The drive could not take everything. The files that were copied last may be damaged there. The originals are still in their place."); again = false; break;
    default: text = tr("An unexpected error is keeping you from doing this: %1").arg(Messages::reason(t.error)); break;
    }
    // Some drives have no bin, or nobody may use it. If it cannot leave its folder, deleting it for good does not work either.
    if (m_kind == FileJob::Bin && t.error != ENOENT && !access(folderOf(t.file).constData(), W_OK) && (m_goes.isEmpty() || (t.file != m_goes && !t.file.startsWith(m_goes + '/')))) {
        title = folder ? tr("Delete Folder") : tr("Delete File");
        text = tr("'%1' can't be moved to the Recycle Bin. Do you want to permanently delete it?").arg(fontMetrics().elidedText(name, Qt::ElideMiddle, 120));
        forGood = true;
        again = false;
    }
    const int key = forGood ? -t.error : t.error;
    if (m_always.contains(key)) {
        m_goes = forGood ? t.file : m_goes;
        return m_always.value(key);
    }

    // The text can be longer than one line.
    const int more = qMax(0, fontMetrics().boundingRect(QRect(0, 0, inner, 1000), Qt::TextWordWrap, text).height() - fontMetrics().height());
    // Leaving out one of them does not help if all go to the same folder, and nothing can be put there.
    const bool several = m_state.allItems > 1, hopeless = (denied && m_together && target == m_to) || (t.error == ENOSPC && !several);
    const int extra = more + (several && !hopeless ? 26 : 0), tall = 191 + extra;
    turnTo(Problem, tall);
    m_headline ? m_headline->hide() : void();
    QLabel *what = line(text, side, 24, inner);
    what->setWordWrap(true);
    what->resize(inner, what->height() + more);
    m_parts << what;

    auto *picture = new QLabel(this);
    picture->setGeometry(28, 33 + more, 64, 64);
    const bool full = t.error == ENOSPC;
    const QByteArray about = denied ? target : t.file;
    picture->setPixmap(full ? About::drivePicture(target, 64, devicePixelRatio()) : About::picture(about, 64, devicePixelRatio()));
    picture->setAlignment(Qt::AlignCenter);
    picture->show();
    m_parts << picture;
    const QStringList facts = full ? About::driveFacts(target) : About::facts(about);
    for (int i = 0; i < facts.size(); ++i)
        m_parts << line(fontMetrics().elidedText(facts[i], Qt::ElideMiddle, wide - 95 - side), 95, 64 + more - int(facts.size()) * 15 / 2 + 12 + i * 15, wide - 95 - side);

    QCheckBox *all = nullptr;
    if (several && !hopeless) {
        all = new QCheckBox(tr("Do this for &all current items"), this);
        all->setGeometry(95, 105 + more, 300, 19);
        all->show();
        m_parts << all;
    }
    QPushButton *first = nullptr;
    int x = 329;
    const auto button = [&](const QString &text, int answer) {
        auto *b = new QPushButton(text, this);
        b->setGeometry(x, 107 + extra, 91, 24);
        b->setAutoDefault(true);
        connect(b, &QPushButton::clicked, this, [this, answer] { m_question.exit(answer); });
        b->show();
        m_parts << b;
        x -= 103;
        first = b;
        return b;
    };
    button(tr("Cancel"), -1);
    if (!hopeless)
        button(forGood ? tr("&No") : tr("&Skip"), FileJob::Leave);
    if (again)
        button(tr("T&ry Again"), FileJob::Again);
    if (forGood)
        button(tr("&Yes"), FileJob::ForGood);
    for (qsizetype i = m_parts.size() - 1; i > 0 && qobject_cast<QPushButton *>(m_parts[i]); --i)
        if (qobject_cast<QPushButton *>(m_parts[i - 1]))
            setTabOrder(m_parts[i], m_parts[i - 1]);
    first->setFocus();
    const int answer = wait(title);
    if (answer < 0) {
        m_job.cancel();
        return FileJob::Cancel;
    }
    if (all && all->isChecked() && answer != FileJob::Again)
        m_always.insert(key, FileJob::Answer(answer));
    if (answer == FileJob::ForGood)
        m_goes = t.file;
    return FileJob::Answer(answer);
}

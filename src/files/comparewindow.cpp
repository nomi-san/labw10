// SPDX-License-Identifier: GPL-2.0-or-later
#include "comparewindow.h"
#include "common/data.h"
#include "common/filemanager.h"
#include "common/filetype.h"
#include "about.h"
#include "messages.h"

#include <QAbstractScrollArea>
#include <QCheckBox>
#include <QDateTime>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionButton>
#include <algorithm>

static constexpr int wide = 526, tall = 493, top = 99, bar = 43, second = 242; // second: how far the other side is
static bool isNewer(const struct stat &a, const struct stat &b) { return a.st_mtim.tv_sec > b.st_mtim.tv_sec; }
static bool isEqual(const FileJob::Conflict &c) { return c.source.st_mtim.tv_sec == c.target.st_mtim.tv_sec && c.source.st_size == c.target.st_size; }

class PairList : public QAbstractScrollArea
{
    Q_OBJECT
public:
    static constexpr int row = 104;
    explicit PairList(const QList<FileJob::Conflict> &all, QWidget *parent) : QAbstractScrollArea(parent), m_all(all)
    {
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        verticalScrollBar()->setSingleStep(row / 3);
        for (QList<bool> &side : m_ticked)
            side.fill(false, all.size());
        setHiding(false);
    }
    bool isTicked(qsizetype i, int side) const { return m_ticked[side][i]; }
    void tickAll(int side, bool on)
    {
        m_ticked[side].fill(on);
        viewport()->update();
    }
    void setHiding(bool equal) // the pairs with the same date and size, which are skipped then
    {
        m_shown.clear();
        for (qsizetype i = 0; i < m_all.size(); ++i)
            if (!equal || !isEqual(m_all[i]))
                m_shown << i;
        m_at = 0;
        resizeEvent(nullptr);
        viewport()->update();
    }
    bool isHidden(qsizetype i) const { return !std::binary_search(m_shown.cbegin(), m_shown.cend(), i); }

Q_SIGNALS:
    void changed();

protected:
    void resizeEvent(QResizeEvent *) override
    {
        verticalScrollBar()->setPageStep(viewport()->height());
        verticalScrollBar()->setRange(0, qMax(0, int(m_shown.size()) * row - viewport()->height()));
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        const qsizetype i = (e->position().toPoint().y() + verticalScrollBar()->value()) / row;
        const int side = e->position().x() >= 25 + second;
        if (e->button() != Qt::LeftButton || i >= m_shown.size())
            return;
        m_at = i;
        m_side = side;
        toggle();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        switch (e->key()) {
        case Qt::Key_Up: m_at = qMax(qsizetype(0), m_at - 1); break;
        case Qt::Key_Down: m_at = qBound(qsizetype(0), m_at + 1, qMax(qsizetype(0), m_shown.size() - 1)); break;
        case Qt::Key_Left: m_side = 0; break;
        case Qt::Key_Right: m_side = 1; break;
        case Qt::Key_Space: toggle(); break;
        default: return QAbstractScrollArea::keyPressEvent(e);
        }
        const int y = int(m_at) * row;
        verticalScrollBar()->setValue(qBound(y + row - viewport()->height(), verticalScrollBar()->value(), y));
        viewport()->update();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(viewport());
        p.fillRect(rect(), Qt::white);
        const int off = verticalScrollBar()->value();
        for (qsizetype n = off / row; n < m_shown.size() && n * row < off + viewport()->height(); ++n) {
            const FileJob::Conflict &c = m_all[m_shown[n]];
            const int y = int(n) * row - off;
            p.setPen(QColor(0x6d, 0x6d, 0x6d));
            p.drawText(QPointF(26, y + 17), fontMetrics().elidedText(Messages::shown(FileType::nameOf(c.to)), Qt::ElideMiddle, viewport()->width() - 52));
            for (int side : {0, 1}) {
                const struct stat &s = side ? c.target : c.source, &other = side ? c.source : c.target;
                const int x = side * second;
                QStyleOptionButton box;
                box.initFrom(this);
                box.rect = QRect(25 + x, y + 29, 13, 13);
                box.state = QStyle::State_Enabled | (m_ticked[side][m_shown[n]] ? QStyle::State_On : QStyle::State_Off);
                style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &box, &p, this);
                const QPixmap picture = pictureOf(side ? c.to : c.from);
                p.drawPixmap(QPointF(43 + x + (64 - picture.deviceIndependentSize().width()) / 2, y + 30), picture);
                p.setPen(Qt::black);
                line(p, 112 + x, y + 39, Labw10::dateAndTime(QDateTime::fromSecsSinceEpoch(s.st_mtim.tv_sec)), isNewer(s, other));
                line(p, 112 + x, y + 54, Labw10::inBytes(s.st_size), s.st_size > other.st_size);
                if (hasFocus() && n == m_at && side == m_side && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
                    QPen dots(Qt::black, 1, Qt::CustomDashLine);
                    dots.setDashPattern({1, 1});
                    p.setPen(dots);
                    p.drawRect(22 + x, y + 26, second - 12, 70);
                }
            }
            p.fillRect(0, y + row - 1, viewport()->width(), 1, QColor(0xe3, 0xe3, 0xe3));
        }
    }

private:
    void toggle()
    {
        if (m_at >= m_shown.size())
            return;
        bool &b = m_ticked[m_side][m_shown[m_at]];
        b = !b;
        viewport()->update();
        Q_EMIT changed();
    }
    void line(QPainter &p, int x, int y, const QString &text, bool bold)
    {
        QFont f = font();
        f.setBold(bold);
        p.setFont(f);
        p.drawText(QPointF(x, y), text);
        p.setFont(font());
    }
    QPixmap pictureOf(const QByteArray &file)
    {
        auto found = m_pictures.constFind(file);
        if (found != m_pictures.cend())
            return *found;
        if (m_pictures.size() > 300)
            m_pictures.clear();
        return *m_pictures.insert(file, About::picture(file, 64, devicePixelRatioF()));
    }

    const QList<FileJob::Conflict> &m_all;
    QList<bool> m_ticked[2];
    QList<qsizetype> m_shown;
    QHash<QByteArray, QPixmap> m_pictures;
    qsizetype m_at = 0;
    int m_side = 0;
};

CompareWindow::CompareWindow(QList<FileJob::Conflict> &all, bool moves, QWidget *parent) : QDialog(parent), m_list(new PairList(all, this)), m_new(new QCheckBox(this)), m_old(new QCheckBox(this))
{
    setWindowTitle(all.size() == 1 ? tr("1 File Conflict") : tr("%1 Total File Conflicts").arg(QLocale().toString(all.size())));
    setFixedSize(wide, tall);
    const auto line = [this](const QString &text, int x, int baseline, int width) {
        auto *l = new QLabel(text, this);
        l->setGeometry(x, baseline - fontMetrics().ascent(), width, fontMetrics().height());
        return l;
    };
    QFont large = font();
    large.setPointSizeF(12);
    QLabel *head = line(tr("Which files do you want to keep?"), 26, 28, 470);
    head->setFont(large);
    head->setGeometry(26, 28 - QFontMetrics(large).ascent(), 470, QFontMetrics(large).height());
    QPalette blue = head->palette();
    blue.setColor(QPalette::WindowText, QColor(0x00, 0x33, 0x99));
    head->setPalette(blue);
    line(moves ? tr("If you select both versions, the moved file will have a number added to its name.") : tr("If you select both versions, the copied file will have a number added to its name."), 26, 45, 470);
    const auto side = [&](QCheckBox *box, int x, const QString &text, const QByteArray &file, int which) {
        const QByteArray folder = file.left(qMax(qsizetype(1), file.lastIndexOf('/')));
        const QString name = folder == "/" ? tr("Computer") : FileType::nameOf(folder);
        box->setGeometry(x, 73, 13, 13);
        box->setAccessibleName(QString(text).arg(name));
        auto *l = line({}, x + 18, 84, 220);
        l->setText(text.arg(QStringLiteral("<a href='x' style='color:#0066cc; text-decoration:none'>%1</a>").arg(fontMetrics().elidedText(Messages::shown(name), Qt::ElideMiddle, 110).toHtmlEscaped())));
        connect(l, &QLabel::linkActivated, this, [folder] { FileManager::open({folder}); });
        connect(box, &QCheckBox::clicked, this, [this, which](bool on) { m_list->tickAll(which, on); });
    };
    side(m_new, 25, tr("Files from %1"), all.first().from, 0);
    side(m_old, 25 + second, tr("Files already in %1"), all.first().to, 1);
    m_list->setGeometry(0, top, wide, tall - top - bar);
    connect(m_list, &PairList::changed, this, [this, &all] {
        for (int side : {0, 1}) {
            bool every = true;
            for (qsizetype i = 0; i < all.size(); ++i)
                every &= m_list->isTicked(i, side);
            (side ? m_old : m_new)->setChecked(every);
        }
    });

    const auto equal = std::count_if(all.cbegin(), all.cend(), isEqual);
    auto *skip = new QCheckBox(equal == 1 ? tr("&Skip 1 file with the same date and size") : tr("&Skip %1 files with the same date and size").arg(QLocale().toString(equal)), this);
    skip->setGeometry(10, 462, 300, 19);
    skip->setEnabled(equal > 0);
    connect(skip, &QCheckBox::toggled, m_list, &PairList::setHiding);
    auto *go = new QPushButton(tr("C&ontinue"), this), *cancel = new QPushButton(tr("Cancel"), this);
    go->setGeometry(325, 460, 91, 24);
    cancel->setGeometry(424, 460, 91, 24);
    go->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(go, &QPushButton::clicked, this, [this, &all] {
        for (qsizetype i = 0; i < all.size(); ++i) {
            const bool fresh = m_list->isTicked(i, 0) && !m_list->isHidden(i), old = m_list->isTicked(i, 1);
            all[i].choice = fresh ? (old ? FileJob::Conflict::Both : FileJob::Conflict::Replace) : FileJob::Conflict::Skip;
        }
        accept();
    });
    m_list->setFocus();
}

void CompareWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::white);
    p.fillRect(0, top - 1, width(), 1, QColor(0xe3, 0xe3, 0xe3));
    p.fillRect(0, tall - bar, width(), bar, QColor(0xf0, 0xf0, 0xf0));
    p.fillRect(0, tall - bar, width(), 1, QColor(0xe3, 0xe3, 0xe3));
}

#include "comparewindow.moc"

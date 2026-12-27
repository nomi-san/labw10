// SPDX-License-Identifier: GPL-2.0-or-later
#include "iconchoice.h"
#include "common/apps.h"

#include <QAbstractListModel>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QStyledItemDelegate>

namespace {
// Names, whose icons are read only when they can be seen
class Icons : public QAbstractListModel
{
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_names.size()); }
    QVariant data(const QModelIndex &i, int role) const override
    {
        if (role == Qt::DecorationRole)
            return Apps::icon(m_names[i.row()]);
        return role == Qt::ToolTipRole || role == Qt::AccessibleTextRole ? m_names[i.row()] : QVariant();
    }
    void setNames(const QStringList &names)
    {
        beginResetModel();
        m_names = names;
        endResetModel();
    }
    const QStringList &names() const { return m_names; }

private:
    QStringList m_names;
};

class Cell : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {38, 43}; }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        if (o.state & QStyle::State_Selected)
            p->fillRect(o.rect, o.palette.color(QPalette::Highlight));
        const QPixmap icon = Apps::picture(i.data(Qt::DecorationRole).value<QIcon>(), 32, p->device()->devicePixelRatioF());
        p->drawPixmap(o.rect.x() + 3, o.rect.y() + 5, icon);
    }
};
} // namespace

// What the theme has for programs, places and files. Those for buttons would be too small.
static QStringList themeIcons()
{
    static const QStringList kinds{QStringLiteral("apps"), QStringLiteral("places"), QStringLiteral("devices"), QStringLiteral("categories"), QStringLiteral("mimetypes"), QStringLiteral("legacy")};
    QSet<QString> all;
    for (const QString &path : QIcon::themeSearchPaths())
        for (const QString &theme : {QIcon::themeName(), QStringLiteral("hicolor")}) {
            const QDir dir(path + u'/' + theme);
            for (const QString &part : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                for (const QString &inside : QDir(dir.filePath(part)).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                    if (kinds.contains(inside) || kinds.contains(part)) // 48x48/apps, or apps/48
                        for (const QString &file : QDir(dir.filePath(part) + u'/' + inside).entryList({QStringLiteral("*.png"), QStringLiteral("*.svg")}, QDir::Files))
                            all << file.chopped(4);
        }
    all.removeIf([](const QString &n) { return n.endsWith(u"-symbolic"); });
    QStringList names(all.cbegin(), all.cend());
    names.sort(Qt::CaseInsensitive);
    return names;
}

IconChoice::IconChoice(const QString &icon, QWidget *parent) : QDialog(parent), m_name(new QLineEdit(this)), m_list(new QListView(this))
{
    // The places are those of Windows.
    setWindowTitle(tr("Change Icon"));
    setFixedSize(290, 325);
    auto *look = new QLabel(tr("&Name of the icon, or a picture:"), this), *select = new QLabel(tr("&Select an icon from the list below:"), this);
    look->setBuddy(m_name);
    look->setGeometry(11, 11, 269, 16);
    m_name->setGeometry(11, 28, 185, 23);
    auto *browse = new QPushButton(tr("&Browse..."), this), *ok = new QPushButton(tr("OK"), this), *cancel = new QPushButton(tr("Cancel"), this);
    browse->setGeometry(203, 28, 75, 23);
    select->setBuddy(m_list);
    select->setGeometry(11, 59, 269, 16);
    m_list->setGeometry(11, 76, 268, 199);
    m_list->setModel(new Icons(m_list));
    m_list->setItemDelegate(new Cell(m_list));
    m_list->setFlow(QListView::TopToBottom);
    m_list->setWrapping(true);
    m_list->setUniformItemSizes(true);
    m_list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    ok->setGeometry(122, 291, 75, 23);
    cancel->setGeometry(203, 291, 75, 23);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(browse, &QPushButton::clicked, this, &IconChoice::browse);
    connect(m_list, &QListView::doubleClicked, this, &QDialog::accept);
    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &i) {
        if (i.isValid() && m_list->hasFocus())
            m_name->setText(static_cast<Icons *>(m_list->model())->names()[i.row()]);
    });
    connect(m_name, &QLineEdit::editingFinished, this, [this] { show(m_name->text()); });
    show(icon);
    m_list->setFocus();
}

QString IconChoice::icon() const { return m_name->text().trimmed(); }

// A picture is the only one in the list, as in Windows, where a file has its own icons.
void IconChoice::show(const QString &icon)
{
    auto *all = static_cast<Icons *>(m_list->model());
    const bool file = icon.startsWith(u'/');
    if (file ? all->names() != QStringList{icon} : all->names().size() < 2)
        all->setNames(file ? QStringList{icon} : themeIcons());
    if (m_name->text() != icon)
        m_name->setText(icon);
    if (const qsizetype at = all->names().indexOf(icon); at >= 0) {
        m_list->setCurrentIndex(all->index(int(at)));
        m_list->scrollTo(all->index(int(at)), QAbstractItemView::PositionAtCenter);
    }
}

void IconChoice::browse()
{
    const QString now = icon().startsWith(u'/') ? icon() : QDir::homePath();
    if (const QString file = QFileDialog::getOpenFileName(this, tr("Change Icon"), now, tr("Icons and pictures (*.png *.svg *.svgz *.xpm *.ico *.jpg)")); !file.isEmpty())
        show(file);
}

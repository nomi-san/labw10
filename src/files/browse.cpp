// SPDX-License-Identifier: GPL-2.0-or-later
#include "browse.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileSystemModel>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeView>

static QString tr(const char *text) { return QCoreApplication::translate("Browse", text); }

QString browseForFilesOrFolders(QWidget *parent, const QString &what)
{
    QDialog d(parent);
    d.setWindowTitle(tr("Browse for Files or Folders"));
    d.setFixedSize(318, 341);
    auto *text = new QLabel(what, &d);
    text->setWordWrap(true);
    text->setGeometry(14, 12, 290, 32);

    auto *files = new QFileSystemModel(&d);
    files->setOption(QFileSystemModel::DontWatchForChanges);
    files->setReadOnly(true);
    files->setFilter(QDir::AllEntries | QDir::AllDirs | QDir::NoDotAndDotDot);
    files->setRootPath(QDir::homePath());
    auto *tree = new QTreeView(&d);
    tree->setModel(files);
    tree->setGeometry(14, 52, 290, 240);
    tree->header()->hide();
    for (int c = 1; c < files->columnCount(); ++c)
        tree->hideColumn(c);
    const QModelIndex home = files->index(QDir::homePath());
    tree->setCurrentIndex(home);
    tree->expand(home);
    QObject::connect(files, &QFileSystemModel::directoryLoaded, tree, [tree, home](const QString &dir) {
        if (dir == QDir::homePath())
            tree->scrollTo(home, QAbstractItemView::PositionAtTop);
    });

    auto *ok = new QPushButton(tr("OK"), &d), *cancel = new QPushButton(tr("Cancel"), &d);
    ok->setGeometry(148, 306, 75, 23);
    cancel->setGeometry(229, 306, 75, 23);
    ok->setDefault(true);
    QObject::connect(ok, &QPushButton::clicked, &d, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(tree, &QTreeView::doubleClicked, &d, [files, &d](const QModelIndex &i) {
        if (!files->isDir(i))
            d.accept();
    });
    tree->setFocus();
    return d.exec() == QDialog::Accepted ? files->filePath(tree->currentIndex()) : QString();
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "renaming.h"
#include "common/fileops.h"
#include "common/filetype.h"
#include "common/runnable.h"
#include "common/undo.h"
#include "messages.h"

#include <QCoreApplication>
#include <cerrno>
#include <sys/stat.h>

namespace Renaming {

static QString tr(const char *text) { return QCoreApplication::translate("Renaming", text); }

void rename(const QByteArray &file, const QString &wanted, bool back)
{
    using Messages::ask, Messages::shown;
    const QString type = FileType::of(file).name(), before = FileType::nameOf(file);
    const Runnable what = Runnable::of(file, type);
    const bool folder = type == u"inode/directory", starter = what.isStarter();
    const auto ending = [folder](const QString &n) { return n.mid(FileOps::stem(n, folder)); };
    if (!starter && !back) {
        if (wanted.startsWith(u'.') && !before.startsWith(u'.')) {
            if (!ask(tr("Rename"), {}, tr("If the name begins with a dot, the file will be hidden.\n\nAre you sure you want to change it?")))
                return;
        } else if (!ending(before).isEmpty() && ending(before).compare(ending(wanted), Qt::CaseInsensitive)) {
            if (!ask(tr("Rename"), {}, tr("If you change a file name extension, the file might become unusable.\n\nAre you sure you want to change it?")))
                return;
        }
    }
    QString name = wanted;
    int error = Runnable::setName(file, type, name);
    if (error == EEXIST) {
        const QByteArray dir = file.left(file.lastIndexOf('/') + 1);
        struct stat s;
        int n = 2;
        while (!lstat((dir + FileOps::numbered(wanted, n, folder).toUtf8()).constData(), &s))
            ++n;
        const QString free = FileOps::numbered(wanted, n, folder);
        const bool other = !stat((dir + wanted.toUtf8()).constData(), &s) && S_ISDIR(s.st_mode);
        if (!ask(folder ? tr("Rename Folder") : tr("Rename File"), tr("Do you want to rename \"%1\" to \"%2\"?").arg(shown(before), shown(free)),
                 other ? tr("There is already a folder with the same name in this location.") : tr("There is already a file with the same name in this location.")))
            return;
        name = free;
        error = Runnable::setName(file, type, name);
    }
    if (!error && !back)
        Undo::add(Undo::Rename, {{starter ? what.name.toUtf8() : file.mid(file.lastIndexOf('/') + 1), starter ? file : file.left(file.lastIndexOf('/') + 1) + name.toUtf8()}});
    if (error)
        Messages::tell(tr("Rename"), tr("\"%1\" could not be renamed.").arg(shown(before)) + QStringLiteral("\n\n") + Messages::reason(error));
}

} // namespace Renaming

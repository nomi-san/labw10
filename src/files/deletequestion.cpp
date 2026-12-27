// SPDX-License-Identifier: GPL-2.0-or-later
#include "deletequestion.h"
#include "about.h"
#include "common/filetype.h"
#include "common/runnable.h"

#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <sys/stat.h>

// The places are those of Windows.
DeleteQuestion::DeleteQuestion(const QList<QByteArray> &files)
{
    const bool one = files.size() == 1;
    const QByteArray file = files.value(0);
    struct stat s{};
    const bool there = one && !lstat(file.constData(), &s), folder = S_ISDIR(s.st_mode);
    const bool link = S_ISLNK(s.st_mode) || (there && !folder && Runnable::of(file, FileType::of(file).name()).isStarter());
    setWindowTitle(!one ? tr("Delete Multiple Items") : link ? tr("Delete Shortcut") : folder ? tr("Delete Folder") : tr("Delete File"));
    setFixedSize(480, one ? 210 : 79);

    const auto picture = [this](const QPixmap &p, const QRect &at) {
        auto *l = new QLabel(this);
        l->setGeometry(at);
        l->setAlignment(Qt::AlignCenter);
        l->setPixmap(p);
    };
    const auto line = [this](const QString &text, int x, int y, int width) {
        auto *l = new QLabel(fontMetrics().elidedText(text, Qt::ElideMiddle, width), this);
        l->setTextFormat(Qt::PlainText);
        l->setGeometry(x, y, width, 16);
    };
    const QString sign = !one ? QStringLiteral("labw10-delete-several") : folder ? QStringLiteral("labw10-delete-folder") : QStringLiteral("labw10-delete-file");
    picture(QIcon::fromTheme(sign, QIcon::fromTheme(one ? QStringLiteral("edit-delete") : QStringLiteral("dialog-warning"))).pixmap(QSize(37, 38), devicePixelRatio()), {11, 11, 37, 38});
    line(!one ? tr("Are you sure you want to permanently delete these %1 items?").arg(QLocale().toString(files.size())) : link ? tr("Are you sure you want to permanently delete this shortcut?")
             : folder ? tr("Are you sure you want to permanently delete this folder?") : tr("Are you sure you want to permanently delete this file?"), 60, 10, 410);
    if (one) {
        picture(About::picture(file, 120, devicePixelRatio()), {60, 37, 120, 120});
        int y = 36;
        for (const QString &fact : About::facts(file)) {
            line(fact, 191, y, 283);
            y += 15;
        }
    }
    auto *yes = new QPushButton(tr("&Yes"), this), *no = new QPushButton(tr("&No"), this);
    const int y = one ? 172 : 41;
    yes->setGeometry(275, y, 89, 26);
    no->setGeometry(376, y, 89, 26);
    yes->setDefault(true);
    connect(yes, &QPushButton::clicked, this, &QDialog::accept);
    connect(no, &QPushButton::clicked, this, &QDialog::reject);
}

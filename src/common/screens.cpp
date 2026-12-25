// SPDX-License-Identifier: GPL-2.0-or-later
#include "screens.h"
#include "data.h"

#include <QCoreApplication>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>

void Labw10::setUpScreen(const QString &name, bool isNew)
{
    static QHash<QString, QString> done;
    const QString value = settings().value(QStringLiteral("screens/") + name).toString();
    if (value.isEmpty() || (!isNew && done.value(name) == value))
        return;
    done.insert(name, value);
    static const QRegularExpression size(QStringLiteral("\\b(\\d+x\\d+(?:@[\\d.]+)?)")), scale(QStringLiteral("\\b(\\d+)%"));
    QStringList common{QStringLiteral("--output"), name};
    if (const auto m = scale.match(value); m.hasMatch())
        common << QStringLiteral("--scale") << QString::number(qBound(50, m.captured(1).toInt(), 400) / 100.0);
    const auto m = size.match(value);
    if (!m.hasMatch()) {
        QProcess::startDetached(QStringLiteral("wlr-randr"), common);
        return;
    }
    // first as one of the screen's own resolutions, then as any other
    auto *p = new QProcess(qApp);
    QObject::connect(p, &QProcess::finished, p, [=](int code) {
        p->deleteLater();
        if (code)
            QProcess::startDetached(QStringLiteral("wlr-randr"), common + QStringList{QStringLiteral("--custom-mode"), m.captured(1)});
    });
    p->start(QStringLiteral("wlr-randr"), common + QStringList{QStringLiteral("--mode"), m.captured(1)});
}

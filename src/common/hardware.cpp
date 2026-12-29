// SPDX-License-Identifier: GPL-2.0-or-later
#include "hardware.h"

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

void Hardware::properties(QObject *parent, const QString &device, std::function<void(const Properties &)> then)
{
    auto *p = new QProcess; // not a child: a window that closes would wait for the answer and crash over it
    QObject::connect(p, &QProcess::finished, parent, [p, then] {
        Properties all;
        for (const QByteArray &line : p->readAllStandardOutput().split('\n'))
            if (const qsizetype eq = line.indexOf('='); eq > 0)
                all.insert(QString::fromUtf8(line.left(eq)), QString::fromUtf8(line.mid(eq + 1)));
        then(all);
    });
    QObject::connect(p, &QProcess::finished, p, &QObject::deleteLater);
    QObject::connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(QStringLiteral("udevadm"), {QStringLiteral("info"), QStringLiteral("-q"), QStringLiteral("property"), QStringLiteral("-p"), device});
}

static QByteArray textOf(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}

// The name that AMD sells a card under
static QString amdName(const QString &device)
{
    const QByteArray model = textOf(device + QStringLiteral("/device")).mid(2).toUpper(), revision = textOf(device + QStringLiteral("/revision")).mid(2).toUpper();
    if (textOf(device + QStringLiteral("/vendor")) == "0x1002")
        for (const QByteArray &line : textOf(QStringLiteral("/usr/share/libdrm/amdgpu.ids")).split('\n')) {
            const auto f = line.split(',');
            if (f.size() == 3 && f[0].trimmed() == model && f[1].trimmed() == revision)
                return QString::fromUtf8(f[2].trimmed());
        }
    return {};
}

void Hardware::cardName(QObject *parent, const QString &device, std::function<void(const QString &)> then)
{
    if (const QString name = amdName(device); !name.isEmpty())
        return then(name);
    properties(parent, QFileInfo(device).canonicalFilePath(), [then](const Properties &p) { // from the list of PCI devices
        QString model = p.value(QStringLiteral("ID_MODEL_FROM_DATABASE"));
        if (const auto inside = QRegularExpression(QStringLiteral("\\[(.+)\\]")).match(model); inside.hasMatch())
            model = inside.captured(1).section(QStringLiteral(" / "), 0, 0);
        const QString maker = p.value(QStringLiteral("ID_VENDOR_FROM_DATABASE"));
        const QString brand = maker.contains(u"AMD") ? QStringLiteral("AMD") : maker.section(u' ', 0, 0);
        then(model.startsWith(brand) ? model : (brand + u' ' + model).trimmed());
    });
}

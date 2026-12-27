// SPDX-License-Identifier: GPL-2.0-or-later
#include "deskicons.h"
#include "store.h"

#include <QCheckBox>
#include <QGroupBox>
#include <QPushButton>
#include <QTabWidget>

struct Own { const char *key; bool usual; };
static constexpr Own own[] = {{"desktop/computer", true}, {"desktop/home", false}, {"desktop/bin", true}};

// The places are those of Windows, without the parts for other pictures, for Network and for Control Panel.
DesktopIconSettings::DesktopIconSettings(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Desktop Icon Settings"));
    setAttribute(Qt::WA_DeleteOnClose);
    setFixedSize(398, 161);
    auto *tabs = new QTabWidget(this);
    tabs->setGeometry(6, 7, 386, 111);
    auto *in = new QWidget;
    tabs->addTab(in, tr("Desktop Icons"));
    auto *group = new QGroupBox(tr("Desktop icons"), in);
    group->setGeometry(11, 8, 357, 66);
    const QString names[] = {tr("Co&mputer"), tr("&User's Files"), tr("&Recycle Bin")};
    const QPoint places[] = {{9, 20}, {9, 42}, {169, 20}};
    for (int i = 0; i < 3; ++i) {
        auto *b = new QCheckBox(names[i], group);
        b->setGeometry(QRect(places[i], QSize(158, 16)));
        b->setChecked(Store::isOn(QLatin1StringView(own[i].key), own[i].usual));
        connect(b, &QCheckBox::toggled, this, [this] { m_apply->setEnabled(true); });
        m_boxes << b;
    }
    auto *ok = new QPushButton(tr("OK"), this), *cancel = new QPushButton(tr("Cancel"), this);
    m_apply = new QPushButton(tr("&Apply"), this);
    ok->setGeometry(155, 128, 75, 23);
    cancel->setGeometry(236, 128, 75, 23);
    m_apply->setGeometry(317, 128, 75, 23);
    m_apply->setEnabled(false);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, this, &DesktopIconSettings::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &DesktopIconSettings::apply);
}

void DesktopIconSettings::apply()
{
    for (int i = 0; i < 3; ++i)
        if (m_boxes[i]->isChecked() != Store::isOn(QLatin1StringView(own[i].key), own[i].usual))
            Store::set(QLatin1StringView(own[i].key), m_boxes[i]->isChecked());
    m_apply->setEnabled(false);
}

void DesktopIconSettings::accept()
{
    apply();
    QDialog::accept();
}

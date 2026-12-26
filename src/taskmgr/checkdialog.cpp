// SPDX-License-Identifier: GPL-2.0-or-later
#include "checkdialog.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>

CheckDialog::CheckDialog(QWidget *parent, const QString &title, const QString &question, const QString &all) : QDialog(parent), m_list(new QListWidget(this)), m_ok(new QPushButton(tr("OK"), this)), m_all(!all.isEmpty())
{
    // The places are those of Windows. Its buttons and texts have fixed sizes, so there is no layout.
    setWindowTitle(title);
    setFixedSize(303, 289);
    auto *label = new QLabel(question, this);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setGeometry(11, 7, 282, 34);
    m_list->setGeometry(11, 46, 282, 195);
    m_list->setUniformItemSizes(true);
    m_list->setSpacing(0);
    auto *cancel = new QPushButton(tr("Cancel"), this);
    m_ok->setGeometry(135, 255, 75, 23);
    cancel->setGeometry(218, 255, 75, 23);
    m_ok->setDefault(true);
    connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    if (m_all)
        add(all, true);
    connect(m_list, &QListWidget::itemChanged, this, [this](const QListWidgetItem *i) { changed(m_list->row(i)); });
}

void CheckDialog::add(const QString &text, bool checked)
{
    const QSignalBlocker quiet(m_list);
    auto *i = new QListWidgetItem(text, m_list);
    i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
    i->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    i->setSizeHint({0, 17});
    if (m_all && !checked)
        m_list->item(0)->setCheckState(Qt::Unchecked);
}

void CheckDialog::changed(int line)
{
    if (!m_all)
        return;
    const QSignalBlocker quiet(m_list);
    if (line == 0) {
        for (int i = 1; i < m_list->count(); ++i)
            m_list->item(i)->setCheckState(m_list->item(0)->checkState());
    } else {
        m_list->item(0)->setCheckState(checked().size() == m_list->count() - 1 ? Qt::Checked : Qt::Unchecked);
    }
    m_ok->setEnabled(!checked().isEmpty());
    m_list->viewport()->update();
}

QList<int> CheckDialog::checked() const
{
    QList<int> l;
    for (int i = m_all; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked)
            l << i - m_all;
    return l;
}

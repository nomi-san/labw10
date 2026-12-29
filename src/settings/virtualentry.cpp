// SPDX-License-Identifier: GPL-2.0-or-later
#include "virtualentry.h"
#include "common/dialog.h"
#include "common/displays.h"
#include "common/ui.h"
#include "displayfacts.h"

#include <QIntValidator>

VirtualEntry::VirtualEntry(QWidget *parent) : QAbstractButton(parent), m_remove(new Button(tr("Remove"), this))
{
    setAttribute(Qt::WA_Hover);
    setCheckable(true);
    setFocusPolicy(Qt::StrongFocus);
    setProperty("outdent", 10); // its ground reaches over the edge of the page
    setProperty("ringInside", true);
    m_remove->hide();
    connect(m_remove, &QPushButton::clicked, this, &VirtualEntry::removed);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        m_remove->setVisible(on);
        updateGeometry();
    });
}

void VirtualEntry::show(const QString &name, const QString &about)
{
    setText(name);
    m_about = about;
    setAccessibleDescription(about);
    setVisible(true);
    update();
}

void VirtualEntry::resizeEvent(QResizeEvent *)
{
    const QSize s = m_remove->sizeHint().expandedTo({120, 32});
    m_remove->setGeometry(width() - 10 - s.width(), 78, s.width(), s.height());
}

void VirtualEntry::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (isChecked())
        p.fillRect(rect(), Ui::theme().popup);
    else if (underMouse())
        p.fillRect(rect(), Ui::ink(isDown() ? 20 : 10));
    p.drawPixmap(11, 14, Labw10::symbol(QStringLiteral("display"), 32, Ui::ink(100), devicePixelRatio()));
    p.setFont(Ui::font(Ui::body));
    p.setPen(Ui::ink(100));
    Ui::line(p, QPointF(56, 10), text());
    p.setPen(Ui::ink(60));
    Ui::line(p, QPointF(56, 30), m_about);
}

// -------------------------------------------------------------------------------------------------

namespace {
class SizeFields : public QWidget
{
public:
    explicit SizeFields(const QSize &now)
    {
        const QString titles[] = {VirtualEntry::tr("Width"), VirtualEntry::tr("Height")};
        for (int i = 0; i < 2; ++i) {
            auto *title = new Text(titles[i], Text::Body, this);
            title->setGeometry(i * 168, 0, 152, 19);
            m_fields[i] = new Field({}, {}, this);
            m_fields[i]->setAccessibleName(titles[i]);
            m_fields[i]->setValidator(new QIntValidator(1, 99999, m_fields[i]));
            m_fields[i]->setText(QString::number(i ? now.height() : now.width()));
            m_fields[i]->setGeometry(i * 168, 27, 152, 32);
        }
        auto *about = new Text(VirtualEntry::tr("From %1 to %2, also upright").arg(DisplayFacts::sizeText(Displays::smallest), DisplayFacts::sizeText(Displays::largest)), Text::Grey, this);
        about->setGeometry(0, 71, 320, 19);
    }
    QSize sizeHint() const override { return {320, 90}; }
    QSize size() const { return {m_fields[0]->text().toInt(), m_fields[1]->text().toInt()}; }
    Field *field(int i) const { return m_fields[i]; }

private:
    Field *m_fields[2];
};
} // namespace

void askForSize(QWidget *window, const QSize &now, std::function<void(QSize)> done)
{
    auto *fields = new SizeFields(now);
    auto *d = new Dialog(window, VirtualEntry::tr("Custom size"), fields, {VirtualEntry::tr("Apply"), VirtualEntry::tr("Cancel")}, [fields, done](int button) {
        done(button == 0 ? Displays::allowedSize(fields->size()) : QSize());
    });
    for (int i = 0; i < 2; ++i)
        QObject::connect(fields->field(i), &QLineEdit::returnPressed, d, [d] { d->choose(0); });
    fields->field(0)->setFocus(Qt::OtherFocusReason);
    fields->field(0)->selectAll();
}

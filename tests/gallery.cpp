// SPDX-License-Identifier: GPL-2.0-or-later
// The same window as the Windows sample used for the reference screenshots, built with Qt.
// Set LABW10_STYLE_SHOT=<file> to save a picture of the window's contents and quit.
#include <QtWidgets>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QMainWindow w;
    w.setWindowTitle(QStringLiteral("Untitled - labw10 sample"));

    QMenu *file = w.menuBar()->addMenu("&File");
    file->addAction("&New")->setShortcut(QKeySequence::New);
    file->addAction("&Open...")->setShortcut(QKeySequence::Open);
    QAction *save = file->addAction("&Save");
    save->setShortcut(QKeySequence::Save);
    save->setEnabled(false);
    QMenu *recent = file->addMenu("Open &Recent");
    recent->addAction("First");
    recent->addAction("Second");
    file->addSeparator();
    QAction *wrap = file->addAction("&Word Wrap");
    wrap->setCheckable(true);
    wrap->setChecked(true);
    file->addAction("Page Set&up...")->setEnabled(false);
    file->addSeparator();
    file->addAction("E&xit", &app, &QApplication::quit);
    w.menuBar()->addMenu("&Edit")->addAction("Undo");
    w.menuBar()->addMenu("F&ormat")->setEnabled(false);
    w.menuBar()->addMenu("&View")->addAction("Zoom");
    w.menuBar()->addMenu("&Help")->addAction("About");

    auto *c = new QWidget;
    w.setCentralWidget(c);
    auto at = [c](QWidget *x, int l, int t, int cx, int cy) { x->setParent(c); x->setGeometry(l, t, cx, cy); return x; };
    auto *ok = new QPushButton("OK");
    ok->setDefault(true);
    at(ok, 16, 16, 75, 23);
    at(new QPushButton("Cancel"), 100, 16, 75, 23);
    at(new QPushButton("Disabled"), 184, 16, 75, 23)->setEnabled(false);
    auto *checked = new QCheckBox("Checked");
    checked->setChecked(true);
    at(checked, 16, 50, 110, 20);
    at(new QCheckBox("Unchecked"), 130, 50, 110, 20);
    auto *selected = new QRadioButton("Selected");
    at(selected, 16, 74, 110, 20);
    at(new QRadioButton("Option"), 130, 74, 110, 20);
    selected->setChecked(true);
    at(new QLineEdit("Text box"), 16, 104, 160, 23);
    auto *combo = new QComboBox;
    combo->addItems({"One", "Two"});
    at(combo, 184, 104, 120, 23);
    auto *spin = new QSpinBox;
    spin->setValue(5);
    at(spin, 312, 104, 70, 23);
    auto *bar = new QProgressBar;
    bar->setValue(60);
    bar->setTextVisible(false);
    at(bar, 16, 140, 240, 20);
    auto *slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 10);
    slider->setValue(4);
    slider->setTickPosition(QSlider::TicksBelow);
    at(slider, 270, 134, 160, 45);
    auto *tabs = new QTabWidget;
    for (const char *t : {"General", "Details", "Tools"})
        tabs->addTab(new QWidget, t);
    at(tabs, 16, 180, 300, 150);
    auto *list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setHeaderLabels({"Name", "Size"});
    for (int i = 1; i <= 14; ++i)
        list->addTopLevelItem(new QTreeWidgetItem({QString("Item %1").arg(i), QString("%1 KB").arg(i)}));
    list->setColumnWidth(0, 170);
    list->topLevelItem(1)->setSelected(true);
    at(list, 330, 180, 296, 150);
    at(new QGroupBox("Group"), 400, 16, 226, 80);
    auto *scroll = new QScrollBar(Qt::Horizontal);
    scroll->setRange(0, 91);
    scroll->setPageStep(10);
    at(scroll, 16, 344, 300, 17);
    w.statusBar()->showMessage("Ready");
    w.resize(644, 448);
    w.show();
    ok->setFocus();

    const QString shot = qEnvironmentVariable("LABW10_STYLE_SHOT");
    if (!shot.isEmpty())
        QTimer::singleShot(400, &app, [&] { w.grab().save(shot); app.quit(); });
    return app.exec();
}

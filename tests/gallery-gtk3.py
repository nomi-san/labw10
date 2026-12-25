#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The same window as gallery.cpp, built with GTK 3, to compare the GTK theme with Windows. Needs python3-gi and gir1.2-gtk-3.0."""
import gi

gi.require_version("Gtk", "3.0")
from gi.repository import Gtk


def menu(bar, name, *entries, active=True):
    item = Gtk.MenuItem.new_with_mnemonic(name)
    item.set_sensitive(active)
    sub = Gtk.Menu()
    for e in entries:
        sub.append(e)
    item.set_submenu(sub)
    bar.append(item)


def entry(text, key=None, enabled=True, checked=None):
    if text is None:
        return Gtk.SeparatorMenuItem()
    item = Gtk.MenuItem.new_with_mnemonic(text) if checked is None else Gtk.CheckMenuItem.new_with_mnemonic(text)
    if checked is not None:
        item.set_active(checked)
    if key:
        item.add_accelerator("activate", accels, *Gtk.accelerator_parse(key), Gtk.AccelFlags.VISIBLE)
    item.set_sensitive(enabled)
    return item


win = Gtk.Window(title="Untitled - labw10 sample")
accels = Gtk.AccelGroup()
win.add_accel_group(accels)
box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
win.add(box)

bar = Gtk.MenuBar()
recent = entry("Open _Recent")
sub = Gtk.Menu()
sub.append(entry("First"))
sub.append(entry("Second"))
recent.set_submenu(sub)
menu(bar, "_File", entry("_New", "<Control>n"), entry("_Open...", "<Control>o"), entry("_Save", "<Control>s", enabled=False), recent,
     entry(None), entry("_Word Wrap", checked=True), entry("Page Set_up...", enabled=False), entry(None), entry("E_xit"))
menu(bar, "_Edit", entry("Undo"))
menu(bar, "F_ormat", active=False)
menu(bar, "_View", entry("Zoom"))
menu(bar, "_Help", entry("About"))
box.pack_start(bar, False, False, 0)

area = Gtk.Fixed()
area.set_size_request(644, 404)
box.pack_start(area, True, True, 0)


def at(w, x, y, width, height):
    w.set_size_request(width, height)
    area.put(w, x, y)
    return w


ok = at(Gtk.Button(label="OK"), 16, 16, 75, 23)
ok.set_can_default(True)
at(Gtk.Button(label="Cancel"), 100, 16, 75, 23)
at(Gtk.Button(label="Disabled"), 184, 16, 75, 23).set_sensitive(False)
at(Gtk.CheckButton(label="Checked"), 16, 50, 110, 20).set_active(True)
at(Gtk.CheckButton(label="Unchecked"), 130, 50, 110, 20)
first = at(Gtk.RadioButton(label="Selected"), 16, 74, 110, 20)
at(Gtk.RadioButton.new_with_label_from_widget(first, "Option"), 130, 74, 110, 20)
at(Gtk.Entry(text="Text box"), 16, 104, 160, 23)
combo = Gtk.ComboBoxText()
combo.append_text("One")
combo.append_text("Two")
combo.set_active(0)
at(combo, 184, 104, 120, 23)
spin = Gtk.SpinButton.new_with_range(0, 99, 1)
spin.set_value(5)
spin.set_width_chars(1)
at(spin, 312, 104, 70, 23)
at(Gtk.ProgressBar(fraction=0.6), 16, 140, 240, 20)
scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 10, 1)
scale.set_value(4)
scale.set_draw_value(False)
for i in range(11):
    scale.add_mark(i, Gtk.PositionType.BOTTOM, None)
at(scale, 270, 134, 160, 45)
tabs = Gtk.Notebook()
for t in ("General", "Details", "Tools"):
    tabs.append_page(Gtk.Box(), Gtk.Label(label=t))
at(tabs, 16, 180, 300, 150)
rows = Gtk.ListStore(str, str)
for i in range(1, 15):
    rows.append([f"Item {i}", f"{i} KB"])
view = Gtk.TreeView(model=rows)
for i, (name, width) in enumerate((("Name", 170), ("Size", 100))):
    column = Gtk.TreeViewColumn(name, Gtk.CellRendererText(), text=i)
    column.set_sizing(Gtk.TreeViewColumnSizing.FIXED)
    column.set_fixed_width(width)
    view.append_column(column)
view.get_selection().select_path(1)
scroller = Gtk.ScrolledWindow(shadow_type=Gtk.ShadowType.IN, overlay_scrolling=False)
scroller.add(view)
at(scroller, 330, 180, 296, 150)
at(Gtk.Frame(label="Group"), 400, 16, 226, 80)
at(Gtk.Scrollbar(orientation=Gtk.Orientation.HORIZONTAL, adjustment=Gtk.Adjustment(value=0, lower=0, upper=101, page_size=10)), 16, 344, 300, 17)

status = Gtk.Statusbar()
status.push(0, "Ready")
box.pack_end(status, False, False, 0)
win.connect("destroy", Gtk.main_quit)
win.show_all()
win.set_default(ok)
ok.grab_focus()
Gtk.main()

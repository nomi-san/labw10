#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The same window as gallery.cpp, built with GTK 4, to compare the GTK theme with Windows. Needs python3-gi and gir1.2-gtk-4.0."""
import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gio, GLib, Gtk

Gtk.init()
win = Gtk.Window(title="Untitled - labw10 sample")
actions = Gio.SimpleActionGroup()
win.insert_action_group("win", actions)


def section(*entries):
    part = Gio.Menu()
    for text, name, key, enabled, checked in entries:
        action = Gio.SimpleAction.new(name, None) if checked is None else Gio.SimpleAction.new_stateful(name, None, GLib.Variant("b", checked))
        action.set_enabled(enabled)
        actions.add_action(action)
        item = Gio.MenuItem.new(text, f"win.{name}")
        if key:
            item.set_attribute_value("accel", GLib.Variant("s", key))
        part.append_item(item)
    return part


def entry(text, key=None, enabled=True, checked=None):
    return text, "".join(c for c in text if c.isalnum()).lower(), key, enabled, checked


bar = Gio.Menu()
file = Gio.Menu()
first = section(entry("_New", "<Control>n"), entry("_Open...", "<Control>o"), entry("_Save", "<Control>s", enabled=False))
first.append_submenu("Open _Recent", section(entry("First"), entry("Second")))
file.append_section(None, first)
file.append_section(None, section(entry("_Word Wrap", checked=True), entry("Page Set_up...", enabled=False)))
file.append_section(None, section(entry("E_xit")))
bar.append_submenu("_File", file)
for name, text in (("_Edit", "Undo"), ("F_ormat", "Font"), ("_View", "Zoom"), ("_Help", "About")):
    bar.append_submenu(name, section(entry(text)))

box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
win.set_child(box)
box.append(Gtk.PopoverMenuBar.new_from_model(bar))
area = Gtk.Fixed(vexpand=True)
area.set_size_request(644, 404)
box.append(area)


def at(w, x, y, width, height):
    w.set_size_request(width, height)
    area.put(w, x, y)
    return w


ok = at(Gtk.Button(label="OK"), 16, 16, 75, 23)
at(Gtk.Button(label="Cancel"), 100, 16, 75, 23)
at(Gtk.Button(label="Disabled"), 184, 16, 75, 23).set_sensitive(False)
at(Gtk.CheckButton(label="Checked"), 16, 50, 110, 20).set_active(True)
at(Gtk.CheckButton(label="Unchecked"), 130, 50, 110, 20)
radio = at(Gtk.CheckButton(label="Selected"), 16, 74, 110, 20)
at(Gtk.CheckButton(label="Option", group=radio), 130, 74, 110, 20)
radio.set_active(True)
at(Gtk.Entry(text="Text box"), 16, 104, 160, 23)
at(Gtk.DropDown.new_from_strings(["One", "Two"]), 184, 104, 120, 23)
spin = Gtk.SpinButton.new_with_range(0, 99, 1)
spin.set_value(5)
spin.set_width_chars(1)
at(spin, 312, 104, 70, 23)
at(Gtk.ProgressBar(fraction=0.6), 16, 140, 240, 20)
scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 10, 1)
scale.set_value(4)
for i in range(11):
    scale.add_mark(i, Gtk.PositionType.BOTTOM, None)
at(scale, 270, 134, 160, 45)
tabs = Gtk.Notebook()
for t in ("General", "Details", "Tools"):
    tabs.append_page(Gtk.Box(), Gtk.Label(label=t))
at(tabs, 16, 180, 300, 150)

rows = Gtk.SingleSelection(model=Gtk.StringList.new([f"Item {i}|{i} KB" for i in range(1, 15)]))
rows.set_selected(1)
view = Gtk.ColumnView(model=rows)
for i, (name, width) in enumerate((("Name", 170), ("Size", 100))):
    factory = Gtk.SignalListItemFactory()
    factory.connect("setup", lambda f, item: item.set_child(Gtk.Label(xalign=0)))
    factory.connect("bind", lambda f, item, n: item.get_child().set_text(item.get_item().get_string().split("|")[n]), i)
    view.append_column(Gtk.ColumnViewColumn(title=name, factory=factory, fixed_width=width))
at(Gtk.ScrolledWindow(child=view, has_frame=True), 330, 180, 296, 150)
at(Gtk.Frame(label="Group"), 400, 16, 226, 80)
at(Gtk.Scrollbar(orientation=Gtk.Orientation.HORIZONTAL, adjustment=Gtk.Adjustment(value=0, lower=0, upper=101, page_size=10)), 16, 344, 300, 17)

status = Gtk.Statusbar()
status.push(0, "Ready")
box.append(status)
win.set_default_widget(ok)
ok.grab_focus()
win.present()
loop = GLib.MainLoop()
win.connect("close-request", lambda w: loop.quit())
loop.run()

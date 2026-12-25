#!/usr/bin/env python3
"""Drives the desktop with virtual input devices, for tests. Needs root and python3-evdev.

    input.py move 100 200, click left, wait 0.3, drag 100 10 400 300, key super, type "hello", scroll -2

Coordinates are pixels on a screen of the size given by SCREEN=WxH.
"""
import os, sys, time
from evdev import UInput, AbsInfo, ecodes as e

W, H = map(int, os.environ.get("SCREEN", "1280x800").split("x"))
BTN = {"left": e.BTN_LEFT, "right": e.BTN_RIGHT, "middle": e.BTN_MIDDLE}
NAMES = {"super": e.KEY_LEFTMETA, "ctrl": e.KEY_LEFTCTRL, "alt": e.KEY_LEFTALT, "shift": e.KEY_LEFTSHIFT, "enter": e.KEY_ENTER, "esc": e.KEY_ESC,
         "space": e.KEY_SPACE, "tab": e.KEY_TAB, "backspace": e.KEY_BACKSPACE, "delete": e.KEY_DELETE, "up": e.KEY_UP, "down": e.KEY_DOWN, "left": e.KEY_LEFT, "right": e.KEY_RIGHT}
PLAIN = {" ": "SPACE", "-": "MINUS", "=": "EQUAL", ".": "DOT", ",": "COMMA", "/": "SLASH", ";": "SEMICOLON", "'": "APOSTROPHE", "\n": "ENTER"}
SHIFTED = {"_": "MINUS", "+": "EQUAL", ":": "SEMICOLON", '"': "APOSTROPHE", "?": "SLASH", "~": "GRAVE", ">": "DOT", "<": "COMMA", "|": "BACKSLASH", "&": "7", "*": "8", "(": "9", ")": "0", "!": "1"}

ptr = UInput({e.EV_KEY: list(BTN.values()), e.EV_ABS: [(e.ABS_X, AbsInfo(0, 0, 65535, 0, 0, 0)), (e.ABS_Y, AbsInfo(0, 0, 65535, 0, 0, 0))], e.EV_REL: [e.REL_WHEEL]}, name="labw10-test-pointer")
kbd = UInput({e.EV_KEY: [c for c in range(1, 249)]}, name="labw10-test-keyboard")
time.sleep(0.45)  # let the compositor notice the devices

def move(x, y):
    ptr.write(e.EV_ABS, e.ABS_X, round(float(x) * 65535 / W)); ptr.write(e.EV_ABS, e.ABS_Y, round(float(y) * 65535 / H)); ptr.syn(); time.sleep(0.012)
def button(b, down): ptr.write(e.EV_KEY, BTN[b], int(down)); ptr.syn(); time.sleep(0.03)
def key(c, down): kbd.write(e.EV_KEY, c, int(down)); kbd.syn(); time.sleep(0.008)
def code(k): return NAMES.get(k) or getattr(e, "KEY_" + k.upper())
def chord(s):
    ks = [code(k) for k in s.split("+")]
    for k in ks: key(k, 1)
    time.sleep(0.02)
    for k in reversed(ks): key(k, 0)
def typed(t):
    for ch in t:
        sh = ch.isupper() or ch in SHIFTED; k = getattr(e, "KEY_" + (SHIFTED.get(ch) or PLAIN.get(ch) or ch.upper()))
        if sh: key(e.KEY_LEFTSHIFT, 1)
        key(k, 1); key(k, 0)
        if sh: key(e.KEY_LEFTSHIFT, 0)
def drag(x1, y1, x2, y2, b="left"):
    x1, y1, x2, y2 = map(float, (x1, y1, x2, y2)); move(x1, y1); button(b, 1)
    for i in range(1, 21): move(x1 + (x2 - x1) * i / 20, y1 + (y2 - y1) * i / 20)
    button(b, 0)

# A comma at the end of an argument ends that command.
cmds = [[]]
for a in sys.argv[1:]:
    cmds[-1].append(a[:-1] if a.endswith(",") and len(a) > 1 else a)
    if a.endswith(","): cmds.append([])
for c, *a in filter(None, cmds):
    if c == "move": move(*a)
    elif c == "click":
        if len(a) == 3: move(a[1], a[2])
        button(a[0] if a else "left", 1); button(a[0] if a else "left", 0)
    elif c == "down": button(a[0], 1)
    elif c == "up": button(a[0], 0)
    elif c == "drag": drag(*a)
    elif c == "key": chord(a[0])
    elif c == "hold": key(code(a[0]), 1)
    elif c == "release": key(code(a[0]), 0)
    elif c == "type": typed(a[0])
    elif c == "scroll": ptr.write(e.EV_REL, e.REL_WHEEL, int(a[0])); ptr.syn()
    elif c == "wait": time.sleep(float(a[0]))
    else: sys.exit("unknown command " + c)
time.sleep(0.1)

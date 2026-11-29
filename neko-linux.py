#!/usr/bin/env python3
"""Desktop overlay for a Linux X11 session, with Qt and XFixes."""
import ctypes as c
import math
import os
from pathlib import Path
import random
import sys
import time
import xml.etree.ElementTree as ET

if not os.environ.get("DISPLAY") or os.environ.get("XDG_SESSION_TYPE") == "wayland":
    sys.exit("Neko Desktop requires a Linux X11 desktop session.")

from PySide6.QtCore import Qt, QTimer, QSettings
from PySide6.QtGui import QCursor, QIcon, QPixmap
from PySide6.QtWidgets import (
    QApplication, QCheckBox, QFileDialog, QFormLayout, QLabel, QMenu,
    QMessageBox, QPushButton, QSpinBox, QSystemTrayIcon, QWidget,
)

ROOT = Path(__file__).resolve().parent
DIRECTIONS = ("right", "downright", "down", "downleft", "left", "upleft", "up", "upright")
FRAMES = ("awake", "sleep1", "sleep2") + tuple(
    direction + str(step) for direction in DIRECTIONS for step in (1, 2)
)

def load_frames(folder, size):
    frames = {}
    mapped = {}
    xml = folder / "skin.xml"
    if xml.is_file() and xml.stat().st_size <= 262144:
        try:
            for node in ET.parse(xml).getroot().findall("motion"):
                paths = []
                for item in node.iter("item"):
                    name = item.get("drawable", "")
                    if name and name not in (".", "..") and not any(x in name for x in "/\\:"):
                        paths.append(folder / (name if Path(name).suffix else name + ".png"))
                if paths:
                    mapped[node.get("state")] = paths
        except ET.ParseError:
            pass
    states = ("stop", "wait", "wait") + tuple(
        "move" + direction for direction in ("Right", "DownRight", "Down", "DownLeft", "Left", "UpLeft", "Up", "UpRight") for _ in (1, 2)
    )
    for index, name in enumerate(FRAMES):
        file = folder / (name + ".png")
        if not file.is_file() and states[index] in mapped:
            candidates = mapped[states[index]]
            file = candidates[min((index - 1) % 2 if index else 0, len(candidates) - 1)]
        pixmap = QPixmap(str(file))
        if pixmap.isNull() or max(pixmap.width(), pixmap.height()) > 2048:
            raise ValueError(name + ".png")
        frames[name] = pixmap.scaled(size, size, Qt.KeepAspectRatio)
    return frames

class X11:
    def __init__(self):
        self.x = c.CDLL("libX11.so.6")
        self.f = c.CDLL("libXfixes.so.3")
        self.x.XOpenDisplay.restype = c.c_void_p
        self.display = self.x.XOpenDisplay(None)
        if not self.display:
            raise RuntimeError("Cannot open X11 display")
        self.x.XDefaultRootWindow.argtypes = [c.c_void_p]
        self.x.XDefaultRootWindow.restype = c.c_ulong
        self.root = self.x.XDefaultRootWindow(self.display)
        ptr = c.POINTER(c.c_int)
        self.x.XQueryPointer.argtypes = [c.c_void_p, c.c_ulong, c.POINTER(c.c_ulong), c.POINTER(c.c_ulong), ptr, ptr, ptr, ptr, c.POINTER(c.c_uint)]
        self.x.XFlush.argtypes = [c.c_void_p]
        self.f.XFixesCreateRegion.argtypes = [c.c_void_p, c.c_void_p, c.c_int]
        self.f.XFixesCreateRegion.restype = c.c_ulong
        self.f.XFixesSetWindowShapeRegion.argtypes = [c.c_void_p, c.c_ulong, c.c_int, c.c_int, c.c_int, c.c_ulong]
        self.f.XFixesDestroyRegion.argtypes = [c.c_void_p, c.c_ulong]

    def passthrough(self, window):
        region = self.f.XFixesCreateRegion(self.display, None, 0)
        self.f.XFixesSetWindowShapeRegion(self.display, window, 2, 0, 0, region)
        self.f.XFixesDestroyRegion(self.display, region)
        self.x.XFlush(self.display)

    def left_pressed(self):
        root, child = c.c_ulong(), c.c_ulong()
        coords = [c.c_int() for _ in range(4)]
        mask = c.c_uint()
        self.x.XQueryPointer(self.display, self.root, c.byref(root), c.byref(child),
                             *(c.byref(n) for n in coords), c.byref(mask))
        return bool(mask.value & 256)

app = QApplication(sys.argv)
app.setQuitOnLastWindowClosed(False)
x11 = X11()
config = QSettings("NekoDesktop", "NekoDesktop")
folder = Path(config.value("skin", str(ROOT / "skin")))
cat = QLabel()
cat.setAlignment(Qt.AlignCenter)
cat.setWindowFlags(Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint |
                   Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus)
cat.setAttribute(Qt.WA_TranslucentBackground)
cat.setAttribute(Qt.WA_ShowWithoutActivating)
panel = QWidget()
panel.setWindowTitle("Neko Desktop")
form = QFormLayout(panel)
fields = {}
for key, label, low, high, default in (
    ("speed", "Скорость, пикс./с", 20, 600, 170), ("size", "Размер, пикс.", 32, 256, 64),
    ("alpha", "Прозрачность, %", 0, 90, 40), ("distance", "Дистанция, пикс.", 10, 250, 55),
    ("response", "Резкость реакции", 1, 20, 6), ("frame", "Кадр бега, мс", 60, 1000, 160),
    ("idle", "Засыпает через, с", 2, 120, 12),
):
    field = fields[key] = QSpinBox()
    field.setRange(low, high)
    field.setValue(config.value(key, default, type=int))
    form.addRow(label, field)
follow = QCheckBox("Следовать за курсором")
follow.setChecked(config.value("follow", True, type=bool))
form.addRow(follow)
form.addRow(QLabel("Без следования щелчок ЛКМ задаёт случайную цель."))
try:
    frames = load_frames(folder, fields["size"].value())
except ValueError:
    folder = ROOT / "skin"
    frames = load_frames(folder, fields["size"].value())
def apply(new_folder=None):
    global folder, frames
    target = new_folder or folder
    try:
        frames = load_frames(target, fields["size"].value())
    except ValueError as err:
        QMessageBox.warning(panel, "Скин не загружен", str(err))
        return
    folder = target
    config.setValue("skin", str(folder))
    for key, field in fields.items():
        config.setValue(key, field.value())
    config.setValue("follow", follow.isChecked())
    cat.setFixedSize(fields["size"].value(), fields["size"].value())
    cat.setWindowOpacity(1 - fields["alpha"].value() / 100)

for label, action in (
    ("Выбрать папку скина…", lambda: choose_folder()),
    ("Вернуть Black2", lambda: apply(ROOT / "skin")),
    ("Применить", apply), ("Выход", app.quit),
):
    button = QPushButton(label)
    button.clicked.connect(lambda checked=False, fn=action: fn())
    form.addRow(button)

def choose_folder():
    path = QFileDialog.getExistingDirectory(panel, "Папка с PNG-кадрами")
    if path:
        apply(Path(path))

icon = QIcon(str(ROOT / "skin" / "icon.png"))
panel.setWindowIcon(icon)
tray = QSystemTrayIcon(icon, app)
menu = QMenu()
menu.addAction("Настройки", panel.show)
menu.addAction("Выход", app.quit)
tray.setContextMenu(menu)
tray.activated.connect(lambda reason: panel.show() if reason == QSystemTrayIcon.DoubleClick else None)
tray.show()

apply()
cursor = QCursor.pos()
area = (app.screenAt(cursor) or app.primaryScreen()).availableGeometry()
x, y = max(area.left(), cursor.x() - 100), max(area.top(), cursor.y() - 100)
vx = vy = 0.0
destination = None
pressed = x11.left_pressed()
last = idle_start = time.monotonic()
last_frame = None
cat.setPixmap(frames["awake"])
cat.move(int(x), int(y))
cat.show()
x11.passthrough(int(cat.winId()))

def tick():
    global x, y, vx, vy, destination, pressed, last, idle_start, last_frame
    now = time.monotonic()
    dt, last = min(now - last, .05), now
    cursor = QCursor.pos()
    size = fields["size"].value()
    if follow.isChecked():
        destination = None
        tx, ty = cursor.x() - size / 2, cursor.y() - size / 2
        distance = fields["distance"].value()
    else:
        down = x11.left_pressed()
        if down and not pressed:
            area = (app.screenAt(cursor) or app.primaryScreen()).availableGeometry()
            destination = (
                random.randint(area.left(), max(area.left(), area.right() - size + 1)),
                random.randint(area.top(), max(area.top(), area.bottom() - size + 1)),
            )
        pressed = down
        tx, ty = destination or (x, y)
        distance = 2
    dx, dy = tx - x, ty - y
    magnitude = math.hypot(dx, dy)
    speed = min(fields["speed"].value(), max(0, magnitude - distance) * 3)
    blend = 1 - math.exp(-fields["response"].value() * dt)
    vx += ((dx / magnitude * speed if magnitude else 0) - vx) * blend
    vy += ((dy / magnitude * speed if magnitude else 0) - vy) * blend
    moving = math.hypot(vx, vy) > .5
    if moving:
        x, y = x + vx * dt, y + vy * dt
        cat.move(round(x), round(y))
        idle_start = now
        direction = DIRECTIONS[round(math.atan2(vy, vx) / (math.pi / 4)) % 8]
        name = direction + str(1 + int(now * 1000 / fields["frame"].value()) % 2)
    else:
        if speed <= .5:
            destination = None
        name = "awake" if now - idle_start < fields["idle"].value() else "sleep" + str(1 + int(now * 2) % 2)
    pixmap = frames[name]
    if pixmap is not last_frame:
        cat.setPixmap(pixmap)
        last_frame = pixmap
    interval = 16 if moving or not follow.isChecked() else 100
    if timer.interval() != interval:
        timer.setInterval(interval)

timer = QTimer()
timer.timeout.connect(tick)
timer.start(16)
if "--autostart" not in sys.argv or not QSystemTrayIcon.isSystemTrayAvailable():
    panel.show()
sys.exit(app.exec())



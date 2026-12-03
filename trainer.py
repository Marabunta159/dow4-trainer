"""Dawn of War IV Trainer - single player (campaign and skirmish).

Qt GUI with numpad hotkeys. Game access is done by a Frida agent
(agent/core.js + agent/features.js) that resolves the game's IL2CPP
classes, methods and fields by name at runtime.
"""
import ctypes
import json
import os
import queue
import sys
import threading
import time
import urllib.request

import frida
import psutil
from PySide6.QtCore import QObject, QTimer, Signal
from PySide6.QtGui import QFont, QIcon
from PySide6.QtWidgets import (QApplication, QComboBox, QDoubleSpinBox, QGridLayout, QHBoxLayout, QLabel,
                               QMainWindow, QPushButton, QSpinBox, QVBoxLayout, QWidget)

VERSION = "1.0.0"
GITHUB_USER = "Marabunta159"
REPO = f"{GITHUB_USER}/dow4-trainer"
REPO_URL = f"https://github.com/{REPO}"
GAME_EXE = "DawnOfWar4.exe"
BASE = getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))
SETTINGS = os.path.join(os.environ.get("APPDATA", BASE), "DoW4Trainer", "settings.json")
SPIN_W, BTN_W, CTRL_H, WIN_W = 104, 72, 26, 600

# ---------------------------------------------------------------- options
# kind: toggle = on/off
#       value  = on: uses the value of the field, off: neutral (1.0)
#       lock   = on: sets the value once and keeps the resource at least at that value
NUM = {str(i): 0x60 + i for i in range(10)}
NUM["."], NUM["+"], NUM["-"] = 0x6E, 0x6B, 0x6D
GROUPS = [
    ("grpRes", [
        # key,         hotkey, ctrl,  kind,    default, min, max, decimals, resource type
        ("lockReq",    "1", False, "lock",  10000, 0, 999999, 0, 0),
        ("lockPow",    "2", False, "lock",  5000, 0, 999999, 0, 1),
        ("lockCp",     "3", False, "lock",  50, 0, 9999, 0, 6),
        ("incomeMult", "4", False, "value", 3.0, 0.1, 100, 1),
        ("infPop",     "5", False, "toggle"),
    ]),
    ("grpCombat", [
        ("god",        "6", False, "toggle"),
        ("ohk",        "7", False, "toggle"),
        ("dmgMult",    "8", False, "value", 3.0, 0.1, 100, 1),
        ("defMult",    "9", False, "value", 3.0, 1.0, 100, 1),
        ("noCooldown", "-", False, "toggle"),
    ]),
    ("grpBuild", [
        ("instantBuild",    "0", False, "toggle"),
        ("instantProd",     ".", False, "toggle"),
        ("instantResearch", "+", False, "toggle"),
    ]),
    ("grpWorld", [
        ("aiEmpty",      "1", True, "toggle"),
        ("aiIncomeMult", "2", True, "value", 0.5, 0.0, 100, 2),
        ("speed",        "3", True, "value", 2.0, 0.1, 10, 1),
        ("campaignReq",  "4", True, "lock",  10000, 0, 9999999, 0, None),
    ]),
]
OPTIONS = [o for _, opts in GROUPS for o in opts]

# ---------------------------------------------------------------- texts
TEXT = {
    "de": {
        "grpRes": "Ressourcen", "grpCombat": "Kampf", "grpBuild": "Bauen & Forschen", "grpWorld": "KI, Spiel & Kampagne",
        "lockReq": "Anforderung", "lockPow": "Energie", "lockCp": "Kommandopunkte",
        "incomeMult": "Einkommen ×", "infPop": "Unbegrenzte Bevölkerung",
        "god": "Gottmodus", "ohk": "One-Hit-Kills", "dmgMult": "Schaden ×", "defMult": "Verteidigung ×", "noCooldown": "Keine Abklingzeiten (Fähigkeiten & Strategeme)",
        "instantBuild": "Sofort bauen", "instantProd": "Sofort rekrutieren & aufrüsten", "instantResearch": "Sofort forschen",
        "aiEmpty": "KI-Ressourcen leeren", "aiIncomeMult": "KI-Einkommen ×", "speed": "Spielgeschwindigkeit ×",
        "campaignReq": "Kampagnenkarte: Anforderung",
        "sub": "Einzelspieler  ·  Num = Ziffernblock  ·  Strg+Umschalt+Pos1: Hotkeys an/aus",
        "ctrl": "Strg+", "on": "AN", "off": "AUS", "alloff": "Alles aus",
        "update": "Update {v} verfügbar",
        "starting": "Starte …",
        "nogame": "Spiel nicht gefunden – starte Dawn of War IV.",
        "waiting": "Warte auf das Spiel …",
        "mp": "Mehrspieler erkannt – alle Optionen pausiert.",
        "battle": "Anforderung {req:.0f}  ·  Energie {pow:.0f}  ·  Kommandopunkte {cp:.0f}  ·  Bevölkerung {pop:.0f}/{popLim:.0f}",
        "idle": "Verbunden – wartet auf Mission oder Gefecht.",
        "campaign": "Kampagnenkarte: Anforderung {v}",
        "hkoffSuffix": "  ·  Hotkeys AUS", "hkon": "Hotkeys aktiv", "hkoff": "Hotkeys deaktiviert",
        "campFail": "Kampagnenkarte nicht offen – Wert wird gesetzt, sobald sie offen ist",
        "missing": "In dieser Spielversion nicht verfügbar: ",
    },
    "en": {
        "grpRes": "Resources", "grpCombat": "Combat", "grpBuild": "Build & research", "grpWorld": "AI, game & campaign",
        "lockReq": "Requisition", "lockPow": "Power", "lockCp": "Command points",
        "incomeMult": "Income ×", "infPop": "Unlimited population",
        "god": "God mode", "ohk": "One-hit kills", "dmgMult": "Damage ×", "defMult": "Defense ×", "noCooldown": "No cooldowns (abilities & stratagems)",
        "instantBuild": "Instant construction", "instantProd": "Instant recruit & upgrades", "instantResearch": "Instant research",
        "aiEmpty": "Empty AI resources", "aiIncomeMult": "AI income ×", "speed": "Game speed ×",
        "campaignReq": "Campaign map: requisition",
        "sub": "Single player  ·  Num = numpad  ·  Ctrl+Shift+Home: hotkeys on/off",
        "ctrl": "Ctrl+", "on": "ON", "off": "OFF", "alloff": "All off",
        "update": "Update {v} available",
        "starting": "Starting …",
        "nogame": "Game not found – start Dawn of War IV.",
        "waiting": "Waiting for the game …",
        "mp": "Multiplayer detected – all options paused.",
        "battle": "Requisition {req:.0f}  ·  Power {pow:.0f}  ·  Command points {cp:.0f}  ·  Population {pop:.0f}/{popLim:.0f}",
        "idle": "Connected – waiting for a mission or skirmish.",
        "campaign": "Campaign map: requisition {v}",
        "hkoffSuffix": "  ·  Hotkeys OFF", "hkon": "Hotkeys enabled", "hkoff": "Hotkeys disabled",
        "campFail": "Campaign map not open – the value is set as soon as it is",
        "missing": "Not available in this game version: ",
    },
}

STYLE = """
QWidget { background: #15171a; color: #d8dade; font-family: 'Segoe UI'; font-size: 10pt; }
QLabel#title { font-size: 16pt; font-weight: 600; color: #e8c170; }
QLabel#sub { color: #8b9099; }
QLabel#group { color: #e8c170; font-weight: 600; padding-top: 6px; }
QLabel#status { padding: 6px 10px; border-radius: 4px; background: #22262b; }
QLabel#hk { color: #c9a95c; font-family: Consolas; }
QPushButton { background: #2a2f36; border: 1px solid #3a4049; border-radius: 4px; }
QPushButton:hover { background: #343a42; }
QPushButton[on="true"] { background: #2f6b3a; border-color: #3f8a4c; color: #fff; }
QPushButton:disabled { color: #555; background: #1d2024; }
QComboBox { background: #0f1113; border: 1px solid #3a4049; border-radius: 3px; padding: 0 6px; }
QAbstractSpinBox { background: #0f1113; border: 1px solid #3a4049; border-radius: 3px; padding: 0 22px 0 6px; }
QAbstractSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px;
                              border-left: 1px solid #3a4049; border-bottom: 1px solid #3a4049; background: #22262b; }
QAbstractSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px;
                                border-left: 1px solid #3a4049; background: #22262b; }
QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: #343a42; }
QAbstractSpinBox::up-arrow { image: url(RES/up.svg); width: 8px; height: 5px; }
QAbstractSpinBox::down-arrow { image: url(RES/down.svg); width: 8px; height: 5px; }
""".replace("RES", os.path.join(BASE, "res").replace("\\", "/"))

user32 = ctypes.windll.user32


def key_down(vk):
    return bool(user32.GetAsyncKeyState(vk) & 0x8000)


# ---------------------------------------------------------------- update check
class Bridge(QObject):
    status = Signal(dict)
    update = Signal(str, str)


def version_tuple(v):
    return tuple(int(x) for x in "".join(c for c in v if c.isdigit() or c == ".").split(".") if x)


def check_update(bridge):
    """Asks GitHub for the latest release; a plain request without any user data."""
    try:
        req = urllib.request.Request(f"https://api.github.com/repos/{REPO}/releases/latest",
                                     headers={"User-Agent": "DoW4-Trainer", "Accept": "application/vnd.github+json"})
        with urllib.request.urlopen(req, timeout=8) as r:
            data = json.load(r)
        tag = data.get("tag_name", "")
        if tag and version_tuple(tag) > version_tuple(VERSION):
            bridge.update.emit(tag, data.get("html_url") or REPO_URL + "/releases/latest")
    except Exception:
        pass  # offline or no release yet: stay quiet


# ---------------------------------------------------------------- game connection
class GameLink(threading.Thread):
    """Finds the game, injects the agent, forwards config/actions, polls status."""

    def __init__(self, bridge):
        super().__init__(daemon=True)
        self.bridge = bridge
        self.q = queue.Queue()
        self.config = {}
        self.campaign_lock = None
        self.stop = False
        src = [open(os.path.join(BASE, "agent", f), encoding="utf-8").read() for f in ("core.js", "features.js")]
        self.source = "\n".join(src)

    def send(self, *msg):
        self.q.put(msg)

    def run(self):
        while not self.stop:
            pid = next((p.pid for p in psutil.process_iter(["name"]) if p.info["name"] == GAME_EXE), None)
            if not pid:
                self.bridge.status.emit({"state": "nogame"})
                time.sleep(2)
                continue
            try:
                self.session(pid)
            except Exception as e:  # game still loading, closed, ...
                self.bridge.status.emit({"state": "error", "error": str(e)})
                time.sleep(4)

    def session(self, pid):
        sess = frida.attach(pid)
        gone = threading.Event()
        sess.on("detached", lambda *a: gone.set())
        script = sess.create_script(self.source)
        script.load()
        api = script.exports_sync
        api.config(self.config)
        try:
            while not self.stop and not gone.is_set():
                try:
                    msg = self.q.get(timeout=0.4)
                except queue.Empty:
                    msg = None
                if msg:
                    kind = msg[0]
                    if kind == "config":
                        self.config.update(msg[1])
                        api.config(msg[1])
                    elif kind == "setres":
                        api.setres(msg[1], msg[2])
                    elif kind == "campaign":
                        self.campaign_lock = msg[1]
                        if msg[1] is not None and not api.setcampaignreq(msg[1]):
                            self.bridge.status.emit({"state": "note", "note": "campFail"})
                st = api.status()
                if self.campaign_lock is not None and st.get("campaignReq", self.campaign_lock) < self.campaign_lock:
                    api.setcampaignreq(self.campaign_lock)
                st["state"] = "attached"
                self.bridge.status.emit(st)
        finally:
            if not gone.is_set():
                try:  # restore normal speed on the main thread before detaching
                    api.config({"speed": 1})
                    time.sleep(0.3)
                    sess.detach()
                except Exception:
                    pass


# ---------------------------------------------------------------- GUI
class Trainer(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle(f"Dawn of War IV Trainer {VERSION}")
        self.setStyleSheet(STYLE)
        self.values = self.load_settings()
        self.lang = self.values.get("language") if self.values.get("language") in TEXT else "en"
        self.on = {o[0]: False for o in OPTIONS}
        self.rows = {}
        self.groups = []
        self.hotkeys_enabled = True
        self.prev_keys = set()
        self.last_status = {"state": "starting"}
        self.update_info = None

        root = QWidget()
        lay = QVBoxLayout(root)
        lay.setContentsMargins(16, 14, 16, 14)
        lay.setSpacing(8)

        head = QHBoxLayout()
        title = QLabel("DAWN OF WAR IV  ·  TRAINER")
        title.setObjectName("title")
        head.addWidget(title, 1)
        head.addWidget(QLabel("Language"))
        self.lang_box = QComboBox()
        self.lang_box.setFixedSize(SPIN_W, CTRL_H)
        self.lang_box.addItem("English", "en")
        self.lang_box.addItem("Deutsch", "de")
        self.lang_box.setCurrentIndex(0 if self.lang == "en" else 1)
        self.lang_box.currentIndexChanged.connect(lambda _: self.set_lang(self.lang_box.currentData()))
        head.addWidget(self.lang_box)
        lay.addLayout(head)

        self.sub = QLabel()
        self.sub.setObjectName("sub")
        lay.addWidget(self.sub)
        self.status = QLabel()
        self.status.setObjectName("status")
        self.status.setWordWrap(True)
        lay.addWidget(self.status)

        grid = QGridLayout()
        grid.setHorizontalSpacing(10)
        grid.setVerticalSpacing(4)
        grid.setColumnMinimumWidth(0, 78)
        grid.setColumnStretch(1, 1)
        r = 0
        for gkey, opts in GROUPS:
            glabel = QLabel()
            glabel.setObjectName("group")
            grid.addWidget(glabel, r, 0, 1, 4)
            self.groups.append((gkey, glabel))
            r += 1
            for opt in opts:
                key, hk, ctrl, kind = opt[:4]
                hkl = QLabel()
                hkl.setObjectName("hk")
                grid.addWidget(hkl, r, 0)
                name = QLabel()
                grid.addWidget(name, r, 1)
                spin = None
                if kind in ("value", "lock"):
                    default, lo, hi, dec = opt[4:8]
                    spin = QDoubleSpinBox() if dec else QSpinBox()
                    if dec:
                        spin.setDecimals(dec)
                        spin.setSingleStep(0.5 if dec == 1 else 0.1)
                    else:
                        spin.setSingleStep(1000 if hi >= 999999 else 10)
                    spin.setRange(lo, hi)
                    spin.setValue(self.values.get(key, default))
                    spin.setFixedSize(SPIN_W, CTRL_H)
                    spin.valueChanged.connect(lambda v, k=key: self.value_changed(k))
                    grid.addWidget(spin, r, 2)
                btn = QPushButton()
                btn.setFixedSize(BTN_W, CTRL_H)
                btn.clicked.connect(lambda _=False, k=key: self.toggle(k))
                grid.addWidget(btn, r, 3)
                self.rows[key] = (opt, spin, btn, hkl, name)
                r += 1
        lay.addLayout(grid)

        foot = QHBoxLayout()
        foot.setSpacing(10)
        self.link_label = QLabel()
        self.link_label.setOpenExternalLinks(True)
        self.note = QLabel("")
        self.note.setObjectName("sub")
        self.update_label = QLabel()
        self.update_label.setOpenExternalLinks(True)
        self.off_btn = QPushButton()
        self.off_btn.setFixedSize(BTN_W, CTRL_H)
        self.off_btn.clicked.connect(self.all_off)
        foot.addWidget(self.link_label)
        foot.addWidget(self.note, 1)
        foot.addWidget(self.update_label)
        foot.addWidget(self.off_btn)
        lay.addSpacing(4)
        lay.addLayout(foot)
        self.setCentralWidget(root)
        self.retranslate()
        self.setFixedWidth(WIN_W)

        self.bridge = Bridge()
        self.bridge.status.connect(self.on_status)
        self.bridge.update.connect(self.on_update)
        threading.Thread(target=check_update, args=(self.bridge,), daemon=True).start()
        self.link = GameLink(self.bridge)
        self.link.start()
        self.keytimer = QTimer(self, interval=30, timeout=self.poll_keys)
        self.keytimer.start()

    # ---- language
    def t(self, key):
        return TEXT[self.lang].get(key, key)

    def set_lang(self, lang):
        self.lang = lang
        self.retranslate()

    def retranslate(self):
        self.sub.setText(self.t("sub"))
        self.off_btn.setText(self.t("alloff"))
        self.link_label.setText(f'<a style="color:#8b9099" href="{REPO_URL}">GitHub: {GITHUB_USER}</a>'
                                f'  <span style="color:#5a5f66">v{VERSION}</span>')
        if self.update_info:
            tag, url = self.update_info
            self.update_label.setText(f'<a style="color:#e8c170" href="{url}">{self.t("update").format(v=tag)}</a>')
        for gkey, glabel in self.groups:
            glabel.setText(self.t(gkey))
        for key, (opt, spin, btn, hkl, name) in self.rows.items():
            hkl.setText((self.t("ctrl") if opt[2] else "") + "Num " + opt[1])
            name.setText(self.t(key))
            btn.setText(self.t("on" if self.on[key] else "off"))
        self.on_status(self.last_status)

    def on_update(self, tag, url):
        self.update_info = (tag, url)
        self.retranslate()

    # ---- settings (language + values of the fields)
    def load_settings(self):
        try:
            with open(SETTINGS, encoding="utf-8") as f:
                return json.load(f)
        except Exception:
            return {}

    def save_settings(self):
        data = {k: row[1].value() for k, row in self.rows.items() if row[1]}
        data["language"] = self.lang
        os.makedirs(os.path.dirname(SETTINGS), exist_ok=True)
        with open(SETTINGS, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=1)

    # ---- option handling
    def apply(self, key):
        """Sends the current state of one option to the game."""
        opt, spin = self.rows[key][:2]
        on, kind = self.on[key], opt[3]
        if key == "campaignReq":
            self.link.send("campaign", int(spin.value()) if on else None)
        elif kind == "toggle":
            self.link.send("config", {key: on})
        elif kind == "value":
            self.link.send("config", {key: spin.value() if on else 1})
        else:  # lock: set once, then keep at least this value
            if on:
                self.link.send("setres", opt[8], spin.value())
            self.link.send("config", {key: spin.value() if on else None})

    def value_changed(self, key):
        if self.on.get(key):
            self.apply(key)

    def toggle(self, key):
        btn = self.rows[key][2]
        if not btn.isEnabled():
            return
        self.on[key] = not self.on[key]
        btn.setText(self.t("on" if self.on[key] else "off"))
        btn.setProperty("on", "true" if self.on[key] else "false")
        btn.style().unpolish(btn)
        btn.style().polish(btn)
        self.apply(key)
        self.flash(f"{self.t(key)}: {self.t('on' if self.on[key] else 'off')}")

    def all_off(self):
        for k in self.rows:
            if self.on[k]:
                self.toggle(k)

    def flash(self, text):
        self.note.setText(text)

    # ---- hotkeys: only numpad keys plus Ctrl/Shift/Home are checked, nothing is recorded
    def poll_keys(self):
        ctrl, shift = key_down(0x11), key_down(0x10)
        pressed = set()
        if ctrl and shift and key_down(0x24):
            pressed.add("toggle-hotkeys")
        for key, row in self.rows.items():
            opt = row[0]
            if key_down(NUM[opt[1]]) and ctrl == opt[2] and not shift:
                pressed.add(key)
        for k in pressed - self.prev_keys:
            if k == "toggle-hotkeys":
                self.hotkeys_enabled = not self.hotkeys_enabled
                self.flash(self.t("hkon" if self.hotkeys_enabled else "hkoff"))
                self.on_status(self.last_status)
            elif self.hotkeys_enabled:
                self.toggle(k)
        self.prev_keys = pressed

    # ---- status from the game
    def on_status(self, st):
        state = st.get("state")
        if state == "note":
            self.flash(self.t(st["note"]))
            return
        self.last_status = st
        if state == "starting":
            text, color = self.t("starting"), "#8b9099"
        elif state == "nogame":
            text, color = self.t("nogame"), "#8b9099"
        elif state == "error":
            text, color = f"{self.t('waiting')} ({st.get('error', '')[:60]})", "#c9a227"
        elif st.get("mp"):
            text, color = self.t("mp"), "#d9534f"
        elif st.get("battle"):
            vals = {k: st.get(k, 0) or 0 for k in ("req", "pow", "cp", "pop", "popLim")}
            text, color = self.t("battle").format(**vals), "#5cb85c"
        elif "campaignReq" in st:
            text, color = self.t("campaign").format(v=st["campaignReq"]), "#5cb85c"
        else:
            text, color = self.t("idle"), "#5bc0de"
        if not self.hotkeys_enabled:
            text += self.t("hkoffSuffix")
        self.status.setText(text)
        self.status.setStyleSheet(f"color: {color};")
        missing = st.get("missing") or {}
        for key, row in self.rows.items():
            btn = row[2]
            miss = key in missing
            btn.setEnabled(not miss)
            btn.setToolTip(self.t("missing") + missing[key] if miss else "")

    def closeEvent(self, e):
        self.save_settings()
        self.link.stop = True
        self.link.join(timeout=2)
        super().closeEvent(e)


def main():
    ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("dow4.trainer")
    app = QApplication(sys.argv)
    app.setFont(QFont("Segoe UI", 10))
    icon = os.path.join(BASE, "res", "logo.ico")
    if os.path.exists(icon):
        app.setWindowIcon(QIcon(icon))
    w = Trainer()
    w.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()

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
from PySide6.QtWidgets import (QApplication, QComboBox, QDoubleSpinBox, QFrame, QGridLayout, QHBoxLayout,
                               QLabel, QMainWindow, QPushButton, QSpinBox, QVBoxLayout, QWidget)

VERSION = "1.2.0"
GITHUB_USER = "Marabunta159"
CTRL_W, CTRL_H = 110, 28   # uniform size of buttons, spin boxes and the language box
WIN_W = 860
REPO = "Marabunta159/dow4-trainer"
REPO_URL = f"https://github.com/{REPO}"
GAME_EXE = "DawnOfWar4.exe"
BASE = getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))
SETTINGS = os.path.join(os.environ.get("APPDATA", BASE), "DoW4Trainer", "settings.json")

# ---------------------------------------------------------------- options
NUM = {str(i): 0x60 + i for i in range(10)}
NUM["."], NUM["+"] = 0x6E, 0x6B
OPTIONS = [
    # key,             hotkey, ctrl,  kind,           default, min, max, decimals
    ("god",             "1", False, "toggle"),
    ("ohk",             "2", False, "toggle"),
    ("setReq",          "3", False, "action", 10000, 0, 999999, 0),
    ("setPow",          "4", False, "action", 5000, 0, 999999, 0),
    ("reqMult",         "5", False, "value-toggle", 5.0, 0.1, 100, 1),
    ("powMult",         "6", False, "value-toggle", 5.0, 0.1, 100, 1),
    ("instantBuild",    "7", False, "toggle"),
    ("instantProd",     "8", False, "toggle"),
    ("instantResearch", "9", False, "toggle"),
    ("infPop",          "0", False, "toggle"),
    ("dmgMult",         ".", False, "value-toggle", 3.0, 0.1, 100, 1),
    ("defMult",         "+", False, "value-toggle", 3.0, 1.0, 100, 1),
    ("freezeReq",       "1", True,  "value-toggle", 5000, 0, 999999, 0),
    ("freezePow",       "2", True,  "value-toggle", 2000, 0, 999999, 0),
    ("campaignReq",     "3", True,  "action", 10000, 0, 9999999, 0),
    ("aiEmptyReq",      "4", True,  "toggle"),
    ("aiEmptyPow",      "5", True,  "toggle"),
    ("aiReqMult",       "6", True,  "value-toggle", 0.5, 0.0, 100, 2),
    ("aiPowMult",       "7", True,  "value-toggle", 0.5, 0.0, 100, 2),
    ("speed",           "8", True,  "value-toggle", 2.0, 0.1, 10, 1),
    ("setCp",           "9", True,  "action", 50, 0, 99999, 0),
    ("freezeCp",        "0", True,  "value-toggle", 20, 0, 99999, 0),
]

# ---------------------------------------------------------------- texts
TEXT = {
    "de": {
        "god": "Gottmodus (eigene Einheiten/Gebäude)", "ohk": "One-Hit-Kills (Gegner)",
        "setReq": "Anforderung setzen", "setPow": "Energie setzen",
        "reqMult": "Anforderungs-Einkommen ×", "powMult": "Energie-Einkommen ×",
        "instantBuild": "Sofort bauen", "instantProd": "Sofort rekrutieren & aufrüsten",
        "instantResearch": "Sofort forschen", "infPop": "Unbegrenzte Bevölkerung",
        "dmgMult": "Schadensmultiplikator ×", "defMult": "Verteidigungsmultiplikator ×",
        "freezeReq": "Anforderung nie unter", "freezePow": "Energie nie unter",
        "campaignReq": "Kampagnenkarte: Anforderung setzen",
        "aiEmptyReq": "KI-Anforderung leeren", "aiEmptyPow": "KI-Energie leeren",
        "aiReqMult": "KI-Anforderungs-Einkommen ×", "aiPowMult": "KI-Energie-Einkommen ×",
        "speed": "Spielgeschwindigkeit ×",
        "setCp": "Kommandopunkte setzen", "freezeCp": "Kommandopunkte nie unter",
        "sub": "Einzelspieler: Kampagne und Gefechte  ·  Num = Ziffernblock  ·  Strg+Umschalt+Pos1: Hotkeys an/aus",
        "ctrl": "Strg+", "set": "Setzen", "on": "AN", "off": "AUS", "alloff": "Alles aus",
        "update": "Update verfügbar: {v} – herunterladen",
        "starting": "Starte …",
        "nogame": "Spiel nicht gefunden – starte Dawn of War IV, der Trainer verbindet sich automatisch.",
        "waiting": "Warte auf das Spiel …",
        "mp": "Mehrspieler erkannt – alle Optionen sind pausiert.",
        "battle": "Mission/Gefecht aktiv  ·  Anforderung {req:.0f}  ·  Energie {pow:.0f}  ·  Kommandopunkte {cp:.0f}  ·  Bevölkerung {pop:.0f}/{popLim:.0f}",
        "idle": "Spiel verbunden – wartet auf Mission/Gefecht (Menü, Kampagnenkarte oder Pause).",
        "campaign": "  ·  Kampagnen-Anforderung {v}",
        "hkoffSuffix": "  ·  Hotkeys AUS", "hkon": "Hotkeys aktiv", "hkoff": "Hotkeys deaktiviert",
        "campOk": "Kampagnen-Anforderung gesetzt", "campFail": "Kampagnenkarte nicht aktiv – erst die Karte öffnen",
        "missing": "In dieser Spielversion nicht verfügbar: ",
    },
    "en": {
        "god": "God mode (own units/buildings)", "ohk": "One-hit kills (enemies)",
        "setReq": "Set requisition", "setPow": "Set power",
        "reqMult": "Requisition income ×", "powMult": "Power income ×",
        "instantBuild": "Instant construction", "instantProd": "Instant recruit & upgrades",
        "instantResearch": "Instant research", "infPop": "Unlimited population",
        "dmgMult": "Damage multiplier ×", "defMult": "Defense multiplier ×",
        "freezeReq": "Requisition never below", "freezePow": "Power never below",
        "campaignReq": "Campaign map: set requisition",
        "aiEmptyReq": "Empty AI requisition", "aiEmptyPow": "Empty AI power",
        "aiReqMult": "AI requisition income ×", "aiPowMult": "AI power income ×",
        "speed": "Game speed ×",
        "setCp": "Set command points", "freezeCp": "Command points never below",
        "sub": "Single player: campaign and skirmish  ·  Num = numpad  ·  Ctrl+Shift+Home: hotkeys on/off",
        "ctrl": "Ctrl+", "set": "Set", "on": "ON", "off": "OFF", "alloff": "All off",
        "update": "Update available: {v} – download",
        "starting": "Starting …",
        "nogame": "Game not found – start Dawn of War IV, the trainer connects automatically.",
        "waiting": "Waiting for the game …",
        "mp": "Multiplayer detected – all options are paused.",
        "battle": "Mission/skirmish running  ·  Requisition {req:.0f}  ·  Power {pow:.0f}  ·  Command points {cp:.0f}  ·  Population {pop:.0f}/{popLim:.0f}",
        "idle": "Connected – waiting for a mission/skirmish (menu, campaign map or pause).",
        "campaign": "  ·  Campaign requisition {v}",
        "hkoffSuffix": "  ·  Hotkeys OFF", "hkon": "Hotkeys enabled", "hkoff": "Hotkeys disabled",
        "campOk": "Campaign requisition set", "campFail": "Campaign map not active – open the map first",
        "missing": "Not available in this game version: ",
    },
}

STYLE = """
QWidget { background: #15171a; color: #d8dade; font-family: 'Segoe UI'; font-size: 10pt; }
QLabel#title { font-size: 17pt; font-weight: 600; color: #e8c170; }
QLabel#sub { color: #8b9099; }
QLabel#status { padding: 6px 10px; border-radius: 4px; background: #22262b; }
QLabel#hk { color: #e8c170; font-family: Consolas; }
QFrame#sep { background: #2c3036; max-height: 1px; }
QPushButton { background: #2a2f36; border: 1px solid #3a4049; border-radius: 4px; padding: 0 8px; }
QPushButton:hover { background: #343a42; }
QPushButton[on="true"] { background: #2f6b3a; border-color: #3f8a4c; color: #fff; }
QPushButton:disabled { color: #555; background: #1d2024; }
QSpinBox, QDoubleSpinBox, QComboBox { background: #0f1113; border: 1px solid #3a4049; border-radius: 3px; padding: 0 4px; }
"""

user32 = ctypes.windll.user32


def key_down(vk):
    return bool(user32.GetAsyncKeyState(vk) & 0x8000)


def default_lang():
    return "en"


# ---------------------------------------------------------------- game connection
class Bridge(QObject):
    status = Signal(dict)
    update = Signal(str, str)


def version_tuple(v):
    return tuple(int(x) for x in "".join(c for c in v if c.isdigit() or c == ".").split(".") if x)


def check_update(bridge):
    """Asks GitHub for the latest release; sends only a plain request without any user data."""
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


class GameLink(threading.Thread):
    """Finds the game, injects the agent, forwards config/actions, polls status."""

    def __init__(self, bridge):
        super().__init__(daemon=True)
        self.bridge = bridge
        self.q = queue.Queue()
        self.config = {}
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
                        ok = api.setcampaignreq(msg[1])
                        self.bridge.status.emit({"state": "note", "note": "campOk" if ok else "campFail"})
                st = api.status()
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
        self.lang = self.values.get("language") if self.values.get("language") in TEXT else default_lang()
        self.on = {o[0]: False for o in OPTIONS}
        self.rows = {}
        self.hotkeys_enabled = True
        self.prev_keys = set()
        self.last_status = {"state": "starting"}

        root = QWidget()
        lay = QVBoxLayout(root)
        lay.setContentsMargins(16, 16, 16, 16)
        lay.setSpacing(10)
        head = QHBoxLayout()
        title = QLabel("DAWN OF WAR IV  ·  TRAINER")
        title.setObjectName("title")
        head.addWidget(title, 1)
        self.lang_label = QLabel()
        self.lang_box = QComboBox()
        self.lang_box.setFixedSize(CTRL_W, CTRL_H)
        self.lang_box.addItem("Deutsch", "de")
        self.lang_box.addItem("English", "en")
        self.lang_box.setCurrentIndex(0 if self.lang == "de" else 1)
        self.lang_box.currentIndexChanged.connect(lambda _: self.set_lang(self.lang_box.currentData()))
        head.addWidget(self.lang_label)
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
        grid.setHorizontalSpacing(12)
        grid.setVerticalSpacing(6)
        grid.setColumnMinimumWidth(0, 90)
        grid.setColumnStretch(1, 1)
        r = 0
        for i, opt in enumerate(OPTIONS):
            key, hk, ctrl, kind = opt[:4]
            if i == 12:
                sep = QFrame()
                sep.setObjectName("sep")
                grid.addWidget(sep, r, 0, 1, 4)
                r += 1
            hkl = QLabel()
            hkl.setObjectName("hk")
            grid.addWidget(hkl, r, 0)
            name = QLabel()
            grid.addWidget(name, r, 1)
            spin = None
            if kind in ("action", "value-toggle"):
                default, lo, hi, dec = opt[4:8]
                spin = QDoubleSpinBox() if dec else QSpinBox()
                if dec:
                    spin.setDecimals(dec)
                    spin.setSingleStep(0.5 if dec == 1 else 0.1)
                else:
                    spin.setSingleStep(1000 if hi >= 999999 else 10)
                spin.setRange(lo, hi)
                spin.setValue(self.values.get(key, default))
                spin.setFixedSize(CTRL_W, CTRL_H)
                spin.valueChanged.connect(lambda v, k=key: self.value_changed(k))
                grid.addWidget(spin, r, 2)
            btn = QPushButton()
            btn.setFixedSize(CTRL_W, CTRL_H)
            btn.clicked.connect(lambda _=False, k=key: self.trigger(k))
            grid.addWidget(btn, r, 3)
            self.rows[key] = (opt, spin, btn, hkl, name)
            r += 1
        lay.addLayout(grid)

        foot = QHBoxLayout()
        self.note = QLabel("")
        self.note.setObjectName("sub")
        self.off_btn = QPushButton()
        self.off_btn.setFixedSize(CTRL_W, CTRL_H)
        self.off_btn.clicked.connect(self.all_off)
        self.link_label = QLabel()
        self.link_label.setOpenExternalLinks(True)
        self.update_label = QLabel()
        self.update_label.setOpenExternalLinks(True)
        self.update_info = None
        foot.setSpacing(12)
        foot.addWidget(self.link_label)
        foot.addWidget(self.note, 1)
        foot.addWidget(self.update_label)
        foot.addWidget(self.off_btn)
        lay.addLayout(foot)
        self.setCentralWidget(root)
        self.retranslate()
        self.setMinimumWidth(WIN_W)
        self.resize(WIN_W, 0)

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

    def on_update(self, tag, url):
        self.update_info = (tag, url)
        self.retranslate()

    def set_lang(self, lang):
        self.lang = lang
        self.retranslate()

    def retranslate(self):
        self.lang_label.setText("Language")
        self.link_label.setText(f'<a style="color:#8b9099" href="{REPO_URL}">GitHub: {GITHUB_USER}</a>  <span style="color:#5a5f66">v{VERSION}</span>')
        if self.update_info:
            tag, url = self.update_info
            self.update_label.setText(f'<a style="color:#e8c170" href="{url}">{self.t("update").format(v=tag)}</a>')
        self.sub.setText(self.t("sub"))
        self.off_btn.setText(self.t("alloff"))
        for key, (opt, spin, btn, hkl, name) in self.rows.items():
            hkl.setText((self.t("ctrl") if opt[2] else "") + "Num " + opt[1])
            name.setText(self.t(key))
            btn.setText(self.t("set") if opt[3] == "action" else self.t("on" if self.on[key] else "off"))
        self.on_status(self.last_status)

    # ---- settings (language + numeric values of the fields)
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
    def agent_value(self, key):
        opt, spin = self.rows[key][:2]
        on = self.on[key]
        if opt[3] == "toggle":
            return on
        if key.startswith("freeze"):
            return spin.value() if on else None
        return spin.value() if on else 1

    def push(self, key):
        self.link.send("config", {key: self.agent_value(key)})

    def value_changed(self, key):
        if self.on.get(key):
            self.push(key)

    def trigger(self, key):
        opt, spin, btn = self.rows[key][:3]
        if not btn.isEnabled():
            return
        if opt[3] == "action":
            v = spin.value()
            if key == "setReq":
                self.link.send("setres", 0, v)
            elif key == "setPow":
                self.link.send("setres", 1, v)
            elif key == "setCp":
                self.link.send("setres", 6, v)
            elif key == "campaignReq":
                self.link.send("campaign", int(v))
            self.flash(f"{self.t(key)}: {int(v)}")
            return
        self.on[key] = not self.on[key]
        btn.setText(self.t("on" if self.on[key] else "off"))
        btn.setProperty("on", "true" if self.on[key] else "false")
        btn.style().unpolish(btn)
        btn.style().polish(btn)
        self.push(key)
        self.flash(f"{self.t(key)}: {self.t('on' if self.on[key] else 'off')}")

    def all_off(self):
        for k, row in self.rows.items():
            if row[0][3] != "action" and self.on[k]:
                self.trigger(k)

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
                self.trigger(k)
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
            text, color = f"{self.t('waiting')} ({st.get('error', '')[:90]})", "#c9a227"
        elif st.get("mp"):
            text, color = self.t("mp"), "#d9534f"
        elif st.get("battle"):
            vals = {k: st.get(k, 0) or 0 for k in ("req", "pow", "cp", "pop", "popLim")}
            text, color = self.t("battle").format(**vals), "#5cb85c"
        else:
            text, color = self.t("idle"), "#5bc0de"
        if "campaignReq" in st:
            text += self.t("campaign").format(v=st["campaignReq"])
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
    icon = os.path.join(BASE, "icon.ico")
    if os.path.exists(icon):
        app.setWindowIcon(QIcon(icon))
    w = Trainer()
    w.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()

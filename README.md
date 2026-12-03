# Dawn of War IV Trainer

Single-player trainer for **Warhammer 40,000: Dawn of War IV** (campaign and skirmish).
GUI in English and German, numpad hotkeys, connects to the running game automatically.

*Deutsche Beschreibung weiter unten.*

> **Single player only.** All options pause automatically as soon as the game reports a multiplayer match.
> Use at your own risk; this project is not affiliated with or endorsed by the game's developers or publishers.

## Features

| Hotkey | Option | Hotkey | Option |
|---|---|---|---|
| Num 1 | God mode (own units and buildings) | Ctrl+Num 1 | Requisition never below *x* |
| Num 2 | One-hit kills (enemies) | Ctrl+Num 2 | Power never below *x* |
| Num 3 | Set requisition | Ctrl+Num 3 | Campaign map: set requisition |
| Num 4 | Set power | Ctrl+Num 4 | Empty AI requisition |
| Num 5 | Requisition income × *x* | Ctrl+Num 5 | Empty AI power |
| Num 6 | Power income × *x* | Ctrl+Num 6 | AI requisition income × *x* |
| Num 7 | Instant construction | Ctrl+Num 7 | AI power income × *x* |
| Num 8 | Instant recruit & upgrades | Ctrl+Num 8 | Game speed × *x* |
| Num 9 | Instant research | Num . | Damage multiplier × *x* |
| Num 0 | Unlimited population | Num + | Defense multiplier × *x* |
| Ctrl+Num 9 | Set command points | Ctrl+Num 0 | Command points never below *x* |

`Ctrl+Shift+Home` turns all hotkeys on/off. The hotkeys do not block the keys for the game.

## Usage

1. Download `DoW4-Trainer.exe` from the releases (or build it, see below).
2. Start the game and the trainer in any order – the trainer attaches by itself.
3. Toggle options in the window or with the hotkeys. Values (multipliers, amounts) are remembered.

Option values and the chosen language are stored in `%APPDATA%\DoW4Trainer\settings.json`.

On start the trainer asks the GitHub API once for the latest release of this repository and shows a download link in the window if a newer version exists. No other data is sent.

## How it works

The game is a Unity IL2CPP title. The trainer injects a small [Frida](https://frida.re) agent that looks up
classes, methods and fields **by name** through the IL2CPP runtime API instead of using fixed addresses or
byte patterns. Small game patches therefore usually keep working; if a patch renames something,
only the affected option is greyed out (the tooltip names what is missing).

| Option | Hook point |
|---|---|
| Set / freeze / empty resources (incl. command points) | `ResourceSystem.SetResource` + `ResourceSystemActor.UpdateAll` (HUD refresh) |
| Income multipliers | `ResourceSystem.GrantResource` |
| Unlimited population | `BattleSlotResources` population (free capacity kept at the limit) |
| God mode, one-hit kills, damage/defense | `DamageModel.ApplyDamageMultipliers` |
| Instant research | `ResearchProgressModel.IncreaseResearchProgress` |
| Instant recruit | `ProductionProgressModel` |
| Instant construction | `StructureSystem` structure states (`PointsToAddNextTick`) |
| Game speed | `TimeScaleManager` time scale table |
| Campaign map requisition | `CrusadeGame` → `CrusadesPlayer.Requisition` |
| Multiplayer guard | `Game._isMultiplayerGame` |

Project layout:

```
trainer.py          GUI, hotkeys, game connection
agent/core.js       IL2CPP name resolver
agent/features.js   the options
tools/dump.py       dumps class layouts of the running game (for updates)
tools/disasm.py     disassembles GameAssembly.dll functions by RVA
```

## Building

Requires Windows and Python 3.11+.

```
pip install -r requirements-dev.txt
build.bat
```

Run from source without building: `pip install -r requirements.txt` and `python trainer.py`.

Tested with game version `6938.118397` (2026-11-27).

## License

MIT – see [LICENSE](LICENSE).

---

# Deutsch

Trainer für **Warhammer 40,000: Dawn of War IV** im Einzelspieler (Kampagne und Gefechte).
Oberfläche auf Deutsch und Englisch (Auswahl oben rechts), Hotkeys auf dem Ziffernblock,
verbindet sich automatisch mit dem laufenden Spiel.

> **Nur Einzelspieler.** Sobald das Spiel eine Mehrspieler-Partie meldet, sind alle Optionen pausiert.
> Nutzung auf eigene Gefahr; kein offizielles Projekt der Entwickler oder Publisher.

**Optionen:** Gottmodus, One-Hit-Kills, Anforderung/Energie setzen, Einkommens-Multiplikatoren,
Sofort bauen / rekrutieren & aufrüsten / forschen, unbegrenzte Bevölkerung, Schadens- und
Verteidigungsmultiplikator, Anforderung/Energie nie unter einem Wert, Kommandopunkte setzen oder nie unter einem Wert, Anforderung auf der
Kampagnenkarte, KI-Ressourcen leeren oder deren Einkommen verändern, Spielgeschwindigkeit.
Die Hotkeys stehen in der Tabelle oben (Num = Ziffernblock, Ctrl = Strg); `Strg+Umschalt+Pos1`
schaltet alle Hotkeys an/aus.

**Benutzung:** `DoW4-Trainer.exe` starten, Spiel starten (Reihenfolge egal), Optionen im Fenster
oder per Hotkey schalten. Werte und Sprache werden in `%APPDATA%\DoW4Trainer\settings.json` gespeichert. Beim Start fragt der
Trainer einmal bei GitHub nach der neuesten Version und zeigt bei Bedarf einen Download-Link an.

**Nach Spiel-Updates:** Der Trainer findet die Spielstellen über ihre Namen. Fehlt nach einem
Update ein Name, wird nur die betroffene Option ausgegraut; der Tooltip nennt den fehlenden Namen.
Mit `tools/dump.py` lässt sich der neue Klassenaufbau auslesen.

# Warhammer 40,000: Dawn of War IV Trainer – 40K DoW4 Cheats

Free single-player **cheat / trainer** for **Warhammer 40,000: Dawn of War IV** (Warhammer 40k Dawn of War 4, DoW4, DoW IV)
for the campaign and skirmish: unlimited requisition and power, god mode, one-hit kills, unit XP multiplier, veteran units,
instant build, freeze enemies, reveal the map (no fog of war), fast capture and more. A tiny 400 KB Windows program with numpad hotkeys; it attaches to the
running game automatically. GUI in English and German.

![Dawn of War IV trainer window with all cheat options](docs/screenshot-v1.3.0.png)

**[⬇ Download the latest release](https://github.com/Marabunta159/dow4-trainer/releases/latest)** · *Deutsche Beschreibung weiter unten.*

> **Single player only.** All options pause automatically as soon as the game reports a multiplayer match.
> Use at your own risk; this project is not affiliated with or endorsed by the game's developers or publishers.

## Features / cheats

| Hotkey | Option |
|---|---|
| **Resources** | |
| Num 1 | Requisition – sets the value and keeps it (unlimited requisition), in battles and on the campaign map; as Necrons this option holds **Dominion** in battles instead (own value) |
| Num 2 | Power – same (unlimited power) |
| Num 3 | Command points – same; as Orks this option holds **WAAAGH!** instead (own value) |
| Num 4 | Income × *x* (requisition, power, command points / WAAAGH!; as Necrons also **Dominion**) |
| Num 5 | Unlimited population (no unit cap) |
| **Combat** | |
| Num 6 | God mode (own units and buildings are invincible) |
| Num 7 | One-hit kills (enemies) |
| Num 8 | Damage × *x* |
| Num 9 | Defense × *x* |
| Num - | No cooldowns (unit abilities and stratagems); stratagems with a single sequence and no unit selection, such as the Necron gravity stratagem, can be triggered again while an earlier use is still running |
| Ctrl+Num 7 | Unit XP × *x* (own units gain veterancy experience faster) |
| Ctrl+Num 8 | Veterancy level of new units – own units that spawn while it is on start at this level (1–10, all factions); units already on the map keep theirs |
| Ctrl+Num 9 | Veterancy level of units on the map – raises every own unit that is below this level (1–10) at once, and units that arrive while it is on |
| **Build & research** | |
| Num 0 | Instant construction |
| Num . | Instant recruit & upgrades (incl. wargear) |
| Num + | Instant research |
| **AI, map & game** | |
| Ctrl+Num 1 | Empty AI resources (requisition, power, Dominion) |
| Ctrl+Num 2 | AI income × *x* (requisition, power, Dominion) |
| Ctrl+Num 3 | Game speed × *x* |
| Ctrl+Num 4 | Freeze enemies (enemy units stop moving and shooting) |
| Ctrl+Num 5 | Reveal map (no fog of war) |
| Ctrl+Num 6 | Capture speed × *x* (capturing and neutralizing points) |

`Ctrl+Shift+Home` turns all hotkeys on/off. The hotkeys do not block the keys for the game.

## Usage

1. Download `DoW4-Trainer.exe` from the [releases](https://github.com/Marabunta159/dow4-trainer/releases/latest) (or build it, see below).
2. Start the game and the trainer in any order – the trainer attaches by itself, also after a game restart.
3. Toggle options in the window or with the hotkeys. Values (multipliers, amounts) are remembered.

Option values and the chosen language are stored in `%APPDATA%\DoW4Trainer\settings.json`.

On start the trainer asks the GitHub API once for the latest release of this repository and shows a download link in the
window if a newer version exists. No other data is sent.

The trainer loads a small DLL into the game process (that is how every trainer works). Some antivirus programs flag this
behaviour; the complete source code is in this repository and can be built yourself.

## How it works

The game is a Unity IL2CPP title. The trainer injects a small native agent (`agent.dll`, hooks via
[MinHook](https://github.com/TsudaKageyu/minhook)) that looks up classes, methods and fields **by name** through the IL2CPP
runtime API instead of using fixed addresses or byte patterns. Small game patches therefore usually keep working; if a patch
renames something, only the affected option is greyed out (the tooltip names what is missing).

| Option | Hook point |
|---|---|
| Keep / empty resources (incl. command points; WAAAGH! for Orks and Dominion for Necrons via `BattleParticipantSystem.GetFaction`) | `ResourceSystem` resource values + `ResourceSystemActor.UpdateAll` (HUD refresh) |
| Income multipliers (incl. Necron Dominion, `ResourceType` 5) | `ResourceSystem.GrantResource` |
| Unlimited population | `BattleSlotResources.GetResource` |
| God mode, one-hit kills, damage/defense | `DamageModel.ApplyDamageMultipliers` |
| Instant research | `ResearchProgressModel.IncreaseResearchProgress` |
| No cooldowns | `AbstractAbilityState.EnterCooldown` / `ReduceCooldown` / `RemoveCharge`, stratagem pool |
| Stratagem again while one runs (part of no cooldowns) | `StratagemSystem.CanExecuteStratagem`, `StratagemActor.SyncWithSimulation`, `Stratagem.Execute` (the running `StratagemSequence` is detached), `StratagemSystem.Plan` |
| Unit XP | `VeterancySystem.TryGetApplicableDamageForExperience` (the damage that counts as experience) |
| Veterancy level of new units | `VeterancySystem.DetermineStartingVeterancyLevel` (the game grants and caps the level itself) |
| Veterancy level of units on the map | `VeterancySystem` model pool + `VeterancySystem.SetToLevel` |
| Instant recruit & upgrades | `ProductionSystem` / `UpgradeSystem` progress pools |
| Instant construction | `StructureSystem.AdvanceState` (structure states) |
| Game speed | `TimeScaleManager` time scale table |
| Freeze enemies | `AISystem.DisableUpdate`, `BehaviourSystem.Disable`, `WeaponModel.DisableWeapon` |
| Reveal map | `VisionService.ToggleFogOfWar`, `EntityService.IsVisibleInFogOfWar` |
| Capture speed | `ConquerSystem.PlanConquering` conquer step |
| Requisition on the campaign map | `CrusadeGame` → `CrusadesPlayer.Requisition` |
| Multiplayer guard, reset between battles | `Game._isMultiplayerGame`, `Game.BattleGeneration` (Game object through `TimeScaleManager.get_Game`) |

Project layout:

```
src/app/main.cpp      window, hotkeys, settings, game connection (injects agent.dll)
src/agent/agent.cpp   IL2CPP name resolver and all options (runs inside the game)
src/shared.h          shared memory layout between both
third_party/minhook   MinHook (BSD-2-Clause)
tools/                dump.py / disasm.py: inspect class layouts after game updates (Python + Frida)
```

## Building

Requires Windows and the Visual Studio C++ Build Tools (2019 or newer, "Desktop development with C++").

```
build.bat
```

Output: `dist\DoW4-Trainer.exe` (about 400 KB, no runtime dependencies). The tools in `tools/` need
`pip install -r requirements-dev.txt`.

Tested with game version `6938.118397` (2026-11-27).

## License

MIT – see [LICENSE](LICENSE). MinHook © Tsuda Kageyu, BSD-2-Clause (`third_party/minhook/LICENSE.txt`).

---

# Deutsch – Dawn of War 4 Trainer (Warhammer 40k Cheats)

Kostenloser Trainer für **Warhammer 40,000: Dawn of War IV** (Dawn of War 4, DoW4) im Einzelspieler (Kampagne und Gefechte).
Nur 400 KB, Oberfläche auf Englisch und Deutsch (Auswahl „Language“ oben rechts), Hotkeys auf dem Ziffernblock,
verbindet sich automatisch mit dem laufenden Spiel.

> **Nur Einzelspieler.** Sobald das Spiel eine Mehrspieler-Partie meldet, sind alle Optionen pausiert.
> Nutzung auf eigene Gefahr; kein offizielles Projekt der Entwickler oder Publisher.

**Optionen / Cheats:** unbegrenzte Anforderung (im Gefecht und auf der Kampagnenkarte), Energie und Kommandopunkte –
bei Orks stattdessen WAAAGH! auf der Taste der Kommandopunkte, bei Necrons im Gefecht Herrschaft (Dominion) auf der Taste
der Anforderung (aktivieren setzt den eingestellten Wert und hält ihn), Einkommen × (bei Necrons auch Herrschaft), unbegrenzte Bevölkerung, Gottmodus, One-Hit-Kills,
Schaden ×, Verteidigung ×, keine Abklingzeiten (Fähigkeiten und Strategeme; einfache Strategeme wie die Schwerkraft der
Necrons lassen sich erneut auslösen, während ein früherer Einsatz noch läuft), **Einheiten-XP ×** (eigene Einheiten sammeln
schneller Erfahrung), **Veteranenstufe neuer Einheiten** (eigene Einheiten erscheinen mit der eingestellten Stufe 1–10, bei
allen Fraktionen; vorhandene Einheiten behalten ihre Stufe), **Veteranenstufe vorhandener Einheiten** (hebt sofort alle
eigenen Einheiten, die darunter liegen, auf die eingestellte Stufe), sofort bauen / rekrutieren & aufrüsten
(inkl. Ausrüstung) / forschen, KI-Ressourcen leeren, KI-Einkommen ×, Spielgeschwindigkeit, **Gegner einfrieren**,
**Karte aufdecken (kein Nebel des Krieges)**, **schnelles Einnehmen** (auch Neutralisieren).
Die Hotkeys stehen in der Tabelle oben (Num = Ziffernblock, Ctrl = Strg); `Strg+Umschalt+Pos1` schaltet alle Hotkeys an/aus.

**Benutzung:** `DoW4-Trainer.exe` aus den [Releases](https://github.com/Marabunta159/dow4-trainer/releases/latest) laden
und starten, Spiel starten (Reihenfolge egal), Optionen im Fenster oder per Hotkey schalten. Werte und Sprache werden in
`%APPDATA%\DoW4Trainer\settings.json` gespeichert. Beim Start fragt der Trainer einmal bei GitHub nach der neuesten Version
und zeigt bei Bedarf einen Download-Link an.

Der Trainer lädt eine kleine DLL in das Spiel; manche Virenscanner melden das. Der komplette Quelltext liegt hier und
lässt sich mit `build.bat` selbst bauen.

**Nach Spiel-Updates:** Der Trainer findet die Spielstellen über ihre Namen. Fehlt nach einem Update ein Name, wird nur
die betroffene Option ausgegraut; der Tooltip nennt den fehlenden Namen.

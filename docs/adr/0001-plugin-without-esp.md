# ADR 0001: an xNVSE plugin without an ESP, settings in an INI

Status: Accepted (2026-12-22)

## Context

Domovoi-NV automates level-ups and armor. It has to live alongside a VR mod (FNVVR) and a co-op mod (New Vegas
True Co-op), which compares the plugins of all players before they can play together.

## Decision

- One DLL in `Data\NVSE\Plugins`, no ESP or ESM. It runs small script functions that it compiles through xNVSE's
  script interface when a game is loaded, and reads and changes the game only through script commands
  (xNVSE, JohnnyGuitar, ShowOff, JIP). No hooks into game code, no addresses besides the HUD message and the game
  heap.
- Settings in `Data\Config\Domovoi-NV.ini`, read again when the file changes. An in-game menu can be added later as
  an optional MCM plugin that writes the same INI.
- Nothing of its own is stored in the save: the choices come from the character as it is.
- Game-free rules (skill plan, perk choice, armor choice) are separate from the game glue and unit tested.

## Consequences

- Co-op is not affected by the load order; each player decides for themselves.
- Level-ups go through the game's own menu: Domovoi fills it in and closes it like the Done button, so the game
  applies everything as usual.
- Without the required xNVSE plugins the script functions do not compile and Domovoi does nothing (logged).

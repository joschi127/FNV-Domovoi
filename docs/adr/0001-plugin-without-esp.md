# ADR 0001: an xNVSE plugin without an ESP, settings in an INI

Status: Accepted (2026-12-22)

## Context

FNV-Domovoi automates level-ups and armor. It has to live alongside a VR mod (FNVVR) and a co-op mod (New Vegas
True Co-op), which compares the plugins of all players before they can play together.

## Decision

- One DLL in `Data\NVSE\Plugins`, no ESP or ESM. It runs small script functions that it compiles through xNVSE's
  script interface when a game is loaded, and reads and changes the game only through script commands
  (xNVSE, JohnnyGuitar, ShowOff, JIP). No hooks into game code and no writes to game memory; the only addresses
  used are the HUD message function, the game heap, and the player and form-map pointers (read only).
- Settings in `Data\Config\FNV-Domovoi.ini`, read again when the file changes. An in-game menu can be added later as
  an optional MCM plugin that writes the same INI.
- Nothing of its own is stored in the save: the choices come from the character as it is.
- Game-free rules (skill plan, perk choice, armor choice) are separate from the game glue and unit tested.

## Consequences

- Co-op is not affected by the load order; each player decides for themselves.
- Level-ups use the game's own menu as the trigger: Domovoi raises the skills itself (`SetAV`), adds the perk
  (`AddPerk`), takes the spent points out of the menu and then closes it like the Done button. Whenever a step fails
  the menu stays open with what is left, so the player can finish by hand.
- Each script function compiles on its own: if a required plugin is missing, only the part that needs it is off
  (logged). Without ShowOff, for example, level-ups are left to the player and armor still works.

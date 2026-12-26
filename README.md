# FNV-Domovoi

A small helper for *Fallout: New Vegas* that takes the fiddly menu work off your hands, so you can keep playing
(made with VR in mind, where menus are slow, but it works the same on a flat screen):

- **Level-up**: when the level-up menu opens, Domovoi spends the skill points along a chosen build and picks a
  perk from that build's list, then closes the menu and shows one line of what it did. If none of the offered
  perks fits, the menu stays open on the perk page and you choose.
- **Armor**: after you close a container, a trader or the sleep/wait menu, Domovoi puts on the best body armor and
  headgear you carry (damage threshold and condition), when nothing is going on around you.
- **Weapons**: at the same moments it puts a clearly better weapon of the same kind in your hand (a better pistol
  for your pistol, with enough ammo for it), and when the ammo for the weapon in your hand runs out it switches
  right away, also in a fight, to the best weapon of the same kind that still has ammo.

- **Quick wheel** (optional, off by default): `[Hotkeys] bEnabled=1` keeps the game's hotkeys (the cells of FNVVR's
  quick wheel) filled with your best pistol, rifle, sniper rifle, shotgun, grenade launcher, grenade and stimpaks.

- **Selling** (optional, off by default): `[Selling] bEnabled=1` asks "Sell what you don't need?" when you open a
  trader's barter menu; Yes sells spare weapons (the two best of each kind stay, plus one weapon for every ammo type
  you carry a weapon for), spare body armor and headgear (the two best stay) and junk with a value that no recipe
  needs, at the game's own price and only as far as the trader's caps go. Ammo, aid, quest items, faction armor,
  unique and valuable items are never sold.

- **Carry weight** (optional, off by default): `[Character] iCarryWeight` raises the carry weight of every character
  you load once to at least that value (it stays in the save).
- **Wear** (optional, off by default): `[Character] fWeaponWear` / `fArmorWear` scale how fast weapons and armor lose
  condition (0 = no wear); set after every load, nothing is kept in the save.

It never touches faction disguises, quest items, clothing with special effects you wear on purpose (for example a lab
coat) unless real armor (DT 5 or more) beats it, or power armor without training. There is no ESP: nothing is added to your load order or your save.

Named after the domovoi, the house spirit of Slavic folklore who quietly keeps things in order. A sibling of the
Domovoi mod for *The Witcher 3*.

## Requirements

- *Fallout: New Vegas* 1.4.0.525 (Steam or GOG)
- [xNVSE](https://github.com/xNVSE/NVSE) 6.2.6 or newer
- [JohnnyGuitar NVSE](https://github.com/carxt/JohnnyGuitarNVSE) (perk list of the level-up menu, weapon damage per
  second)
- [ShowOff xNVSE](https://github.com/Demorome/ShowOff-NVSE) (level-up menu points and pages)
- [JIP LN NVSE](https://github.com/jazzisparis/JIP-LN-NVSE) (item condition, weapon damage, weapon mods, grenade explosions)

## Install

1. Copy `FNV-Domovoi.dll` to `Data\NVSE\Plugins\`.
2. Copy `data\FNV-Domovoi.ini` to `Data\Config\FNV-Domovoi.ini` and pick a build.

Log: `FNV-Domovoi.log` next to `FalloutNV.exe`.

## Settings

See [data/FNV-Domovoi.ini](data/FNV-Domovoi.ini). The file is read again whenever it changes, so an in-game menu
(for example an optional MCM plugin that writes the same file) can be added later without changing the DLL.

## Behaviour in detail

[docs/behaviour.md](docs/behaviour.md); decisions in [docs/adr/](docs/adr/).

## Build

Visual Studio 2026 with CMake, 32-bit:

```
git submodule update --init
cmake --preset x86
cmake --build --preset release
ctest --preset release
```

## Licence

zlib, see [LICENSE](LICENSE). Developed with AI assistance.

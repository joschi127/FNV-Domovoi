# How Domovoi-NV behaves

## Level-up

1. The level-up menu opens (the game opens it some seconds after you reach the XP, when nothing else is going on).
2. Domovoi reads the points the menu offers (ShowOff `GetLevelUpMenuPoints`) and the skills of the character.
3. **Skill points** follow the build's stages, in order: each stage brings one skill to a target. The main skills go
   to 25, 50, 75, 100 in turns, the side skills follow ten points behind up to 75. When all stages are reached the
   build's skills go on to 100, then the lowest other skill. No skill goes over 100.
4. **Perk**: the first perk of the build's list the menu offers (JohnnyGuitar `GetAvailablePerks`); if none, the
   first of a general list (Swift Learner, Comprehension, Educated, …). Never Intense Training, Tag! or
   Almost Perfect (choices only the player should make).
5. Domovoi closes the menu like Done and shows: "Domovoi: level 4: Guns +10, Speech +5; perk Lady Killer".
6. If no perk fits, the skill points are spent and the menu stays on the perk page: "…; pick your perk".
7. If anything fails (points or skills can't be read), the menu stays as it is and you level up by hand.

Builds: `gunslinger` (Guns, Speech, Lockpick, Science; side Medicine, Repair), `energy` (Energy Weapons, Science,
Repair, Medicine; side Speech, Lockpick), `melee` (Melee Weapons, Survival, Medicine, Repair; side Barter, Unarmed),
`sniper` (Guns, Sneak, Lockpick, Science; side Survival, Medicine).

## Armor

- When: about half a second after a container, a trader or the sleep/wait menu closes, at the first calm moment
  (no menu, not in combat, alive, not sitting). Also on request (`bTidyNow=1`) or after loading (test option).
- Armor is put on through the game's own equip command; the message comes about half a second later, once the
  game shows the piece as worn (if the game refused it, only the log says so).
- The first time faction armor is worn the game shows its own tutorial box; Domovoi never puts faction armor on.
- What: two groups, body (upper body slot) and head (head, hair, hat, headband). Per group the best piece by
  damage threshold, scaled with condition (`DT × (0.5 + 0.5 × condition)`, damage resistance counts a tenth).
- It changes only if the best piece is at least `fMargin` (1 DT) better than the worn one.
- Never: pieces that are not playable, quest items, faction gear (the game's faction disguise lists), power armor
  without the Power Armor Training perk.
- It leaves the worn piece on if it is faction gear, a quest item or has special effects (lab coats, outfits with
  skill bonuses, …): those you wear on purpose.

## Not (yet)

- Weapons are not touched (ammo, weapon type and the player's style are too personal).
- Traits, tag skills at the start and implants are left to the player.
- Auto-loot is planned separately (pointing with the hand at a container, like Auto Item Collector).

## Assumptions and open questions (for the first tests)

- Skills are raised with `SetAV` on the stored part of the skill. Checked in the game: the values stay over further
  level-ups and over save and load. Not checked: that the menu's own Done writes exactly the same part (its skill
  callback only updates the menu's display; the values are applied when the menu closes).
- Perks are added with `AddPerk` before the menu closes; the menu then closes with page 2 (as Done).
- Faction disguise detection relies on the game's `FactionGear…` lists of FalloutNV.esm.
- The builds and perk lists are a first guess; a custom build in the INI would be a later step.

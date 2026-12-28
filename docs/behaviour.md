# How FNV-Domovoi behaves

## Level-up

1. The level-up menu opens (the game opens it some seconds after you reach the XP, when nothing else is going on).
   Domovoi answers each level once; while the menu is open it looks every frame, so a second level right after
   the first is answered too.
2. Domovoi reads the points the menu offers (ShowOff `GetLevelUpMenuPoints`) and the skills of the character.
3. **Skill points** follow the build's stages, in order: each stage brings one skill to a target. The main skills go
   to 25, 50, 75, 100 in turns, the side skills follow ten points behind up to 75. When all stages are reached the
   build's skills go on to 100, then the lowest other skill. No skill goes over 100.
4. The spent points are taken out of the menu (ShowOff `SetLevelUpMenuPoints`), so they cannot be spent twice.
5. **Perk**: the first perk of the build's list the menu offers (JohnnyGuitar `GetAvailablePerks`); if none, the
   first of a general list (Educated, Comprehension, Toughness, Swift Learner, Strong Back, …). Never Intense
   Training, Tag! or Almost Perfect (choices only the player should make). A perk counts as added when its rank
   went up (JIP `HasPerkRank`).
6. The filled-in menu stays in view for `fCloseDelay` (1 s), then Domovoi closes it like Done and shows (for
   `fMessageSeconds`, 6 s): "Domovoi: level 4: Guns +10, Speech +5; perk Lady Killer".
7. When not everything could be done, the menu stays open with what is left and the message says so:
   - no perk fits, or more than one perk is due (perk-rate mods): the perk page stays open, "…; pick your perk";
   - a skill did not take or points are left: "…; assign the rest yourself";
   - the points or skills can't be read, or `sBuild` is unknown: nothing is changed, the menu is yours.

Builds: in every build Speech goes first and 25 points ahead, so 50 / 75 / 100 in the first three rounds (user 26.12.:
it shortens many quests of the main story and lets the final battle be settled in dialogue); then: `gunslinger` (Guns,
Lockpick, Science; side Medicine, Repair), `energy` (Energy Weapons, Science, Repair, Medicine; side Lockpick), `melee`
(Melee Weapons, Survival, Medicine, Repair; side Barter, Unarmed), `sniper` (Guns, Sneak, Lockpick, Science; side Survival,
Medicine).

## Armor

- When: once no menu is open any more after a container, a trader or the sleep/wait menu was open (also when a
  dialogue or message box came in between), at the first calm moment (no menu, not in combat, alive, not
  sitting), about 30 frames later. Also on request (`bTidyNow=1`) or after loading (test option).
- What: body (upper body slot) first, then head (head, hair, hat, headband). Score: damage threshold scaled with
  condition (`DT × (0.5 + 0.5 × condition)`) plus a tenth of the damage resistance (in percent). Each copy of an
  armor is judged by its own condition, and that copy is put on.
- A candidate takes off every worn piece whose slots overlap its own, as the game does. It is put on only if it
  scores at least `fMargin` (at least 0.1) more than all of those together. A suit with a hood is therefore not
  replaced by a helmet that is weaker than the suit. Into an empty slot only pieces scoring at least `fMargin`.
- Never: pieces that are not playable, quest items, faction gear (the game's faction disguise lists), power armor
  without the Power Armor Training perk.
- It never takes off a worn piece that is faction gear or a quest item. Clothing with an effect (DT below 5: lab
  coats, jumpsuits and outfits with skill bonuses, glasses with a bonus, …) is taken off only for a piece with a DT
  of at least `fClothingGuardDT` (5): real armor replaces the Vault 21 jumpsuit, rags do not (headset session h30). Armor with an effect (many of the game's armors have one, for example metal and power armor) is compared
  like any other piece.
- The condition of each copy comes from JIP `GetItemRefCurrentHealth` (1 when undamaged).
- A piece the game refuses to put on ("You cannot equip this item") is not tried again until the next load.
- Armor is put on through the game's own equip command; the message comes about 20 frames later, once the game
  shows the piece as worn (if the game refused it, only the log says so).
- The first time faction armor is worn the game shows its own tutorial box; Domovoi never puts faction armor on.

## Weapons

Only the weapon in hand is looked at, and only weapons **of the same kind** replace it, so the player's choice of
pistol, rifle, shotgun, melee weapon and so on stays.

- **Kind**: the game's weapon type (pistol, energy pistol, rifle, automatic rifle, energy rifle, heavy weapon,
  launcher, one-handed or two-handed melee, unarmed) and its skill (a grenade rifle is a rifle, but Explosives), and
  in addition shotgun or not (more than one projectile) and
  scoped or not (built-in scope or an installed scope mod). A sniper rifle is never swapped for a shotgun or an
  unscoped rifle. Grenades, mines and thrown weapons are never chosen and never replaced.
- **Score**: damage per second as the game works it out for the Pip-Boy (JohnnyGuitar `GetCalculatedWeaponDPS`,
  with your skills and perks), scaled by this copy's damage against the plain weapon's (JIP
  `GetCalculatedWeaponDamage`: condition, damage mods, ammo). Mods that change the rate of fire or the magazine are
  not counted. Each copy (condition, installed mods) is its own item; a broken weapon (condition 0) and items that do
  no damage (binoculars and the like) are never chosen.
- **Scoped**: a built-in scope (the game's scope flag, unless the scope is one of the weapon's mods) or an installed
  scope mod. The game also sets the scope flag on weapons that only offer a scope mod (9mm pistol, varmint rifle,
  hunting rifle); those count as unscoped until the mod is installed.
- **Ammo**: all ammo types of the weapon's ammo list count. Weapons that recharge their own ammo (Recharger rifle and
  pistol) count as needing none.
- **Better weapon** (`[Weapons]`): at the same calm moments as armor (after a container, a trader or sleeping/
  waiting), a weapon of the same kind is put in the hand if it does at least `fBetter` (15 %) more damage per second
  and you carry ammo for `iMinMagazines` (3) magazines, at least `iMinRounds` (20) rounds (all ammo types the weapon
  takes count). After a switch Domovoi does not switch back to the weapon it put away for `iHoldSeconds` (120 s), so it
  does not swap back and forth (wall-clock time); another, better weapon may come at once (h30). The ammo rule applies to every weapon: a better launcher needs 20 rockets, a minigun 3 full belts. The
  moments are the `[Equip]` ones (`bAfterContainer`, `bAfterBarter`, `bAfterSleepWait`), also with `[Equip]
  bEnabled=0`. Message: "holding Sniper Rifle (48 DPS) instead of Hunting Rifle (31 DPS)".
- **Out of ammo** (`bOutOfAmmo`): every few frames (no menu open, also in combat) Domovoi checks the ammo for the
  weapon in hand. When none is left (magazine and carried rounds; the rounds in the magazine are part of what you
  carry), it puts the best weapon of the same kind with any ammo in the hand; if there is none, the best weapon
  with the same skill (for example a rifle when the last pistol is empty); else nothing. (The game itself keeps an
  empty weapon in hand.) Message: "out of ammo: 9mm Pistol -> .357 Magnum Revolver".
  It tries once per empty weapon, until that weapon has ammo again: if you take the empty weapon back, it stays in
  your hand. Not while a menu is open (Pip-Boy, VATS, dialogue).

## Quick wheel (hotkeys, optional)

Off by default (`[Hotkeys] bEnabled=0`). Made for FNVVR's quick wheel, which shows the game's 8 hotkey slots; on a flat
screen they are the D-pad hotkeys of the game.

- **When**: at the same calm moments as armor (after a container, a trader or sleeping/waiting closes; the `[Equip]
  bAfter...` keys), once at the first calm moment after a save is loaded, and on request (`[Test] bTidyNow=1`). Never
  in combat, with a menu open or in dialogue.
- **Cells** (game slot, 0-based as the game stores it; xNVSE's hotkey commands take slot + 1), default kinds:

  | Cell | Slot | Default (`[Hotkeys]` key) |
  |---|---|---|
  | up | 1 | the game's ammo swap, never touched |
  | up-left | 0 | best pistol (`sUpLeft=pistol`) |
  | left | 3 | best rifle without scope (`sLeft=rifle`) |
  | down-left | 5 | best sniper rifle (`sDownLeft=sniper`) |
  | down | 6 | stimpak (`sDown=stimpak`) |
  | down-right | 7 | best grenade (`sDownRight=grenade`) |
  | right | 4 | best grenade launcher (`sRight=launcher`) |
  | up-right | 2 | best shotgun (`sUpRight=shotgun`) |

- **Kinds** (from the game's weapon type, skill, projectiles and scope, as the weapon module reads them):
  - `pistol`: pistol or energy pistol with one projectile (Guns or Energy Weapons; a scoped revolver counts too);
  - `rifle`: rifle, automatic rifle or energy rifle without scope, one projectile, Guns or Energy Weapons;
  - `sniper`: the same with a scope (built in or an installed scope mod);
  - `shotgun`: a Guns or Energy Weapons pistol or rifle with more than one projectile;
  - `launcher`: Explosives weapons that are not thrown (grenade rifle, grenade launcher, grenade machinegun). Missile
    launchers and the Fat Man (the game's launcher type) only when there is no grenade launcher: a mini nuke at close
    range is rarely what a quick pick should give;
  - `grenade`: thrown grenades you carry (not mines, not throwing knives or spears), by the damage of their explosion
    (JIP `GetProjectileExplosion`, `GetExplosionTraitNumeric` 1); the game's damage per second leaves the explosion out;
  - `stimpak`: Stimpak, else Super Stimpak, else Healing Powder, else the Legion's healing powder (other aid such as
    Doctor's Bag or food is not healing enough to be worth the cell);
  - `any`: the best weapon not on the wheel yet; `off`: Domovoi leaves the cell and its item alone.
- **Best**: the weapon module's damage per second; only weapons that do damage, are not broken, are playable and have
  ammo (or need none).
- **Nothing of the kind**: the cell gets the best weapon with ammo that is not on the wheel yet ("any" cells first,
  then clockwise from up-right). Grenades, missile launchers and the Fat Man are never stand-ins. If nothing is left
  the cell is cleared.
- An item is on one cell at most (the game keeps one hotkey per item). The item on the ammo swap slot and on `off`
  cells is never taken for another cell (that would clear its slot).
- Each run overwrites the 7 cells (only the slots whose item differs are changed; also items you put there
  yourself). The hotkey goes on the item, not on one copy of it: with several copies of a weapon (other mods or
  condition) the game picks which one it equips.
- Log line per change ("quick wheel (after a container): left (slot 3, rifle) 00000000 -> 000E3778"), one message:
  "Domovoi: quick wheel: left Hunting Rifle, down Stimpak" or, for more than three cells, "quick wheel: 7 cells updated".

## Selling (optional)

Off by default (`[Selling] bEnabled=0`).

- **When**: about 15 frames after the barter menu (menu 1053) opens, once per opening. If there is nothing to sell
  Domovoi stays quiet (log line only). Otherwise the game's own message box (no ESP) asks
  "Sell what you don't need? (N items, X caps)" with the buttons No (first, so a stray press of A keeps everything)
  and Yes. The answer is read in a later frame; an answer within one second of the box appearing brings the question
  back once (it was likely meant for something else). If the box goes away without an answer (menus closed), nothing
  happens. Opening the barter menu again asks again.
- **Yes**: everything is read again (merchant, inventory, hotkeys, keep list), then each stack picked is moved from the
  player to the merchant's goods container (JIP `GetMenuTargetRef 1053` and `GetMerchantContainer`; the merchant itself
  if it has none) with xNVSE's `RemoveMeIR`, which keeps the stack's condition and weapon mods. One stack at a time:
  it is moved, a frame later (up to five frames) the items that left the inventory are counted and paid right away
  from that container (`RemoveItem` / `AddItem Caps001`, silent; never for more items than planned). If the merchant
  runs out of caps, selling stops there. At the end the barter menu is refreshed (JIP `RefreshItemsList`) and the HUD
  says "sold 7 items for 230 caps" (nothing if nothing was sold), plus "the merchant paid X of Y caps" if he paid less
  than owed. Closing the barter menu while selling stops it (the stack just moved is still counted and paid). Every
  sold and every kept stack is logged with its reason. After that you trade as usual.
- **Price**: per item `round(value x condition^1.5 x sell factor)`, the sell factor being the barter menu's own (JIP
  `GetBarterPriceMult 1`: `fBarterSellBase + fBarterSellMult x Barter / 100`, with perks; 0.549 at Barter 22). Items
  without condition (misc items) use the value alone. This is what the barter menu lists for the player's items
  (checked in run c124 for 9mm Pistol, .357 Magnum Revolver and Leather Armor at several conditions, Acoustic Guitar,
  Golden Gecko Egg, Carton of Cigarettes, and against a sale by hand). Exact halves round down, so Domovoi never pays
  more than the game would; weapon mods add to the game's price but are not paid for (less, never more).
- **Stacks**: the game rounds each item (run c124 r3: 10 Iron of value 2 sold by hand brought 10 caps; rounding the
  sum would give 11). The two rules differ only for cheap items, so a stack brings the smaller of `count x rounded
  price` and `floor(count x unrounded price)`: 3 Golden Gecko Eggs bring 81 (not 82), 10 items of value 1 bring 5
  (the game may pay 10 there; never more).
- **At most the merchant's caps**: the caps in the goods container; the most valuable stacks first, smaller ones fill
  up what is left. A stack is sold or kept as a whole.
- **What is looked at**: weapons, armor and misc items (object types 40, 24, 31); ammo, aid, keys, notes and caps
  are never even read.
- **Never sold**: worn or equipped items, quest items, unplayable items, items on a hotkey (the quick wheel), items
  with a base value of `fRareValue` (1000) or more, the items in `[SellingKeep]`, faction gear (the game's
  `FactionGear...` lists), clothing with an effect (object effect and DT below 5), thrown weapons (grenades, mines,
  throwing spears), armor that covers neither body nor head (rings, glasses ...), misc items that a recipe takes
  (JIP `GetFormRecipes`: scrap metal, a carton of cigarettes ...) and items the merchant pays nothing for.
- **Weapons**: per kind (the weapon module's kind: type, skill, shotgun, scope) the best `iKeepWeapons` (2) by damage
  per second stay; equipped, hotkey and rare ones count among them (Lucky is one of your two best pistols). Then every
  ammo type (the first ammo of a weapon's ammo list) of any carried weapon keeps its best weapon if none of its
  weapons stays yet, so all ammo you find stays usable. The rest is sold.
- **Armor**: per slot group (body, head) the best `iKeepArmor` (2) by the armor module's score (DT and condition;
  power armor without Power Armor Training last) stay. Faction gear and clothing with an effect stay anyway but take no
  place among the best, because Equip never puts them on.
- **Misc items**: sold if they have a value, no recipe takes them and they are not in `[SellingKeep]`.
- **Memory**: the lists exist only while the question is prepared and while selling, then they are freed; the keep
  list is read from the INI (a temporary 64 KB buffer) at those moments only.
- **[SellingKeep]**: lines `Master.esm:XXXXXX=Name` (form ID without the load order index); the load order index is
  looked up in the game's list of loaded files, lines of files that are not loaded are skipped. The default list is
  built from the game's masters (FalloutNV, the four story DLC, Gun Runners' Arsenal and the four packs) by
  `python tools/make_keep_list.py "<game>/Data"`, which reads each master's own WEAP, ARMO and MISC records (no
  overrides, playable, named, not quest items) and lists: weapons and armor whose editor ID or model path contains
  "unique" (the game's unique variants: Lucky, Maria, Ratslayer, the GRA uniques, Christine's COS Recon Armor ...);
  misc items with a value whose editor ID marks them as more than junk: schematics, recipes, Lucky 38 and Novac
  house upgrades, Gun Runners' Arsenal ammo boxes, bobby pins, NCR and Legion money, dogtags and ears, keycards,
  tokens, lottery tickets, pass cards, Old World Blues' Sink upgrades, Lonesome Road's Roughin' It! kits, the parts
  quests and repairs ask for (sensor module, fission battery, conductor, pilot light; also where no recipe takes
  them), and side quest items (editor IDs `V..`, `MS..`, `FF..`, `HV..`, `NVCC..`). Add your own
  lines the same way.
- **Co-op (New Vegas True Co-op)**: selling uses the same commands a mod script would; it moves items and caps between
  the player and the merchant's container, which the co-op mod syncs like a trade by hand. Risks, untested with two
  players: both players selling at the same merchant at the same moment could both be paid from the same caps (each
  game checks only its own view of the container); on a guest the merchant's container is the guest's copy, so caps
  and goods may differ until the host's state arrives. Nothing is sold without the question being answered.

## Not (yet)

- Traits, tag skills at the start and implants are left to the player.
- Auto-loot is planned separately (pointing with the hand at a container, like Auto Item Collector).

## Assumptions and open questions (for the first tests)

- Skills are raised with `SetAV` on the stored part of the skill. Checked in the game: the values stay over further
  level-ups and over save and load. Not checked: that the menu's own Done writes exactly the same part (its skill
  callback only updates the menu's display; the values are applied when the menu closes).
- Perks are added with `AddPerk` before the menu closes; the menu then closes with page 2 (as Done).
- Faction disguise detection relies on the game's `FactionGear…` lists of FalloutNV.esm.
- The builds and perk lists are a first guess; a custom build in the INI would be a later step.
- Domovoi does not remember the player's own choice: if you deliberately wear a weaker armor without a bonus
  effect, the next tidy-up puts the stronger one back on. Possible remedy (not built): leave a slot alone whose worn
  piece the player changed since Domovoi's last tidy-up.
- Delays are counted in frames, so they are shorter at 90 fps than at 60 fps.

## Carry weight (optional)

- `[Character] iCarryWeight` (0 = off). About 3 s after a save is loaded, and when the INI changes, Domovoi
  checks `player.GetAV CarryWeight`; if it is below the value it adds the value once with `ModAV CarryWeight`
  (message "carry weight 190 -> 10190"). The bonus is kept in the save, so it is not added twice. Setting it back
  to 0 does not remove it: `player.modav carryweight -<value>` in the console does.

## Wear (optional)

- `[Character] fWeaponWear` and `fArmorWear` (1 = the game's wear, 0 = none, 0.5 = half). After every load and when
  the INI changes, Domovoi sets the game settings that take condition from items: `fDamageToWeaponValue` (weapons; the
  per-type `fDamageToWeapon...Mult` are -1 in the game, "not used", and stay untouched; `fDamageWeaponMult` is combat
  damage, not wear, and is never touched) and `fDamageToArmorPercentage` (armor) to the game's own value times the
  factor. The game's values are read once, before the first change, so mods that change them are respected. Game
  settings are not kept in the save: with 1 (or without Domovoi) the game's wear is back. Items that are already worn
  stay as they are.

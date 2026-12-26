// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// The decisions, free of the game: which skills get the level-up points, which perk is taken, which armor is worn.
// The plugin reads the game's state, asks these functions and applies the answer; the unit tests drive them directly.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace domovoi
{
    // The 13 skills in the order of their actor value codes (Barter 32, then Energy Weapons 34 .. Unarmed 45; 33 is
    // the unused Big Guns)
    enum Skill : int
    {
        kBarter, kEnergyWeapons, kExplosives, kGuns, kLockpick, kMedicine, kMeleeWeapons, kRepair, kScience, kSneak,
        kSpeech, kSurvival, kUnarmed, kSkillCount
    };
    // The skill of an actor value code (GetWeaponSkill); -1 for anything else
    int SkillOfActorValue(int code);
    constexpr int kSkillMax = 100;
    // Actor value names as scripts write them
    extern const char* const kSkillNames[kSkillCount];
    // Names a player reads ("Energy Weapons")
    extern const char* const kSkillTitles[kSkillCount];

    using Skills = std::array<int, kSkillCount>;

    // One step of a build: raise <skill> to <target>
    struct Stage
    {
        Skill skill;
        int target;
    };

    struct Build
    {
        std::string key;    // INI value ("gunslinger")
        std::string title;  // shown in messages
        std::vector<Stage> stages;
        std::vector<uint32_t> perks;  // wish list, FalloutNV.esm form IDs, most wanted first
    };

    // The four builds; the first is the default
    const std::vector<Build>& Builds();
    // The build for an INI value (key or 1-based number); the default for anything else
    const Build& FindBuild(const std::string& name);

    // Perks taken when the build's list has nothing the game offers now, most wanted first
    const std::vector<uint32_t>& GeneralPerks();
    // Perks never taken on the player's behalf (they open a menu of their own or are not "more of the same")
    const std::vector<uint32_t>& NeverPerks();

    struct Allocation
    {
        Skills add{};
        int spent = 0;
    };

    // Spends <points> on the build: stage by stage (each up to its target), then the build's skills up to 100 in
    // stage order, then the lowest other skill. <base> are the skills' base values now; nothing goes over 100.
    Allocation AllocateSkillPoints(const Build& build, const Skills& base, int points);

    // The first perk of the build's list the game offers, else of GeneralPerks(); 0 if none (the player picks).
    // Perks of NeverPerks() are skipped even when listed.
    uint32_t ChoosePerk(const Build& build, const std::vector<uint32_t>& available);

    // -------- Armor --------

    // Biped slot bits of the game (GetEquipmentSlotsMask)
    constexpr uint32_t kSlotHead = 1u << 0, kSlotHair = 1u << 1, kSlotUpperBody = 1u << 2, kSlotHeadband = 1u << 9,
                       kSlotHat = 1u << 10;

    struct ArmorItem
    {
        uint32_t form = 0;
        uint32_t slots = 0;
        float dt = 0;       // damage threshold
        float dr = 0;       // damage resistance
        float health = 1;   // condition 0..1 (1 for items without condition)
        int value = 0;
        float weight = 0;
        bool equipped = false;
        bool powerArmor = false;
        bool quest = false;
        bool playable = true;
        bool enchanted = false;   // has an object effect (skill or SPECIAL bonus; many armors have one too)
        bool factionGear = false; // in one of the game's faction gear lists (a disguise)
    };

    enum class ArmorGroup
    {
        kBody,
        kHead,
        kNone,
    };
    ArmorGroup GroupOf(uint32_t slots);

    // True if <key> names a build (key or 1-based number); FindBuild falls back to the first build otherwise
    bool KnownBuild(const std::string& key);

    struct ArmorRules
    {
        bool powerArmorTraining = false;
        float margin = 1.0f;  // a new piece must score this much higher than what it displaces (at least kMinMargin)
        // Worn clothing with an effect stays on only against candidates with a DT below this (rags, outfits);
        // real armor (headset session h30: combat armor over the Vault 21 jumpsuit) replaces it
        float clothingGuardDT = 5.0f;
    };
    constexpr float kMinMargin = 0.1f;
    // Worn clothing with an effect (DT below this: lab coat, outfits, glasses) is worn for the effect and taken off
    // only for armor with a DT of at least ArmorRules::clothingGuardDT; armor with an effect (many of the game's
    // armors have one) is compared like any other
    constexpr float kClothingMaxDT = 5.0f;

    // The score a piece is compared by: damage threshold, scaled down when worn out, plus a little resistance
    float ArmorScore(const ArmorItem& item);

    struct ArmorChange
    {
        ArmorGroup group;
        uint32_t form;          // to equip
        float health;           // condition of the stack to equip (copies of one armor differ)
        uint32_t replaces;      // the best worn piece it takes off (0: nothing)
    };

    // What to put on: body first, then head. A candidate takes off every worn piece whose slots overlap its own (as
    // the game does); it is put on only if none of those is quest gear, faction gear or clothing with a bonus
    // effect while the candidate's DT is below the guard (the player chose those) and it scores at least the margin more than all of them together. Into empty slots only
    // pieces scoring at least the margin. Each stack (copy with its own condition) is its own item.
    std::vector<ArmorChange> ChooseArmor(const std::vector<ArmorItem>& items, const ArmorRules& rules);

    // -------- Weapons --------

    // GetWeaponType of the game
    enum WeaponType : int
    {
        kHandToHand, kMeleeOneHand, kMeleeTwoHand, kPistol, kPistolEnergy, kRifle, kRifleAutomatic, kRifleEnergy,
        kHeavy, kLauncher, kGrenade, kMine, kLunchboxMine, kThrown
    };

    struct WeaponItem
    {
        uint32_t form = 0;
        int type = kPistol;
        int skill = -1;           // Skill index (-1: none the game names)
        int projectiles = 1;      // more than one: a shotgun
        bool scoped = false;      // built-in scope or an installed scope mod
        float dps = 0;            // damage per second as the game works it out (condition, mods, skills, perks)
        float health = 1;         // condition 0..1
        uint32_t mods = 0;        // installed weapon mods (bits 1, 2, 4), part of what makes a stack
        int clip = 0;             // rounds per magazine
        int rounds = -1;          // rounds of usable ammo carried (all ammo types the weapon takes); -1: needs none
        float weight = 0;
        bool equipped = false;
        bool quest = false;
        bool playable = true;
        int count = 1;            // grenades: how many are carried (read for grenades only)
        float blast = 0;          // grenades: damage of the explosion (0: none read)
    };

    // Same kind: the game's weapon type and skill (a grenade rifle is a rifle, but Explosives), and shotgun or not, and scoped or not (a sniper rifle is never swapped for a
    // shotgun or an unscoped rifle)
    bool SameKind(const WeaponItem& a, const WeaponItem& b);
    // Grenades, mines and thrown weapons are used up: never chosen, never replaced
    bool Throwable(int type);

    struct WeaponRules
    {
        float better = 0.15f;  // a weapon of the same kind must do this share more damage per second
        int minMagazines = 3;  // and come with ammo for this many magazines
        int minRounds = 20;    // but at least this many rounds
    };

    enum class WeaponWhy
    {
        kBetter,
        kOutOfAmmo,
    };

    struct WeaponChange
    {
        uint32_t form = 0;   // 0: no change
        float health = 1;
        uint32_t mods = 0;
        uint32_t replaces = 0;
        WeaponWhy why = WeaponWhy::kBetter;
        bool otherKind = false;  // out of ammo and nothing of the same kind left: same skill
    };

    // A better weapon of the same kind than <current> (which the player holds), with enough ammo; none if nothing is
    // better by the rules' share. Each stack (condition, mods) is its own item.
    WeaponChange ChooseBetterWeapon(const std::vector<WeaponItem>& items, const WeaponItem& current,
        const WeaponRules& rules);
    // <current> has no ammo left: the best weapon of the same kind that has ammo, else the best of the same skill
    // (no throwables), else none
    WeaponChange ChooseWeaponWithAmmo(const std::vector<WeaponItem>& items, const WeaponItem& current);

    // -------- Quick wheel (the game's hotkeys) --------

    // The game's 8 hotkey slots (0-based, as the game stores them; xNVSE's hotkey commands take slot + 1). FNVVR's
    // quick wheel shows them as cells: up = slot 1 (the game's ammo swap, never touched), up-right 2, right 4,
    // down-right 7, down 6, down-left 5, left 3, up-left 0.
    constexpr int kHotkeySlots = 8;
    constexpr int kAmmoSwapSlot = 1;

    enum class HotkeyKind
    {
        kOff,       // Domovoi leaves the cell alone (and never takes its item for another cell)
        kPistol,    // best pistol (ballistic or energy, one projectile, scoped or not)
        kRifle,     // best rifle without scope (also automatic and energy rifles; not shotguns, not Explosives)
        kSniper,    // best scoped rifle (Guns or Energy Weapons)
        kShotgun,   // best shotgun (more than one projectile; Guns or Energy Weapons)
        kLauncher,  // best grenade launcher (Explosives, not thrown); missile launcher / Fat Man only if none
        kGrenade,   // best grenade (thrown explosive, not mines) by explosion damage
        kHealing,   // stimpak, else super stimpak, else healing powder (HealingAid order)
        kAny,       // the best weapon not on the wheel yet
    };

    // A cell of the wheel: its INI key (without the leading 's'), its slot, its default kind
    struct HotkeyCell
    {
        const char* key;    // "UpLeft"
        const char* title;  // "up-left", in messages
        int slot;
        HotkeyKind kind;
    };
    // The 7 assignable cells, clockwise from up-right
    const std::vector<HotkeyCell>& HotkeyCells();
    // The INI value of a kind ("pistol", "rifle", "sniper", "shotgun", "launcher", "grenade", "stimpak", "any",
    // "off"; case ignored); <fallback> for anything else
    HotkeyKind HotkeyKindFromName(const std::string& name, HotkeyKind fallback);
    const char* HotkeyKindName(HotkeyKind kind);
    // The layout by slot: the default cells, or kinds per slot from the INI. The ammo swap slot is always kOff.
    using HotkeyLayout = std::array<HotkeyKind, kHotkeySlots>;
    HotkeyLayout DefaultHotkeyLayout();

    // The cell a weapon belongs to (kAny for weapons that fit none of the named kinds: melee, heavy, ...; kOff for
    // what never goes on the wheel: mines, thrown weapons)
    HotkeyKind HotkeyKindOf(const WeaponItem& w);

    // Healing aid for the healing cell, most wanted first: Stimpak, Super Stimpak, Healing Powder, Legion healing
    // powder (FalloutNV.esm form IDs)
    const std::vector<uint32_t>& HealingAid();

    struct AidItem
    {
        uint32_t form = 0;
        int count = 0;
    };

    using Hotkeys = std::array<uint32_t, kHotkeySlots>;  // form per slot, 0: empty

    // What the 8 slots should hold. <current> are the forms on the slots now. Each cell gets the best item of its
    // kind; a cell whose kind has nothing gets the best weapon not on the wheel yet ("any" cells first, then
    // in cell order) (no grenades, no missile
    // launchers or Fat Man); else it is emptied. Weapons count only when they do damage, are not broken, are playable
    // and have ammo (or need none). An item is on one cell at most (the game keeps one hotkey per item). Slots of kind
    // kOff and the ammo swap slot keep what they have, and their items are never taken for another cell.
    Hotkeys ChooseHotkeys(const std::vector<WeaponItem>& weapons, const std::vector<AidItem>& aid,
        const HotkeyLayout& layout, const Hotkeys& current);
}

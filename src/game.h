// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// Everything that touches the game. The plugin never writes game memory: it reads and acts through script functions
// compiled once (xNVSE's NVSEScriptInterface), which call the game's, xNVSE's, JIP LN's, JohnnyGuitar's and
// ShowOff's own commands, so it does what a player or a mod script could do.

#pragma once

#include "rules.h"

#include <cstdint>
#include <string>
#include <vector>

struct NVSEInterface;

namespace domovoi::game
{
    // Menu IDs (the game's menu types)
    constexpr int kMenuInventory = 1002, kMenuContainer = 1008, kMenuDialog = 1009, kMenuSleepWait = 1012,
                  kMenuLevelUp = 1027, kMenuBarter = 1053, kMenuVats = 1056;

    // Takes the interfaces; false if xNVSE lacks them
    bool Init(const NVSEInterface* nvse);

    // Compiles the script functions once, the first time a game world is there (xNVSE does not allow it earlier).
    // Returns how many failed to compile (each failure is logged and turns its module off).
    int Prepare();
    bool Prepared();

    bool WorldLoaded();

    // 0 when no menu is open, else the topmost menu's ID
    int ActiveMenu();
    // No menu, not in combat, alive, not sitting: a moment where tidying up does not get in the way
    bool CalmMoment();
    int PlayerLevel();
    // Raises the carry weight by bonus if it is below bonus: the carry weight before, negative if nothing was done,
    // 0 if the call failed
    int RaiseCarryWeight(int bonus);
    // Wear settings of the game (not kept in the save): 0-4 weapons, 5 armor. A negative value (the game keeps -1 in
    // the per-type multipliers) means "not used" and is left alone. Never touch fDamageWeaponMult (that scales combat
    // weapon damage, not weapon wear).
    constexpr int kWearSettings = 6, kWearArmor = 5;
    extern const char* const kWearNames[kWearSettings];
    bool GetWear(int index, float& value);
    bool SetWear(int index, float value);

    // -------- Level-up --------
    bool ReadSkills(Skills& base);
    // Raises a skill's base value by <add> the way SetAV does on the player (see docs/behaviour.md); returns the new
    // base value or -1
    int AddSkill(Skill skill, int add);
    // The open level-up menu's points: skill points to assign, perks to assign (-1 when there is no menu)
    int LevelUpSkillPoints();
    int LevelUpPerks();
    std::vector<uint32_t> AvailablePerks();
    bool AddPerk(uint32_t perk);
    // Level-up menu: 0 skills, 1 perks, 2 close (as its own Done button does)
    bool SetLevelUpPage(int page);
    // Sets the skill points the open menu still offers (after Domovoi spent some or all of them)
    bool SetLevelUpSkillPointsLeft(int left);

    // -------- Armor --------
    bool ReadArmor(std::vector<ArmorItem>& items, bool& powerArmorTraining);
    // Asks the game to put on the stack of <form> whose condition is nearest <health>; the game does it in the next
    // frame, so check with Worn() a bit later
    bool Equip(uint32_t form, float health);
    bool Worn(uint32_t form);

    // -------- Weapons --------
    bool ReadWeapons(std::vector<WeaponItem>& items);
    // The weapon in hand (0: none) and the rounds of its ammo carried (-1: needs none). With nothing in hand, the
    // rounds for <last> (the weapon held before: the game may put an empty weapon away).
    bool WeaponInHand(uint32_t last, uint32_t& form, int& rounds);
    // Puts the stack of <form> with these mods and the condition nearest <health> in the hand (next frame)
    bool EquipWeapon(uint32_t form, float health, uint32_t mods);

    // -------- Quick wheel (the game's hotkeys) --------
    // The forms on the 8 hotkey slots (0-based slots as the game stores them; 0: empty)
    bool ReadHotkeys(Hotkeys& forms);
    // Puts <form> (in the player's inventory) on a slot; true if the slot holds it afterwards
    bool SetHotkey(int slot, uint32_t form);
    bool ClearHotkey(int slot);
    // How many of <form> the player carries (0 also when the form is not in the load order; -1: the call failed)
    int ItemCount(uint32_t form);
    // Damage of a grenade's explosion (0 if none or unknown)
    float GrenadeBlast(uint32_t form);
    // The hotkey script functions compiled
    bool HotkeysReady();

    // -------- Selling --------
    // The open barter menu's merchant, the container its goods and caps are in (the merchant itself if it has none),
    // the caps in it, and the barter menu's sell factor (the share of an item's worth the merchant pays)
    struct Merchant
    {
        uint32_t ref = 0;
        uint32_t container = 0;
        int caps = 0;
        int gold = 0;              // the caps the barter menu shows for the merchant (JIP GetBarterGoldAlt)
        float sellFactor = 0;
    };
    // The barter menu is open (also below a message box)
    bool BarterOpen();
    bool ReadMerchant(Merchant& merchant);
    // The weapons, armor and misc items the player carries, one entry per stack, with everything but price, hotkey and
    // listed filled in; also whether the player has Power Armor Training
    bool ReadSellItems(std::vector<SellItem>& items, bool& powerArmorTraining);
    // Moves the stack of <item> (same mods, condition nearest, not equipped) from the player to <container>: 1 handed
    // over (count the items with ItemCount on a later frame), 0 no stack fits, -1 the call failed
    int MoveStack(const SellItem& item, uint32_t container);
    // Moves up to <caps> caps from <container> to the player; the caps moved
    int TakeCaps(uint32_t container, int caps);
    // Lets the open barter menu show the inventories again (JIP RefreshItemsList)
    void RefreshBarter();
    // The load order index of a master or plugin ("FalloutNV.esm" -> 0); -1 if it is not loaded
    int ModIndex(const std::string& file);
    // A form ID of the load order is a form the game knows
    bool FormExists(uint32_t form);
    // The game's message box with two buttons (no ESP needed). Ask shows it; Answer gives -1 while it waits, else the
    // button pressed (0 the first). Forget drops a question whose box went away unanswered.
    bool Ask(const std::string& text, const char* first, const char* second);
    int Answer();
    void Forget();

    // A form's name as the game shows it ("Leather Armor"); "?" if unknown
    std::string Name(uint32_t form);

    // A line in the HUD's message area (where the game says "Quicksaving...")
    void Message(const std::string& text, float seconds);
}

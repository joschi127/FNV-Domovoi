// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// Data\Config\FNV-Domovoi.ini, read again whenever the file changes (so a future in-game menu only has to write it).

#pragma once

#include "rules.h"

#include <string>
#include <vector>

namespace domovoi
{
    struct Settings
    {
        bool enabled = true;
        bool messages = true;
        float messageSeconds = 6.0f;
        float levelUpCloseDelay = 1.0f;  // seconds the filled level-up menu stays open before Domovoi closes it
        // Character: spend level-up points and pick the perk
        bool character = true;
        std::string build = "gunslinger";
        // Equip: wear the best body armor and headgear
        bool equip = true;
        float margin = 1.0f;
        float clothingGuardDT = 5.0f;
        bool afterContainer = true;
        bool afterBarter = true;
        bool afterSleepWait = true;
        // Weapons: a better one of the same kind, and another one when the ammo runs out
        bool weapons = true;
        float weaponBetter = 0.15f;
        int weaponMinMagazines = 3;
        int weaponMinRounds = 20;
        int weaponHoldSeconds = 120;
        bool weaponOutOfAmmo = true;
        // Quick wheel: fill the game's hotkey slots (FNVVR's quick wheel) with the best items; off by default
        bool hotkeys = false;
        HotkeyLayout hotkeyLayout = DefaultHotkeyLayout();
        std::string hotkeyUnknown;  // INI values of [Hotkeys] cells that name no kind (the cell keeps its default)
        // Carry weight: raised once per character to at least this (0: off); ModAV, so it stays in the save
        int carryWeight = 0;
        // Wear of weapons and armor: factor on the game's own values, set after every load (1: the game's, 0: none)
        float weaponWear = 1.0f;
        float armorWear = 1.0f;
        // Selling: offer to sell what is not needed when the barter menu opens; off by default
        bool selling = false;
        int sellKeepWeapons = 2;
        int sellKeepArmor = 2;
        float sellRareValue = 1000.0f;
        // Test aids
        bool tidyAfterLoad = false;
        bool tidyNow = false;  // set to 1 to tidy up once; Domovoi writes it back to 0
    };

    // The lines of an INI section ("key=value" each; comments and empty lines left out), read on demand; <cut>: the
    // section did not fit the 64 KB buffer
    std::vector<std::string> ReadSection(const std::string& path, const char* section, bool* cut = nullptr);

    class SettingsFile
    {
    public:
        explicit SettingsFile(std::string path) : m_path(std::move(path)) {}
        // Reads the file if it changed since the last read (or the first time); true if it did
        bool Refresh();
        const Settings& Get() const { return m_settings; }
        void ClearTidyNow();
        const std::string& Path() const { return m_path; }

    private:
        std::string m_path;
        Settings m_settings;
        unsigned long long m_stamp = ~0ull;
    };
}

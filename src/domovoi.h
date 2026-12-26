// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// When to act and what to do: the level-up menu is answered as soon as it opens, armor is sorted out in the first
// calm moment after a container, a trader or sleeping/waiting closes (or when the INI asks).

#pragma once

#include "game.h"
#include "rules.h"
#include "settings.h"

#include <cstdint>
#include <string>
#include <vector>

namespace domovoi
{
    class Domovoi
    {
    public:
        explicit Domovoi(std::string iniPath) : m_ini(std::move(iniPath)) {}

        // Every game frame (cheap: real work only every few frames or when something happened)
        void Tick();
        // A save was loaded or a new game started: forget what belonged to the old one
        void OnLoad();
        void OnLeaveGame();

    private:
        void HandleLevelUp(int level);
        void CloseLevelUp();
        void Tidy(const char* why);
        void Say(const std::string& text);
        void Verify();
        void ApplyWear(const Settings& s);
        float m_wearOriginal[game::kWearSettings] = {};
        bool m_wearKnown = false;
        float m_wearApplied[2] = {1.0f, 1.0f};
        void TidyWeapons(const char* why);
        void CheckAmmo();
        void TidyHotkeys(const char* why);
        void SwitchWeapon(const WeaponChange& change, const std::vector<WeaponItem>& items);
        // Selling: the plan for the open barter menu (lists only for the moment they are needed)
        bool PlanSales(game::Merchant& merchant, std::vector<SellItem>& items, SellPlan& plan);
        void OfferSales();
        void Sell();
        void SellStep();
        void CountSold();
        void FinishSelling(const char* why);
        void EndBarter();

        SettingsFile m_ini;
        uint64_t m_frame = 0;
        int m_menu = 0;
        uint64_t m_levelUpSince = 0;   // frame the level-up menu for a new level was first seen (0: none)
        int m_handledLevel = 0;        // the level whose menu was answered or left to the player (never twice)
        uint64_t m_tidyAt = 0;         // tidy up at the first calm moment from this frame on (0: nothing pending)
        const char* m_tidyWhy = "";
        const char* m_tidyWanted = nullptr;  // a watched menu was open: tidy up once no menu is open any more
        uint64_t m_nextIniCheck = 0;
        std::string m_settingsLine;  // last settings logged (the file also changes when bTidyNow is reset)
        // Pieces asked for in the last tidy-up, checked a bit later (the game equips in the next frame)
        struct Pending
        {
            uint32_t form;
            std::string text;
        };
        std::vector<Pending> m_pending;
        std::vector<uint32_t> m_refused;  // armor the game refused to put on: not tried again until the next load
        uint64_t m_verifyAt = 0;
        uint32_t m_emptyTried = 0;        // out-of-ammo switch already tried for this weapon (until it has ammo again)
        uint64_t m_weaponHoldUntil = 0;   // no switch back to m_weaponHoldBack before this time (GetTickCount64)
        uint32_t m_weaponHoldBack = 0;    // the weapon the last switch put away
        uint64_t m_hotkeysAt = 0;         // fill the quick wheel at the first calm moment from this frame on (0: no)
        uint64_t m_carryCheckAt = 0;      // check the carry weight from this frame on (0: nothing pending)
        uint64_t m_closeLevelUpAt = 0;    // close the filled level-up menu at this time (GetTickCount64; 0: nothing)
        std::string m_closeLevelUpText;   // the message once it closed
        // Selling, per barter menu: 0 none open, 1 open (offer at m_sellAt), 2 the question is up, 3 done, 4 selling
        // (one stack after the other: move it, count and pay it a frame later)
        int m_sellState = 0;
        uint64_t m_sellAt = 0;
        std::string m_sellText;           // the question, for asking it again
        uint64_t m_sellAskedAt = 0;       // when the question appeared (GetTickCount64)
        bool m_sellAskedAgain = false;    // an answer came too soon once already
        std::vector<SellItem> m_sellQueue;  // the stacks being sold (freed when done)
        size_t m_sellNext = 0;            // the stack moved or to move next
        uint32_t m_sellContainer = 0;     // the merchant's goods
        int m_sellBefore = -1;            // the player's count of the stack's item before the move (-1: not moved yet)
        int m_sellWaits = 0;              // frames waited for the count to drop
        int m_sold = 0, m_owed = 0, m_paid = 0;
    };
}

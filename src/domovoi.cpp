// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.

#include "domovoi.h"

#include "game.h"
#include "log.h"
#include "rules.h"

#include <algorithm>
#include <cstdio>

#include <windows.h>

namespace domovoi
{
    namespace
    {
        constexpr uint64_t kMenuCheckFrames = 10;    // how often the open menu is looked up
        constexpr uint64_t kLevelUpSettleFrames = 10; // the level-up menu sets itself up first
        constexpr uint64_t kTidyDelayFrames = 30;    // after a menu closed, before armor is sorted out
        constexpr uint64_t kAfterLoadFrames = 180;
        constexpr uint64_t kIniCheckFrames = 120;
        constexpr uint64_t kVerifyFrames = 20;
        constexpr uint64_t kAmmoCheckFrames = 10;
        constexpr uint64_t kSellOfferFrames = 15;   // the barter menu sets itself up before the question comes
        constexpr int kSellCountFrames = 5;         // frames to wait for a moved stack to leave the inventory
        constexpr uint64_t kSellAnswerMs = 1000;    // an answer sooner than this after the question is asked again (once)

        std::string Signed(int n)
        {
            return (n >= 0 ? "+" : "") + std::to_string(n);
        }
    }

    void Domovoi::Say(const std::string& text)
    {
        Log("%s", text.c_str());
        if (m_ini.Get().messages)
            game::Message("Domovoi: " + text, (std::clamp)(m_ini.Get().messageSeconds, 1.0f, 30.0f));
    }

    void Domovoi::OnLoad()
    {
        OnLeaveGame();
        m_carryCheckAt = m_frame + kAfterLoadFrames;
        m_hotkeysAt = m_frame + kAfterLoadFrames;  // the quick wheel once after loading (if [Hotkeys] is on)
        if (m_ini.Get().enabled && m_ini.Get().tidyAfterLoad)
        {
            m_tidyAt = m_frame + kAfterLoadFrames;
            m_tidyWhy = "after loading";
        }
    }

    void Domovoi::OnLeaveGame()
    {
        m_menu = 0;
        m_levelUpSince = 0;
        m_handledLevel = 0;
        m_tidyAt = 0;
        m_tidyWanted = nullptr;
        m_pending.clear();
        m_verifyAt = 0;
        m_emptyTried = 0;
        m_weaponHoldUntil = 0;
        m_weaponHoldBack = 0;
        m_closeLevelUpAt = 0;
        m_carryCheckAt = 0;
        m_hotkeysAt = 0;
        m_refused.clear();
        EndBarter();
    }

    void Domovoi::Tick()
    {
        ++m_frame;
        if (m_frame >= m_nextIniCheck)
        {
            m_nextIniCheck = m_frame + kIniCheckFrames;
            if (m_ini.Refresh())
            {
                const Settings& s = m_ini.Get();
                char line[448];
                std::snprintf(line, sizeof(line), "settings: %s, messages %d (%.0f s), character %d (build %s%s, close after %.1f s), equip %d "
                    "(margin %.1f, clothing guard DT %.0f; after container %d, barter %d, sleep/wait %d), weapons %d (better %.2f, %d magazines, "
                    "%d rounds, hold %d s, out of ammo %d), quick wheel %d", s.enabled ? "on" : "off",
                    s.messages, s.messageSeconds, s.character, s.build.c_str(), KnownBuild(s.build) ? "" : ": unknown, level-ups left "
                    "to the player", s.levelUpCloseDelay, s.equip, s.margin, s.clothingGuardDT, s.afterContainer, s.afterBarter, s.afterSleepWait, s.weapons,
                    s.weaponBetter, s.weaponMinMagazines, s.weaponMinRounds, s.weaponHoldSeconds, s.weaponOutOfAmmo,
                    s.hotkeys);
                m_carryCheckAt = m_frame + 1;  // the value may have changed
                std::string full = line;
                if (s.hotkeys)
                {
                    full += "; wheel:";
                    for (const HotkeyCell& cell : HotkeyCells())
                        full += std::string(" ") + cell.title + "=" + HotkeyKindName(s.hotkeyLayout[cell.slot]);
                }
                char selling[128];
                std::snprintf(selling, sizeof(selling), "; selling %d (keep %d weapons per kind, %d armor per slot, rare from %.0f)",
                    s.selling, s.sellKeepWeapons, s.sellKeepArmor, s.sellRareValue);
                full += selling;
                if (!s.hotkeyUnknown.empty())
                    full += "; [Hotkeys] unknown kind, default kept: " + s.hotkeyUnknown;
                if (m_settingsLine != full)
                {
                    m_settingsLine = full;
                    Log("%s", full.c_str());
                }
            }
        }
        const Settings& s = m_ini.Get();
        if (!s.enabled || !game::WorldLoaded())
            return;
        if (!game::Prepared())
            game::Prepare();

        // While the level-up menu is open look every frame, so a second level right after the first is not missed
        if (m_frame % kMenuCheckFrames == 0 || m_menu == game::kMenuLevelUp)
        {
            int menu = game::ActiveMenu();
            if (menu != m_menu)
            {
                m_menu = menu;
                const bool tidies = s.equip || s.weapons || s.hotkeys;
                if (tidies && menu == game::kMenuContainer && s.afterContainer)
                    m_tidyWanted = "after a container";
                else if (tidies && menu == game::kMenuBarter && s.afterBarter)
                    m_tidyWanted = "after trading";
                else if (tidies && menu == game::kMenuSleepWait && s.afterSleepWait)
                    m_tidyWanted = "after sleeping or waiting";
                if (menu == game::kMenuBarter && m_sellState == 0 && s.selling)
                {
                    m_sellState = 1;
                    m_sellAt = m_frame + kSellOfferFrames;
                }
                else if ((menu == 0 || menu == game::kMenuDialog) && m_sellState)
                    EndBarter();
                // Container -> message box -> nothing, or barter -> dialogue -> nothing: tidy up once all are closed
                if (menu == 0 && m_tidyWanted)
                {
                    m_tidyAt = m_frame + kTidyDelayFrames;
                    m_tidyWhy = m_tidyWanted;
                    m_tidyWanted = nullptr;
                }
            }
        }

        if (m_menu == game::kMenuLevelUp)
        {
            int level = game::PlayerLevel();
            if (level > 0 && level != m_handledLevel)
            {
                if (!m_levelUpSince)
                    m_levelUpSince = m_frame;
                if (m_frame >= m_levelUpSince + kLevelUpSettleFrames)
                {
                    m_handledLevel = level;
                    m_levelUpSince = 0;
                    if (s.character)
                        HandleLevelUp(level);
                }
            }
        }
        else
            m_levelUpSince = 0;

        if (m_carryCheckAt && m_frame >= m_carryCheckAt && m_menu == 0)
        {
            m_carryCheckAt = 0;
            ApplyWear(s);
            if (s.carryWeight > 0)
            {
                int before = game::RaiseCarryWeight(s.carryWeight);
                if (before > 0)
                    Say("carry weight " + std::to_string(before) + " -> " + std::to_string(before + s.carryWeight));
                else if (before < 0)
                    Log("carry weight %d, at least %d: nothing to do", -before, s.carryWeight);
                else
                    Log("carry weight: the call failed");
            }
        }

        if (m_sellState == 1 && m_frame >= m_sellAt && m_menu == game::kMenuBarter)
            OfferSales();
        else if (m_sellState == 4)
            SellStep();
        else if (m_sellState == 2)
        {
            // Buttons: 0 No (first, so a stray press of A keeps everything), 1 Yes. An answer within a second of the
            // box appearing was likely meant for something else: the box comes back once.
            int answer = game::Answer();
            if (answer >= 0 && !m_sellAskedAgain && GetTickCount64() < m_sellAskedAt + kSellAnswerMs)
            {
                m_sellAskedAgain = true;
                Log("selling: answer %d came too soon; asking again", answer);
                if (game::Ask(m_sellText, "No", "Yes"))
                    m_sellAskedAt = GetTickCount64();
                else
                {
                    m_sellState = 3;
                    Log("selling: the game did not show the question again");
                }
            }
            else if (answer == 1)
            {
                m_sellState = 3;
                Sell();  // 4 from here on if there is something to sell
            }
            else if (answer >= 0)
            {
                m_sellState = 3;
                Log("selling: declined");
            }
        }

        if (m_closeLevelUpAt && GetTickCount64() >= m_closeLevelUpAt)
            CloseLevelUp();

        if (m_verifyAt && m_frame >= m_verifyAt)
            Verify();

        // Out of ammo: also in combat, as soon as the last round is gone (no menu open)
        if (s.weapons && s.weaponOutOfAmmo && m_menu == 0 && m_frame % kAmmoCheckFrames == 3)
            CheckAmmo();

        if (s.tidyNow && m_frame % kMenuCheckFrames == 5)
        {
            m_ini.ClearTidyNow();
            m_tidyAt = m_frame;
            m_tidyWhy = "on request";
        }
        if (m_tidyAt && m_frame >= m_tidyAt && m_frame % kMenuCheckFrames == 5 && game::CalmMoment())
        {
            const char* why = m_tidyWhy;
            m_tidyAt = 0;
            if (s.equip)
                Tidy(why);
            if (s.weapons)
                TidyWeapons(why);
            if (s.hotkeys)
            {
                m_hotkeysAt = 0;
                TidyHotkeys(why);
            }
        }
        if (m_hotkeysAt && m_frame >= m_hotkeysAt && m_frame % kMenuCheckFrames == 5 && game::CalmMoment())
        {
            m_hotkeysAt = 0;
            if (s.hotkeys)
                TidyHotkeys("after loading");
        }
    }

    void Domovoi::HandleLevelUp(int level)
    {
        const std::string& buildName = m_ini.Get().build;
        if (!KnownBuild(buildName))
        {
            Say("unknown build \"" + buildName + "\" in FNV-Domovoi.ini; level " + std::to_string(level) +
                " left to you");
            return;
        }
        const Build& build = FindBuild(buildName);
        int points = game::LevelUpSkillPoints();
        int perks = game::LevelUpPerks();
        Log("level-up menu: level %d, %d skill points, %d perk(s), build %s", level, points, perks, build.key.c_str());
        if (points < 0 || perks < 0)
        {
            Log("level-up: the menu's points can't be read; left to the player");
            return;
        }
        Skills base{};
        if (!game::ReadSkills(base))
        {
            Log("level-up: skills can't be read; left to the player");
            return;
        }
        Allocation plan = AllocateSkillPoints(build, base, points);
        std::string skillText;
        int spent = 0;
        bool skillsOk = true;
        for (int s = 0; s < kSkillCount; ++s)
        {
            if (!plan.add[s])
                continue;
            int now = game::AddSkill(static_cast<Skill>(s), plan.add[s]);
            if (now != base[s] + plan.add[s])
            {
                Log("level-up: %s should be %d, is %d", kSkillNames[s], base[s] + plan.add[s], now);
                skillsOk = false;
            }
            if (now > base[s])
            {
                spent += now - base[s];
                skillText += (skillText.empty() ? "" : ", ") + std::string(kSkillTitles[s]) + " " +
                    Signed(now - base[s]);
            }
        }
        // The menu must not offer what Domovoi spent (else the player could spend it again)
        int left = (std::max)(0, points - spent);
        if (spent > 0 && !game::SetLevelUpSkillPointsLeft(left))
        {
            Log("level-up: could not take the spent points out of the menu");
            Say("level " + std::to_string(level) + ": " + skillText + " – the menu still shows the points; "
                "please do not spend them again");
            return;
        }
        Log("level-up: %d of %d points spent, %d left in the menu", spent, points, left);

        std::string perkText;
        bool perkOk = perks == 0;
        if (perks > 0)
        {
            std::vector<uint32_t> offered = game::AvailablePerks();
            uint32_t perk = ChoosePerk(build, offered);
            Log("level-up: %zu perks offered, chosen %08X", offered.size(), perk);
            if (perk && game::AddPerk(perk))
            {
                perkText = "perk " + game::Name(perk);
                perkOk = perks == 1;  // more than one perk per level (mods): the player picks the others
            }
            else if (perk)
                Log("level-up: AddPerk %08X failed", perk);
        }

        std::string what = "level " + std::to_string(level) + ": " +
            (skillText.empty() ? "no skill points" : skillText) + (perkText.empty() ? "" : "; " + perkText);
        if (!skillsOk || left > 0)
        {
            Say(what + "; assign the rest yourself");
            return;
        }
        if (!perkOk)
        {
            // Skill points are done: show the perk page, the player picks there
            game::SetLevelUpPage(1);
            Say(what + "; pick your perk");
            return;
        }
        // Leave the filled menu in view for a moment: closing at once looked like a flicker (h30)
        m_closeLevelUpAt = GetTickCount64() + static_cast<uint64_t>((std::clamp)(m_ini.Get().levelUpCloseDelay, 0.0f, 10.0f) * 1000);
        m_closeLevelUpText = what;
    }

    void Domovoi::CloseLevelUp()
    {
        m_closeLevelUpAt = 0;
        if (game::ActiveMenu() != game::kMenuLevelUp)
        {
            Log("level-up: the player closed the menu");
            Say(m_closeLevelUpText);
            return;
        }
        if (!game::SetLevelUpPage(2))
        {
            Log("level-up: the menu did not close");
            Say(m_closeLevelUpText + "; press Done");
            return;
        }
        Say(m_closeLevelUpText);
    }

    void Domovoi::Tidy(const char* why)
    {
        std::vector<ArmorItem> items;
        ArmorRules rules;
        rules.margin = m_ini.Get().margin;
        rules.clothingGuardDT = m_ini.Get().clothingGuardDT;
        if (!game::ReadArmor(items, rules.powerArmorTraining))
        {
            Log("tidy (%s): armor can't be read", why);
            return;
        }
        for (const ArmorItem& i : items)
            if (GroupOf(i.slots) != ArmorGroup::kNone)
                Log("  armor %08X slots %X DT %.1f DR %.1f condition %.2f score %.2f%s%s%s%s%s", i.form, i.slots, i.dt,
                    i.dr, i.health, ArmorScore(i), i.equipped ? " worn" : "", i.quest ? " quest" : "",
                    i.factionGear ? " faction" : "", i.enchanted ? " effect" : "", i.playable ? "" : " unplayable");
        // Pieces the game refused earlier ("You cannot equip this item") are left out, so the message does not repeat
        items.erase(std::remove_if(items.begin(), items.end(), [&](const ArmorItem& i) {
            return !i.equipped && std::find(m_refused.begin(), m_refused.end(), i.form) != m_refused.end();
        }), items.end());
        std::vector<ArmorChange> changes = ChooseArmor(items, rules);
        Log("tidy (%s): %zu armor pieces, %zu change(s)", why, items.size(), changes.size());
        for (const ArmorChange& c : changes)
        {
            auto find = [&](uint32_t form) -> const ArmorItem* {
                for (const ArmorItem& i : items)
                    if (i.form == form)
                        return &i;
                return nullptr;
            };
            const ArmorItem* item = find(c.form);
            const ArmorItem* old = c.replaces ? find(c.replaces) : nullptr;
            if (!game::Equip(c.form, c.health))
            {
                Log("tidy: equipping %08X failed", c.form);
                continue;
            }
            char dt[64];
            std::snprintf(dt, sizeof(dt), " (DT %.0f)", item ? item->dt : 0.0f);
            std::string text = "wearing " + game::Name(c.form) + dt;
            if (old)
            {
                std::snprintf(dt, sizeof(dt), " (DT %.0f)", old->dt);
                text += " instead of " + game::Name(c.replaces) + dt;
            }
            m_pending.push_back({c.form, text});
        }
        if (!m_pending.empty())
            m_verifyAt = m_frame + kVerifyFrames;
    }

    void Domovoi::Verify()
    {
        m_verifyAt = 0;
        for (const Pending& p : m_pending)
        {
            if (game::Worn(p.form))
                Say(p.text);
            else
            {
                Log("tidy: %08X is not worn after equipping (the game refused it); not tried again until the next load",
                    p.form);
                if (m_refused.size() < 64)
                    m_refused.push_back(p.form);
            }
        }
        m_pending.clear();
    }

    namespace
    {
        std::string Dps(float dps)
        {
            char text[32];
            std::snprintf(text, sizeof(text), " (%.0f DPS)", dps);
            return text;
        }

        void LogWeapons(const std::vector<WeaponItem>& items)
        {
            for (const WeaponItem& w : items)
                Log("  weapon %08X type %d skill %d%s%s DPS %.1f condition %.2f mods %X clip %d rounds %d%s%s%s",
                    w.form, w.type, w.skill, w.projectiles > 1 ? " shotgun" : "", w.scoped ? " scoped" : "", w.dps,
                    w.health, w.mods, w.clip, w.rounds, w.equipped ? " held" : "", w.quest ? " quest" : "",
                    w.playable ? "" : " unplayable");
        }

        const WeaponItem* Held(const std::vector<WeaponItem>& items, uint32_t form)
        {
            const WeaponItem* found = nullptr;
            for (const WeaponItem& w : items)
                if (w.form == form && (w.equipped || !found))
                    found = &w;
            return found;
        }
    }

    void Domovoi::SwitchWeapon(const WeaponChange& c, const std::vector<WeaponItem>& items)
    {
        const WeaponItem* to = nullptr;
        for (const WeaponItem& w : items)
            if (w.form == c.form && w.mods == c.mods && w.health == c.health)
                to = &w;
        const WeaponItem* from = Held(items, c.replaces);
        if (!game::EquipWeapon(c.form, c.health, c.mods))
        {
            Log("weapons: equipping %08X failed", c.form);
            return;
        }
        std::string text;
        if (c.why == WeaponWhy::kOutOfAmmo)
            text = "out of ammo: " + game::Name(c.replaces) + " -> " + game::Name(c.form);
        else
            text = "holding " + game::Name(c.form) + (to ? Dps(to->dps) : "") + " instead of " +
                game::Name(c.replaces) + (from ? Dps(from->dps) : "");
        m_pending.push_back({c.form, text});
        m_verifyAt = m_frame + kVerifyFrames;
        m_weaponHoldUntil = GetTickCount64() + static_cast<uint64_t>((std::max)(0, m_ini.Get().weaponHoldSeconds)) * 1000;
        m_weaponHoldBack = c.replaces;
    }

    void Domovoi::TidyWeapons(const char* why)
    {
        std::vector<WeaponItem> items;
        if (!game::ReadWeapons(items))
        {
            Log("weapons (%s): weapons can't be read", why);
            return;
        }
        const WeaponItem* held = nullptr;
        for (const WeaponItem& w : items)
            if (w.equipped)
                held = &w;
        LogWeapons(items);
        if (!held)
        {
            Log("weapons (%s): %zu weapons, none in hand", why, items.size());
            return;
        }
        const Settings& s = m_ini.Get();
        WeaponRules rules;
        rules.better = s.weaponBetter;
        rules.minMagazines = s.weaponMinMagazines;
        rules.minRounds = s.weaponMinRounds;
        WeaponChange c = ChooseBetterWeapon(items, *held, rules);
        // After a switch, not back to the weapon it replaced for a while (no back and forth); another one may come
        if (c.form && c.form == m_weaponHoldBack && GetTickCount64() < m_weaponHoldUntil)
        {
            Log("weapons (%s): %08X was put away a short while ago; not back yet", why, c.form);
            return;
        }
        Log("weapons (%s): %zu weapons, %s", why, items.size(), c.form ? "a better one" : "keep the one in hand");
        if (c.form)
            SwitchWeapon(c, items);
    }

    void Domovoi::CheckAmmo()
    {
        // The menu seen up to 10 frames ago may be stale: look again (VATS and the Pip-Boy are menus too)
        if (game::ActiveMenu() != 0)
            return;
        uint32_t weapon = 0;
        int rounds = -1;
        // Only the weapon in hand: the game keeps an empty weapon in hand (c109), and a weapon the player put away
        // is the player's choice
        if (!game::WeaponInHand(0, weapon, rounds) || !weapon)
            return;
        if (rounds != 0)
        {
            // The marker is only cleared when the weapon it names has ammo again: switching away from an empty X
            // and the player taking X back must not switch away again and again
            if (weapon == m_emptyTried)
                m_emptyTried = 0;
            return;
        }
        if (m_emptyTried == weapon)
            return;
        m_emptyTried = weapon;
        std::vector<WeaponItem> items;
        if (!game::ReadWeapons(items))
            return;
        const WeaponItem* empty = Held(items, weapon);
        if (!empty)
            return;
        LogWeapons(items);
        WeaponChange c = ChooseWeaponWithAmmo(items, *empty);
        Log("weapons: %08X is out of ammo; %s", weapon,
            c.form ? (c.otherKind ? "another of the same skill" : "another of the same kind") : "nothing to switch to");
        if (c.form)
            SwitchWeapon(c, items);
    }

    void Domovoi::TidyHotkeys(const char* why)
    {
        if (!game::HotkeysReady())
        {
            Log("quick wheel (%s): the script functions did not compile; off", why);
            return;
        }
        Hotkeys current{};
        std::vector<WeaponItem> weapons;
        if (!game::ReadHotkeys(current) || !game::ReadWeapons(weapons))
        {
            Log("quick wheel (%s): hotkeys or weapons can't be read", why);
            return;
        }
        // Grenades: how many, and how hard they hit (only read for them)
        for (WeaponItem& w : weapons)
            if (w.type == kGrenade)
            {
                w.count = (std::max)(0, game::ItemCount(w.form));
                w.blast = game::GrenadeBlast(w.form);
                Log("  grenade %08X count %d blast %.0f DPS %.1f", w.form, w.count, w.blast, w.dps);
            }
        std::vector<AidItem> aid;
        for (uint32_t form : HealingAid())
        {
            int count = game::ItemCount(form);
            if (count > 0)
                aid.push_back({form, count});
        }
        const HotkeyLayout& layout = m_ini.Get().hotkeyLayout;
        Hotkeys want = ChooseHotkeys(weapons, aid, layout, current);
        std::string text;
        int changes = 0, failed = 0;
        for (const HotkeyCell& cell : HotkeyCells())
        {
            const int slot = cell.slot;
            if (want[slot] == current[slot])
                continue;
            bool ok = want[slot] ? game::SetHotkey(slot, want[slot]) : game::ClearHotkey(slot);
            Log("quick wheel (%s): %s (slot %d, %s) %08X -> %08X%s", why, cell.title, slot,
                HotkeyKindName(layout[slot]), current[slot], want[slot], ok ? "" : " FAILED");
            if (!ok)
            {
                ++failed;
                continue;
            }
            ++changes;
            if (changes <= 3)
                text += (text.empty() ? "" : ", ") + std::string(cell.title) + " " +
                    (want[slot] ? game::Name(want[slot]) : std::string("empty"));
        }
        Log("quick wheel (%s): %d change(s), %d failed", why, changes, failed);
        if (changes > 3)
            Say("quick wheel: " + std::to_string(changes) + " cells updated");
        else if (changes)
            Say("quick wheel: " + text);
    }

    // Weapon and armor wear: the game's own values times the INI factors, after every load (game settings are not
    // kept in the save, so 1 gives the game's values back). The game's values are read once, before the first change.
    void Domovoi::ApplyWear(const Settings& s)
    {
        if (!m_wearKnown)
        {
            if (s.weaponWear == 1.0f && s.armorWear == 1.0f)
                return;  // nothing changed yet and nothing to change
            for (int i = 0; i < game::kWearSettings; ++i)
                if (!game::GetWear(i, m_wearOriginal[i]))
                {
                    Log("wear: could not read %s", game::kWearNames[i]);
                    return;
                }
            m_wearKnown = true;
            Log("wear: the game's values %.3f %.3f %.3f %.3f %.3f %.3f, armor %.3f", m_wearOriginal[0], m_wearOriginal[1],
                m_wearOriginal[2], m_wearOriginal[3], m_wearOriginal[4], m_wearOriginal[5], m_wearOriginal[6]);
            std::string unused;
            for (int i = 0; i < game::kWearSettings; ++i)
                if (m_wearOriginal[i] < 0.0f)
                    unused += std::string(unused.empty() ? "" : ", ") + game::kWearNames[i];
            if (!unused.empty())
                Log("wear: left alone (below 0, not used by the game): %s", unused.c_str());
        }
        bool ok = true;
        for (int i = 0; i < game::kWearSettings; ++i)
        {
            if (m_wearOriginal[i] < 0.0f)
                continue;  // not used by the game
            float factor = i == game::kWearArmor ? s.armorWear : s.weaponWear;
            ok = game::SetWear(i, m_wearOriginal[i] * factor) && ok;
        }
        if (!ok)
            Log("wear: setting a value failed");
        else if (s.weaponWear != m_wearApplied[0] || s.armorWear != m_wearApplied[1])
        {
            Log("wear: weapons x%.2f, armor x%.2f", s.weaponWear, s.armorWear);
            m_wearApplied[0] = s.weaponWear;
            m_wearApplied[1] = s.armorWear;
        }
    }

    // -------- Selling --------

    bool Domovoi::PlanSales(game::Merchant& merchant, std::vector<SellItem>& items, SellPlan& plan)
    {
        const Settings& s = m_ini.Get();
        if (!game::ReadMerchant(merchant))
        {
            Log("selling: the barter menu's merchant can't be read");
            return false;
        }
        bool training = false;
        if (!game::ReadSellItems(items, training))
        {
            Log("selling: the inventory can't be read");
            return false;
        }
        // Items on the quick wheel are never sold: without the wheel nothing is offered
        Hotkeys hotkeys{};
        if (!game::ReadHotkeys(hotkeys))
        {
            Log("selling: the quick wheel can't be read; nothing offered");
            return false;
        }
        // [SellingKeep]: "Master.esm:XXXXXX=Name" lines, resolved for this sale only
        std::vector<uint32_t> listed;
        std::vector<std::pair<std::string, int>> indices;
        bool cut = false;
        std::vector<std::string> keep = ReadSection(m_ini.Path(), "SellingKeep", &cut);
        if (cut)
            Log("selling: [SellingKeep] is longer than 64 KB; the lines after %zu are not read", keep.size());
        for (const std::string& line : keep)
        {
            size_t colon = line.find(':');
            size_t equals = line.find('=');
            if (colon == std::string::npos || (equals != std::string::npos && equals < colon))
                continue;
            std::string file = line.substr(0, colon);
            uint32_t local = static_cast<uint32_t>(std::strtoul(line.c_str() + colon + 1, nullptr, 16)) & 0xFFFFFF;
            auto known = std::find_if(indices.begin(), indices.end(), [&](const auto& p) { return p.first == file; });
            int index = known != indices.end() ? known->second : game::ModIndex(file);
            if (known == indices.end())
                indices.emplace_back(file, index);
            if (index >= 0)
                listed.push_back((static_cast<uint32_t>(index) << 24) | local);
        }
        std::sort(listed.begin(), listed.end());
        for (SellItem& item : items)
        {
            item.hotkey = std::find(hotkeys.begin(), hotkeys.end(), item.form) != hotkeys.end();
            item.listed = std::binary_search(listed.begin(), listed.end(), item.form);
            bool condition = item.category != SellCategory::kMisc;
            item.price = SellPrice(item.value, item.health, merchant.sellFactor, condition);
            item.worth = SellWorth(item.value, item.health, merchant.sellFactor, condition);
        }
        SellRules rules;
        rules.keepWeapons = s.sellKeepWeapons;
        rules.keepArmor = s.sellKeepArmor;
        rules.rareValue = s.sellRareValue;
        rules.powerArmorTraining = training;
        plan = ChooseSales(items, rules, merchant.caps);
        Log("selling: merchant %08X, goods in %08X with %d caps (menu shows %d), sell factor %.3f; %zu stacks carried, "
            "%zu listed as rare; %d items for %d caps, %d stacks left for lack of caps", merchant.ref, merchant.container,
            merchant.caps, merchant.gold, merchant.sellFactor, items.size(), listed.size(), plan.items, plan.caps,
            plan.leftForCaps);
        return true;
    }

    void Domovoi::OfferSales()
    {
        m_sellState = 3;  // once per barter menu, whatever happens
        game::Merchant merchant;
        std::vector<SellItem> items;
        SellPlan plan;
        if (!PlanSales(merchant, items, plan))
            return;
        if (plan.items == 0)
        {
            Log("selling: nothing to sell");
            return;
        }
        std::string text = "Sell what you don't need? (" + std::to_string(plan.items) + (plan.items == 1 ? " item, " : " items, ") +
            std::to_string(plan.caps) + " caps)";
        if (!game::Ask(text, "No", "Yes"))
        {
            Log("selling: the game did not show the question");
            return;
        }
        m_sellText = text;
        m_sellAskedAt = GetTickCount64();
        m_sellAskedAgain = false;
        Log("selling: asked \"%s\"", text.c_str());
        m_sellState = 2;
    }

    void Domovoi::Sell()
    {
        if (!game::BarterOpen())
        {
            Log("selling: the barter menu closed before the answer; nothing sold");
            return;
        }
        // Read everything again: the answer came a few frames later
        game::Merchant merchant;
        std::vector<SellItem> items;
        SellPlan plan;
        if (!PlanSales(merchant, items, plan))
            return;
        for (size_t n = 0; n < items.size(); ++n)
            if (plan.why[n])
                Log("selling: kept %s x%d: %s", game::Name(items[n].form).c_str(), items[n].count, plan.why[n]);
        if (plan.sell.empty())
        {
            Log("selling: nothing left to sell");
            return;
        }
        m_sellQueue.clear();
        m_sellQueue.reserve(plan.sell.size());
        for (size_t index : plan.sell)
            m_sellQueue.push_back(items[index]);
        m_sellNext = 0;
        m_sellContainer = merchant.container;
        m_sellBefore = -1;
        m_sellWaits = 0;
        m_sold = m_owed = m_paid = 0;
        m_sellState = 4;
    }

    void Domovoi::SellStep()
    {
        if (!game::BarterOpen())
        {
            FinishSelling("the barter menu closed while selling");
            return;
        }
        if (m_sellBefore >= 0)
        {
            CountSold();
            return;
        }
        if (m_sellNext >= m_sellQueue.size())
        {
            FinishSelling(nullptr);
            return;
        }
        const SellItem& item = m_sellQueue[m_sellNext];
        int before = game::ItemCount(item.form);
        int handed = before > 0 ? game::MoveStack(item, m_sellContainer) : 0;
        if (handed <= 0)
        {
            Log("selling: %s (%08X) could not be moved (%d, %d carried)", game::Name(item.form).c_str(), item.form,
                handed, before);
            ++m_sellNext;
            return;
        }
        m_sellBefore = before;
        m_sellWaits = 0;
    }

    // A frame after the move: the items that left the inventory are paid at once, from the merchant's caps
    void Domovoi::CountSold()
    {
        const SellItem& item = m_sellQueue[m_sellNext];
        int now = game::ItemCount(item.form);
        int moved = now >= 0 ? m_sellBefore - now : 0;
        if (moved <= 0 && ++m_sellWaits < kSellCountFrames && m_sellState == 4)
            return;
        m_sellBefore = -1;
        ++m_sellNext;
        if (moved <= 0)
        {
            Log("selling: %s (%08X) did not leave the inventory", game::Name(item.form).c_str(), item.form);
            return;
        }
        // Never pay for more than the plan counted (a stack the game merged with another one)
        int owed = StackPrice(item, (std::min)(moved, item.count));
        int paid = game::TakeCaps(m_sellContainer, owed);
        m_sold += moved;
        m_owed += owed;
        m_paid += paid;
        Log("selling: %s x%d (condition %.0f %%, value %d) for %d caps%s", game::Name(item.form).c_str(), moved,
            item.health * 100.0f, item.value, paid, paid == owed ? "" : " (less than owed)");
        if (paid < owed)
            m_sellNext = m_sellQueue.size();  // the merchant has run out of caps: nothing more is given away
    }

    void Domovoi::FinishSelling(const char* why)
    {
        if (m_sellBefore >= 0)
        {
            m_sellWaits = kSellCountFrames;  // count now, whatever it shows
            CountSold();
        }
        if (why)
            Log("selling: %s", why);
        if (m_sold > 0 || m_owed > 0)
        {
            Log("selling: %d items for %d caps (owed %d)", m_sold, m_paid, m_owed);
            if (game::BarterOpen())
                game::RefreshBarter();
            Say("sold " + std::to_string(m_sold) + (m_sold == 1 ? " item for " : " items for ") + std::to_string(m_paid) +
                " caps");
            if (m_paid != m_owed)
                Say("the merchant paid " + std::to_string(m_paid) + " of " + std::to_string(m_owed) + " caps");
        }
        else
            Log("selling: nothing sold");
        std::vector<SellItem>().swap(m_sellQueue);
        m_sellNext = 0;
        m_sellBefore = -1;
        m_sellState = 3;
    }

    void Domovoi::EndBarter()
    {
        if (m_sellState == 4)
            FinishSelling("the barter menu closed while selling");
        if (m_sellState == 2)
        {
            Log("selling: the question went away unanswered");
            game::Forget();
        }
        m_sellState = 0;
        m_sellAt = 0;
    }
}

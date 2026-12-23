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

        std::string Signed(int n)
        {
            return (n >= 0 ? "+" : "") + std::to_string(n);
        }
    }

    void Domovoi::Say(const std::string& text)
    {
        Log("%s", text.c_str());
        if (m_ini.Get().messages)
            game::Message("Domovoi: " + text);
    }

    void Domovoi::OnLoad()
    {
        OnLeaveGame();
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
        m_lastWeapon = 0;
        m_emptyTried = 0;
        m_weaponHoldUntil = 0;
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
                char line[384];
                std::snprintf(line, sizeof(line), "settings: %s, messages %d, character %d (build %s%s), equip %d "
                    "(margin %.1f; after container %d, barter %d, sleep/wait %d), weapons %d (better %.2f, %d magazines, "
                    "%d rounds, hold %d s, out of ammo %d)", s.enabled ? "on" : "off",
                    s.messages, s.character, s.build.c_str(), KnownBuild(s.build) ? "" : ": unknown, level-ups left "
                    "to the player", s.equip, s.margin, s.afterContainer, s.afterBarter, s.afterSleepWait, s.weapons,
                    s.weaponBetter, s.weaponMinMagazines, s.weaponMinRounds, s.weaponHoldSeconds, s.weaponOutOfAmmo);
                if (m_settingsLine != line)
                {
                    m_settingsLine = line;
                    Log("%s", line);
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
                const bool tidies = s.equip || s.weapons;
                if (tidies && menu == game::kMenuContainer && s.afterContainer)
                    m_tidyWanted = "after a container";
                else if (tidies && menu == game::kMenuBarter && s.afterBarter)
                    m_tidyWanted = "after trading";
                else if (tidies && menu == game::kMenuSleepWait && s.afterSleepWait)
                    m_tidyWanted = "after sleeping or waiting";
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
        if (!game::SetLevelUpPage(2))
        {
            Log("level-up: the menu did not close");
            Say(what + "; press Done");
            return;
        }
        Say(what);
    }

    void Domovoi::Tidy(const char* why)
    {
        std::vector<ArmorItem> items;
        ArmorRules rules;
        rules.margin = m_ini.Get().margin;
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
                Log("tidy: %08X is not worn after equipping (the game refused it)", p.form);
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
    }

    void Domovoi::TidyWeapons(const char* why)
    {
        if (GetTickCount64() < m_weaponHoldUntil)
        {
            Log("weapons (%s): a switch was made a short while ago; not now", why);
            return;
        }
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
        Log("weapons (%s): %zu weapons, %s", why, items.size(), c.form ? "a better one" : "keep the one in hand");
        if (c.form)
            SwitchWeapon(c, items);
    }

    void Domovoi::CheckAmmo()
    {
        // The menu seen up to 10 frames ago may be stale: look again (VATS and the Pip-Boy are menus too)
        if (game::ActiveMenu() != 0)
            return;
        uint32_t form = 0;
        int rounds = -1;
        if (!game::WeaponInHand(m_lastWeapon, form, rounds))
            return;
        uint32_t weapon = form ? form : m_lastWeapon;
        if (form)
            m_lastWeapon = form;
        if (!weapon || rounds != 0)
        {
            // The marker is only cleared when the weapon it names has ammo again: switching away from an empty X
            // and the player taking X back must not switch away again and again
            if (weapon == m_emptyTried && rounds != 0)
                m_emptyTried = 0;
            if (!form)
                m_lastWeapon = 0;
            return;
        }
        if (m_emptyTried == weapon)
            return;
        m_emptyTried = weapon;
        if (!form)
            m_lastWeapon = 0;  // the game put it away: one try, then it is the player's choice again
        std::vector<WeaponItem> items;
        if (!game::ReadWeapons(items))
            return;
        const WeaponItem* empty = Held(items, weapon);
        if (!empty)
            return;
        LogWeapons(items);
        WeaponChange c = ChooseWeaponWithAmmo(items, *empty);
        Log("weapons: %08X is out of ammo%s; %s", weapon, form ? "" : " and was put away",
            c.form ? (c.otherKind ? "another of the same skill" : "another of the same kind") : "nothing to switch to");
        if (c.form)
            SwitchWeapon(c, items);
    }
}

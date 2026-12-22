// Domovoi-NV. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.

#include "domovoi.h"

#include "game.h"
#include "log.h"
#include "rules.h"

#include <cstdio>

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
        m_menu = 0;
        m_levelUpSince = 0;
        m_levelUpDone = false;
        m_tidyAt = 0;
        m_pending.clear();
        m_verifyAt = 0;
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
        m_tidyAt = 0;
        m_pending.clear();
        m_verifyAt = 0;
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
                char line[256];
                std::snprintf(line, sizeof(line), "settings: %s, messages %d, character %d (build %s), equip %d "
                    "(margin %.1f; after container %d, barter %d, sleep/wait %d)", s.enabled ? "on" : "off",
                    s.messages, s.character, FindBuild(s.build).key.c_str(), s.equip, s.margin, s.afterContainer,
                    s.afterBarter, s.afterSleepWait);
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

        if (m_frame % kMenuCheckFrames == 0)
        {
            int menu = game::ActiveMenu();
            if (menu != m_menu)
            {
                int was = m_menu;
                m_menu = menu;
                if (menu == game::kMenuLevelUp)
                {
                    m_levelUpSince = m_frame;
                    m_levelUpDone = false;
                }
                bool closed = menu == 0;
                if (closed && s.equip &&
                    ((was == game::kMenuContainer && s.afterContainer) || (was == game::kMenuBarter && s.afterBarter) ||
                        (was == game::kMenuSleepWait && s.afterSleepWait)))
                {
                    m_tidyAt = m_frame + kTidyDelayFrames;
                    m_tidyWhy = was == game::kMenuContainer ? "after a container" :
                        was == game::kMenuBarter ? "after trading" : "after sleeping or waiting";
                }
            }
        }

        if (m_menu == game::kMenuLevelUp && !m_levelUpDone && m_frame >= m_levelUpSince + kLevelUpSettleFrames)
        {
            m_levelUpDone = true;
            if (s.character)
                HandleLevelUp();
        }

        if (m_verifyAt && m_frame >= m_verifyAt)
            Verify();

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
        }
    }

    void Domovoi::HandleLevelUp()
    {
        const Build& build = FindBuild(m_ini.Get().build);
        int points = game::LevelUpSkillPoints();
        int perks = game::LevelUpPerks();
        int level = game::PlayerLevel();
        Log("level-up menu: level %d, %d skill points, %d perk(s), build %s", level, points, perks, build.key.c_str());
        if (points < 0)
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
        for (int s = 0; s < kSkillCount; ++s)
        {
            if (!plan.add[s])
                continue;
            int now = game::AddSkill(static_cast<Skill>(s), plan.add[s]);
            if (now != base[s] + plan.add[s])
                Log("level-up: %s should be %d, is %d", kSkillNames[s], base[s] + plan.add[s], now);
            if (now > base[s])
            {
                spent += now - base[s];
                skillText += (skillText.empty() ? "" : ", ") + std::string(kSkillTitles[s]) + " " +
                    Signed(now - base[s]);
            }
        }
        Log("level-up: %d of %d points spent", spent, points);

        std::string perkText;
        bool leaveToPlayer = false;
        if (perks > 0)
        {
            std::vector<uint32_t> offered = game::AvailablePerks();
            uint32_t perk = ChoosePerk(build, offered);
            Log("level-up: %zu perks offered, chosen %08X", offered.size(), perk);
            if (perk && game::AddPerk(perk))
                perkText = "perk " + game::Name(perk);
            else
            {
                if (perk)
                    Log("level-up: AddPerk %08X failed", perk);
                leaveToPlayer = true;
            }
        }

        if (leaveToPlayer)
        {
            // Points are spent: the menu keeps only the perk page, the player picks there
            game::ClearLevelUpSkillPoints();
            game::SetLevelUpPage(1);
            Say("level " + std::to_string(level) + ": " + (skillText.empty() ? "no skill points" : skillText) +
                "; pick your perk");
            return;
        }
        if (!game::SetLevelUpPage(2))
            Log("level-up: the menu did not close");
        Say("level " + std::to_string(level) + ": " + (skillText.empty() ? "no skill points" : skillText) +
            (perkText.empty() ? "" : "; " + perkText));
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
            if (!game::Equip(c.form))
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
}

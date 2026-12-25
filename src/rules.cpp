// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.

#include "rules.h"

#include <algorithm>
#include <cmath>
#include <cctype>

namespace domovoi
{
    const char* const kSkillNames[kSkillCount] = {"Barter", "EnergyWeapons", "Explosives", "Guns", "Lockpick",
        "Medicine", "MeleeWeapons", "Repair", "Science", "Sneak", "Speech", "Survival", "Unarmed"};
    const char* const kSkillTitles[kSkillCount] = {"Barter", "Energy Weapons", "Explosives", "Guns", "Lockpick",
        "Medicine", "Melee Weapons", "Repair", "Science", "Sneak", "Speech", "Survival", "Unarmed"};

    namespace
    {
        // FalloutNV.esm perk form IDs (editor IDs checked in the master)
        constexpr uint32_t kEducated = 0x031DD8, kComprehension = 0x031DE1, kSwiftLearner = 0x031DD3,
            kToughness = 0x031DE0, kStrongBack = 0x031DDE, kPackRat = 0x14609B, kLivingAnatomy = 0x146099,
            kBetterCriticals = 0x031DBB, kFinesse = 0x094EC1, kQuickDraw = 0x1377FE, kRapidReload = 0x1377FD,
            kLightStep = 0x031DB7, kFortuneFinder = 0x031DE3, kScrounger = 0x031DAA, kHunter = 0x135F18,
            kLadyKiller = 0x094EB9, kBlackWidow = 0x094EB8, kConfirmedBachelor = 0x1361B4, kCowboy = 0x138562,
            kGunslinger = 0x094EBB, kSniper = 0x031DB4, kCommando = 0x099827, kLaserCommander = 0x165789,
            kPlasmaSpaz = 0x165AEF, kMeltdown = 0x14609A, kNerdRage = 0x044CA7, kSuperSlam = 0x14609E,
            kPiercingStrike = 0x14609F, kSlayer = 0x165446, kStonewall = 0x165449, kNinja = 0x031DCC,
            kMisterSandman = 0x031DAD, kSilentRunning = 0x031DB3, kInfiltrator = 0x044CB0, kRetention = 0x10F09E,
            kTravelLight = 0x146096, kComputerWhiz = 0x031DC4, kIntenseTraining = 0x044CB1, kTag = 0x031DBD,
            kAlmostPerfect = 0x044CA6;

        std::string Lower(std::string s)
        {
            for (char& c : s)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        // Interleaved steps: every build skill reaches 25, then 50 ... so locks, terminals and speech checks of the
        // early game open early, the way a player would spread the points. An optional lead skill goes first in every
        // round and leadBy points ahead of the others (capped at 100)
        std::vector<Stage> Steps(std::initializer_list<Skill> main, std::initializer_list<Skill> side,
            Skill lead = kSkillCount, int leadBy = 0)
        {
            std::vector<Stage> steps;
            for (int target : {25, 50, 75, 100})
            {
                if (lead != kSkillCount)
                    steps.push_back({lead, std::min(kSkillMax, target + leadBy)});
                for (Skill s : main)
                    steps.push_back({s, target});
                if (target <= 75)
                    for (Skill s : side)
                        steps.push_back({s, target - 10});
            }
            return steps;
        }
    }

    const std::vector<Build>& Builds()
    {
        static const std::vector<Build> builds = {
            // Speech leads in every build (user 26.12.): it shortens many tedious quests of the main story and lets the
            // final battle be settled in dialogue; 25 ahead puts it at 50 / 75 / 100 in the first three rounds
            {"gunslinger", "Gunslinger talker",
                Steps({kGuns, kLockpick, kScience}, {kMedicine, kRepair}, kSpeech, 25),
                {kEducated, kComprehension, kLadyKiller, kBlackWidow, kConfirmedBachelor, kGunslinger, kCowboy,
                    kRapidReload, kToughness, kFinesse, kBetterCriticals, kLivingAnatomy, kQuickDraw, kSniper}},
            {"energy", "Energy weapons scientist",
                Steps({kEnergyWeapons, kScience, kRepair, kMedicine}, {kLockpick}, kSpeech, 25),
                {kEducated, kComprehension, kLadyKiller, kBlackWidow, kConfirmedBachelor, kCommando, kNerdRage,
                    kToughness, kPlasmaSpaz, kLaserCommander, kMeltdown, kFinesse, kBetterCriticals,
                    kLivingAnatomy, kComputerWhiz}},
            {"melee", "Melee tank",
                Steps({kMeleeWeapons, kSurvival, kMedicine, kRepair}, {kBarter, kUnarmed}, kSpeech, 25),
                {kEducated, kToughness, kStrongBack, kSuperSlam, kPiercingStrike, kStonewall, kSlayer, kPackRat,
                    kBetterCriticals, kLivingAnatomy, kNinja, kFinesse, kLadyKiller, kBlackWidow,
                    kConfirmedBachelor}},
            {"sniper", "Sneaking sniper",
                Steps({kGuns, kSneak, kLockpick, kScience}, {kSurvival, kMedicine}, kSpeech, 25),
                {kEducated, kComprehension, kSniper, kCommando, kFinesse, kMisterSandman, kSilentRunning,
                    kLightStep, kRapidReload, kBetterCriticals, kNinja, kToughness, kLivingAnatomy, kInfiltrator}},
        };
        return builds;
    }

    const Build& FindBuild(const std::string& name)
    {
        const auto& builds = Builds();
        std::string want = Lower(name);
        for (size_t i = 0; i < builds.size(); ++i)
            if (want == builds[i].key || want == std::to_string(i + 1))
                return builds[i];
        return builds.front();
    }

    bool KnownBuild(const std::string& name)
    {
        const auto& builds = Builds();
        std::string want = Lower(name);
        for (size_t i = 0; i < builds.size(); ++i)
            if (want == builds[i].key || want == std::to_string(i + 1))
                return true;
        return false;
    }

    const std::vector<uint32_t>& GeneralPerks()
    {
        static const std::vector<uint32_t> perks = {kEducated, kComprehension, kToughness, kSwiftLearner,
            kStrongBack, kPackRat, kLivingAnatomy, kBetterCriticals, kFinesse, kQuickDraw, kRapidReload,
            kLightStep, kFortuneFinder, kScrounger, kHunter, kRetention, kTravelLight};
        return perks;
    }

    const std::vector<uint32_t>& NeverPerks()
    {
        static const std::vector<uint32_t> perks = {kIntenseTraining, kTag, kAlmostPerfect};
        return perks;
    }

    Allocation AllocateSkillPoints(const Build& build, const Skills& base, int points)
    {
        Allocation out;
        Skills now = base;
        auto give = [&](Skill s, int upTo) {
            int room = std::min(upTo, kSkillMax) - now[s];
            int n = std::min(points - out.spent, std::max(room, 0));
            now[s] += n;
            out.add[s] += n;
            out.spent += n;
        };
        for (const Stage& stage : build.stages)
        {
            if (out.spent >= points)
                return out;
            give(stage.skill, stage.target);
        }
        // All stages reached: the build's skills to 100, in stage order
        for (const Stage& stage : build.stages)
        {
            if (out.spent >= points)
                return out;
            give(stage.skill, kSkillMax);
        }
        // Everything of the build at 100: one point at a time to the lowest other skill
        while (out.spent < points)
        {
            int lowest = -1;
            for (int s = 0; s < kSkillCount; ++s)
                if (now[s] < kSkillMax && (lowest < 0 || now[s] < now[lowest]))
                    lowest = s;
            if (lowest < 0)
                break;  // all at 100
            give(static_cast<Skill>(lowest), now[lowest] + 1);
        }
        return out;
    }

    uint32_t ChoosePerk(const Build& build, const std::vector<uint32_t>& available)
    {
        auto offered = [&](uint32_t perk) {
            return std::find(available.begin(), available.end(), perk) != available.end() &&
                std::find(NeverPerks().begin(), NeverPerks().end(), perk) == NeverPerks().end();
        };
        for (uint32_t perk : build.perks)
            if (offered(perk))
                return perk;
        for (uint32_t perk : GeneralPerks())
            if (offered(perk))
                return perk;
        return 0;
    }

    ArmorGroup GroupOf(uint32_t slots)
    {
        if (slots & kSlotUpperBody)
            return ArmorGroup::kBody;
        if (slots & (kSlotHead | kSlotHair | kSlotHeadband | kSlotHat))
            return ArmorGroup::kHead;
        return ArmorGroup::kNone;
    }

    float ArmorScore(const ArmorItem& item)
    {
        // Worn-out armor protects less; half of the threshold is kept at zero condition (assumption, see docs)
        float condition = 0.5f + 0.5f * std::clamp(item.health, 0.0f, 1.0f);
        return item.dt * condition + item.dr * 0.1f;
    }

    std::vector<ArmorChange> ChooseArmor(const std::vector<ArmorItem>& items, const ArmorRules& rules)
    {
        const float margin = std::max(rules.margin, kMinMargin);
        // What is worn, updated with each change so the head choice sees the body choice
        std::vector<const ArmorItem*> worn;
        for (const ArmorItem& item : items)
            if (item.equipped)
                worn.push_back(&item);

        std::vector<ArmorChange> changes;
        for (ArmorGroup group : {ArmorGroup::kBody, ArmorGroup::kHead})
        {
            const ArmorItem* best = nullptr;
            std::vector<const ArmorItem*> bestDisplaced;
            float bestGain = 0;
            for (const ArmorItem& item : items)
            {
                if (item.equipped || GroupOf(item.slots) != group)
                    continue;
                if (!item.playable || item.quest || item.factionGear)
                    continue;
                if (item.powerArmor && !rules.powerArmorTraining)
                    continue;
                std::vector<const ArmorItem*> displaced;
                bool protectedPiece = false;
                float displacedScore = 0;
                for (const ArmorItem* w : worn)
                {
                    if (!(w->slots & item.slots))
                        continue;
                    displaced.push_back(w);
                    displacedScore += ArmorScore(*w);
                    if (w->quest || w->factionGear ||
                        (w->enchanted && w->dt < kClothingMaxDT && item.dt < rules.clothingGuardDT))
                        protectedPiece = true;
                }
                if (protectedPiece)
                    continue;
                float gain = ArmorScore(item) - displacedScore;
                if (gain < margin)
                    continue;
                if (!best || gain > bestGain || (gain == bestGain && item.weight < best->weight))
                {
                    best = &item;
                    bestGain = gain;
                    bestDisplaced = displaced;
                }
            }
            if (!best)
                continue;
            const ArmorItem* replaced = nullptr;
            for (const ArmorItem* d : bestDisplaced)
                if (!replaced || ArmorScore(*d) > ArmorScore(*replaced))
                    replaced = d;
            changes.push_back({group, best->form, best->health, replaced ? replaced->form : 0});
            std::erase_if(worn, [&](const ArmorItem* w) {
                return std::find(bestDisplaced.begin(), bestDisplaced.end(), w) != bestDisplaced.end();
            });
            worn.push_back(best);
        }
        return changes;
    }

    int SkillOfActorValue(int code)
    {
        // Actor values 32 .. 45: Barter, Big Guns (unused), Energy Weapons, Explosives, Lockpick, Medicine,
        // Melee Weapons, Repair, Science, Guns (the old Small Guns), Sneak, Speech, Survival, Unarmed
        static const int kByCode[] = {kBarter, -1, kEnergyWeapons, kExplosives, kLockpick, kMedicine, kMeleeWeapons,
            kRepair, kScience, kGuns, kSneak, kSpeech, kSurvival, kUnarmed};
        return code >= 32 && code <= 45 ? kByCode[code - 32] : -1;
    }

    bool SameKind(const WeaponItem& a, const WeaponItem& b)
    {
        return a.type == b.type && a.skill == b.skill && (a.projectiles > 1) == (b.projectiles > 1) && a.scoped == b.scoped;
    }

    bool Throwable(int type)
    {
        return type == kGrenade || type == kMine || type == kLunchboxMine || type == kThrown;
    }

    namespace
    {
        bool SameStack(const WeaponItem& a, const WeaponItem& b)
        {
            return a.form == b.form && a.mods == b.mods && std::abs(a.health - b.health) < 0.001f;
        }

        // Usable at all: playable, not broken, not used up when thrown, does damage (binoculars and the like do not)
        bool Usable(const WeaponItem& w)
        {
            return w.playable && !Throwable(w.type) && w.health > 0.0f && w.dps > 0.0f;
        }

        WeaponChange Change(const WeaponItem& to, const WeaponItem& from, WeaponWhy why)
        {
            WeaponChange c;
            c.form = to.form;
            c.health = to.health;
            c.mods = to.mods;
            c.replaces = from.form;
            c.why = why;
            return c;
        }

        // Of the usable weapons passing <fits>, not <current>'s own stack: the one with the most damage per second
        // (ties: the lighter one)
        template <typename Fits>
        const WeaponItem* Best(const std::vector<WeaponItem>& items, const WeaponItem& current, Fits fits)
        {
            const WeaponItem* best = nullptr;
            for (const WeaponItem& w : items)
            {
                if (!Usable(w) || SameStack(w, current) || !fits(w))
                    continue;
                if (!best || w.dps > best->dps || (w.dps == best->dps && w.weight < best->weight))
                    best = &w;
            }
            return best;
        }
    }

    WeaponChange ChooseBetterWeapon(const std::vector<WeaponItem>& items, const WeaponItem& current,
        const WeaponRules& rules)
    {
        if (!current.form || Throwable(current.type) || current.dps <= 0.0f)
            return {};
        const float share = std::max(rules.better, 0.0f);
        const WeaponItem* best = Best(items, current, [&](const WeaponItem& w) {
            if (!SameKind(w, current) || w.dps < current.dps * (1.0f + share) || w.dps <= current.dps)
                return false;
            if (w.rounds < 0)
                return true;
            int need = std::max(rules.minMagazines * std::max(w.clip, 1), rules.minRounds);
            return w.rounds >= need;
        });
        return best ? Change(*best, current, WeaponWhy::kBetter) : WeaponChange{};
    }

    WeaponChange ChooseWeaponWithAmmo(const std::vector<WeaponItem>& items, const WeaponItem& current)
    {
        if (!current.form || Throwable(current.type) || current.rounds != 0)
            return {};
        const WeaponItem* best = Best(items, current, [&](const WeaponItem& w) {
            return w.rounds != 0 && SameKind(w, current);
        });
        if (best)
            return Change(*best, current, WeaponWhy::kOutOfAmmo);
        if (current.skill < 0)
            return {};
        best = Best(items, current, [&](const WeaponItem& w) { return w.rounds != 0 && w.skill == current.skill; });
        if (!best)
            return {};
        WeaponChange c = Change(*best, current, WeaponWhy::kOutOfAmmo);
        c.otherKind = true;
        return c;
    }
}

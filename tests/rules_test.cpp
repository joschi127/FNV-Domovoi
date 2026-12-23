// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// Unit tests of the game-free decisions (no game, no xNVSE).

#include "rules.h"

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace domovoi;

namespace
{
    int g_failed = 0;
    int g_checks = 0;

    void Check(bool ok, const char* what, int line)
    {
        ++g_checks;
        if (!ok)
        {
            ++g_failed;
            std::printf("FAIL line %d: %s\n", line, what);
        }
    }
#define CHECK(x) Check((x), #x, __LINE__)

    int Sum(const Skills& s)
    {
        int n = 0;
        for (int v : s)
            n += v;
        return n;
    }

    Skills Flat(int value)
    {
        Skills s;
        s.fill(value);
        return s;
    }

    void BuildsAreSane()
    {
        CHECK(Builds().size() == 4);
        CHECK(FindBuild("").key == "gunslinger");
        CHECK(FindBuild("ENERGY").key == "energy");
        CHECK(FindBuild("3").key == "melee");
        CHECK(FindBuild("nonsense").key == "gunslinger");
        for (const Build& b : Builds())
        {
            CHECK(!b.stages.empty());
            CHECK(!b.perks.empty());
            for (const Stage& st : b.stages)
                CHECK(st.target > 0 && st.target <= kSkillMax);
            for (uint32_t never : NeverPerks())
                for (uint32_t p : b.perks)
                    CHECK(p != never);
        }
    }

    void SpendsAllPointsInStageOrder()
    {
        const Build& b = FindBuild("gunslinger");
        Skills base = Flat(15);
        Allocation a = AllocateSkillPoints(b, base, 14);
        CHECK(a.spent == 14);
        CHECK(Sum(a.add) == 14);
        // First stage: Guns to 25 (10 points), then Speech
        CHECK(a.add[kGuns] == 10);
        CHECK(a.add[kSpeech] == 4);
        CHECK(a.add[kBarter] == 0);
    }

    void SkipsReachedStages()
    {
        const Build& b = FindBuild("gunslinger");
        Skills base = Flat(15);
        base[kGuns] = 40;  // past the first Guns step
        Allocation a = AllocateSkillPoints(b, base, 12);
        CHECK(a.add[kGuns] == 0);
        CHECK(a.add[kSpeech] == 10);
        CHECK(a.add[kLockpick] == 2);
    }

    void NeverOverHundred()
    {
        const Build& b = FindBuild("melee");
        Skills base = Flat(100);
        base[kMeleeWeapons] = 98;
        base[kExplosives] = 60;
        Allocation a = AllocateSkillPoints(b, base, 20);
        CHECK(a.add[kMeleeWeapons] == 2);
        CHECK(a.add[kExplosives] == 18);  // everything of the build at 100: the lowest other skill
        CHECK(a.spent == 20);
        for (int s = 0; s < kSkillCount; ++s)
            CHECK(base[s] + a.add[s] <= kSkillMax);
    }

    void AllAtHundredSpendsNothing()
    {
        Allocation a = AllocateSkillPoints(FindBuild("sniper"), Flat(100), 15);
        CHECK(a.spent == 0);
        CHECK(Sum(a.add) == 0);
    }

    void ZeroPoints()
    {
        Allocation a = AllocateSkillPoints(FindBuild("energy"), Flat(10), 0);
        CHECK(a.spent == 0);
    }

    void BuildSkillsBeforeOthers()
    {
        // All stage targets reached (100 for the main skills, 65 for the side ones): side skills go on to 100
        const Build& b = FindBuild("gunslinger");
        Skills base = Flat(15);
        for (const Stage& st : b.stages)
            base[st.skill] = std::max(base[st.skill], st.target);
        Allocation a = AllocateSkillPoints(b, base, 10);
        CHECK(a.add[kMedicine] == 10);  // first side skill below 100
    }

    void PerkFromBuildListFirst()
    {
        const Build& b = FindBuild("gunslinger");
        std::vector<uint32_t> offered = {0x031DD3 /*Swift Learner*/, 0x094EB9 /*Lady Killer*/, 0x044CB1 /*Intense*/};
        CHECK(ChoosePerk(b, offered) == 0x094EB9);
    }

    void PerkFallsBackToGeneral()
    {
        const Build& b = FindBuild("melee");
        std::vector<uint32_t> offered = {0x031DD3 /*Swift Learner*/, 0x10F09E /*Retention*/};
        CHECK(ChoosePerk(b, offered) == 0x031DD3);
    }

    void PerkNoneLeavesItToThePlayer()
    {
        const Build& b = FindBuild("melee");
        CHECK(ChoosePerk(b, {}) == 0);
        CHECK(ChoosePerk(b, {0x044CB1 /*Intense Training*/, 0x031DBD /*Tag!*/, 0x0100F216}) == 0);
    }

    ArmorItem Piece(uint32_t form, uint32_t slots, float dt, bool worn = false)
    {
        ArmorItem a;
        a.form = form;
        a.slots = slots;
        a.dt = dt;
        a.equipped = worn;
        return a;
    }

    void ArmorPicksBestPerGroup()
    {
        std::vector<ArmorItem> items = {Piece(1, kSlotUpperBody, 6, true), Piece(2, kSlotUpperBody, 12),
            Piece(3, kSlotUpperBody, 9), Piece(4, kSlotHat, 2), Piece(5, kSlotHead | kSlotHair, 4)};
        auto changes = ChooseArmor(items, {});
        CHECK(changes.size() == 2);
        CHECK(changes[0].group == ArmorGroup::kBody && changes[0].form == 2 && changes[0].replaces == 1);
        CHECK(changes[1].group == ArmorGroup::kHead && changes[1].form == 5 && changes[1].replaces == 0);
    }

    void ArmorKeepsWhenNotBetterByMargin()
    {
        std::vector<ArmorItem> items = {Piece(1, kSlotUpperBody, 10, true), Piece(2, kSlotUpperBody, 10.5f)};
        CHECK(ChooseArmor(items, {}).empty());
        ArmorRules loose;
        loose.margin = 0.1f;
        CHECK(ChooseArmor(items, loose).size() == 1);
    }

    void ArmorRespectsChoicesAndLimits()
    {
        ArmorItem faction = Piece(1, kSlotUpperBody, 5, true);
        faction.factionGear = true;
        ArmorItem better = Piece(2, kSlotUpperBody, 20);
        CHECK(ChooseArmor({faction, better}, {}).empty());  // a disguise stays on

        ArmorItem bonus = Piece(3, kSlotUpperBody, 1, true);
        bonus.enchanted = true;
        CHECK(ChooseArmor({bonus, better}, {}).empty());  // a lab coat stays on
        ArmorItem armorWithEffect = Piece(9, kSlotUpperBody, 12, true);
        armorWithEffect.enchanted = true;
        CHECK(ChooseArmor({armorWithEffect, better}, {}).size() == 1);  // metal armor's effect does not pin it

        ArmorItem power = Piece(4, kSlotUpperBody, 30);
        power.powerArmor = true;
        ArmorItem worn = Piece(5, kSlotUpperBody, 6, true);
        CHECK(ChooseArmor({worn, power}, {}).empty());  // no training
        ArmorRules trained;
        trained.powerArmorTraining = true;
        CHECK(ChooseArmor({worn, power}, trained).size() == 1);

        ArmorItem quest = Piece(6, kSlotUpperBody, 40);
        quest.quest = true;
        ArmorItem unplayable = Piece(7, kSlotUpperBody, 40);
        unplayable.playable = false;
        ArmorItem disguise = Piece(8, kSlotUpperBody, 40);
        disguise.factionGear = true;
        CHECK(ChooseArmor({worn, quest, unplayable, disguise}, {}).empty());
    }

    void ArmorConditionCounts()
    {
        ArmorItem worn = Piece(1, kSlotUpperBody, 10, true);
        ArmorItem broken = Piece(2, kSlotUpperBody, 12);
        broken.health = 0.1f;  // 12 * 0.55 = 6.6 < 10
        CHECK(ChooseArmor({worn, broken}, {}).empty());
        CHECK(ArmorScore(broken) < ArmorScore(worn));
    }

    void ArmorCopiesAreSeparateStacks()
    {
        // Wearing armor B; armor A twice, as new and nearly broken: the new copy is put on, with its condition
        ArmorItem worn = Piece(2, kSlotUpperBody, 8, true);
        ArmorItem goodCopy = Piece(1, kSlotUpperBody, 12);
        ArmorItem badCopy = Piece(1, kSlotUpperBody, 12);
        badCopy.health = 0.1f;
        auto changes = ChooseArmor({badCopy, worn, goodCopy}, {});
        CHECK(changes.size() == 1);
        CHECK(changes[0].form == 1 && changes[0].health == 1.0f && changes[0].replaces == 2);
        // Wearing the broken copy: the good copy of the same armor replaces it
        ArmorItem badWorn = badCopy;
        badWorn.equipped = true;
        changes = ChooseArmor({badWorn, goodCopy}, {});
        CHECK(changes.size() == 1 && changes[0].form == 1 && changes[0].health == 1.0f);
    }

    void ArmorSuitWithHoodKeepsItsHood()
    {
        // A worn suit covers body and head: a helmet would take the whole suit off and is not worth it
        ArmorItem suit = Piece(1, kSlotUpperBody | kSlotHead | kSlotHair, 12, true);
        ArmorItem helmet = Piece(2, kSlotHat | kSlotHair, 4);
        CHECK(ChooseArmor({suit, helmet}, {}).empty());
        // A new suit with hood replaces body armor and the hat together only if better than both
        ArmorItem body = Piece(3, kSlotUpperBody, 10, true);
        ArmorItem hat = Piece(4, kSlotHat, 3, true);
        ArmorItem hooded = Piece(5, kSlotUpperBody | kSlotHat, 12);
        CHECK(ChooseArmor({body, hat, hooded}, {}).empty());  // 12 < 10 + 3 + margin
        hooded.dt = 15;
        auto changes = ChooseArmor({body, hat, hooded}, {});
        CHECK(changes.size() == 1 && changes[0].form == 5 && changes[0].replaces == 3);
    }

    void ArmorKeepsBonusGlasses()
    {
        constexpr uint32_t kEyeglasses = 1u << 11;
        ArmorItem glasses = Piece(1, kEyeglasses, 0, true);
        glasses.enchanted = true;
        ArmorItem helmetWithVisor = Piece(2, kSlotHead | kEyeglasses, 8);
        ArmorItem hat = Piece(3, kSlotHat, 2);
        auto changes = ChooseArmor({glasses, helmetWithVisor, hat}, {});
        CHECK(changes.size() == 1 && changes[0].form == 3);  // the hat, not the visor over the glasses
    }

    void ArmorNoSwapOnEqualScore()
    {
        ArmorRules zero;
        zero.margin = 0;
        CHECK(ChooseArmor({Piece(1, kSlotUpperBody, 10, true), Piece(2, kSlotUpperBody, 10)}, zero).empty());
        CHECK(ChooseArmor({Piece(1, kSlotUpperBody, 10), Piece(2, kSlotUpperBody, 10, true)}, zero).empty());
    }

    void ArmorEmptySlotNeedsProtection()
    {
        CHECK(ChooseArmor({Piece(1, kSlotHat, 0)}, {}).empty());  // a DT-0 hat is not put on
        CHECK(ChooseArmor({Piece(1, kSlotHat, 2)}, {}).size() == 1);
    }

    void ArmorResistanceIsMinor()
    {
        ArmorItem resist = Piece(1, kSlotUpperBody, 0);
        resist.dr = 10;  // percent
        CHECK(ChooseArmor({Piece(2, kSlotUpperBody, 3, true), resist}, {}).empty());
    }

    void KnownBuilds()
    {
        CHECK(KnownBuild("Gunslinger"));
        CHECK(KnownBuild("4"));
        CHECK(!KnownBuild("gunslnger"));
        CHECK(!KnownBuild("5"));
    }

    void GroupsBySlots()
    {
        CHECK(GroupOf(kSlotUpperBody) == ArmorGroup::kBody);
        CHECK(GroupOf(kSlotUpperBody | kSlotHead) == ArmorGroup::kBody);
        CHECK(GroupOf(kSlotHat) == ArmorGroup::kHead);
        CHECK(GroupOf(kSlotHeadband) == ArmorGroup::kHead);
        CHECK(GroupOf(1u << 11) == ArmorGroup::kNone);  // eyeglasses
        CHECK(GroupOf(0) == ArmorGroup::kNone);
    }
}

int main()
{
    std::vector<std::pair<const char*, std::function<void()>>> tests = {
        {"BuildsAreSane", BuildsAreSane},
        {"SpendsAllPointsInStageOrder", SpendsAllPointsInStageOrder},
        {"SkipsReachedStages", SkipsReachedStages},
        {"NeverOverHundred", NeverOverHundred},
        {"AllAtHundredSpendsNothing", AllAtHundredSpendsNothing},
        {"ZeroPoints", ZeroPoints},
        {"BuildSkillsBeforeOthers", BuildSkillsBeforeOthers},
        {"PerkFromBuildListFirst", PerkFromBuildListFirst},
        {"PerkFallsBackToGeneral", PerkFallsBackToGeneral},
        {"PerkNoneLeavesItToThePlayer", PerkNoneLeavesItToThePlayer},
        {"ArmorPicksBestPerGroup", ArmorPicksBestPerGroup},
        {"ArmorKeepsWhenNotBetterByMargin", ArmorKeepsWhenNotBetterByMargin},
        {"ArmorRespectsChoicesAndLimits", ArmorRespectsChoicesAndLimits},
        {"ArmorConditionCounts", ArmorConditionCounts},
        {"ArmorCopiesAreSeparateStacks", ArmorCopiesAreSeparateStacks},
        {"ArmorSuitWithHoodKeepsItsHood", ArmorSuitWithHoodKeepsItsHood},
        {"ArmorKeepsBonusGlasses", ArmorKeepsBonusGlasses},
        {"ArmorNoSwapOnEqualScore", ArmorNoSwapOnEqualScore},
        {"ArmorEmptySlotNeedsProtection", ArmorEmptySlotNeedsProtection},
        {"ArmorResistanceIsMinor", ArmorResistanceIsMinor},
        {"KnownBuilds", KnownBuilds},
        {"GroupsBySlots", GroupsBySlots},
    };
    for (auto& [name, test] : tests)
    {
        int before = g_failed;
        test();
        std::printf("%s %s\n", g_failed == before ? "ok  " : "FAIL", name);
    }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

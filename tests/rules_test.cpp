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
        // First stage: Speech leads to 50 (35 points), so all 14 go there
        CHECK(a.add[kSpeech] == 14);
        CHECK(a.add[kGuns] == 0);
        CHECK(a.add[kBarter] == 0);
    }

    void SkipsReachedStages()
    {
        const Build& b = FindBuild("gunslinger");
        Skills base = Flat(15);
        base[kSpeech] = 55;  // past the first Speech step (50)
        base[kGuns] = 40;    // past the first Guns step
        Allocation a = AllocateSkillPoints(b, base, 12);
        CHECK(a.add[kSpeech] == 0);
        CHECK(a.add[kGuns] == 0);
        CHECK(a.add[kLockpick] == 10);
        CHECK(a.add[kScience] == 2);
    }

    void SpeechLeadsTheGunslinger()
    {
        // Speech reaches 100 in the third round, before Guns gets past 75
        const Build& b = FindBuild("gunslinger");
        int speechAt100 = -1, gunsAt100 = -1;
        for (size_t i = 0; i < b.stages.size(); ++i)
        {
            if (b.stages[i].skill == kSpeech && b.stages[i].target == 100 && speechAt100 < 0)
                speechAt100 = static_cast<int>(i);
            if (b.stages[i].skill == kGuns && b.stages[i].target == 100 && gunsAt100 < 0)
                gunsAt100 = static_cast<int>(i);
        }
        CHECK(speechAt100 >= 0);
        CHECK(speechAt100 < gunsAt100);
        CHECK(b.stages[0].skill == kSpeech && b.stages[0].target == 50);
        for (const char* key : {"energy", "melee", "sniper"})
            CHECK(FindBuild(key).stages[0].skill == kSpeech && FindBuild(key).stages[0].target == 50);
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
        CHECK(ChooseArmor({bonus, better}, {}).size() == 1);  // real armor replaces a lab coat (h30)
        ArmorItem weak = Piece(10, kSlotUpperBody, 4);
        CHECK(ChooseArmor({bonus, weak}, {}).empty());  // a lab coat stays on against weak armor
        ArmorRules guard;
        guard.clothingGuardDT = 30;
        CHECK(ChooseArmor({bonus, better}, guard).empty());  // the guard is a setting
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
        CHECK(changes.size() == 1 && changes[0].form == 2);  // a helmet of DT 8 replaces the glasses (guard 5)
        helmetWithVisor.dt = 4;
        changes = ChooseArmor({glasses, helmetWithVisor, hat}, {});
        CHECK(changes.size() == 1 && changes[0].form == 3);  // a weak visor does not: the hat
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

    WeaponItem Gun(uint32_t form, int type, float dps, int rounds, int clip = 10)
    {
        WeaponItem w;
        w.form = form;
        w.type = type;
        w.skill = type == kPistolEnergy || type == kRifleEnergy ? kEnergyWeapons : kGuns;
        w.dps = dps;
        w.rounds = rounds;
        w.clip = clip;
        return w;
    }

    void WeaponBetterSameKind()
    {
        WeaponItem cur = Gun(1, kPistol, 20, 100, 7);
        cur.equipped = true;
        std::vector<WeaponItem> items = {cur, Gun(2, kPistol, 30, 100, 7), Gun(3, kRifle, 60, 100), Gun(4, kPistol, 25, 100, 7)};
        WeaponChange c = ChooseBetterWeapon(items, cur, WeaponRules{});
        CHECK(c.form == 2);
        CHECK(c.replaces == 1);
        CHECK(c.why == WeaponWhy::kBetter);
    }

    void WeaponToleranceKeepsCurrent()
    {
        WeaponItem cur = Gun(1, kPistol, 20, 100, 7);
        std::vector<WeaponItem> items = {cur, Gun(2, kPistol, 22.9f, 100, 7)};
        CHECK(ChooseBetterWeapon(items, cur, WeaponRules{}).form == 0);
        items[1].dps = 23.0f;
        CHECK(ChooseBetterWeapon(items, cur, WeaponRules{}).form == 2);
    }

    void WeaponNeedsEnoughAmmo()
    {
        WeaponItem cur = Gun(1, kPistol, 20, 100, 7);
        // 3 magazines of 12 = 36, but at least 20
        std::vector<WeaponItem> items = {cur, Gun(2, kPistol, 40, 35, 12)};
        CHECK(ChooseBetterWeapon(items, cur, WeaponRules{}).form == 0);
        items[1].rounds = 36;
        CHECK(ChooseBetterWeapon(items, cur, WeaponRules{}).form == 2);
        items[1] = Gun(2, kPistol, 40, 19, 5);  // 3 x 5 = 15 < 20
        CHECK(ChooseBetterWeapon(items, cur, WeaponRules{}).form == 0);
        items[1].rounds = 20;
        CHECK(ChooseBetterWeapon(items, cur, WeaponRules{}).form == 2);
    }

    void WeaponKindsStayApart()
    {
        WeaponItem sniper = Gun(1, kRifle, 30, 100, 5);
        sniper.scoped = true;
        WeaponItem shotgun = Gun(2, kRifle, 90, 100, 2);
        shotgun.projectiles = 7;
        WeaponItem hunting = Gun(3, kRifle, 60, 100, 5);
        WeaponItem scopedMod = Gun(4, kRifle, 40, 100, 5);
        scopedMod.scoped = true;
        std::vector<WeaponItem> items = {sniper, shotgun, hunting, scopedMod};
        CHECK(ChooseBetterWeapon(items, sniper, WeaponRules{}).form == 4);
        CHECK(ChooseBetterWeapon(items, hunting, WeaponRules{}).form == 0);
        CHECK(!SameKind(sniper, hunting));
        CHECK(!SameKind(hunting, shotgun));
        // Fameboy log 25.12.: Varmint Rifle out of ammo -> Mercenary's Grenade Rifle (both rifles, but Explosives)
        WeaponItem varmint = Gun(5, kRifle, 11, 0, 5);
        WeaponItem grenadeRifle = Gun(6, kRifle, 27, 20, 1);
        grenadeRifle.skill = kExplosives;
        CHECK(!SameKind(varmint, grenadeRifle));
        WeaponChange c = ChooseWeaponWithAmmo({varmint, grenadeRifle}, varmint);
        CHECK(c.form == 0);  // no other Guns weapon with ammo: nothing
    }

    void WeaponStacksAndCondition()
    {
        WeaponItem cur = Gun(1, kPistol, 15, 100, 7);
        cur.health = 0.3f;
        WeaponItem fresh = cur;
        fresh.health = 1.0f;
        fresh.dps = 20;
        WeaponItem broken = cur;
        broken.health = 0.0f;
        broken.dps = 50;
        std::vector<WeaponItem> items = {cur, fresh, broken};
        WeaponChange c = ChooseBetterWeapon(items, cur, WeaponRules{});
        CHECK(c.form == 1);
        CHECK(c.health == 1.0f);
        // the same stack is never "better" than itself
        CHECK(ChooseBetterWeapon({cur}, cur, WeaponRules{}).form == 0);
    }

    void WeaponMeleeNeedsNoAmmo()
    {
        WeaponItem knife = Gun(1, kMeleeOneHand, 10, -1);
        knife.skill = kMeleeWeapons;
        WeaponItem machete = Gun(2, kMeleeOneHand, 15, -1);
        machete.skill = kMeleeWeapons;
        CHECK(ChooseBetterWeapon({knife, machete}, knife, WeaponRules{}).form == 2);
        CHECK(ChooseWeaponWithAmmo({knife, machete}, knife).form == 0);
    }

    void WeaponOutOfAmmo()
    {
        WeaponItem cur = Gun(1, kPistol, 30, 0, 7);
        std::vector<WeaponItem> items = {cur, Gun(2, kPistol, 10, 5, 7), Gun(3, kPistol, 20, 2, 7),
            Gun(4, kPistol, 50, 0, 7), Gun(5, kRifle, 80, 100)};
        WeaponChange c = ChooseWeaponWithAmmo(items, cur);
        CHECK(c.form == 3);  // best of the same kind with any ammo, however little
        CHECK(c.why == WeaponWhy::kOutOfAmmo);
        CHECK(!c.otherKind);
        // nothing of the same kind: same skill
        items = {cur, Gun(4, kPistol, 50, 0, 7), Gun(5, kRifle, 80, 100), Gun(6, kRifleEnergy, 90, 100)};
        c = ChooseWeaponWithAmmo(items, cur);
        CHECK(c.form == 5);
        CHECK(c.otherKind);
        // nothing with the same skill: none
        items = {cur, Gun(6, kRifleEnergy, 90, 100)};
        CHECK(ChooseWeaponWithAmmo(items, cur).form == 0);
        // ammo left: no out-of-ammo change
        cur.rounds = 3;
        CHECK(ChooseWeaponWithAmmo({cur, Gun(5, kRifle, 80, 100)}, cur).form == 0);
    }

    void WeaponWithoutDamageIgnored()
    {
        // binoculars-like items: same type, no damage, no ammo
        WeaponItem glasses = Gun(9, kPistol, 0, -1, 0);
        WeaponItem cur = Gun(1, kPistol, 30, 0, 7);
        CHECK(ChooseWeaponWithAmmo({cur, glasses}, cur).form == 0);
        CHECK(ChooseBetterWeapon({glasses, Gun(2, kPistol, 10, 100, 7)}, glasses, WeaponRules{}).form == 0);
    }

    void SkillsOfActorValues()
    {
        CHECK(SkillOfActorValue(32) == kBarter);
        CHECK(SkillOfActorValue(33) == -1);  // Big Guns, unused
        CHECK(SkillOfActorValue(34) == kEnergyWeapons);
        CHECK(SkillOfActorValue(38) == kMeleeWeapons);
        CHECK(SkillOfActorValue(41) == kGuns);
        CHECK(SkillOfActorValue(45) == kUnarmed);
        CHECK(SkillOfActorValue(46) == -1);
    }

    void WeaponThrowablesLeftAlone()
    {
        WeaponItem grenade = Gun(1, kGrenade, 100, 5);
        grenade.skill = kExplosives;
        WeaponItem mine = Gun(2, kMine, 200, 5);
        mine.skill = kExplosives;
        WeaponItem launcher = Gun(3, kLauncher, 300, 0, 1);
        launcher.skill = kExplosives;
        CHECK(ChooseBetterWeapon({grenade, mine}, grenade, WeaponRules{}).form == 0);
        CHECK(ChooseWeaponWithAmmo({launcher, grenade, mine}, launcher).form == 0);
        WeaponItem unplayable = Gun(4, kPistol, 99, 100, 7);
        unplayable.playable = false;
        WeaponItem cur = Gun(5, kPistol, 10, 100, 7);
        CHECK(ChooseBetterWeapon({cur, unplayable}, cur, WeaponRules{}).form == 0);
    }
    // -------- Quick wheel --------

    WeaponItem Wheel(uint32_t form, int type, float dps, int skill = kGuns, int projectiles = 1, bool scoped = false)
    {
        WeaponItem w = Gun(form, type, dps, 50);
        w.skill = skill;
        w.projectiles = projectiles;
        w.scoped = scoped;
        return w;
    }

    WeaponItem Grenade(uint32_t form, float blast, int count)
    {
        WeaponItem w = Gun(form, kGrenade, 1, -1);
        w.skill = kExplosives;
        w.blast = blast;
        w.count = count;
        return w;
    }

    constexpr uint32_t kStim = 0x015169, kSuperStim = 0x0CCEF2, kPowder = 0x136A1D;

    void HotkeyCellsMatchTheWheel()
    {
        // FNVVR vr_quick_wheel_layout: up 1 (ammo swap), up-right 2, right 4, down-right 7, down 6, down-left 5,
        // left 3, up-left 0
        const auto& cells = HotkeyCells();
        CHECK(cells.size() == 7);
        HotkeyLayout l = DefaultHotkeyLayout();
        CHECK(l[0] == HotkeyKind::kPistol);
        CHECK(l[1] == HotkeyKind::kOff);
        CHECK(l[2] == HotkeyKind::kShotgun);
        CHECK(l[3] == HotkeyKind::kRifle);
        CHECK(l[4] == HotkeyKind::kLauncher);
        CHECK(l[5] == HotkeyKind::kSniper);
        CHECK(l[6] == HotkeyKind::kHealing);
        CHECK(l[7] == HotkeyKind::kGrenade);
        for (const HotkeyCell& c : cells)
            CHECK(c.slot != kAmmoSwapSlot);
        CHECK(HotkeyKindFromName(" Stimpak ", HotkeyKind::kAny) == HotkeyKind::kHealing);
        CHECK(HotkeyKindFromName("OFF", HotkeyKind::kAny) == HotkeyKind::kOff);
        CHECK(HotkeyKindFromName("nonsense", HotkeyKind::kRifle) == HotkeyKind::kRifle);
        CHECK(std::string(HotkeyKindName(HotkeyKind::kLauncher)) == "launcher");
    }

    void HotkeyKinds()
    {
        CHECK(HotkeyKindOf(Wheel(1, kPistol, 10)) == HotkeyKind::kPistol);
        CHECK(HotkeyKindOf(Wheel(1, kPistolEnergy, 10, kEnergyWeapons)) == HotkeyKind::kPistol);
        CHECK(HotkeyKindOf(Wheel(1, kPistol, 10, kGuns, 1, true)) == HotkeyKind::kPistol);  // scoped revolver
        CHECK(HotkeyKindOf(Wheel(1, kRifle, 10)) == HotkeyKind::kRifle);
        CHECK(HotkeyKindOf(Wheel(1, kRifleAutomatic, 10)) == HotkeyKind::kRifle);
        CHECK(HotkeyKindOf(Wheel(1, kRifleEnergy, 10, kEnergyWeapons)) == HotkeyKind::kRifle);
        CHECK(HotkeyKindOf(Wheel(1, kRifle, 10, kGuns, 1, true)) == HotkeyKind::kSniper);
        CHECK(HotkeyKindOf(Wheel(1, kRifleEnergy, 10, kEnergyWeapons, 1, true)) == HotkeyKind::kSniper);
        CHECK(HotkeyKindOf(Wheel(1, kRifle, 10, kGuns, 7)) == HotkeyKind::kShotgun);
        CHECK(HotkeyKindOf(Wheel(1, kRifle, 10, kExplosives)) == HotkeyKind::kLauncher);   // grenade rifle
        CHECK(HotkeyKindOf(Wheel(1, kHeavy, 10, kExplosives)) == HotkeyKind::kLauncher);   // grenade machinegun
        CHECK(HotkeyKindOf(Wheel(1, kLauncher, 10, kExplosives)) == HotkeyKind::kLauncher); // missile launcher
        CHECK(HotkeyKindOf(Grenade(1, 100, 3)) == HotkeyKind::kGrenade);
        CHECK(HotkeyKindOf(Wheel(1, kMine, 10, kExplosives)) == HotkeyKind::kOff);
        CHECK(HotkeyKindOf(Wheel(1, kThrown, 10, kMeleeWeapons)) == HotkeyKind::kOff);
        CHECK(HotkeyKindOf(Wheel(1, kMeleeOneHand, 10, kMeleeWeapons)) == HotkeyKind::kAny);
        CHECK(HotkeyKindOf(Wheel(1, kHeavy, 10)) == HotkeyKind::kAny);  // minigun
    }

    void HotkeysFullWheel()
    {
        std::vector<WeaponItem> w = {
            Wheel(0x10, kPistol, 20), Wheel(0x11, kPistol, 30),
            Wheel(0x20, kRifle, 40), Wheel(0x21, kRifleAutomatic, 45),
            Wheel(0x30, kRifle, 60, kGuns, 1, true),
            Wheel(0x40, kRifle, 50, kGuns, 7),
            Wheel(0x50, kRifle, 35, kExplosives), Wheel(0x51, kLauncher, 200, kExplosives),
            Grenade(0x60, 100, 5), Grenade(0x61, 135, 2), Grenade(0x62, 300, 0),
            Wheel(0x70, kMeleeTwoHand, 80, kMeleeWeapons),
        };
        std::vector<AidItem> aid = {{kSuperStim, 2}, {kStim, 10}};
        Hotkeys cur{};
        cur[kAmmoSwapSlot] = 0x99;
        Hotkeys h = ChooseHotkeys(w, aid, DefaultHotkeyLayout(), cur);
        CHECK(h[0] == 0x11);  // best pistol
        CHECK(h[1] == 0x99);  // ammo swap untouched
        CHECK(h[2] == 0x40);  // shotgun
        CHECK(h[3] == 0x21);  // best unscoped rifle
        CHECK(h[4] == 0x50);  // grenade rifle before the missile launcher
        CHECK(h[5] == 0x30);  // sniper
        CHECK(h[6] == kStim); // stimpak before super stimpak
        CHECK(h[7] == 0x61);  // most blast among grenades carried (the 300 one has none left)
    }

    void HotkeysFallbacks()
    {
        // No shotgun, no sniper, no grenades, no stimpaks: next best weapons not on the wheel, no missile launcher
        std::vector<WeaponItem> w = {
            Wheel(0x10, kPistol, 20), Wheel(0x11, kPistol, 30),
            Wheel(0x20, kRifle, 40), Wheel(0x21, kRifle, 45),
            Wheel(0x51, kLauncher, 200, kExplosives),
            Wheel(0x70, kMeleeTwoHand, 80, kMeleeWeapons),
        };
        std::vector<AidItem> aid = {{kPowder, 3}};
        Hotkeys h = ChooseHotkeys(w, aid, DefaultHotkeyLayout(), Hotkeys{});
        CHECK(h[0] == 0x11);
        CHECK(h[3] == 0x21);
        CHECK(h[4] == 0x51);   // only heavy ordnance: it may go on the launcher cell
        CHECK(h[6] == kPowder); // healing powder when there are no stimpaks
        // Open cells in cell order (up-right first): the melee weapon, then the other rifle, then the other pistol
        CHECK(h[2] == 0x70);
        CHECK(h[7] == 0x20);
        CHECK(h[5] == 0x10);
        // Nothing left: emptied
        Hotkeys full{};
        full.fill(0x55);
        Hotkeys e = ChooseHotkeys({}, {}, DefaultHotkeyLayout(), full);
        for (int s = 0; s < kHotkeySlots; ++s)
            CHECK(e[s] == (s == kAmmoSwapSlot ? 0x55u : 0u));
    }

    void HotkeysOnlyUsableWeapons()
    {
        WeaponItem empty = Wheel(0x10, kPistol, 90);
        empty.rounds = 0;
        WeaponItem broken = Wheel(0x11, kPistol, 80);
        broken.health = 0;
        WeaponItem unplayable = Wheel(0x12, kPistol, 70);
        unplayable.playable = false;
        WeaponItem plain = Wheel(0x13, kPistol, 10);
        WeaponItem recharging = Wheel(0x14, kPistolEnergy, 15, kEnergyWeapons);
        recharging.rounds = -1;  // needs no ammo
        Hotkeys h = ChooseHotkeys({empty, broken, unplayable, plain, recharging}, {}, DefaultHotkeyLayout(), Hotkeys{});
        CHECK(h[0] == 0x14);
        for (int s = 0; s < kHotkeySlots; ++s)
            CHECK(h[s] != 0x10 && h[s] != 0x11 && h[s] != 0x12);
        // Grenades need no condition (a stack may read 0), only a count
        WeaponItem g = Grenade(0x60, 100, 2);
        g.health = 0;
        CHECK(ChooseHotkeys({g}, {}, DefaultHotkeyLayout(), Hotkeys{})[7] == 0x60);
    }

    void HotkeysOffCellsAndOneItemPerCell()
    {
        // A cell set to off keeps its item, and that item is not moved elsewhere; the ammo swap's item neither
        std::vector<WeaponItem> w = {Wheel(0x10, kPistol, 20), Wheel(0x11, kPistol, 30), Wheel(0x12, kPistol, 25)};
        HotkeyLayout l = DefaultHotkeyLayout();
        l[3] = HotkeyKind::kOff;
        Hotkeys cur{};
        cur[3] = 0x11;
        cur[kAmmoSwapSlot] = 0x12;
        Hotkeys h = ChooseHotkeys(w, {}, l, cur);
        CHECK(h[3] == 0x11);
        CHECK(h[1] == 0x12);
        CHECK(h[0] == 0x10);
        int count = 0;
        for (uint32_t f : h)
            count += f == 0x10;
        CHECK(count == 1);
        // "any" takes the best weapon left
        l = DefaultHotkeyLayout();
        l[6] = HotkeyKind::kAny;
        Hotkeys a = ChooseHotkeys(w, {{kStim, 5}}, l, Hotkeys{});
        CHECK(a[0] == 0x11);
        CHECK(a[6] == 0x12);
    }
}

int main()
{
    std::vector<std::pair<const char*, std::function<void()>>> tests = {
        {"BuildsAreSane", BuildsAreSane},
        {"SpendsAllPointsInStageOrder", SpendsAllPointsInStageOrder},
        {"SkipsReachedStages", SkipsReachedStages},
        {"SpeechLeadsTheGunslinger", SpeechLeadsTheGunslinger},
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
        {"WeaponBetterSameKind", WeaponBetterSameKind},
        {"WeaponToleranceKeepsCurrent", WeaponToleranceKeepsCurrent},
        {"WeaponNeedsEnoughAmmo", WeaponNeedsEnoughAmmo},
        {"WeaponKindsStayApart", WeaponKindsStayApart},
        {"WeaponStacksAndCondition", WeaponStacksAndCondition},
        {"WeaponMeleeNeedsNoAmmo", WeaponMeleeNeedsNoAmmo},
        {"WeaponOutOfAmmo", WeaponOutOfAmmo},
        {"WeaponThrowablesLeftAlone", WeaponThrowablesLeftAlone},
        {"SkillsOfActorValues", SkillsOfActorValues},
        {"WeaponWithoutDamageIgnored", WeaponWithoutDamageIgnored},
        {"HotkeyCellsMatchTheWheel", HotkeyCellsMatchTheWheel},
        {"HotkeyKinds", HotkeyKinds},
        {"HotkeysFullWheel", HotkeysFullWheel},
        {"HotkeysFallbacks", HotkeysFallbacks},
        {"HotkeysOnlyUsableWeapons", HotkeysOnlyUsableWeapons},
        {"HotkeysOffCellsAndOneItemPerCell", HotkeysOffCellsAndOneItemPerCell},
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

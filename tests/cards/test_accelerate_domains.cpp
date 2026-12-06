// [Accelerate] Power and the unit's Domains (CR 805.1.b.1 / 805.1.b.2):
//   805.1.b.1 "If the unit has one or more domains, the Power portion of the
//   Accelerate cost can be paid only with a Power that matches one of the
//   domains of the unit."
//   805.1.b.2 "If the unit has no domain, the Power portion of the Accelerate
//   cost can be paid with [A] (a Power of any domain)."
// So a multi-domain unit pays it with a Power of one of ITS Domains, not with
// a Power of any Domain (the pre-October 805.1.a.2 reading).
//
// Real cards: no multi-domain unit has a printed [Accelerate], so it is given
// by Firelights' Hideout ("When you conquer here, the next unit you play this
// turn has [Accelerate]"). Shadow is the multi-domain unit (Calm/Chaos, [3],
// played to base so its own "enters ready at a battlefield" doesn't apply);
// Reckless Innovator is the single-domain one (Chaos, [3], printed
// [Accelerate]). The cost is funded from the pool — Energy for the printed
// cost plus [1], and exactly one Power of a chosen Domain — so the only
// prompt is the Accelerate yes/no.

#include "tests/cards/card_test_fixture.h"

#include <gtest/gtest.h>

namespace riftbound::test {
namespace test_accelerate_domains {

class AccelerateDomains : public CardTestFixture {
protected:
    static constexpr CardDefId kShadow = 752;      // Calm/Chaos unit, [3]
    static constexpr CardDefId kInnovator = 1034;  // Chaos unit, [3], [Accelerate]
    static constexpr CardDefId kHideout = 1079;    // Firelights' Hideout
    static constexpr CardDefId kHolder = 13;       // Pouty Poro, holds the battlefield

    void SetUp() override {
        CardTestFixture::SetUp();
        ASSERT_EQ(card_db.get(kShadow).name, "Shadow");
        ASSERT_EQ(card_db.get(kShadow).domains.size(), 2u);
        ASSERT_FALSE(card_db.get(kShadow).keywords.has(Keyword::Accelerate));
        ASSERT_EQ(card_db.get(kInnovator).name, "Reckless Innovator");
        ASSERT_EQ(card_db.get(kInnovator).domains.size(), 1u);
        ASSERT_TRUE(card_db.get(kInnovator).keywords.has(Keyword::Accelerate));
    }

    // Firelights' Hideout's conquer trigger: the next unit has [Accelerate].
    void grantNextUnitAccelerate() {
        if (hideout_ == kInvalidId) {
            auto id = state.createObject();
            auto& obj = state.getObject(id);
            obj.card_def_id = kHideout;
            obj.name = card_db.get(kHideout).name;
            obj.card_type = CardType::Battlefield;
            obj.owner = P1;
            obj.controller = P1;
            obj.zone = ZoneType::BattlefieldZone;
            state.battlefields[0].card_object_id = id;
            state.battlefields[0].controller = P1;
            addUnit(P1, kHolder, 1, 0);
            hideout_ = id;
        }
        fireTriggerThroughEngine(hideout_, TriggerType::WhenYouConquerHere);
        ASSERT_EQ(state.player(P1).next_unit_accelerate, 1);
    }

    // Energy for the printed cost plus Accelerate's [1], and one Power of
    // `domain` (no universal Power).
    void fund(CardDefId def, Domain domain) {
        auto& pool = state.player(P1).rune_pool;
        pool.energy = card_db.get(def).energy_cost + 1;
        pool.universal_power = 0;
        for (auto& p : pool.power) p = 0;
        pool.power[static_cast<int>(domain)] = 1;
    }

    int power(Domain d) { return state.player(P1).rune_pool.power[static_cast<int>(d)]; }

    // Plays `def` from hand to base, answering "pay" to an Accelerate prompt.
    // Returns the unit; `prompts` is how many yes/no prompts were asked.
    // A rune recycled for the Power is picked by a prompt of its own, so the
    // tests that fund Accelerate from runes pass {1, kRest}.
    GameObjectId play(CardDefId def, size_t* prompts,
                      std::vector<int> answers = {1}) {
        auto unit = addToHand(P1, def);
        EnginePathAgent pay(EnginePathAgent::script(std::move(answers)));
        playThroughEngine(unit, &pay, LocationId{BaseLocation{P1}}, nullptr, false);
        *prompts = pay.prompts.size();
        return unit;
    }

    // The pool for a play that pays no cost of its own: [1] for Accelerate and
    // exactly one Power of `domain`.
    void fundAccelerateOnly(Domain domain) {
        auto& pool = state.player(P1).rune_pool;
        pool.energy = 1;
        pool.universal_power = 0;
        for (auto& p : pool.power) p = 0;
        pool.power[static_cast<int>(domain)] = 1;
    }

    // `def` from hand to base, ignoring its cost (an effect's "play it,
    // ignoring its cost": CR 356.1.b.3 still adds the Accelerate cost). That
    // path pays Accelerate on its own (GameEngine::offerAccelerateOnItsOwn),
    // not with the card's cost. `prompts` is how many yes/no prompts were asked.
    GameObjectId playIgnoringCost(CardDefId def, size_t* prompts) {
        auto unit = addToHand(P1, def);
        EnginePathAgent pay(EnginePathAgent::script({1}));
        resolveThroughEngine([&](EffectExecutor& ex, GameState&) {
            ex.playIgnoringCost(P1, unit, LocationId{BaseLocation{P1}});
        }, &pay);
        *prompts = pay.prompts.size();
        return unit;
    }

    bool onBoard(GameObjectId id) { return state.getObject(id).location.has_value(); }

    // Runes of `domain` still in P1's base (ready or not).
    int runesInBase(Domain d) {
        int n = 0;
        for (auto& [id, obj] : state.objects) {
            if (!obj.isRune() || obj.controller != P1 || !obj.location.has_value()) continue;
            if (!std::holds_alternative<BaseLocation>(*obj.location)) continue;
            for (auto rd : obj.domains) if (rd == d) { ++n; break; }
        }
        return n;
    }

    // Energy for the printed cost plus Accelerate's [1] and NO Power in the
    // pool: the Power has to come from recycling a rune in base.
    void fundEnergyOnly(CardDefId def) {
        auto& pool = state.player(P1).rune_pool;
        pool.energy = card_db.get(def).energy_cost + 1;
        pool.universal_power = 0;
        for (auto& p : pool.power) p = 0;
    }

    GameObjectId hideout_ = kInvalidId;
};

// Accepted: a Power of either of the unit's Domains pays it.
TEST_F(AccelerateDomains, MultiDomainUnit_PowerOfOneOfItsDomainsPays) {
    for (Domain d : {Domain::Calm, Domain::Chaos}) {
        SCOPED_TRACE(static_cast<int>(d));
        grantNextUnitAccelerate();
        fund(kShadow, d);
        size_t prompts = 0;
        auto unit = play(kShadow, &prompts);
        EXPECT_EQ(prompts, 1u) << "the Accelerate yes/no is offered";
        EXPECT_FALSE(state.getObject(unit).is_exhausted) << "paid: it enters ready";
        EXPECT_EQ(state.player(P1).rune_pool.energy, 0);
        EXPECT_EQ(power(d), 0) << "the Power of its Domain was spent";
    }
}

// Rejected: a Power of a Domain the unit doesn't have can't pay it
// (CR 805.1.b.1), so Accelerate isn't offered and the unit enters exhausted.
TEST_F(AccelerateDomains, MultiDomainUnit_PowerOfAnotherDomainDoesNotPay) {
    for (Domain d : {Domain::Fury, Domain::Order}) {
        SCOPED_TRACE(static_cast<int>(d));
        grantNextUnitAccelerate();
        fund(kShadow, d);
        size_t prompts = 0;
        auto unit = play(kShadow, &prompts);
        EXPECT_EQ(prompts, 0u) << "not payable, so not offered";
        EXPECT_TRUE(state.getObject(unit).is_exhausted) << "CR 143.4: enters exhausted";
        EXPECT_EQ(state.player(P1).rune_pool.energy, 1) << "only the printed [3] was paid";
        EXPECT_EQ(power(d), 1) << "the off-Domain Power is untouched";
        EXPECT_EQ(state.player(P1).next_unit_accelerate, 0) << "the grant is still spent";
    }
}

// Single-domain unit: unchanged — its own Domain pays, any other doesn't.
TEST_F(AccelerateDomains, SingleDomainUnit_OnlyItsDomainPays) {
    fund(kInnovator, Domain::Chaos);
    size_t prompts = 0;
    auto paid = play(kInnovator, &prompts);
    EXPECT_EQ(prompts, 1u);
    EXPECT_FALSE(state.getObject(paid).is_exhausted);
    EXPECT_EQ(state.player(P1).rune_pool.energy, 0);
    EXPECT_EQ(power(Domain::Chaos), 0);

    fund(kInnovator, Domain::Calm);
    auto unpaid = play(kInnovator, &prompts);
    EXPECT_EQ(prompts, 0u);
    EXPECT_TRUE(state.getObject(unpaid).is_exhausted);
    EXPECT_EQ(state.player(P1).rune_pool.energy, 1);
    EXPECT_EQ(power(Domain::Calm), 1);
}

// ── A play that pays Accelerate "on its own" ────────────────────────────────
// Ignoring its cost, a unit still pays Accelerate's [1] and one Power of its
// own Domain(s) (805.1.b.1); the same mask applies as with a paid cost.

TEST_F(AccelerateDomains, IgnoringCost_MultiDomainUnit_PowerOfOneOfItsDomainsPays) {
    for (Domain d : {Domain::Calm, Domain::Chaos}) {
        SCOPED_TRACE(static_cast<int>(d));
        grantNextUnitAccelerate();
        fundAccelerateOnly(d);
        size_t prompts = 0;
        auto unit = playIgnoringCost(kShadow, &prompts);
        ASSERT_TRUE(onBoard(unit));
        EXPECT_EQ(prompts, 1u) << "the Accelerate yes/no is offered";
        EXPECT_FALSE(state.getObject(unit).is_exhausted) << "paid: it enters ready";
        EXPECT_EQ(state.player(P1).rune_pool.energy, 0);
        EXPECT_EQ(power(d), 0) << "the Power of its Domain was spent";
    }
}

TEST_F(AccelerateDomains, IgnoringCost_MultiDomainUnit_PowerOfAnotherDomainDoesNotPay) {
    for (Domain d : {Domain::Fury, Domain::Order}) {
        SCOPED_TRACE(static_cast<int>(d));
        grantNextUnitAccelerate();
        fundAccelerateOnly(d);
        size_t prompts = 0;
        auto unit = playIgnoringCost(kShadow, &prompts);
        ASSERT_TRUE(onBoard(unit));
        EXPECT_EQ(prompts, 0u) << "not payable, so not offered";
        EXPECT_TRUE(state.getObject(unit).is_exhausted) << "CR 143.4: enters exhausted";
        EXPECT_EQ(state.player(P1).rune_pool.energy, 1) << "nothing was paid";
        EXPECT_EQ(power(d), 1) << "the off-Domain Power is untouched";
    }
}

TEST_F(AccelerateDomains, IgnoringCost_SingleDomainUnit_OnlyItsDomainPays) {
    fundAccelerateOnly(Domain::Chaos);
    size_t prompts = 0;
    auto paid = playIgnoringCost(kInnovator, &prompts);
    ASSERT_TRUE(onBoard(paid));
    EXPECT_EQ(prompts, 1u);
    EXPECT_FALSE(state.getObject(paid).is_exhausted);
    EXPECT_EQ(state.player(P1).rune_pool.energy, 0);
    EXPECT_EQ(power(Domain::Chaos), 0);

    for (Domain d : {Domain::Calm, Domain::Fury}) {
        SCOPED_TRACE(static_cast<int>(d));
        fundAccelerateOnly(d);
        auto unpaid = playIgnoringCost(kInnovator, &prompts);
        ASSERT_TRUE(onBoard(unpaid));
        EXPECT_EQ(prompts, 0u);
        EXPECT_TRUE(state.getObject(unpaid).is_exhausted);
        EXPECT_EQ(state.player(P1).rune_pool.energy, 1);
        EXPECT_EQ(power(d), 1);
    }
}

// ── Runes in base fund the Power only if they match the unit ────────────────
// The Power of Accelerate may be recycled from a rune in base (CR 164.2.b),
// but only a rune of one of the unit's Domains: an off-Domain rune can't pay
// it, so Accelerate isn't offered and the rune stays where it is.

TEST_F(AccelerateDomains, SingleDomainUnit_OffDomainRuneDoesNotFundIt) {
    fundEnergyOnly(kInnovator);
    addRune(P1, Domain::Fury);
    size_t prompts = 0;
    auto unit = play(kInnovator, &prompts);
    ASSERT_TRUE(onBoard(unit));
    EXPECT_EQ(prompts, 0u) << "an off-Domain rune can't pay it, so not offered";
    EXPECT_TRUE(state.getObject(unit).is_exhausted);
    EXPECT_EQ(state.player(P1).rune_pool.energy, 1) << "only the printed [3] was paid";
    EXPECT_EQ(runesInBase(Domain::Fury), 1) << "the off-Domain rune was not recycled";
}

TEST_F(AccelerateDomains, SingleDomainUnit_RuneOfItsDomainFundsIt) {
    fundEnergyOnly(kInnovator);
    addRune(P1, Domain::Chaos);
    size_t prompts = 0;
    auto unit = play(kInnovator, &prompts, {1, EnginePathAgent::kRest});
    ASSERT_TRUE(onBoard(unit));
    EXPECT_GE(prompts, 1u) << "the Accelerate yes/no is offered";
    EXPECT_FALSE(state.getObject(unit).is_exhausted);
    EXPECT_EQ(state.player(P1).rune_pool.energy, 0);
    EXPECT_EQ(runesInBase(Domain::Chaos), 0) << "the rune was recycled for the Power";
}

TEST_F(AccelerateDomains, MultiDomainUnit_OffDomainRuneDoesNotFundIt) {
    for (Domain d : {Domain::Fury, Domain::Order}) {
        SCOPED_TRACE(static_cast<int>(d));
        grantNextUnitAccelerate();
        fundEnergyOnly(kShadow);
        addRune(P1, d);
        size_t prompts = 0;
        auto unit = play(kShadow, &prompts);
        ASSERT_TRUE(onBoard(unit));
        EXPECT_EQ(prompts, 0u) << "not payable, so not offered";
        EXPECT_TRUE(state.getObject(unit).is_exhausted);
        EXPECT_EQ(state.player(P1).rune_pool.energy, 1);
        EXPECT_EQ(runesInBase(d), 1) << "the off-Domain rune was not recycled";
    }
}

TEST_F(AccelerateDomains, MultiDomainUnit_RuneOfOneOfItsDomainsFundsIt) {
    for (Domain d : {Domain::Calm, Domain::Chaos}) {
        SCOPED_TRACE(static_cast<int>(d));
        grantNextUnitAccelerate();
        fundEnergyOnly(kShadow);
        addRune(P1, d);
        size_t prompts = 0;
        auto unit = play(kShadow, &prompts, {1, EnginePathAgent::kRest});
        ASSERT_TRUE(onBoard(unit));
        EXPECT_GE(prompts, 1u) << "the Accelerate yes/no is offered";
        EXPECT_FALSE(state.getObject(unit).is_exhausted);
        EXPECT_EQ(runesInBase(d), 0) << "the rune was recycled for the Power";
    }
}

}  // namespace test_accelerate_domains
}  // namespace riftbound::test

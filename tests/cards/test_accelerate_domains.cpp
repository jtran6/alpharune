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
    GameObjectId play(CardDefId def, size_t* prompts) {
        auto unit = addToHand(P1, def);
        EnginePathAgent pay(EnginePathAgent::script({1}));
        playThroughEngine(unit, &pay, LocationId{BaseLocation{P1}}, nullptr, false);
        *prompts = pay.prompts.size();
        return unit;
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

}  // namespace test_accelerate_domains
}  // namespace riftbound::test

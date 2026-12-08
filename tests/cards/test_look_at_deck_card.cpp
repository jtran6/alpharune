/// The seven cards that look at the top of their controller's Main Deck
/// through lookAtDeckCard (src/cards/card_helpers.h): Trifarian Captain,
/// Fate Weaver, Ivern, Lightning Rush, Command: Attack, Encore and Baited
/// Hook. Looking is not revealing (CR 425.2.b): the look must not fire what
/// fires on a reveal from the deck, so these pin the master behaviour on the
/// cards that react to one: Undertitan ("As I'm revealed from your deck,
/// [Add] [2]") gets nothing from a look, and Nocturne, Horrifying, whose
/// replacement applies to a look as well, is offered once where the card
/// applies it (EffectExecutor::seenOnTopOfDeck; CR 370.2), not a second
/// time through a reveal.
/// A front end is told of each card looked at, once, by a CardLookedAtEvent.

#include "tests/cards/card_test_fixture.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <vector>

namespace riftbound::test::look_at_deck_card {
namespace {

constexpr CardDefId kUndertitan = 495;
constexpr CardDefId kNocturne = 194;
constexpr CardDefId kTrifarianCaptain = 1054;
constexpr CardDefId kFateWeaver = 626;
constexpr CardDefId kIvern = 613;
constexpr CardDefId kLightningRush = 943;
constexpr CardDefId kCommandAttack = 1094;
constexpr CardDefId kEncore = 1121;
constexpr CardDefId kBaitedHook = 242;

class LookAtDeckCardTest : public CardTestFixture {
protected:
    /// Every reveal from a Main Deck and every look, in order, duplicates kept.
    std::vector<GameObjectId> deck_reveals;
    std::vector<GameObjectId> looks;
    boost::signals2::scoped_connection reveal_conn, look_conn;

    void SetUp() override {
        CardTestFixture::SetUp();
        reveal_conn = events.on_card_revealed.connect([this](const CardRevealedEvent& e) {
            if (e.source_zone == ZoneType::MainDeck) deck_reveals.push_back(e.card);
        });
        look_conn = events.on_card_looked_at.connect([this](const CardLookedAtEvent& e) {
            EXPECT_EQ(e.looker, P1);
            EXPECT_EQ(e.owner, P1);
            looks.push_back(e.card);
        });
    }

    /// `n` Undertitans on top of a filler card; returns them, top first.
    std::vector<GameObjectId> undertitansOnTop(int n) {
        addToDeck(P1, kShipyardSkulker);
        std::vector<GameObjectId> top;
        for (int i = 0; i < n; ++i) top.insert(top.begin(), addToDeck(P1, kUndertitan));
        return top;
    }

    /// What every look must leave as master did: no reveal from the deck, so
    /// no Undertitan Energy; each card looked at announced exactly once.
    void expectALookAndNoReveal(const std::vector<GameObjectId>& looked_at) {
        EXPECT_TRUE(deck_reveals.empty()) << "a look is not a reveal (CR 425.2.b)";
        EXPECT_EQ(state.player(P1).rune_pool.energy, 0) << "no Undertitan [Add] [2]";
        const std::set<GameObjectId> distinct(looks.begin(), looks.end());
        EXPECT_EQ(distinct.size(), looks.size()) << "a card is announced once";
        EXPECT_EQ(distinct, std::set<GameObjectId>(looked_at.begin(), looked_at.end()));
    }

    /// Prompts with two options: Nocturne's "banish me?" in these setups.
    static int yesNoPrompts(const EnginePathAgent& agent) {
        return static_cast<int>(std::count_if(agent.prompts.begin(), agent.prompts.end(),
            [](const std::vector<Intent>& legal) { return legal.size() == 2; }));
    }

    GameObjectId gear(PlayerId p, CardDefId def_id) {
        auto id = state.createObject();
        auto& g = state.getObject(id);
        const auto& def = card_db.get(def_id);
        g.owner = g.controller = p;
        g.card_def_id = def_id;
        g.card_type = CardType::Gear;
        g.name = def.name;
        g.domains = def.domains;
        g.keywords = def.keywords;
        g.zone = ZoneType::Base;
        g.location = BaseLocation{p};
        return id;
    }
    void activate(GameObjectId source, AgentInterface* agent, std::vector<GameObjectId> targets) {
        Intent act;
        act.type = IntentType::ActivateAbility;
        act.player = P1;
        act.ability_source = source;
        act.targets = std::move(targets);
        withEngine([&](GameEngine& e) { e.testHook_executeIntent(act); settleLikeTheEngine(e); },
                   agent, nullptr, P1);
    }
};

// ─── Undertitan: no Energy from a look ──────────────────────────────────────

TEST_F(LookAtDeckCardTest, TrifarianCaptain_LookingAtUndertitansAddsNothing) {
    const auto top = undertitansOnTop(4);
    auto captain = addToHand(P1, kTrifarianCaptain);
    EnginePathAgent agent;
    playThroughEngine(captain, &agent);
    expectALookAndNoReveal(top);
}

TEST_F(LookAtDeckCardTest, FateWeaver_LookingAtUndertitansAddsNothing) {
    const auto top = undertitansOnTop(4);
    auto weaver = addToHand(P1, kFateWeaver);
    EnginePathAgent agent;
    playThroughEngine(weaver, &agent);
    expectALookAndNoReveal(top);
}

TEST_F(LookAtDeckCardTest, Ivern_LookingAtUndertitansAddsNothingAndAResumedLookIsNotAnnouncedAgain) {
    const auto top = undertitansOnTop(3);
    auto ivern = addToHand(P1, kIvern);
    // "None" (the last option): revealing a unit to draw it would be a reveal.
    EnginePathAgent agent([](const std::vector<Intent>& legal) { return legal.back(); });
    playThroughEngine(ivern, &agent);
    ASSERT_FALSE(agent.prompts.empty()) << "the which-unit prompt resumes the effect";
    expectALookAndNoReveal(top);
}

TEST_F(LookAtDeckCardTest, LightningRush_LookingAtUndertitansAddsNothing) {
    const auto top = undertitansOnTop(3);
    auto spell = addToHand(P1, kLightningRush);
    EnginePathAgent agent;
    playThroughEngine(spell, &agent);
    expectALookAndNoReveal(top);
}

TEST_F(LookAtDeckCardTest, CommandAttack_LookingAtUndertitansAddsNothing) {
    const auto top = undertitansOnTop(5);
    auto spell = addToHand(P1, kCommandAttack);
    EnginePathAgent agent;   // no Deploy gear on the board: "Look at the top 5" only
    playThroughEngine(spell, &agent);
    expectALookAndNoReveal(top);
}

TEST_F(LookAtDeckCardTest, Encore_LookingTwiceAtUndertitansAddsNothing) {
    const auto top = undertitansOnTop(4);
    auto spell = addToHand(P1, kEncore);
    // "Look at the top 2" twice; the first looked-at card is drawn each time,
    // so the second look sees the second card and the third.
    EnginePathAgent agent(EnginePathAgent::script({3, 3, EnginePathAgent::kRest}));
    playThroughEngine(spell, &agent);
    EXPECT_TRUE(deck_reveals.empty());
    EXPECT_EQ(state.player(P1).rune_pool.energy, 0);
    const std::set<GameObjectId> distinct(looks.begin(), looks.end());
    EXPECT_EQ(distinct.size(), looks.size()) << "a card is announced once";
    EXPECT_FALSE(looks.empty());
    for (auto id : looks)
        EXPECT_NE(std::find(top.begin(), top.end(), id), top.end()) << "only the top cards";
}

TEST_F(LookAtDeckCardTest, BaitedHook_LookingAtUndertitansAddsNothing) {
    auto hook = gear(P1, kBaitedHook);
    state.player(P1).rune_pool.energy = 1;
    state.player(P1).rune_pool.power[static_cast<int>(Domain::Order)] = 1;
    auto victim = addUnit(P1, kInvalidId, 1);
    const auto top = undertitansOnTop(5);
    EnginePathAgent agent;
    activate(hook, &agent, {victim});
    expectALookAndNoReveal(top);
}

// ─── Nocturne: one offer for one look ───────────────────────────────────────

// Lightning Rush applies it itself: one offer for the one look.
TEST_F(LookAtDeckCardTest, LightningRush_OffersNocturnesBanishOnce) {
    addToDeck(P1, kShipyardSkulker);
    auto nocturne = addToDeck(P1, kNocturne);
    addToDeck(P1, kShipyardSkulker);
    auto spell = addToHand(P1, kLightningRush);
    EnginePathAgent agent;   // declines Nocturne's offer
    playThroughEngine(spell, &agent);
    EXPECT_EQ(yesNoPrompts(agent), 1) << "\"Nocturne: banish me?\" once (CR 370.2)";
    EXPECT_NE(state.getObject(nocturne).zone, ZoneType::Banishment);
    EXPECT_TRUE(deck_reveals.empty());
}

}  // namespace
}  // namespace riftbound::test::look_at_deck_card

// tools/search_strength_stats.h: the --pairs layout (each agent plays both
// seats and both decks within a pair), per-pair statistics (a pair counts
// only when both games completed), Wilson, the --sprt sequential test, and the
// number flag parsers.

#include <gtest/gtest.h>

#include "tools/search_strength_stats.h"

#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

namespace riftbound::test::search_strength_stats {

using namespace riftbound::search_strength;

TEST(SearchStrengthPairs, BothGamesOfAPairShareTheSetupAndSwapTheAgents) {
    const GameLayout g0 = gameLayout(/*paired=*/true, 0, 3, 7);
    const GameLayout g1 = gameLayout(/*paired=*/true, 1, 3, 7);
    EXPECT_TRUE(g0.a_in_seat1);
    EXPECT_FALSE(g1.a_in_seat1);
    // Same engine setup: seat 1 plays deck i, seat 2 deck j, both games.
    EXPECT_EQ(g0.seat1_deck, 3u);
    EXPECT_EQ(g0.seat2_deck, 7u);
    EXPECT_EQ(g1.seat1_deck, 3u);
    EXPECT_EQ(g1.seat2_deck, 7u);
    // So A plays deck 3 in game 0 and deck 7 in game 1 (both seats, both decks).
    const auto a_deck = [](const GameLayout& l) { return l.a_in_seat1 ? l.seat1_deck : l.seat2_deck; };
    EXPECT_EQ(a_deck(g0), 3u);
    EXPECT_EQ(a_deck(g1), 7u);
}

TEST(SearchStrengthPairs, UnpairedGamesKeepTheirOldLayout) {
    const GameLayout g0 = gameLayout(false, 0, 3, 7);
    const GameLayout g1 = gameLayout(false, 1, 3, 7);
    EXPECT_EQ(g0.seat1_deck, 3u);
    EXPECT_EQ(g0.seat2_deck, 7u);
    EXPECT_EQ(g1.seat1_deck, 7u);
    EXPECT_EQ(g1.seat2_deck, 3u);
}

TEST(SearchStrengthPairs, APairCountsOnlyWhenBothGamesCompleted) {
    const std::vector<GameScore> games = {
        {true, 1.0}, {true, 1.0},   // won pair
        {true, 1.0}, {true, 0.0},   // tied pair
        {true, 0.5}, {true, 0.0},   // lost pair (score 0.25)
        {true, 1.0}, {false, 0.0},  // half pair: dropped
    };
    const PairSummary s = summarizePairs(games);
    EXPECT_EQ(s.complete, 3);
    EXPECT_EQ(s.incomplete, 1);
    EXPECT_EQ(s.won, 1);
    EXPECT_EQ(s.tied, 1);
    EXPECT_EQ(s.lost, 1);
    EXPECT_NEAR(s.mean, (1.0 + 0.5 + 0.25) / 3.0, 1e-12);
    EXPECT_LE(s.ci.lo, s.mean);
    EXPECT_GE(s.ci.hi, s.mean);
    const Interval w = wilson(1.5, 3);
    EXPECT_DOUBLE_EQ(s.wilson.lo, w.lo);
    EXPECT_DOUBLE_EQ(s.wilson.hi, w.hi);
    EXPECT_THROW(summarizePairs({{true, 1.0}}), std::invalid_argument);
}

TEST(SearchStrengthPairs, NoCompletePairIsAnEmptySummary) {
    const PairSummary s = summarizePairs({{false, 0}, {true, 1}});
    EXPECT_EQ(s.complete, 0);
    EXPECT_EQ(s.incomplete, 1);
    EXPECT_DOUBLE_EQ(s.ci.lo, 0.0);
    EXPECT_DOUBLE_EQ(s.ci.hi, 1.0);
}

TEST(SearchStrengthPairs, PairedCiIsTheNormalIntervalOverPairs) {
    // Pair scores 1, ½, ½, ½: mean 0.625, sd 0.25, half-width 1.96*0.25/2.
    const PairSummary s =
        summarizePairs({{true, 1}, {true, 1}, {true, 1}, {true, 0},
                        {true, 0}, {true, 1}, {true, 0.5}, {true, 0.5}});
    EXPECT_EQ(s.complete, 4);
    EXPECT_NEAR(s.mean, 0.625, 1e-12);
    const double h = 1.96 * 0.25 / 2.0;
    EXPECT_NEAR(s.ci.lo, 0.625 - h, 1e-12);
    EXPECT_NEAR(s.ci.hi, 0.625 + h, 1e-12);
}

TEST(SearchStrengthPairs, WilsonMatchesHandValues) {
    const Interval a = wilson(5, 6);
    EXPECT_NEAR(a.lo, 0.436, 1e-3);
    EXPECT_NEAR(a.hi, 0.970, 1e-3);
    const Interval z = wilson(0, 0);
    EXPECT_EQ(z.lo, 0.0);
    EXPECT_EQ(z.hi, 1.0);
}

TEST(SearchStrengthFlags, WholeNumbersOnly) {
    EXPECT_EQ(parseWholeNumber("--pairs", "400"), 400);
    try {
        parseWholeNumber("--pairs", "abc");
        ADD_FAILURE() << "abc accepted";
    } catch (const std::invalid_argument& e) {
        EXPECT_STREQ(e.what(), "--pairs needs a whole number, got 'abc'");
    }
    EXPECT_THROW(parseWholeNumber("--pairs", "12x"), std::invalid_argument);
    EXPECT_THROW(parseWholeNumber("--games", ""), std::invalid_argument);
}

GameScore ok(double score) { return {true, score}; }

/// Plays pairs whose two games A wins with chance p each, until a decision or
/// `most` pairs.
Sprt simulate(const SprtOptions& o, double p, int most, std::mt19937_64& rng) {
    std::bernoulli_distribution win(p);
    Sprt t(o);
    for (int i = 0; i < most && t.decision() == SprtDecision::None; ++i) {
        const double a = win(rng), b = win(rng);
        t.record(static_cast<std::size_t>(i), ok(a), ok(b));
    }
    return t;
}

TEST(SearchStrengthSprt, LlrMatchesTheFormula) {
    SprtOptions o;
    o.s0 = 0.5;
    o.s1 = 0.6;
    Sprt t(o);
    t.record(0, ok(1), ok(1));  // 1
    t.record(1, ok(1), ok(0));  // 0.5
    t.record(2, ok(0), ok(0));  // 0
    t.record(3, ok(1), ok(1));  // 1
    // mean 0.625, squared deviations 0.6875; variance (0.6875 + 10 * 0.125) / 14.
    const double var = 1.9375 / 14;
    EXPECT_NEAR(t.llr(), 4 * 0.1 * (1.25 - 1.1) / (2 * var), 1e-12);
    EXPECT_NEAR(t.upper(), std::log(19.0), 1e-12);
    EXPECT_NEAR(t.lower(), -std::log(19.0), 1e-12);
    EXPECT_EQ(t.tested(), 4);
    EXPECT_EQ(t.decision(), SprtDecision::None);
}

TEST(SearchStrengthSprt, NoAnswerBeforeMinPairsAndNoneAfterTheDecision) {
    SprtOptions o;
    o.min_pairs = 10;
    Sprt t(o);
    for (std::size_t p = 0; p < 9; ++p)
        EXPECT_EQ(t.record(p, ok(1), ok(1)), SprtDecision::None);
    EXPECT_EQ(t.record(9, ok(1), ok(1)), SprtDecision::H1);
    for (std::size_t p = 10; p < 200; ++p) t.record(p, ok(0), ok(0));
    EXPECT_EQ(t.decision(), SprtDecision::H1);
    EXPECT_EQ(t.tested(), 10);
    EXPECT_EQ(t.seen(), 10u);
}

TEST(SearchStrengthSprt, TheOrderPairsFinishInDoesNotMatter) {
    std::mt19937_64 rng(7);
    std::bernoulli_distribution win(0.6);
    std::vector<std::pair<GameScore, GameScore>> pairs;
    for (int i = 0; i < 600; ++i) {
        const double a = win(rng), b = win(rng);
        pairs.push_back({ok(a), ok(b)});
    }
    Sprt in_order{SprtOptions{}}, shuffled{SprtOptions{}};
    for (std::size_t p = 0; p < pairs.size(); ++p)
        in_order.record(p, pairs[p].first, pairs[p].second);
    ASSERT_EQ(in_order.decision(), SprtDecision::H1);
    // Blocks of 50 finishing last pair first.
    for (std::size_t block = 0; block < pairs.size(); block += 50)
        for (std::size_t k = 50; k-- > 0;)
            shuffled.record(block + k, pairs[block + k].first, pairs[block + k].second);
    EXPECT_EQ(shuffled.decision(), in_order.decision());
    EXPECT_EQ(shuffled.tested(), in_order.tested());
    EXPECT_DOUBLE_EQ(shuffled.llr(), in_order.llr());
}

TEST(SearchStrengthSprt, AnErrorPairIsPassedOver) {
    Sprt t{SprtOptions{}};
    t.record(0, ok(1), ok(1));
    t.record(1, ok(1), {false, 0});
    EXPECT_EQ(t.seen(), 2u);
    EXPECT_EQ(t.tested(), 1);
    t.record(2, ok(1), ok(0));
    EXPECT_EQ(t.seen(), 3u);
    EXPECT_EQ(t.tested(), 2);
}

TEST(SearchStrengthSprt, WrongAnswersStayNearAlphaAndBeta) {
    SprtOptions o;
    std::mt19937_64 rng(12345);
    const int runs = 2000;
    int wrong_h1 = 0, wrong_h0 = 0;
    for (int i = 0; i < runs; ++i) {
        wrong_h1 += simulate(o, o.s0, 20000, rng).decision() != SprtDecision::H0;
        wrong_h0 += simulate(o, o.s1, 20000, rng).decision() != SprtDecision::H1;
    }
    // 5% asked for; the slack is for the sampling error of 2000 runs.
    EXPECT_LE(wrong_h1, runs * 7 / 100);
    EXPECT_LE(wrong_h0, runs * 7 / 100);
}

TEST(SearchStrengthSprt, WrongAnswersStayBoundedWhenMostPairsTie) {
    // Close agents split most pairs, so the first pairs can show no variance
    // at all. The fewest pairs allowed is the hardest case.
    SprtOptions o;
    o.min_pairs = 10;
    std::mt19937_64 rng(4242);
    std::uniform_real_distribution<double> u(0, 1);
    const int runs = 2000;
    for (const double truth : {o.s0, o.s1}) {
        const double ties = 0.8, a_wins = (truth - ties / 2) / (1 - ties);
        const SprtDecision right = truth == o.s1 ? SprtDecision::H1 : SprtDecision::H0;
        int wrong = 0;
        for (int i = 0; i < runs; ++i) {
            Sprt t(o);
            for (std::size_t p = 0; p < 20000 && t.decision() == SprtDecision::None; ++p) {
                const double x = u(rng) < ties ? 0.5 : u(rng) < a_wins ? 1.0 : 0.0;
                t.record(p, ok(x), ok(x));
            }
            wrong += t.decision() != right;
        }
        EXPECT_LE(wrong, runs * 7 / 100) << "true score " << truth;
    }
}

TEST(SearchStrengthSprt, RejectsOptionsItIsNotDefinedFor) {
    const auto bad = [](double s0, double s1, double alpha, double beta, int min_pairs) {
        EXPECT_THROW(checkSprtOptions({s0, s1, alpha, beta, min_pairs}), std::invalid_argument);
    };
    EXPECT_NO_THROW(checkSprtOptions({0.5, 0.55, 0.05, 0.05, 40}));
    bad(0.55, 0.5, 0.05, 0.05, 40);
    bad(0.5, 0.5, 0.05, 0.05, 40);
    bad(-0.1, 0.5, 0.05, 0.05, 40);
    bad(0.5, 1.1, 0.05, 0.05, 40);
    bad(0.5, 0.55, 0, 0.05, 40);
    bad(0.5, 0.55, 0.05, 0.5, 40);
    bad(0.5, 0.55, 0.05, 0.05, 9);
    bad(std::numeric_limits<double>::quiet_NaN(), 0.55, 0.05, 0.05, 40);
}

TEST(SearchStrengthFlags, ParsesNumbers) {
    EXPECT_DOUBLE_EQ(parseNumber("--sprt", "0.55"), 0.55);
    for (const char* v : {"", "abc", "0.5x", "0.5 ", "nan", "inf"})
        EXPECT_THROW(parseNumber("--sprt", v), std::invalid_argument) << "'" << v << "'";
}

TEST(SearchStrengthFlags, RejectsSpaceAndPlusAndOutOfRange) {
    // stoll alone accepts all of these.
    for (const char* bad : {" 5", "\t5", "+5", "5 ", "- 5", "-", "+", "--5", "0x10", "1e3", "5.0"})
        EXPECT_THROW(parseWholeNumber("--pairs", bad), std::invalid_argument) << "'" << bad << "'";
    EXPECT_EQ(parseWholeNumber("--seed", "-3"), -3);
    EXPECT_EQ(parseWholeNumber("--seed", "0"), 0);

    // Range: [lo, hi] inclusive; a number too big for long long is a range error too.
    EXPECT_EQ(parseWholeNumber("--pairs", "2147483647", 0, 2147483647), 2147483647);
    EXPECT_EQ(parseWholeNumber("--pairs", "0", 0, 2147483647), 0);
    EXPECT_THROW(parseWholeNumber("--pairs", "2147483648", 0, 2147483647), std::invalid_argument);
    EXPECT_THROW(parseWholeNumber("--pairs", "-1", 0, 2147483647), std::invalid_argument);
    EXPECT_THROW(parseWholeNumber("--pairs", "99999999999999999999"), std::invalid_argument);
    try {
        parseWholeNumber("--pairs", "99999999999", 0, 2147483647);
        ADD_FAILURE() << "accepted";
    } catch (const std::invalid_argument& e) {
        EXPECT_STREQ(e.what(),
                     "--pairs must be between 0 and 2147483647, got '99999999999'");
    }
    try {
        parseWholeNumber("--pairs", " 5");
        ADD_FAILURE() << "accepted";
    } catch (const std::invalid_argument& e) {
        EXPECT_STREQ(e.what(), "--pairs needs a whole number, got ' 5'");
    }
}

}  // namespace riftbound::test::search_strength_stats

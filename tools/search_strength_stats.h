#pragma once
/// @file search_strength_stats.h
/// Pure helpers of tools/search_strength.cpp (unit-tested on their own in
/// tests/test_search_strength_stats.cpp): the seat/deck layout of a game,
/// Wilson's interval, the per-pair summary of --pairs mode (spec §5.3), and
/// the sequential test of --sprt.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace riftbound::search_strength {

/// Which agent sits in seat 1 and which deck each seat plays.
struct GameLayout {
    bool a_in_seat1 = true;
    std::size_t seat1_deck = 0;  // index into the deck list
    std::size_t seat2_deck = 0;
};

/// Unpaired game g on decks (i, j): A alternates seats and keeps deck i.
/// Paired game g (pair g/2) on decks (i, j): the engine setup is the same
/// for both games of the pair (seat 1 plays deck i, seat 2 deck j, same
/// seed); only the agents swap. So within a pair each agent plays both
/// seats AND both decks, which cancels seat and deck-pair variance.
inline GameLayout gameLayout(bool paired, int g, std::size_t i, std::size_t j) {
    GameLayout l;
    l.a_in_seat1 = g % 2 == 0;
    if (paired) {
        l.seat1_deck = i;
        l.seat2_deck = j;
    } else {
        l.seat1_deck = l.a_in_seat1 ? i : j;
        l.seat2_deck = l.a_in_seat1 ? j : i;
    }
    return l;
}

struct Interval { double lo = 0, hi = 1; };

/// Wilson's 95% interval for `wins` successes out of `n` (draws as halves).
inline Interval wilson(double wins, double n) {
    if (n <= 0) return {0, 1};
    const double z = 1.96, p = wins / n;
    const double d = 1 + z * z / n;
    const double c = (p + z * z / (2 * n)) / d;
    const double h = z * std::sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d;
    return {std::max(0.0, c - h), std::min(1.0, c + h)};
}

/// A's result in one game: 1 win, 0.5 draw, 0 loss; `done` false for an
/// engine error (or a game that never ran).
struct GameScore {
    bool done = false;
    double score = 0;
};

/// Per-pair summary. A pair counts only when both of its games completed.
/// `pair_score` is the mean of A's two scores, in {0, ¼, ½, ¾, 1}; a pair
/// is won when it is above ½, lost below, tied at ½. `mean` is the mean
/// pair score; `ci` is the paired normal 95% interval on it
/// (mean ± 1.96·sd/√n over pairs; [0,1] below 2 pairs); `wilson` is
/// Wilson's interval on (pairs won + ½ pairs tied) / pairs.
struct PairSummary {
    int complete = 0;
    int incomplete = 0;
    int won = 0, lost = 0, tied = 0;
    double mean = 0;
    Interval ci;
    Interval wilson;
};

inline PairSummary summarizePairs(const std::vector<GameScore>& games) {
    if (games.size() % 2 != 0)
        throw std::invalid_argument("summarizePairs: odd number of games");
    PairSummary s;
    std::vector<double> scores;
    for (std::size_t p = 0; p + 1 < games.size(); p += 2) {
        const GameScore& a = games[p];
        const GameScore& b = games[p + 1];
        if (!a.done || !b.done) {
            ++s.incomplete;
            continue;
        }
        const double ps = (a.score + b.score) / 2.0;
        scores.push_back(ps);
        if (ps > 0.5) ++s.won;
        else if (ps < 0.5) ++s.lost;
        else ++s.tied;
    }
    s.complete = static_cast<int>(scores.size());
    if (s.complete == 0) return s;
    double sum = 0;
    for (double v : scores) sum += v;
    s.mean = sum / s.complete;
    if (s.complete >= 2) {
        double ss = 0;
        for (double v : scores) ss += (v - s.mean) * (v - s.mean);
        const double sd = std::sqrt(ss / (s.complete - 1));
        const double h = 1.96 * sd / std::sqrt(static_cast<double>(s.complete));
        s.ci = {std::max(0.0, s.mean - h), std::min(1.0, s.mean + h)};
    }
    s.wilson = wilson(s.won + 0.5 * s.tied, s.complete);
    return s;
}

/// --sprt S0,S1: a sequential test of "A's mean pair score is S1" (H1)
/// against "it is S0" (H0).
struct SprtOptions {
    double s0 = 0.5;
    double s1 = 0.55;
    double alpha = 0.05;  // chance of answering H1 when the score is S0
    double beta = 0.05;   // chance of answering H0 when the score is S1
    int min_pairs = 40;   // no answer before this many completed pairs
};

/// Throws std::invalid_argument on options the test is not defined for.
inline void checkSprtOptions(const SprtOptions& o) {
    // Written so that a NaN fails every check.
    if (!(o.s0 >= 0 && o.s0 < o.s1 && o.s1 <= 1))
        throw std::invalid_argument("--sprt needs 0 <= S0 < S1 <= 1");
    if (!(o.alpha > 0 && o.alpha < 0.5) || !(o.beta > 0 && o.beta < 0.5))
        throw std::invalid_argument("--sprt-alpha and --sprt-beta must be between 0 and 0.5");
    // Below this the variance estimate is noise and the error rates do not hold.
    if (o.min_pairs < 10) throw std::invalid_argument("--sprt-min-pairs must be >= 10");
}

enum class SprtDecision { None, H0, H1 };

/// Generalized sequential probability ratio test on pair scores (normal
/// approximation, variance estimated from the pairs seen, starting from a
/// prior worth 10 pairs):
///
///     LLR = n (s1 - s0) (2 mean - s0 - s1) / (2 var)
///
/// H1 at LLR >= log((1 - beta) / alpha), H0 at LLR <= log(beta / (1 - alpha)).
/// Games finish in any order on several threads, so finished pairs are held
/// and tested one at a time in pair order: the answer, and the pair it comes
/// at, depend on the seed only, not on the thread count, and slow games
/// cannot bias the stop. A pair with an engine error is passed over. Nothing
/// changes after a decision. Not thread-safe.
class Sprt {
public:
    explicit Sprt(const SprtOptions& o)
        : o_(o),
          lower_((checkSprtOptions(o), std::log(o.beta / (1 - o.alpha)))),
          upper_(std::log((1 - o.beta) / o.alpha)) {}

    /// Pair `pair`'s two games have run. Returns the decision so far.
    SprtDecision record(std::size_t pair, const GameScore& a, const GameScore& b) {
        if (pair >= held_.size()) held_.resize(pair + 1);
        held_[pair] = {true, a.done && b.done, (a.score + b.score) / 2.0};
        while (decision_ == SprtDecision::None && seen_ < held_.size() && held_[seen_].ran)
            test(held_[seen_++]);
        return decision_;
    }

    SprtDecision decision() const { return decision_; }
    double llr() const { return llr_; }
    double lower() const { return lower_; }
    double upper() const { return upper_; }
    /// Pairs passed in order, errors included: the result covers pairs [0, seen).
    std::size_t seen() const { return seen_; }
    /// Of those, the ones that completed.
    int tested() const { return n_; }

private:
    static constexpr double kPriorPairs = 10;
    static constexpr double kPriorVariance = 0.125;

    struct Held {
        bool ran = false;
        bool complete = false;
        double score = 0;
    };

    void test(const Held& h) {
        if (!h.complete) return;
        ++n_;
        const double d = h.score - mean_;  // Welford
        mean_ += d / n_;
        squares_ += d * (h.score - mean_);
        // The variance of the first few pairs is often far too small (three
        // ties in a row have none), which would settle the test on noise. So
        // it starts as kPriorPairs pairs of two even, independent games and
        // the pairs seen take over.
        const double var = (squares_ + kPriorPairs * kPriorVariance) / (n_ + kPriorPairs);
        llr_ = n_ * (o_.s1 - o_.s0) * (2 * mean_ - o_.s0 - o_.s1) / (2 * var);
        if (n_ < o_.min_pairs) return;
        if (llr_ >= upper_) decision_ = SprtDecision::H1;
        else if (llr_ <= lower_) decision_ = SprtDecision::H0;
    }

    SprtOptions o_;
    double lower_, upper_;
    std::vector<Held> held_;
    std::size_t seen_ = 0;
    int n_ = 0;
    double mean_ = 0, squares_ = 0, llr_ = 0;
    SprtDecision decision_ = SprtDecision::None;
};

/// A finite decimal number and nothing after it, or throws
/// std::invalid_argument naming the flag.
inline double parseNumber(const std::string& flag, const std::string& v) {
    std::size_t used = 0;
    double x = 0;
    try {
        x = std::stod(v, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (v.empty() || used != v.size() || !std::isfinite(x))
        throw std::invalid_argument(flag + " needs a number, got '" + v + "'");
    return x;
}

/// A whole decimal integer in [lo, hi]: optional '-', then digits only (no
/// leading space, no '+', no trailing text), or throws std::invalid_argument
/// naming the flag: `--pairs abc` -> "--pairs needs a whole number, got 'abc'";
/// `--pairs 99999999999` -> "--pairs must be between 0 and 2147483647, got
/// '99999999999'".
inline long long parseWholeNumber(const std::string& flag, const std::string& v,
                                  long long lo = std::numeric_limits<long long>::min(),
                                  long long hi = std::numeric_limits<long long>::max()) {
    const std::size_t first = (!v.empty() && v[0] == '-') ? 1 : 0;
    bool digits = v.size() > first;
    for (std::size_t i = first; i < v.size(); ++i)
        if (v[i] < '0' || v[i] > '9') digits = false;
    long long n = 0;
    bool fits = digits;
    if (digits) {
        try {
            n = std::stoll(v);
        } catch (const std::out_of_range&) {
            fits = false;
        }
    }
    if (!digits) throw std::invalid_argument(flag + " needs a whole number, got '" + v + "'");
    if (!fits || n < lo || n > hi)
        throw std::invalid_argument(flag + " must be between " + std::to_string(lo) + " and " +
                                    std::to_string(hi) + ", got '" + v + "'");
    return n;
}

}  // namespace riftbound::search_strength

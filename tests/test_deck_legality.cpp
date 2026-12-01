// Every repository deck list (decks/*.txt) is legal on 20261123, the day the
// Radiance bans took effect.
//
// Built as its own binary, riftbound_deck_legality_tests: riftbound_tests
// does not compile at present (testing::Message << StrongId ambiguity in
// tests/cards/card_test_fixture.h), and a check that every training and test
// fixture deck is legal should run regardless.
//
//   RIFTBOUND_ROOT=. ./build/riftbound_deck_legality_tests

#include <gtest/gtest.h>

#include "cards/card_registry.h"
#include "core/card_db.h"
#include "rules/deck_validator.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace riftbound::test::deck_legality {

namespace fs = std::filesystem;

constexpr int kLegalityDate = 20261123;

/// Decks allowed to fail on kLegalityDate, with the only errors they may
/// have. yasuo_546.txt is the testing-phase C1 coverage list for the
/// Yasuo, Windrider #546 printing (Batch8Test): its Stellacorn Herder
/// ("When I move, draw 1") is part of what it covers, so it stays as
/// written and is checked on 20261122, the day before the bans
/// (Batch8Test.C1_TheCoverageListsAreLegal; also checked below).
const std::map<std::string, std::vector<std::string>>& allowlist() {
    static const std::map<std::string, std::vector<std::string>> kAllow = {
        {"yasuo_546.txt", {"Banned card in main deck: Stellacorn Herder"}},
    };
    return kAllow;
}

fs::path decksDir() {
    const char* root = std::getenv("RIFTBOUND_ROOT");
    return fs::path(root && *root ? root : ".") / "decks";
}

class DeckLegalityTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        registry_ = new CardRegistry();
        registry_->loadAll();
        db_ = new CardDB();
        db_->buildFromClasses(*registry_);
    }
    static void TearDownTestSuite() {
        delete db_;
        delete registry_;
        db_ = nullptr;
        registry_ = nullptr;
    }
    static std::vector<fs::path> deckLists() {
        std::vector<fs::path> out;
        for (const auto& e : fs::directory_iterator(decksDir()))
            if (e.is_regular_file() && e.path().extension() == ".txt") out.push_back(e.path());
        std::sort(out.begin(), out.end());
        return out;
    }

    static ValidationResult validateOn(const fs::path& path, int date) {
        const DeckSubmission deck = DeckValidator::loadFromDeckList(path.string(), *db_);
        return DeckValidator(*db_).validateOn(deck, date);   // no global clock
    }

    static CardRegistry* registry_;
    static CardDB* db_;
};

CardRegistry* DeckLegalityTest::registry_ = nullptr;
CardDB* DeckLegalityTest::db_ = nullptr;

TEST_F(DeckLegalityTest, EveryRepositoryDeckIsLegalOn20261123) {
    const auto decks = deckLists();
    ASSERT_GT(decks.size(), 20u) << "no deck lists under " << decksDir();
    int legal = 0, allowed = 0;
    for (const auto& path : decks) {
        const std::string name = path.filename().string();
        ValidationResult r;
        try {
            r = validateOn(path, kLegalityDate);
        } catch (const std::exception& e) {
            ADD_FAILURE() << name << " does not load: " << e.what();
            continue;
        }
        const auto allow = allowlist().find(name);
        if (allow == allowlist().end()) {
            std::string errors;
            for (const auto& e : r.errors) errors += "\n  " + e;
            EXPECT_TRUE(r.is_legal) << name << " is illegal on " << kLegalityDate << errors;
            legal += r.is_legal ? 1 : 0;
            continue;
        }
        // An allowlisted deck may fail only for its listed reasons.
        for (const auto& e : r.errors) {
            EXPECT_NE(std::find(allow->second.begin(), allow->second.end(), e),
                      allow->second.end())
                << name << ": an error the allowlist does not cover: " << e;
        }
        ++allowed;
    }
    std::cout << "[ deck legality on " << kLegalityDate << ": " << decks.size() << " lists, "
              << legal << " legal, " << allowed << " allowlisted ]\n";
}

TEST_F(DeckLegalityTest, AllowlistedDecksExistAndAreLegalTheDayBefore) {
    for (const auto& [name, errors] : allowlist()) {
        const fs::path path = decksDir() / name;
        ASSERT_TRUE(fs::is_regular_file(path)) << "stale allowlist entry: " << name;
        const ValidationResult before = validateOn(path, kLegalityDate - 1);
        std::string text;
        for (const auto& e : before.errors) text += "\n  " + e;
        EXPECT_TRUE(before.is_legal) << name << " on " << (kLegalityDate - 1) << text;
        // Still needed: once it is legal on the ban date, drop the entry.
        EXPECT_FALSE(validateOn(path, kLegalityDate).is_legal)
            << name << " is legal on " << kLegalityDate << "; remove it from the allowlist";
    }
}

}  // namespace riftbound::test::deck_legality

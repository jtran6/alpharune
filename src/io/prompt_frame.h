#pragma once
/// @file prompt_frame.h
/// What a decision asks, as a play-server frame carries it (`prompt_info`,
/// docs/play-api.md).

#include <nlohmann/json.hpp>

namespace riftbound {

class CardDB;
struct GameState;
struct Prompt;

/// The question of the pending decision, for the seat being asked: its kind
/// (`toString(PromptKind)`: "target", "first target", "main phase", ...), the
/// chain item being finalized or resolved and the asking object with its card
/// name, when there are any (a spell's target is asked before the spell is on
/// the chain, CR 355 -> 356: the spell is then only the source). The card is
/// named only if the decider may know it (`knowledge::identityVisible`). The
/// options themselves are the
/// frame's `legal` entries, whose `chosen_objects` / `chosen_value` say what
/// each answer names.
nlohmann::json promptFrameJson(const CardDB& db, const GameState& state, const Prompt& prompt);

} // namespace riftbound

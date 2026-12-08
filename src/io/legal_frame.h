#pragma once
/// @file legal_frame.h
/// The options of a decision as a play-server frame carries them (`legal`,
/// docs/play-api.md).

#include <nlohmann/json.hpp>

#include <vector>

namespace riftbound {

class CardDB;
class StateRenderer;
struct GameState;
struct Intent;

/// One entry per option, in the engine's order: its index, label and type,
/// the card and ability source it names, what a `MakeChoice` answer names
/// (`chosen_objects` / `chosen_value`) and the targets an option carries
/// (`targets`, in slot order; a play or activation offered once per target
/// set), the units a Standard Move moves (`units`) and where a move, a play
/// or a hide goes (`destination`: a battlefield id, or `"base"` for the
/// player's base), each only when there is one.
nlohmann::json legalActionsJson(const CardDB& db, const StateRenderer& renderer,
                                const GameState& state, const std::vector<Intent>& actions);

} // namespace riftbound

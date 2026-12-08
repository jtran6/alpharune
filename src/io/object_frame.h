#pragma once
/// @file object_frame.h
/// One object as a play-server frame carries it in `zones` and
/// `battlefields[].units` (docs/play-api.md).

#include "core/types.h"

#include <nlohmann/json.hpp>

namespace riftbound {

class CardDB;
struct GameState;

/// `id`, `name` (the card's, or the token's own), `exhausted`, `damage`,
/// `might`, `controller`, `owner`, `attached_to`: the id of the unit a
/// gear is attached to (CR 716), null for anything not attached, and its
/// current statuses: `keywords` (the names of every keyword it has now,
/// printed, given this turn or by an aura: `GameObject::hasKeyword`),
/// `buffs` (Buff counters, CR 427), `stunned` and `empowered` (number of
/// Empowered statuses, CR 442).
nlohmann::json objectFrameJson(const CardDB& db, const GameState& state, GameObjectId oid);

/// The `battlefields` array: per battlefield its `id`, `name`, `controller`,
/// `contributed_by`, `is_token`, `units` (objects as above) and `facedown`:
/// the cards hidden there (CR 811), each with `"facedown": true`. A hidden
/// card is sent as an object only if the frame's viewer may identify it
/// (`knowledge::identityVisible`; viewers as for chainFrameJson): otherwise
/// it is `controller`, `owner`, `facedown` and a `null` `name`, with no `id`,
/// since the object kept the id it had in the hand it was hidden from.
nlohmann::json battlefieldsFrameJson(const CardDB& db, const GameState& state,
                                     bool viewer_p1, bool viewer_p2,
                                     bool reveal_all = false);

/// `looked_at`: the cards of `seat`'s Main Deck it is looking at, as objects:
/// the ones an effect took out and holds, then the run of cards from the top
/// whose identity it knows (`knowledge::identityVisible`), stopping at the
/// first it does not.
nlohmann::json lookedAtJson(const CardDB& db, const GameState& state, PlayerId seat);

} // namespace riftbound

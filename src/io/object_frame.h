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
/// card's identity is sent only when its controller's hand is shown
/// (`show_p1` / `show_p2`, as for `zones.*.hand`): otherwise it is `id`,
/// `controller`, `owner`, `facedown` and a `null` `name`.
nlohmann::json battlefieldsFrameJson(const CardDB& db, const GameState& state,
                                     bool show_p1, bool show_p2);

} // namespace riftbound

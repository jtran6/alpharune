#pragma once
/// @file chain_frame.h
/// The chain as a play-server frame carries it (`chain`, docs/play-api.md).

#include <nlohmann/json.hpp>

namespace riftbound {

class CardDB;
struct GameState;

/// One entry per chain item, bottom first, then the item being resolved
/// (`status` "resolving"), if any. Every frame audience gets the same list: a
/// spell or ability on the chain is public, and a chosen object is listed only
/// while it is on the board face up. The source of an item whose card is in a
/// hand, a deck or facedown (a spell asking its choices before it is paid, a
/// hidden card's ability) is named only when that card's controller's hand is
/// shown (`show_p1` / `show_p2`, as for `zones.*.hand`).
nlohmann::json chainFrameJson(const CardDB& db, const GameState& state,
                              bool show_p1 = false, bool show_p2 = false);

} // namespace riftbound

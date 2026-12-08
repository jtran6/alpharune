#pragma once
/// @file chain_frame.h
/// The chain as a play-server frame carries it (`chain`, docs/play-api.md).

#include <nlohmann/json.hpp>

namespace riftbound {

class CardDB;
struct GameState;

/// One entry per chain item, bottom first, then the item being resolved
/// (`status` "resolving"), if any. A spell or ability on the chain is public,
/// and a chosen object is listed only while it is on the board face up. An
/// item is named, with its `source`, only if the frame's viewer may identify
/// its source (`knowledge::identityVisible`): `viewer_p1` / `viewer_p2` say
/// whose view the frame is, `reveal_all` that it shows everything (god
/// mode). So a spell asking its choices from a hand, or a hidden card's
/// ability, is named to its controller only, and an item whose source is
/// gone is not named.
nlohmann::json chainFrameJson(const CardDB& db, const GameState& state,
                              bool viewer_p1 = false, bool viewer_p2 = false,
                              bool reveal_all = false);

} // namespace riftbound

#pragma once
/// @file chain_frame.h
/// The chain as a play-server frame carries it (`chain`, docs/play-api.md).

#include "core/types.h"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>

namespace riftbound {

class CardDB;
struct GameState;

/// The name of each chain item whose source was public when the item was
/// finalized (`publicObjectName`), by item: what every player still knows of
/// a source that has since ceased to exist (a legend Neeko added, CR 107.4.d.2).
using ChainSourceNames = std::map<ChainItemId, std::string>;

/// The card name of `object` if every player may identify it now
/// (`knowledge::identityVisible` with no observer), otherwise nullopt.
std::optional<std::string> publicObjectName(const CardDB& db, const GameState& state,
                                            GameObjectId object);

/// One entry per chain item, bottom first, then the item being resolved
/// (`status` "resolving"), if any. A spell or ability on the chain is public,
/// and a chosen object is listed only while it is on the board face up. An
/// item is named, with its `source`, only if the frame's viewer may identify
/// its source (`knowledge::identityVisible`): `viewer_p1` / `viewer_p2` say
/// whose view the frame is, `reveal_all` that it shows everything (god
/// mode). So a spell asking its choices from a hand, or a hidden card's
/// ability, is named to its controller only. An item whose source no longer
/// exists is named from `gone_sources` (public when it was finalized), and
/// otherwise not at all.
nlohmann::json chainFrameJson(const CardDB& db, const GameState& state,
                              bool viewer_p1 = false, bool viewer_p2 = false,
                              bool reveal_all = false,
                              const ChainSourceNames& gone_sources = {});

} // namespace riftbound

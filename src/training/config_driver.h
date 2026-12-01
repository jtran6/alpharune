#pragma once
/// @file config_driver.h
/// V3 self-play and AdamW loop driven by a parsed training config.

#include "config/config.h"

namespace riftbound::training {

/// Validates every deck list in the self and opponent pools (DeckValidator,
/// on `legality_date`; 0 means `legalityDate()`, the date the games are
/// played on). Throws std::runtime_error naming each deck that does not load
/// or is illegal, with its errors. runConfigTraining calls it before
/// building the model, so a bad pool fails at startup, not mid-run.
void validateDeckPools(const ::riftbound::config::DeckPools& pools, int legality_date = 0);

/// Runs every iteration in the config. Returns how many iterations finished.
int runConfigTraining(const ::riftbound::config::Config& cfg);

}  // namespace riftbound::training

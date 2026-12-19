#pragma once

#include "game/Profile.h"

namespace urde::hooks {

// Host-side replication: while ActorReplication::processReplicationForPlayers
// runs on the integrated server, replace the native 57-offset table with a
// disk derived from entity_range + replication_margin. Chunk loading / ticking
// paths keep the native offsets. All locators come from the matched profile.
bool installReplicationHooks(game::Profile const& profile);

} // namespace urde::hooks

#pragma once

#include <memory>

#include "config/Settings.h"
#include "game/Profile.h"

namespace urde::hooks {

// Client-side render-range hooks (the mobile equivalent of the desktop
// client build's collection hooks).
bool installClientRange(game::Profile const& profile);
void uninstallClientRange();
bool clientRangeInstalled();

// Called whenever the config snapshot changes.
void publishSettings(std::shared_ptr<Settings const> settings);

// True when the temporary replication-call tracing is enabled in the config.
bool replicationDiagnosticsEnabled();

// Settings accessors for the replication hooks.
int  liveEntityRange();
int  liveReplicationMargin();
bool liveActorsEnabled();

} // namespace urde::hooks

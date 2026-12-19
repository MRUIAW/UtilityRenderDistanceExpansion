#include "hooks/ReplicationDiag.h"

#include <atomic>
#include <vector>

#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>

#include "config/Limits.h"
#include "hooks/ClientRange.h"
#include "util/Log.h"

namespace urde::hooks {
namespace {

// Same size/alignment as the game's ChunkPos (two ints, align 8).
struct alignas(8) ChunkPos {
    int x;
    int z;
};

// ActorReplication::processReplicationForPlayers(
//     std::vector<WeakEntityRef> const&, Level const&, ChunkSource&)
// The entry and ABI are verified per game build; the AOB comes from Profile.
using ReplicateFn = void (*)(void* self, void const* players, void const* level, void const* source);

// ChunkTickOffsetManager expansion:
//   vector<ChunkPos> expand(centers, offsets)
// sret ABI reproduced by returning a vector.
using ExpandFn = std::vector<ChunkPos> (*)(std::vector<ChunkPos> const* centers,
                                           std::vector<ChunkPos> const* offsets);

ReplicateFn gOrigReplicate = nullptr;
ExpandFn    gOrigExpand    = nullptr;
uintptr_t   gReplicateTarget = 0;
uintptr_t   gExpandTarget    = 0;
std::atomic<bool> gReplicateHooked{false};
std::atomic<bool> gExpandHooked{false};

thread_local int tReplicationDepth = 0;

std::vector<ChunkPos> expandDetour(std::vector<ChunkPos> const* centers, std::vector<ChunkPos> const* offsets) {
    if (tReplicationDepth > 0 && liveActorsEnabled()) {
        int const radius = localReplicationChunks(static_cast<float>(liveEntityRange()),
                                                  static_cast<float>(liveReplicationMargin()));
        if (radius > 0) {
            thread_local std::vector<ChunkPos> expanded;
            thread_local int                   cachedRadius = -1;
            if (cachedRadius != radius) {
                expanded.clear();
                expanded.reserve(static_cast<size_t>(diskCount(radius)));
                for (int x = -radius; x <= radius; ++x) {
                    for (int z = -radius; z <= radius; ++z) {
                        if (x * x + z * z <= radius * radius) expanded.push_back(ChunkPos{x, z});
                    }
                }
                cachedRadius = radius;
            }
            std::vector<ChunkPos> result = gOrigExpand(centers, &expanded);
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) == 0) {
                urde::log::info("host replication expanded: radius={} centers={} offsets={} result={}", radius,
                                centers ? centers->size() : 0, expanded.size(), result.size());
            }
            return result;
        }
    }
    return gOrigExpand(centers, offsets);
}

void replicateDetour(void* self, void const* players, void const* level, void const* source) {
    struct Guard {
        int previous;
        Guard() : previous(tReplicationDepth) { ++tReplicationDepth; }
        ~Guard() { tReplicationDepth = previous; }
    } guard;
    gOrigReplicate(self, players, level, source);
}

} // namespace

bool installReplicationHooks(game::Profile const& profile) {
    if (gReplicateHooked.load() && gExpandHooked.load()) return true;

    if (!profile.replicationAob || !profile.expansionAob) {
        urde::log::warn("profile '{}' has no replication locators; host replication stays native", profile.name);
        return false;
    }

    if (!gReplicateHooked.load()) {
        gReplicateTarget = pl::memory::resolveSignature(profile.replicationAob, "libminecraftpe.so");
        urde::log::info("resolve ActorReplication::processReplicationForPlayers=0x{:x}", gReplicateTarget);
        if (gReplicateTarget &&
            pl::memory::hook(reinterpret_cast<void*>(gReplicateTarget), reinterpret_cast<void*>(replicateDetour),
                             reinterpret_cast<void**>(&gOrigReplicate)) == 0) {
            gReplicateHooked = true;
        } else {
            urde::log::error("processReplicationForPlayers hook failed");
            return false;
        }
    }

    if (!gExpandHooked.load()) {
        gExpandTarget = pl::memory::resolveSignature(profile.expansionAob, "libminecraftpe.so");
        urde::log::info("resolve chunk-offset expansion=0x{:x}", gExpandTarget);
        if (gExpandTarget &&
            pl::memory::hook(reinterpret_cast<void*>(gExpandTarget), reinterpret_cast<void*>(expandDetour),
                             reinterpret_cast<void**>(&gOrigExpand)) == 0) {
            gExpandHooked = true;
        } else {
            urde::log::error("chunk-offset expansion hook failed");
            return false;
        }
    }

    urde::log::info("host replication hooks installed");
    return true;
}

} // namespace urde::hooks

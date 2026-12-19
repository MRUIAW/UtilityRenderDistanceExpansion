#pragma once

#include <cstddef>
#include <cstdint>

namespace urde::game {

// One game build's locator data. Everything here is derived from a specific
// libminecraftpe.so; entries are filled in tools/analyze-lib.js reports.
//
// Slots are Itanium vtable indices counted from the vtable address point
// (0 = first virtual function). Candidate values come from the matching
// LeviLamina class declarations and are always verified by disassembly.
struct Profile {
    char const* name;

    // RTTI typeinfo names, without the _ZTS prefix.
    char const* cameraType;      // concrete camera class (vtable owner)
    char const* blockSourceType; // BlockSource

    // Vtable slots.
    int cameraQueueSlot;        // LevelRendererCamera::queueRenderEntities
    int cameraRenderBlocksSlot; // LevelRendererCamera::renderBlockEntities
    int blockSourceFetchSlot;   // BlockSource::fetchEntities (Actor const*, AABB const&, bool, bool)
    int componentWithinSlot;    // IVanillaRenderBlockActorComponent::isWithinRenderDistance
    int levelAddParticleSlot;    // Level::addParticle (virtual, bool isGlobal argument)
    int particleDistanceSlot;    // ParticleSystemInterfaceProxy::getDistanceToCameraSqr
    int particleEmitterSlot;     // ParticleSystem::ParticleEmitterActual::emitParticleManually
    int particleManualAllowedSlot; // ParticleSystem::EmitterRateManualComponent::getNumberOfManualParticlesAllowed

    // A unique byte pattern from this exact build. A profile is only used when
    // this pattern resolves, so an uncalibrated game build stays inert.
    char const* anchorAob;

    // Non-virtual function AOB signatures (hex bytes with ?? wildcards), always
    // taken from the function entry.
    char const* farChunksAob;    // LevelRendererCamera::updateFarChunksDistance
    char const* blockFetchAob;   // BlockSource::fetchRenderBlockActorComponents
    char const* replicationAob;  // ActorReplication::processReplicationForPlayers
    char const* expansionAob;    // ChunkTickOffsetManager offset expansion

    // Member offsets inside LevelRendererCamera (bytes from object start).
    int offCameraTargetPos; // Vec3
    int offFarChunks;       // float
    int offFogEnd;          // float (current distance fog end)
    int offTempBlockList;   // std::vector<IVanillaRenderBlockActorComponent*>
    int offRenderQueue;     // std::vector<...> (opaque)
    int offRenderAlphaQueue;
    int offParticleMaxParticles; // ParticleEmitterActual::mMaxNumParticles (uint64)

    bool entityRangeReady() const {
        return cameraType && blockSourceType && cameraQueueSlot >= 0 && blockSourceFetchSlot >= 0;
    }
};

// Profiles are tried in order; the anchor decides which one belongs to the
// loaded game build. An unmatched build installs nothing.
Profile const* profiles(size_t& count);

} // namespace urde::game

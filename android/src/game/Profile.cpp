#include "game/Profile.h"

namespace urde::game {
namespace {
// 1.26.60.04 (arm64, 342,231,392 bytes). Evidence is recorded in
// docs/research.md; all patterns below are unique in that library.
constexpr char kAnchor2660[] =
    "ff c3 01 d1 fd 7b 03 a9 f8 5f 04 a9 f6 57 05 a9 f4 4f 06 a9 fd c3 00 91 56 d0 3b d5 95 46 04 b0 b5 02 02 91 c8 16 40 f9 f3 03 00 aa e0 03 15 aa";
constexpr char kBlockFetch2660[] =
    "ff 03 03 d1 fd 7b 06 a9 fc 6f 07 a9 fa 67 08 a9 f8 5f 09 a9 f6 57 0a a9 f4 4f 0b a9 fd 83 01 91 48 d0 3b d5 f7 03 00 aa a0 53 00 d1 e8 07 00 f9";
constexpr char kReplication2660[] =
    "ff 83 03 d1 fd 7b 08 a9 fc 6f 09 a9 fa 67 0a a9 f8 5f 0b a9 f6 57 0c a9 f4 4f 0d a9 fd 03 02 91 e2 13 00 f9 56 d0 3b d5 c8 16 40 f9 a8 83 1f f8";
constexpr char kExpansion2660[] =
    "ff c3 01 d1 fd 7b 01 a9 fc 6f 02 a9 fa 67 03 a9 f8 5f 04 a9 f6 57 05 a9 f4 4f 06 a9 fd 43 00 91 f3 03 08 aa 1a 20 40 a9 36 50 40 a9";

// 1.26.51.01 (arm64, 328,419,680 bytes). The block-fetch, replication and
// expansion prologues are byte-identical to 1.26.60, so they share the
// constants above; only the far/anchor entry moved.
constexpr char kFar2651[] =
    "ff c3 01 d1 fd 7b 03 a9 f8 5f 04 a9 f6 57 05 a9 f4 4f 06 a9 fd c3 00 91 56 d0 3b d5 b5 06 04 d0 b5 e2 15 91 c8 16 40 f9 f3 03 00 aa e0 03 15 aa";

constexpr Profile kProfiles[] = {
    {
        .name = "1.26.60-android-arm64",
        .cameraType = "19LevelRendererPlayer",
        .blockSourceType = "11BlockSource",
        .cameraQueueSlot = 28,
        .cameraRenderBlocksSlot = 17,
        .blockSourceFetchSlot = 29,
        .componentWithinSlot = 6,
        .levelAddParticleSlot = 254,
        .particleDistanceSlot = 2,
        .particleEmitterSlot = 10,
        .particleManualAllowedSlot = 8,
        .anchorAob = kAnchor2660,
        .farChunksAob = kAnchor2660,
        .blockFetchAob = kBlockFetch2660,
        .replicationAob = kReplication2660,
        .expansionAob = kExpansion2660,
        .offCameraTargetPos = 0x620,
        .offFarChunks = 0x59C,
        .offFogEnd = 0x430,
        .offTempBlockList = 0x9E8,
        .offRenderQueue = 0x220,
        .offRenderAlphaQueue = 0x238,
        .offParticleMaxParticles = 0x3C0,
    },
    {
        .name = "1.26.51.01-android-arm64",
        .cameraType = "19LevelRendererPlayer",
        .blockSourceType = "11BlockSource",
        .cameraQueueSlot = 28,
        .cameraRenderBlocksSlot = 17,
        .blockSourceFetchSlot = 29,
        .componentWithinSlot = 6,
        .levelAddParticleSlot = 254,
        .particleDistanceSlot = 2,
        .particleEmitterSlot = 10,
        .particleManualAllowedSlot = 8,
        .anchorAob = kFar2651,
        .farChunksAob = kFar2651,
        .blockFetchAob = kBlockFetch2660,
        .replicationAob = kReplication2660,
        .expansionAob = kExpansion2660,
        .offCameraTargetPos = 0x628,
        .offFarChunks = 0x5A4,
        .offFogEnd = 0x438,
        .offTempBlockList = 0x9F0,
        .offRenderQueue = 0x220,
        .offRenderAlphaQueue = 0x238,
        .offParticleMaxParticles = 0x3C0,
    },
};
} // namespace

Profile const* profiles(size_t& count) {
    count = sizeof(kProfiles) / sizeof(kProfiles[0]);
    return kProfiles;
}
} // namespace urde::game

#include "hooks/ClientRange.h"

#include "util/Log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>
#include <pl/memory/Vtable.hpp>

#include "config/Particle.h"

namespace urde::hooks {
namespace {

struct Vec3 {
    float x, y, z;
};
struct AABB {
    Vec3 min;
    Vec3 max;
};
// Native return order observed at 0x10374e9c (x0 = count, x1 = data pointer):
// the callee computes x0 = (end - begin) / 8 and leaves the begin pointer in x1.
struct ActorSpan {
    size_t size;
    void*  data;
};
static_assert(sizeof(ActorSpan) == 16, "actor span ABI");

using QueueFn     = void (*)(void* self, void const* params);
using FetchFn     = ActorSpan (*)(void* self, void const* except, AABB const* box, bool hitbox, bool display);
using BlockFetchFn = void (*)(void* self, AABB const* box, void* result, bool flag);
using FarFn       = void (*)(void* self);
// IVanillaRenderBlockActorComponent::isWithinRenderDistance(Vec3 const&) const
using WithinFn    = bool (*)(void* self, void const* cameraPosition);
using AddParticleFn = void* (*)(void* self, int type, void const* pos, void const* dir, int data, void const* tag, bool isGlobal);
using ParticleDistanceFn = float (*)(void* self, void const* pos);
using ParticleEmitFn = void (*)(void* self, void const* particlePosition, void const* velocityAdd, float scaleMult);
using ParticleManualAllowedFn = uint64_t (*)(void* self, void* emitter, void* renderParams);

// Lock-free snapshot consumed by the hooks. Written by the Mod Menu thread.
struct Live {
    std::atomic<bool> enabled{false};
    std::atomic<int>  entityRange{0};
    std::atomic<int>  blockEntityRange{0};
    std::atomic<int>  terrainDetail{0};
    std::atomic<int>  replicationMargin{16};
    std::atomic<int>  updateInterval{1};
    std::atomic<bool> square{false};
    std::atomic<bool> hookActors{true};
    std::atomic<bool> hookBlockEntities{true};
    std::atomic<bool> hookTerrain{true};
    std::atomic<bool> diagnoseReplication{false};
    std::atomic<int> particleRange{0};
    std::atomic<uint64_t> particleCapacity{0};
};
Live gLive;

QueueFn gOrigQueue = nullptr;
FetchFn gOrigFetch = nullptr;
BlockFetchFn gOrigBlockFetch = nullptr;
FarFn   gOrigFar   = nullptr;

uintptr_t gQueueTarget = 0;
uintptr_t gFetchTarget = 0;
uintptr_t gBlockFetchTarget = 0;
uintptr_t gFarTarget   = 0;

std::atomic<bool> gQueueHooked{false};
std::atomic<bool> gFetchHooked{false};
std::atomic<bool> gBlockFetchHooked{false};
std::atomic<bool> gFarHooked{false};
int               gWithinSlot = 6;

AddParticleFn gOrigAddParticle = nullptr;
ParticleDistanceFn gOrigParticleDistance = nullptr;
ParticleEmitFn gOrigParticleEmit = nullptr;
ParticleManualAllowedFn gOrigParticleManualAllowed = nullptr;
uintptr_t gAddParticleTarget = 0;
uintptr_t gParticleDistanceTarget = 0;
uintptr_t gParticleEmitTarget = 0;
uintptr_t gParticleManualAllowedTarget = 0;
std::atomic<bool> gAddParticleHooked{false};
std::atomic<bool> gParticleDistanceHooked{false};
std::atomic<bool> gParticleEmitHooked{false};
std::atomic<bool> gParticleManualAllowedHooked{false};
int gOffParticleMaxParticles = 0;
thread_local bool tInAddParticle = false;
thread_local bool tAddParticleGlobal = false;
struct ParticleManualContext {
    void* emitter;
    uint64_t capacity;
};
thread_local ParticleManualContext* tParticleManualContext = nullptr;

thread_local void* tCamera    = nullptr;
thread_local int   tDepth     = 0;
thread_local int   tConsumed  = 0;
thread_local int   tBlocksConsumed = 0;
thread_local bool  tInQueue   = false;
thread_local bool  tDiagnosed = false;
thread_local bool  tActorLogged = false;
thread_local bool  tBlockLogged = false;
thread_local bool  tBlockCountLogged = false;

// Block-entity components collected by the current frame's widened query. The
// native render-distance predicate is allowed to accept exactly these.
thread_local std::vector<void*> tCollectedComponents;

// Dynamically discovered IVanillaRenderBlockActorComponent predicates. Slot 6
// (offset 0x30) is isWithinRenderDistance; confirmed by the call site at
// 0xb7bb064 in _tryInsertBlockEntityIntoRenderQueues, which passes camera+0x620.
constexpr int kWithinSlots = 3;
WithinFn gOrigWithin[kWithinSlots]{};
uintptr_t gWithinTargets[kWithinSlots]{};
std::atomic<bool> gWithinHooked[kWithinSlots]{};
int gWithinCount = 0;

bool collectedContains(void* component) {
    return !tCollectedComponents.empty() &&
           std::binary_search(tCollectedComponents.begin(), tCollectedComponents.end(), component);
}

template <int INDEX>
bool withinDetour(void* self, void const* cameraPosition) {
    if (gLive.enabled.load() && gLive.hookBlockEntities.load() && collectedContains(self)) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) == 0) urde::log::info("block-entity predicate accepts a widened component: {}", self);
        return true;
    }
    auto orig = gOrigWithin[INDEX];
    return orig ? orig(self, cameraPosition) : false;
}

void* withinDetourFor(int index) {
    switch (index) {
    case 0: return reinterpret_cast<void*>(withinDetour<0>);
    case 1: return reinterpret_cast<void*>(withinDetour<1>);
    default: return reinterpret_cast<void*>(withinDetour<2>);
    }
}

void ensureWithinHooks() {
    if (gWithinCount >= kWithinSlots) return;
    for (void* component : tCollectedComponents) {
        if (gWithinCount >= kWithinSlots) return;
        if (!component) continue;
        auto* vtable = *reinterpret_cast<void***>(component);
        if (!vtable) continue;
        void* fn = vtable[gWithinSlot];
        if (!fn) continue;

        bool known = false;
        for (int i = 0; i < gWithinCount; ++i) {
            if (gWithinTargets[i] == reinterpret_cast<uintptr_t>(fn)) {
                known = true;
                break;
            }
        }
        if (known) continue;

        int slot = gWithinCount;
        if (pl::memory::hook(fn, withinDetourFor(slot), reinterpret_cast<void**>(&gOrigWithin[slot])) == 0) {
            gWithinTargets[slot] = reinterpret_cast<uintptr_t>(fn);
            gWithinHooked[slot]   = true;
            ++gWithinCount;
            uint32_t first = 0;
            std::memcpy(&first, fn, sizeof(first));
            urde::log::info("isWithinRenderDistance hooked at 0x{:x} first=0x{:08x} (slot {})",
                            reinterpret_cast<uintptr_t>(fn), first, slot);
        } else {
            urde::log::error("isWithinRenderDistance hook failed at 0x{:x}", reinterpret_cast<uintptr_t>(fn));
        }
    }
}

int gOffCameraTarget = 0;
int gOffFogEnd       = 0;
int gOffFarChunks    = 0;
int gOffTempBlockList = 0;

inline bool finite(Vec3 const& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// A hook target must be a real function entry. Patching mid-function installs a
// trampoline with the wrong stack/register context.
bool plausibleFunctionEntry(uintptr_t address, char const* name) {
    if (!address) return false;
    uint32_t instruction = 0;
    std::memcpy(&instruction, reinterpret_cast<void const*>(address), sizeof(instruction));
    uint8_t top = static_cast<uint8_t>(instruction >> 24);
    bool ok = top == 0xD1 /* sub sp,sp,#imm */ || top == 0xA9 /* stp ... */ ||
              instruction == 0xD503245F /* bti c */ || instruction == 0xD503233F /* paciasp */;
    urde::log::info("hook target {} = 0x{:x} first=0x{:08x} entry={}", name, address, instruction, ok);
    return ok;
}

// Level::addParticle is a two-instruction vtable thunk in both Android builds:
//     ldr x0, [x0, #disp]
//     b   body
// It converts Level* to the internal particle owner before jumping. Patch the
// body, not the 8-byte thunk, and reject an unknown shape (fail closed).
uintptr_t resolveAddParticleBody(uintptr_t entry) {
    if (!entry) return 0;
    uint32_t load = 0;
    uint32_t branch = 0;
    std::memcpy(&load, reinterpret_cast<void const*>(entry), sizeof(load));
    std::memcpy(&branch, reinterpret_cast<void const*>(entry + 4), sizeof(branch));
    bool const isLoadX0FromX0 = (load & 0xFFC00000u) == 0xF9400000u && (load & 0x1Fu) == 0 &&
                                ((load >> 5) & 0x1Fu) == 0 && ((load >> 10) & 0xFFFu) != 0;
    if (isLoadX0FromX0 && (branch & 0xFC000000u) == 0x14000000u) {
        uint32_t const shifted = branch << 6;
        int64_t const delta = static_cast<int64_t>(static_cast<int32_t>(shifted)) >> 4;
        if (delta != 0) {
            uintptr_t const target = static_cast<uintptr_t>(entry + 4 + delta);
            urde::log::info("addParticle thunk=0x{:x} -> body=0x{:x}", entry,
                            target);
            return target;
        }
    }
    urde::log::error("addParticle thunk shape unrecognized at 0x{:x}: first=0x{:08x} second=0x{:08x}", entry,
                     load, branch);
    return 0;
}

bool saneCenter(Vec3 const& center) {
    return finite(center) && std::fabs(center.x) < 3.0e7f && std::fabs(center.y) < 3.0e7f &&
           std::fabs(center.z) < 3.0e7f;
}

inline Vec3 cameraTarget(void* camera) {
    Vec3 out{};
    if (camera && gOffCameraTarget) std::memcpy(&out, reinterpret_cast<char*>(camera) + gOffCameraTarget, sizeof(out));
    return out;
}

inline float fogEnd(void* camera) {
    float out = std::numeric_limits<float>::quiet_NaN();
    if (camera && gOffFogEnd) std::memcpy(&out, reinterpret_cast<char*>(camera) + gOffFogEnd, sizeof(out));
    return out;
}

void diagnose(void* camera) {
    if (tDiagnosed) return;
    tDiagnosed = true;
    Vec3 pos = cameraTarget(camera);
    urde::log::info("camera={} target=({},{},{}) fogEnd={} offsets(target=0x{:x}, fogEnd=0x{:x}, far=0x{:x})", camera, pos.x,
               pos.y, pos.z, fogEnd(camera), gOffCameraTarget, gOffFogEnd, gOffFarChunks);
}

// LevelRendererCamera::queueRenderEntities: bracket the native collector so the
// actor fetch that belongs to it can be recognized and widened.
void queueDetour(void* self, void const* params) {
    auto previousCamera   = tCamera;
    auto previousDepth    = tDepth;
    auto previousConsumed = tConsumed;
    auto previousBlocks   = tBlocksConsumed;

    tCamera        = self;
    tDepth         = previousDepth + 1;
    tConsumed      = 0;
    tBlocksConsumed = 0;
    tInQueue       = true;
    tCollectedComponents.clear();
    if (gLive.enabled.load()) diagnose(self);

    gOrigQueue(self, params);

    tInQueue       = false;
    tCamera        = previousCamera;
    tDepth         = previousDepth;
    tConsumed      = previousConsumed;
    tBlocksConsumed = previousBlocks;
}

// BlockSource::fetchEntities: the native ordinary actor collector asks for a
// cube of min(72, fogEnd). Widen exactly that query once per queue scope.
ActorSpan fetchDetour(void* self, void const* except, AABB const* box, bool hitbox, bool display) {
    bool ordinary = !except && !hitbox && !display;
    if (!ordinary || !tInQueue || tDepth <= 0 || tConsumed != 0 || !box || !gLive.enabled.load() || !gLive.hookActors.load()) {
        return gOrigFetch(self, except, box, hitbox, display);
    }
    tConsumed = 1;
    int const range = gLive.entityRange.load();
    if (range <= 0) return gOrigFetch(self, except, box, hitbox, display);

    Vec3 const center{
        (box->min.x + box->max.x) * 0.5f,
        (box->min.y + box->max.y) * 0.5f,
        (box->min.z + box->max.z) * 0.5f,
    };
    if (!saneCenter(center)) return gOrigFetch(self, except, box, hitbox, display);

    float const r = static_cast<float>(range);
    AABB        expanded{
        {center.x - r, center.y - r, center.z - r},
        {center.x + r, center.y + r, center.z + r},
    };
    if (!tActorLogged) {
        tActorLogged = true;
        urde::log::info("actor collector widened: center=({},{},{}) nativeHalf={} range={}",
                   center.x, center.y, center.z,
                   (box->max.x - box->min.x) * 0.5f, range);
    }
    ActorSpan span = gOrigFetch(self, except, &expanded, hitbox, display);
    if (span.size > 0 && span.size < 100000) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) == 0) urde::log::info("actor fetch returned {} actors", span.size);
    }
    return span;
}

// BlockSource::fetchRenderBlockActorComponents: the native block-entity
// collector uses the same min(72, fogEnd) cube and writes into the camera's
// mTempBlockActorList (this+0x9e8). Widen that one call.
void blockFetchDetour(void* self, AABB const* box, void* result, bool flag) {
    auto* camera = static_cast<void*>(tCamera);
    bool  match  = box && camera && tInQueue && tDepth > 0 && tBlocksConsumed == 0 && flag &&
                  result == (static_cast<char*>(camera) + gOffTempBlockList) && gLive.enabled.load() &&
                  gLive.hookBlockEntities.load();
    if (!match) {
        gOrigBlockFetch(self, box, result, flag);
        return;
    }
    tBlocksConsumed = 1;
    int const range = gLive.blockEntityRange.load();
    if (range <= 0) {
        gOrigBlockFetch(self, box, result, flag);
        return;
    }
    Vec3 const center{
        (box->min.x + box->max.x) * 0.5f,
        (box->min.y + box->max.y) * 0.5f,
        (box->min.z + box->max.z) * 0.5f,
    };
    if (!saneCenter(center)) {
        gOrigBlockFetch(self, box, result, flag);
        return;
    }
    float const r = static_cast<float>(range);
    AABB        expanded{
        {center.x - r, center.y - r, center.z - r},
        {center.x + r, center.y + r, center.z + r},
    };
    if (!tBlockLogged) {
        tBlockLogged = true;
        urde::log::info("block-entity collector widened: center=({},{},{}) nativeHalf={} range={}", center.x, center.y,
                   center.z, (box->max.x - box->min.x) * 0.5f, range);
    }
    gOrigBlockFetch(self, &expanded, result, flag);
    auto**   words = reinterpret_cast<void**>(result);
    auto*    begin = reinterpret_cast<void**>(words[0]);
    auto*    end   = reinterpret_cast<void**>(words[1]);
    size_t   count = (begin && end && end >= begin) ? static_cast<size_t>(end - begin) : 0;
    if (count > 100000) count = 0; // never trust a corrupted vector

    tCollectedComponents.clear();
    tCollectedComponents.reserve(count);
    for (size_t i = 0; i < count; ++i) tCollectedComponents.push_back(begin[i]);
    std::sort(tCollectedComponents.begin(), tCollectedComponents.end());
    if (count > 0) ensureWithinHooks();

    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) == 0) urde::log::info("block-entity fetch returned {} components", count);
    if (count > 0 && !tBlockCountLogged) {
        tBlockCountLogged = true;
        urde::log::info("block-entity components visible to collector: count={} center=({},{},{}) range={}", count,
                        center.x, center.y, center.z, range);
    }
}

// LevelRendererCamera::updateFarChunksDistance: keep native fog arithmetic and
// only raise the far-chunk detail threshold afterwards (same order as the
// desktop client build).
void farDetour(void* self) {
    gOrigFar(self);
    if (!gLive.enabled.load() || !gLive.hookTerrain.load()) return;
    int const detail = gLive.terrainDetail.load();
    if (detail <= 0 || !gOffFarChunks) return;
    static std::atomic<int> logged{0};
    float native = *reinterpret_cast<float*>(reinterpret_cast<char*>(self) + gOffFarChunks);
    // Never write into an object that does not look like a renderer camera.
    if (!std::isfinite(native) || native < 0.0f || native > 1.0e6f) return;
    if (logged.fetch_add(1) == 0) {
        urde::log::info("far hook first call this={} native={} detail={}", self, native, detail);
    }
    *reinterpret_cast<float*>(reinterpret_cast<char*>(self) + gOffFarChunks) = static_cast<float>(detail);
}

void* addParticleDetour(void* self, int type, void const* pos, void const* dir, int data, void const* tag,
                        bool isGlobal) {
    struct Guard {
        bool previousIn;
        bool previousGlobal;
        explicit Guard(bool global) : previousIn(tInAddParticle), previousGlobal(tAddParticleGlobal) {
            tInAddParticle = true;
            tAddParticleGlobal = global;
        }
        ~Guard() {
            tInAddParticle = previousIn;
            tAddParticleGlobal = previousGlobal;
        }
    } guard(isGlobal);
    return gOrigAddParticle(self, type, pos, dir, data, tag, isGlobal);
}

// ParticleSystemInterfaceProxy::getDistanceToCameraSqr. The native addParticle
// gate compares this value with its radius. While we are inside addParticle,
// rescale the squared distance so the native threshold equals particle_range.
float particleDistanceDetour(void* self, void const* pos) {
    float const d2 = gOrigParticleDistance(self, pos);
    if (!tInAddParticle || !gLive.enabled.load()) return d2;
    int const configured = gLive.particleRange.load();
    if (configured <= 0 || !std::isfinite(d2) || d2 < 0.0f) return d2;

    auto*  base = reinterpret_cast<char const*>(self);
    int    viewChunks = *reinterpret_cast<int const*>(base + 0x50);
    float  pvd = *reinterpret_cast<float const*>(base + 0x54);
    if (!std::isfinite(pvd)) return d2;
    float const native = particle::nativeRadius(viewChunks, pvd, tAddParticleGlobal);
    float const target = particle::effectiveRadius(static_cast<float>(configured), viewChunks, pvd, tAddParticleGlobal);
    if (!(target > 0.0f) || !std::isfinite(target)) return d2;
    if (d2 > target * target) return std::numeric_limits<float>::infinity();
    if (!(native > 0.0f) || !std::isfinite(native)) return d2;
    float const scale = native / target;
    return d2 * scale * scale;
}

void particleEmitDetour(void* self, void const* particlePosition, void const* velocityAdd, float scaleMult) {
    uint64_t const capacity = gLive.particleCapacity.load();
    if (!gLive.enabled.load() || capacity == 0 || gOffParticleMaxParticles == 0) {
        gOrigParticleEmit(self, particlePosition, velocityAdd, scaleMult);
        return;
    }
    struct ContextGuard {
        ParticleManualContext* previous;
        uint64_t* field;
        uint64_t saved;
        ContextGuard(ParticleManualContext* context, uint64_t* fieldRef)
            : previous(tParticleManualContext), field(fieldRef), saved(*fieldRef) {
            tParticleManualContext = context;
            *fieldRef = context->capacity;
        }
        ~ContextGuard() {
            *field = saved;
            tParticleManualContext = previous;
        }
    };
    auto* field = reinterpret_cast<uint64_t*>(static_cast<char*>(self) + gOffParticleMaxParticles);
    ParticleManualContext context{self, capacity};
    ContextGuard guard(&context, field);
    gOrigParticleEmit(self, particlePosition, velocityAdd, scaleMult);
}

uint64_t particleManualAllowedDetour(void* self, void* emitter, void* renderParams) {
    uint64_t const native = gOrigParticleManualAllowed(self, emitter, renderParams);
    auto* context = tParticleManualContext;
    if (gLive.enabled.load() && context && context->capacity > 0) {
        return particle::effectiveManualCapacity(native, context->capacity);
    }
    return native;
}

bool installEntityHooks(game::Profile const& profile) {
    uintptr_t queue = pl::memory::resolveVtableFunction(profile.cameraType, profile.cameraQueueSlot, "libminecraftpe.so");
    uintptr_t fetch = pl::memory::resolveVtableFunction(profile.blockSourceType, profile.blockSourceFetchSlot, "libminecraftpe.so");
    urde::log::info("resolve queueRenderEntities={} fetchEntities={} (camera={} slot={}, blockSource={} slot={})", queue, fetch,
               profile.cameraType, profile.cameraQueueSlot, profile.blockSourceType, profile.blockSourceFetchSlot);
    if (!queue || !fetch) return false;
    if (!plausibleFunctionEntry(queue, "queueRenderEntities")) return false;
    if (!plausibleFunctionEntry(fetch, "fetchEntities")) return false;

    if (!gQueueHooked.load()) {
        gQueueTarget = queue;
        if (pl::memory::hook(reinterpret_cast<void*>(gQueueTarget), reinterpret_cast<void*>(queueDetour),
                             reinterpret_cast<void**>(&gOrigQueue)) != 0) {
            urde::log::error("queueRenderEntities hook failed");
            gQueueTarget = 0;
            return false;
        }
        gQueueHooked = true;
    }

    if (!gFetchHooked.load()) {
        gFetchTarget = fetch;
        if (pl::memory::hook(reinterpret_cast<void*>(gFetchTarget), reinterpret_cast<void*>(fetchDetour),
                             reinterpret_cast<void**>(&gOrigFetch)) != 0) {
            urde::log::error("fetchEntities hook failed");
            gFetchTarget = 0;
            return false;
        }
        gFetchHooked = true;
    }
    return true;
}

bool installBlockFetchHook(game::Profile const& profile) {
    if (gBlockFetchHooked.load()) return true;
    if (!profile.blockFetchAob) return false;
    uintptr_t addr = pl::memory::resolveSignature(profile.blockFetchAob, "libminecraftpe.so");
    urde::log::info("resolve fetchRenderBlockActorComponents={}", addr);
    if (!addr) return false;
    if (!plausibleFunctionEntry(addr, "fetchRenderBlockActorComponents")) return false;
    gBlockFetchTarget = addr;
    if (pl::memory::hook(reinterpret_cast<void*>(gBlockFetchTarget), reinterpret_cast<void*>(blockFetchDetour),
                         reinterpret_cast<void**>(&gOrigBlockFetch)) != 0) {
        urde::log::error("fetchRenderBlockActorComponents hook failed");
        return false;
    }
    gBlockFetchHooked = true;
    return true;
}

bool installFarHook(game::Profile const& profile) {
    if (gFarHooked.load()) return true;
    if (!profile.farChunksAob) return false;
    uintptr_t far = pl::memory::resolveSignature(profile.farChunksAob, "libminecraftpe.so");
    urde::log::info("resolve updateFarChunksDistance={}", far);
    if (!far) return false;
    if (!plausibleFunctionEntry(far, "updateFarChunksDistance")) return false;
    gFarTarget = far;
    if (pl::memory::hook(reinterpret_cast<void*>(gFarTarget), reinterpret_cast<void*>(farDetour),
                         reinterpret_cast<void**>(&gOrigFar)) != 0) {
        urde::log::error("updateFarChunksDistance hook failed");
        return false;
    }
    gFarHooked = true;
    return true;
}

bool installParticleHooks(game::Profile const& profile) {
    if (gAddParticleHooked.load() && gParticleDistanceHooked.load() && gParticleEmitHooked.load() &&
        gParticleManualAllowedHooked.load()) return true;
    if (profile.levelAddParticleSlot < 0 || profile.particleDistanceSlot < 0 || profile.particleEmitterSlot < 0 ||
        profile.particleManualAllowedSlot < 0 || profile.offParticleMaxParticles <= 0) return false;

    uintptr_t addParticleEntry = pl::memory::resolveVtableFunction("5Level", profile.levelAddParticleSlot,
                                                                   "libminecraftpe.so");
    uintptr_t addParticle = resolveAddParticleBody(addParticleEntry);
    uintptr_t particleDistance = pl::memory::resolveVtableFunction(
        "28ParticleSystemInterfaceProxy", profile.particleDistanceSlot, "libminecraftpe.so");
    uintptr_t particleEmit = pl::memory::resolveVtableFunction(
        "N14ParticleSystem21ParticleEmitterActualE", profile.particleEmitterSlot, "libminecraftpe.so");
    uintptr_t particleManualAllowed = pl::memory::resolveVtableFunction(
        "N14ParticleSystem26EmitterRateManualComponentE", profile.particleManualAllowedSlot,
        "libminecraftpe.so");
    urde::log::info("resolve addParticle slot={} thunk={} body={} particleDistance={} emitParticleManually={} "
                    "manualAllowed={}",
                    profile.levelAddParticleSlot, addParticleEntry, addParticle, particleDistance, particleEmit,
                    particleManualAllowed);
    if (!addParticle || !particleDistance || !particleEmit || !particleManualAllowed) return false;
    if (!plausibleFunctionEntry(particleDistance, "getDistanceToCameraSqr")) return false;
    if (!plausibleFunctionEntry(particleEmit, "emitParticleManually")) return false;
    if (!plausibleFunctionEntry(particleManualAllowed, "getNumberOfManualParticlesAllowed")) return false;

    if (!gAddParticleHooked.load()) {
        gAddParticleTarget = addParticle;
        if (pl::memory::hook(reinterpret_cast<void*>(gAddParticleTarget), reinterpret_cast<void*>(addParticleDetour),
                             reinterpret_cast<void**>(&gOrigAddParticle)) != 0) {
            urde::log::error("addParticle hook failed");
            gAddParticleTarget = 0;
            return false;
        }
        gAddParticleHooked = true;
    }
    if (!gParticleDistanceHooked.load()) {
        gParticleDistanceTarget = particleDistance;
        if (pl::memory::hook(reinterpret_cast<void*>(gParticleDistanceTarget),
                             reinterpret_cast<void*>(particleDistanceDetour),
                             reinterpret_cast<void**>(&gOrigParticleDistance)) != 0) {
            urde::log::error("getDistanceToCameraSqr hook failed");
            gParticleDistanceTarget = 0;
            return false;
        }
        gParticleDistanceHooked = true;
    }
    if (!gParticleEmitHooked.load()) {
        gParticleEmitTarget = particleEmit;
        if (pl::memory::hook(reinterpret_cast<void*>(gParticleEmitTarget), reinterpret_cast<void*>(particleEmitDetour),
                             reinterpret_cast<void**>(&gOrigParticleEmit)) != 0) {
            urde::log::error("emitParticleManually hook failed");
            gParticleEmitTarget = 0;
            return false;
        }
        gParticleEmitHooked = true;
    }
    if (!gParticleManualAllowedHooked.load()) {
        gParticleManualAllowedTarget = particleManualAllowed;
        if (pl::memory::hook(reinterpret_cast<void*>(gParticleManualAllowedTarget),
                             reinterpret_cast<void*>(particleManualAllowedDetour),
                             reinterpret_cast<void**>(&gOrigParticleManualAllowed)) != 0) {
            urde::log::error("getNumberOfManualParticlesAllowed hook failed");
            gParticleManualAllowedTarget = 0;
            return false;
        }
        gParticleManualAllowedHooked = true;
    }
    return true;
}

} // namespace

bool installClientRange(game::Profile const& profile) {
    if (gQueueHooked.load() && gFetchHooked.load() && gFarHooked.load() && gBlockFetchHooked.load() &&
        gAddParticleHooked.load() && gParticleDistanceHooked.load() && gParticleEmitHooked.load() &&
        gParticleManualAllowedHooked.load()) return true;

    gOffCameraTarget = profile.offCameraTargetPos;
    gOffFogEnd       = profile.offFogEnd;
    gOffFarChunks    = profile.offFarChunks;
    gOffTempBlockList = profile.offTempBlockList;
    gOffParticleMaxParticles = profile.offParticleMaxParticles;
    if (profile.componentWithinSlot > 0) gWithinSlot = profile.componentWithinSlot;
    urde::log::info("profile '{}' offsets target=0x{:x} fogEnd=0x{:x} far=0x{:x} tempBlock=0x{:x} withinSlot={}",
                    profile.name, gOffCameraTarget, gOffFogEnd, gOffFarChunks, gOffTempBlockList, gWithinSlot);

    bool any = false;
    if (gLive.hookActors.load() && profile.entityRangeReady() && !(gQueueHooked.load() && gFetchHooked.load())) {
        any |= installEntityHooks(profile);
    }
    if (gLive.hookBlockEntities.load() && !gBlockFetchHooked.load()) any |= installBlockFetchHook(profile);
    if (gLive.hookTerrain.load() && !gFarHooked.load()) any |= installFarHook(profile);
    any |= installParticleHooks(profile);
    if (any) {
        urde::log::info("client range hooks installed (actor={} blockEntity={} terrain={} particle={})",
                        gQueueHooked.load(), gBlockFetchHooked.load(), gFarHooked.load(),
                        gAddParticleHooked.load() && gParticleDistanceHooked.load() && gParticleEmitHooked.load() &&
                            gParticleManualAllowedHooked.load());
    }
    return any;
}

void uninstallClientRange() {
    if (gFetchHooked.exchange(false) && gFetchTarget && gOrigFetch) {
        pl::memory::unhook(reinterpret_cast<void*>(gFetchTarget), reinterpret_cast<void*>(fetchDetour));
    }
    if (gBlockFetchHooked.exchange(false) && gBlockFetchTarget && gOrigBlockFetch) {
        pl::memory::unhook(reinterpret_cast<void*>(gBlockFetchTarget), reinterpret_cast<void*>(blockFetchDetour));
    }
    if (gQueueHooked.exchange(false) && gQueueTarget && gOrigQueue) {
        pl::memory::unhook(reinterpret_cast<void*>(gQueueTarget), reinterpret_cast<void*>(queueDetour));
    }
    if (gFarHooked.exchange(false) && gFarTarget && gOrigFar) {
        pl::memory::unhook(reinterpret_cast<void*>(gFarTarget), reinterpret_cast<void*>(farDetour));
    }
    if (gAddParticleHooked.exchange(false) && gAddParticleTarget && gOrigAddParticle) {
        pl::memory::unhook(reinterpret_cast<void*>(gAddParticleTarget), reinterpret_cast<void*>(addParticleDetour));
    }
    if (gParticleDistanceHooked.exchange(false) && gParticleDistanceTarget && gOrigParticleDistance) {
        pl::memory::unhook(reinterpret_cast<void*>(gParticleDistanceTarget),
                           reinterpret_cast<void*>(particleDistanceDetour));
    }
    if (gParticleEmitHooked.exchange(false) && gParticleEmitTarget && gOrigParticleEmit) {
        pl::memory::unhook(reinterpret_cast<void*>(gParticleEmitTarget), reinterpret_cast<void*>(particleEmitDetour));
    }
    if (gParticleManualAllowedHooked.exchange(false) && gParticleManualAllowedTarget &&
        gOrigParticleManualAllowed) {
        pl::memory::unhook(reinterpret_cast<void*>(gParticleManualAllowedTarget),
                           reinterpret_cast<void*>(particleManualAllowedDetour));
    }
    gOrigQueue        = nullptr;
    gOrigFetch        = nullptr;
    gOrigBlockFetch   = nullptr;
    gOrigFar          = nullptr;
    gQueueTarget      = 0;
    gFetchTarget      = 0;
    gBlockFetchTarget = 0;
    gFarTarget        = 0;
    gOrigAddParticle  = nullptr;
    gOrigParticleDistance = nullptr;
    gOrigParticleEmit = nullptr;
    gOrigParticleManualAllowed = nullptr;
    gAddParticleTarget = 0;
    gParticleDistanceTarget = 0;
    gParticleEmitTarget = 0;
    gParticleManualAllowedTarget = 0;
    gOffParticleMaxParticles = 0;
}

bool clientRangeInstalled() {
    return gQueueHooked.load() || gFarHooked.load() || gBlockFetchHooked.load() || gAddParticleHooked.load();
}

bool replicationDiagnosticsEnabled() { return gLive.diagnoseReplication.load(); }

int  liveEntityRange() { return gLive.entityRange.load(); }
int  liveReplicationMargin() { return gLive.replicationMargin.load(); }
bool liveActorsEnabled() { return gLive.enabled.load() && gLive.hookActors.load(); }

void publishSettings(std::shared_ptr<Settings const> settings) {
    if (!settings) {
        gLive.enabled.store(false);
        return;
    }
    gLive.entityRange.store(static_cast<int>(settings->entityRange));
    gLive.blockEntityRange.store(static_cast<int>(settings->blockEntityRange));
    gLive.terrainDetail.store(static_cast<int>(settings->terrainDetail));
    gLive.particleRange.store(static_cast<int>(settings->particleRange));
    gLive.particleCapacity.store(settings->particleCapacity);
    gLive.replicationMargin.store(static_cast<int>(settings->replicationMargin));
    gLive.updateInterval.store(settings->updateInterval);
    gLive.square.store(settings->squareShape);
    gLive.hookActors.store(settings->hookActors);
    gLive.hookBlockEntities.store(settings->hookBlockEntities);
    gLive.hookTerrain.store(settings->hookTerrain);
    gLive.diagnoseReplication.store(settings->diagnoseReplication);
    gLive.enabled.store(settings->enabled);
}

} // namespace urde::hooks

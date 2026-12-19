# Reverse-engineering notes (URDE Mobile)

## 1. How Android loads the mod

- LeviLauncher does not load LeviLamina mods. It uses its `libpreloader.so` (Preloader
  SDK 0.2.2) to inject a `.so` declared as `type: "preload-native"` in `manifest.json`.
- Lifecycle: export `PLGetModRegistration()` (or use `PL_REGISTER_MOD(Type, Type::instance())`)
  with load/enable/disable/unload callbacks.
- The settings page is `pl::modmenu::registerModule(ModuleInfo)`. The launcher draws it and
  delivers changes through `onConfigChanged(moduleId, key, value)`.
- There is no LeviLamina `bedrock_runtime_data` symbol lookup. The available APIs are:
  - `pl::memory::hook(target, detour, &orig)` / `unhook` (GlossHook inline hook);
  - `pl::memory::resolveSignature(aob, "libminecraftpe.so")`, which scans `.text`;
  - `pl::memory::resolveVtableFunction(typeinfoName, slot, "libminecraftpe.so")`, which
    finds the RTTI typeinfo in `.data.rel.ro`, its primary vtable, and the selected slot;
  - direct memory read/write helpers.

The desktop source therefore cannot be cross-compiled. The range algorithms and hook
design were kept; every function and member was located again for Android.

## 2. Analysed libraries

The supplied Android 1.26.51.01 and 1.26.60.04 APKs contain
`lib/arm64-v8a/libminecraftpe.so`:

```
1.26.51.01   328,419,680 bytes
1.26.60.04   342,231,392 bytes
```

Both are stripped ELF64 AArch64 libraries: no `.symtab`, but `.dynsym`, complete
`.rodata` and `.data.rel.ro`, and RTTI are available. The version string inside each
library identifies the profile.

## 3. Tools

The scripts in `tools/` need Node.js only for the ELF/vtable helpers.

| Script | Purpose |
|---|---|
| `analyze-lib.js` | Parse ELF64, apply `R_AARCH64_RELATIVE` relocations, find RTTI -> typeinfo -> vtable -> slot addresses. |
| `get-slot.js` | Read specific vtable slots for a class without dumping the whole table. |
| `sigcheck.js` | Extract a candidate AOB at a file offset and count matches in `.text` (must be unique). |
| `levilamina-offsets.js` | Compute candidate member offsets from LeviLamina `TypedStorage<align,size>` declarations (reference only). |
| `binsearch.js`, `versionsearch.js` | Find strings or version numbers in a binary. |

A disassembler such as `llvm-objdump -d` from the Android NDK is used for final
evidence; all offsets below were confirmed from instructions, not copied blindly from
MSVC headers.

## 4. Key findings (1.26.60.04, arm64)

### 4.1 Vtables resolved through RTTI

| Method | Typeinfo name | Slot |
|---|---|---:|
| `LevelRendererPlayer::queueRenderEntities` | `19LevelRendererPlayer` | 28 |
| `LevelRendererPlayer::renderBlockEntities` | `19LevelRendererPlayer` | 17 |
| `LevelRendererPlayer::updateViewArea` | `19LevelRendererPlayer` | 11 |
| `LevelRendererPlayer::preRenderUpdate` | `19LevelRendererPlayer` | 23 |
| `BlockSource::fetchEntities(Actor const*, AABB const&, bool, bool)` | `11BlockSource` | 29 |
| `Level::addParticle` | `5Level` | 254 |
| `ParticleSystemInterfaceProxy::getDistanceToCameraSqr` | `28ParticleSystemInterfaceProxy` | 2 |
| `ParticleSystemInterfaceProxy::getViewDistanceChunks` | `28ParticleSystemInterfaceProxy` | 3 |
| `ParticleSystemInterfaceProxy::getParticleViewDistance` | `28ParticleSystemInterfaceProxy` | 4 |
| `ParticleSystemInterfaceProxy::instance` | `28ParticleSystemInterfaceProxy` | 5 |
| `ParticleEmitterActual::emitParticleManually` | `N14ParticleSystem21ParticleEmitterActualE` | 10 |
| `ParticleEmitterActual::setMaxNumParticles` | `N14ParticleSystem21ParticleEmitterActualE` | 32 |
| `EmitterRateManualComponent::getNumberOfManualParticlesAllowed` | `N14ParticleSystem26EmitterRateManualComponentE` | 8 |

The particle classes' vtable order follows the base class (`ParticleEmitter` and
`EffectComponentBase`) first; the generated LL header's own listing is not the final
layout. The slot numbers above were checked by reading the vtable entries and
disassembling the resulting functions.

`Level::addParticle` (slot 254 in both Android profiles) is a two-instruction thunk:
it loads the internal particle owner from the Level object (`Level+0x4d0` on
1.26.51.01, `Level+0x4d8` on 1.26.60.04) and branches to the body. The body consumes
the six arguments and takes `isGlobal` in `w6`. It calls the particle interface's
distance (vtable offset 0x10), view-chunks (0x18), particle-view-distance (0x20) and
instance (0x28) methods. Slot 2 is `Level::initialize`; hooking it as addParticle
crashes when a world is opened. Always follow the thunk and check the body before
installing a hook.

### 4.2 Non-virtual functions (AOB)

| Function | Locator |
|---|---|
| `BlockSource::fetchRenderBlockActorComponents` | 48-byte AOB at function entry |
| `LevelRendererCamera::updateFarChunksDistance` | 40-byte AOB at function entry |
| `ActorReplication::processReplicationForPlayers` | profile AOB |
| chunk-offset expansion | profile AOB |

Each AOB must be unique in `.text`. If a signature misses, the profile is rejected and
the mod stays vanilla (fail closed).

### 4.3 Member offsets (instruction-level evidence, 1.26.60.04)

| Member | Android offset |
|---|---:|
| `mActorRenderCandidates` | 0x1c0 |
| `mRenderComponentRenderQueue` | 0x220 |
| `mRenderComponentRenderAlphaQueue` | 0x238 |
| `mCurrentDistanceFog.mEnd` | 0x430 |
| `mFarChunksDistance` | 0x59c |
| `mRenderDistance` | 0x5a0 |
| `mCameraPos` | 0x614 |
| `mCameraTargetPos` | 0x620 |
| `mTempBlockActorList` | 0x9e8 |
| `ParticleEmitterActual::mMaxNumParticles` | 0x3c0 |
| `ParticleSystemInterfaceProxy` view chunks / particle view distance | 0x50 / 0x54 |

LeviLamina headers use MSVC STL layouts (`std::string` 32 bytes, `std::map` 16
bytes); Android libc++ uses different sizes (24 and 24). Offsets after that point
therefore differ. Always verify on the real instructions.

### 4.4 Collector call shape

The base `queueRenderEntities` reads the camera fog end, clamps the query half-size to
`min(72, fogEnd)`, and calls `BlockSource::fetchEntities`. The block-entity collector is
called in the same frame with the camera target and the `mTempBlockActorList` result
vector. The client hooks widen only these query boxes; they do not change chunk loading,
fog, view distance or tick distance.

### 4.5 Android particle port (1.1.0)

Desktop URDE 1.1.0 adds `particle_range` and `particle_capacity`. The Android port uses
the same decisions from `src/config/Particle.h`:

- `Level::addParticle` (slot 254) is wrapped after resolving its thunk to the body,
  and remembers its `isGlobal` argument in a thread-local scope.
- Inside that scope, `getDistanceToCameraSqr` is rescaled so the native comparison
  becomes `effectiveRadius(particle_range, viewChunks, particleViewDistance, isGlobal)`
  exactly as on desktop. The native radius is `32 + (clamp(viewChunks*8, 40, 64) - 32) *
  particleViewDistance` (times 5 for global requests). Outside `addParticle`, the
  original distance is returned untouched.
- `emitParticleManually` saves `mMaxNumParticles`, temporarily raises it to the
  configured capacity, and restores it on every return. During that scope,
  `getNumberOfManualParticlesAllowed` returns the configured capacity (subject to the
  desktop rule: zero native capacity stays zero).
- Both profiles use the same slots and the same max-particle offset, `0x3c0`.

## 5. Calibrating a new game build

1. Extract `lib/arm64-v8a/libminecraftpe.so` from the new APK.
2. Run `node tools/analyze-lib.js <so> "19LevelRendererPlayer" "11BlockSource"
   "28ParticleSystemInterfaceProxy" "N14ParticleSystem21ParticleEmitterActualE"
   "N14ParticleSystem26EmitterRateManualComponentE"`.
3. Disassemble candidate slots and confirm the known fields and call patterns.
4. Use `tools/sigcheck.js` to take unique entry AOBs for the non-virtual targets.
5. Add or update a `Profile` in `src/game/Profile.cpp`; put the newest build first.
6. Repeat the checklist in `docs/versioning.md`.

## 6. Known limits and risks

- AOBs are byte-exact. A game update needs a new profile; a miss leaves vanilla behavior.
- The particle distance hook is scoped to `Level::addParticle`. Other callers of
  `getDistanceToCameraSqr` are not changed.
- The high-level terrain-detail threshold is experimental and does not guarantee glass
  under Vibrant Visuals or ray tracing.
- A remote dedicated server still needs the desktop URDE server build; Android has no
  dedicated server package.
- If a build has the same AOB anchor but different code, a profile could be wrongly
  selected; the profile anchor must be re-taken from the exact library.

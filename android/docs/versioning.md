# Version calibration and new profiles

The URDE algorithms, settings, menu and packaging are independent of the game build.
The build-specific data lives in `src/game/Profile.cpp`.

## 1. Data each profile pins

| Item | 1.26.60.04 | 1.26.51.01 | Used for |
|---|---:|---:|---|
| Camera typeinfo | `19LevelRendererPlayer` | same | `resolveVtableFunction` |
| Camera queue / block render slots | 28 / 17 | same | actor and block-entity hooks |
| BlockSource fetch slot | 29 | same | actor query |
| Block component predicate slot | 6 | same | accept widened block-entity results |
| Camera target offset | 0x620 | 0x628 | queue AABBs and logs |
| Far chunks offset | 0x59C | 0x5A4 | terrain detail |
| Fog end offset (logging only) | 0x430 | 0x438 | diagnostics |
| Temporary block list offset | 0x9E8 | 0x9F0 | block-entity result vector |
| `Level::addParticle` slot | 254 | 254 | particle range scope (thunk -> body) |
| Particle distance slot | 2 | 2 | `ParticleSystemInterfaceProxy::getDistanceToCameraSqr` |
| Manual emit slot | 10 | 10 | `ParticleEmitterActual::emitParticleManually` |
| Manual allowed slot | 8 | 8 | `EmitterRateManualComponent::getNumberOfManualParticlesAllowed` |
| `mMaxNumParticles` offset | 0x3c0 | 0x3c0 | particle capacity |
| View chunks / particle view distance | 0x50 / 0x54 | 0x50 / 0x54 | native radius formula |

`blockFetch`, `replication` and `expansion` AOB constants are shared by the two
builds when their bytes are identical; the far/anchor AOB is separate. Always check a
constant against the profile's exact library before sharing it.

Two ABI assumptions are stable but should be rechecked on a new build:

- `BlockSource::fetchEntities` returns actor count in `x0` and a data pointer in `x1`;
- the chunk-offset expansion returns `std::vector<ChunkPos>` via sret, with
  `WeakEntityRef` stride 0x18 and `ChunkPos` size 8.

## 2. Profile gate (fail closed)

Every profile has a unique `anchorAob`. Runtime first resolves the anchor and only
uses a profile when it matches; an unmatched build installs no hooks. The manifest keeps
`minecraft_versions: ["1.26.*"]`; the anchor is the actual build check. Logs include
`profile '<name>' anchor=0x...` and every resolved hook address. If one AOB fails, only
that feature is disabled.

## 3. Adding a new Android build

1. Extract `lib/arm64-v8a/libminecraftpe.so` and confirm its version with
   `tools/versionsearch.js`.
2. Use the matching LeviLamina `src-client` headers as the first candidate for vtable
   order. Do not copy MSVC member offsets; Android uses libc++.
3. Disassemble and verify the slots:
   - `queueRenderEntities`: reads `min(72, fog)`, camera target, and calls actor fetch;
   - `renderBlockEntities`: reads the two render queue offsets;
   - `fetchEntities`: called with `x1=0,w3=0,w4=0` through BlockSource vtable slot 29;
   - block predicate: `[vtable+0x30]` with a camera Vec3 argument;
   - `Level::addParticle`: slot 254 is a two-instruction thunk (`ldr x0,[x0,#disp]`
     followed by `b body`); follow it and hook the body, which takes `isGlobal` in
     `w6` and calls the particle interface's distance (0x10), view-chunks (0x18),
     particle-view-distance (0x20) and instance (0x28) methods. Slot 2 is
     `Level::initialize` and must not be hooked;
   - particle emitters: verify `emitParticleManually` takes two Vec3 pointers and a
     float, `getNumberOfManualParticlesAllowed` ends in the configured native count, and
     `setMaxNumParticles` writes the uint64 at offset 0x3c0.
4. Disassemble for member offsets: `updateViewArea` writes camera pos/target; the base
   queue reads fog end and passes the temp list; `updateFarChunksDistance` writes far
   distance; particle getters read 0x50 and 0x54.
5. Take AOBs: `node tools/sigcheck.js <lib> <function-entry-vaddr> 48`, require
   `hits 1`. Only entry signatures are accepted.
6. Host replication: find `getSortedPositionsFromClientOffsets` in the Level vtable
   (26.60 slot 264, its thunk loads the `ChunkTickOffsetManager` at `x0+0x610` and
   branches to the offset-expansion function). Scan for the Level vtable caller whose
   `ldr ..., #0x840` is followed by `blr` and whose body walks 0x18-byte
   `WeakEntityRef` entries. If static confirmation is not possible, build with
   `diagnose_replication: true`, enter a world, and use the logged expansion caller
   address minus the library load base.
7. Add a new `Profile` entry (newest first) and run `tools/verify-sigs.js`.
8. Record the evidence in `docs/research.md` or this file.

## 4. Acceptance checklist

- Log has `profile '<version>' anchor=0x...`, each `hook target ... entry=true` and
  `camera=... target=(x,y,z)` matching the player position.
- Block entities: a chest at +Z 200 appears or disappears with
  `block_entity_range`; the predicate log shows it was accepted.
- Terrain detail: compare far leaves/glass at 0 versus 256.
- Hosting/single-player: a cow at 100-150 blocks follows `entity_range`; log has
  `host replication expanded`.
- Particles: `particle_range` 512 versus vanilla changes distance-gated particles and
  the log shows both particle resolution addresses. `particle_capacity` 16384 versus
  vanilla changes the manual emitter cap without an immediate eviction.
- Unknown game build: no hook installation logs, game runs normally.

## 5. Android build dependency layout

```
android/third_party/preloader/include/pl/...       preloader-android SDK headers
android/third_party/preloader/lib/arm64-v8a/libpreloader.so  import library (not committed)
android/third_party/fmt/include/fmt/...            fmt 11.2.0 headers
android/third_party/nlohmann/include/nlohmann/...  nlohmann/json 3.12.0 headers
```

The preloader import library is extracted from the `lib/arm64-v8a/libpreloader.so` entry
of the installed LeviLauncher APK. The headers come from the open-source
`preloader-android`, fmt and nlohmann/json projects.

# URDE Mobile (LeviLauncher Android native mod)

A native pre-loader mod for **LeviLauncher Android** (`preload-native`, arm64-v8a)
that brings the far-distance rendering features of
[URDE | UtilityRenderDistanceExpansion](https://github.com/MRUIAW/UtilityRenderDistanceExpansion)
to Minecraft Bedrock on Android.

This is a separate implementation, not a cross-compile of the desktop mod. The desktop
build uses LeviLamina and named `bedrock_runtime_data` symbols; Android has neither.
The mobile port keeps the URDE distance algorithms and hook design, but resolves
functions with RTTI vtables, AOB signatures and member offsets measured from the
supplied Android `libminecraftpe.so`.

## Supported builds

| Game build | Status | Profile |
|---|---|---|
| Android 1.26.60.04 | supported | anchor + measured vtable/AOB offsets |
| Android 1.26.51.01 | supported | separate profile for the older build |

An unknown game build installs nothing and keeps vanilla behavior. Version 1.1.0 is
the first unified tree: the same source builds the 26.51 and 26.60 profiles.

## Features

Settings are in the URDE Mod Menu page and are persisted to
`mods/UtilityRenderDistanceExpansion/config/config.json`.

| Key | Default | What it does |
|---|---:|---|
| `enabled` | true | Master switch. |
| `entity_range` | 128 | Widens the entity query cube used by the actor queue. |
| `block_entity_range` | 128 | Widens the block-entity collector query. |
| `terrain_detail` | 128 | Raises the far-chunk detail threshold after the native fog calculation. |
| `replication_margin` | 16 | Host side only: expands the local actor replication disk. |
| `update_interval` | 1 | Host side distant-actor update interval (0 = native). |
| `entity_shape` | square | Entity query shape (circle currently acts as square). |
| `particle_range` | 512 | Widens the `Level::addParticle` distance gate (0 = vanilla). |
| `particle_capacity` | 16384 | Raises manual particle emitter caps without eviction (0 = vanilla). |
| `hook_actors`, `hook_block_entities`, `hook_terrain` | true | Per-hook diagnostic switches. |

The particle settings mirror desktop URDE 1.1.0. The distance hook records the
`isGlobal` argument of `Level::addParticle`, rescales
`ParticleSystemInterfaceProxy::getDistanceToCameraSqr`, and therefore makes the native
check follow `particle_range` (global requests keep `max(particle_range, native)`, as on
desktop). The capacity port hooks `ParticleEmitterActual::emitParticleManually` and
`EmitterRateManualComponent::getNumberOfManualParticlesAllowed` and temporarily raises
`mMaxNumParticles` (offset `0x3c0` in both profiles). Both hooks restore the original
state on return.

## Install

Import `dist/arm64-v8a/UtilityRenderDistanceExpansion.levipack` in LeviLauncher.
For a manual install, copy the `UtilityRenderDistanceExpansion` folder to the instance's
`mods` directory. The native library has the preloader ABI (`PL_REGISTER_MOD`) and is
only built for `arm64-v8a`.

The mod is **client-side**. In single-player and LAN hosting the in-process server
uses the same settings. A remote dedicated server needs the desktop URDE server build
for actor replication; Android does not ship a dedicated server build.

## Logs and testing

The full log is the mod's own file:

```
/sdcard/Android/media/org.levimc.launcher/minecraft/<instance>/mods/UtilityRenderDistanceExpansion/logs/urde.log
```

A new log is opened per launch; files over 512 KB roll to `urde.prev.log`. The
LeviLauncher Logcat overlay only follows the launcher process, so its missing URDE lines
do not mean the mod failed. On a PC use `adb logcat -s URDE`; on the phone use Termux +
`android-tools` if you prefer live output.

What to look for in the log:

```
URDE : URDE mobile 1.1.0 loading; ...
URDE : config: entity_range=... particle_range=512 particle_capacity=16384 ...
URDE : resolve ... addParticle=... particleDistance=... emitParticleManually=... manualAllowed=...
URDE : client range hooks installed (... particle=true)
URDE : actor collector widened: ...
URDE : block-entity collector widened: ...
```

Smoke checks:

1. Open the Mod Menu, change a value and reopen the menu: the value must persist.
2. Compare `terrain_detail` 0 / 128 / 512 while looking at distant leaves or glass.
3. In creative flat worlds, place a chest at +Z 200, then compare
   `block_entity_range` 256 and 64.
4. Summon a cow at +Z 150 and compare `entity_range` 128 and 64 (single-player host);
   check the host-replication log line.
5. Compare `particle_range` 512 and vanilla on a distance-gated particle effect. Keep
   `particle_capacity` at 16384 for the default; lower it only for a quick A/B check.

If a hook causes trouble, first save the log, then turn off the matching
`hook_terrain` / `hook_block_entities` / `hook_actors` switch in the config. Those are
diagnostic switches; the unknown-build fallback logs the failed resolution and installs
nothing.

## Build

```powershell
# Android NDK r27c; the script defaults to <workspace>/_dl/ndk/android-ndk-r27c
.\build.ps1 -Ndk <NDK path> -Clean
# Output: dist/arm64-v8a/UtilityRenderDistanceExpansion.levipack
```

The build uses the NDK clang++ directly and links against the preloader import library.
The needed open-source header dependencies (`preloader-android`, fmt 11.2.0,
nlohmann/json 3.12.0) and the preloader import library are normally in `third_party/`.
For a fresh checkout, use your installed LeviLauncher APK for `lib/arm64-v8a/libpreloader.so`
and take the headers from the upstream projects; see `docs/versioning.md` for the required
layout. The binary is intentionally not committed: extract it to
`third_party/preloader/lib/arm64-v8a/libpreloader.so` (from the LeviLauncher APK entry of
the same name). CMake is only needed for packaging (or use `-NoPackage` for a compile
check).

## Layout

```
src/config      settings, validation, particle range/capacity math
src/game        version profiles: RTTI type names, vtable slots, AOB, member offsets
src/hooks       actor / block-entity / terrain / host-replication / particle hooks
src/ui          Mod Menu registration
tools           offline ELF, RTTI-vtable and signature analysis helpers
docs            reverse-engineering notes and version calibration checklist
```

See `docs/research.md` for the measured vtable slots and offsets and
`docs/versioning.md` for the procedure and acceptance checklist for a new game build.

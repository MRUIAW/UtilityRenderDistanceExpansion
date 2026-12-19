# Bundled Android build headers

| Directory | Origin | Version |
|---|---|---|
| `preloader/include` | https://github.com/LiteLDev/preloader-android (`include/`) | main branch, Preloader SDK 0.2.2 |
| `fmt/include` | https://github.com/fmtlib/fmt | 11.2.0, MIT (`fmt/LICENSE`) |
| `nlohmann/include` | https://github.com/nlohmann/json | 3.12.0, MIT (`nlohmann/LICENSE.MIT`) |

The preloader import library is **not** in this tree. Extract
`lib/arm64-v8a/libpreloader.so` from your installed LeviLauncher APK into
`preloader/lib/arm64-v8a/libpreloader.so` before building. See
`../docs/versioning.md` for the dependency layout.

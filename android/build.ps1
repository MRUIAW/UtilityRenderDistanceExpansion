param(
    [string]$Ndk = "",
    [string]$CMake = "",
    [ValidateSet("arm64-v8a", "armeabi-v7a")]
    [string]$Abi = "arm64-v8a",
    [string]$Api = "28",
    [switch]$Clean,
    [switch]$NoPackage
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$workspaceRoot = Split-Path -Parent $root
if (-not $Ndk) { $Ndk = Join-Path $workspaceRoot "_dl\ndk\android-ndk-r27c" }
$third = Join-Path $root "third_party"
$buildRoot = Join-Path $root "build\$Abi"
$distRoot = Join-Path $root "dist\$Abi"

$target = if ($Abi -eq "arm64-v8a") { "aarch64-linux-android$Api" } else { "armv7a-linux-androideabi$Api" }
$llvmBin = Join-Path $Ndk "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clangxx = Join-Path $llvmBin "clang++.exe"
$strip = Join-Path $llvmBin "llvm-strip.exe"
if (-not (Test-Path $clangxx)) { throw "NDK clang++ not found: $clangxx" }

if ($Clean -and (Test-Path $buildRoot)) { Remove-Item -Recurse -Force $buildRoot }
New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null

$sources = @(Get-ChildItem (Join-Path $root "src") -Recurse -Filter *.cpp | ForEach-Object { $_.FullName })
if ($sources.Count -eq 0) { throw "No sources found" }

$out = Join-Path $buildRoot "liburde.so"
$args = @(
    "--target=$target"
    "-std=c++20"
    "-O2"
    "-DNDEBUG"
    "-DFMT_HEADER_ONLY"
    "-fPIC"
    "-shared"
    "-fvisibility=hidden"
    "-fvisibility-inlines-hidden"
    "-I$(Join-Path $third 'preloader\include')"
    "-I$(Join-Path $third 'fmt\include')"
    "-I$(Join-Path $third 'nlohmann\include')"
    "-I$(Join-Path $root 'src')"
)
$args += $sources
$args += @(
    "-o", $out
    "-Wl,-z,max-page-size=16384"
    "-Wl,--no-as-needed"
    (Join-Path $third "preloader\lib\$Abi\libpreloader.so")
    "-Wl,--unresolved-symbols=ignore-all"
    "-llog"
)

Write-Host "Compiling $($sources.Count) source(s) for $Abi ..."
& $clangxx @args
if ($LASTEXITCODE -ne 0) { throw "Compilation failed ($LASTEXITCODE)" }

if (Test-Path $strip) { & $strip --strip-unneeded $out }
Write-Host "Built: $out"

if ($NoPackage) { return }

$modId = "UtilityRenderDistanceExpansion"
$pkg = Join-Path $distRoot $modId
if (Test-Path $pkg) { Remove-Item -Recurse -Force $pkg }
New-Item -ItemType Directory -Force -Path (Join-Path $pkg "config") | Out-Null

Copy-Item $out (Join-Path $pkg "liburde.so")
Copy-Item (Join-Path $root "manifest.json") (Join-Path $pkg "manifest.json")
foreach ($name in @("config.json", "config.schema.json")) {
    $src = Join-Path $root "config\$name"
    if (Test-Path $src) { Copy-Item $src (Join-Path $pkg "config\$name") }
}
if (Test-Path (Join-Path $root "assets\icon.png")) { Copy-Item (Join-Path $root "assets\icon.png") (Join-Path $pkg "icon.png") }

$levipack = Join-Path $distRoot "$modId.levipack"
if (Test-Path $levipack) { Remove-Item -Force $levipack }

# Zip with forward-slash entry names (Android importers reject backslashes).
$cmakeExe = $CMake
if (-not $cmakeExe) {
    $cmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmd) { $cmakeExe = $cmd.Source }
}
if (-not $cmakeExe) {
    $candidate = Join-Path $workspaceRoot "_dl\cmake\cmake-3.30.5-windows-x86_64\bin\cmake.exe"
    if (Test-Path $candidate) { $cmakeExe = $candidate }
}
if (-not $cmakeExe) { throw "cmake not found; pass -CMake <path to cmake.exe> (used only for packaging)" }
$previousLocation = Get-Location
Push-Location $distRoot
try {
    & $cmakeExe -E tar cf $levipack --format=zip $modId
    if ($LASTEXITCODE -ne 0) { throw "Packaging failed ($LASTEXITCODE)" }
} finally {
    Pop-Location
}
Write-Host "Packaged: $levipack"

add_rules("mode.debug", "mode.release")

-- Single version constant; keep lip.toml in sync.
local urde_version = "1.1.0"
set_version(urde_version)

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

option("target_type")
    set_default("server")
    set_showmenu(true)
    set_values("server", "client")
option_end()

option("ll_version")
    set_default("26.60.9")
    set_showmenu(true)
    set_values("26.60.9", "26.51.9")
    set_description("LeviLamina / game version to build against")
option_end()

-- add_requires("levilamina x.x.x") for a specific version
-- add_requires("levilamina develop") to use develop version
-- please note that you should add bdslibrary yourself if using dev version
local ll_version = os.getenv("URDE_LL_VERSION") or get_config("ll_version") or "26.60.9"
print("URDE: ll_version=" .. ll_version)
add_requires("levilamina " .. ll_version, {configs = {target_type = get_config("target_type") or "server"}})

add_requires("levibuildscript")
add_requires("nlohmann_json v3.12.0")

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

target("UtilityRenderDistanceExpansion")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = urde_version})
    -- modpacker always writes bin/<name>; keep the server and client packages apart.
    after_build(function (target)
        import("core.project.config")
        local packed = path.join(os.projectdir(), "bin", target:name())
        local dest = path.join(os.projectdir(), "bin", config.get("target_type"), target:name())
        if os.isdir(packed) then
            os.tryrm(dest)
            os.mkdir(path.directory(dest))
            os.mv(packed, dest)
            cprint("${bright green}[urde]: ${reset}package moved to " .. dest)
        end
    end)
    if is_plat("windows") then
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
        set_exceptions("none") -- To avoid conflicts with /EHa.
        add_cxflags( "/EHa", "/utf-8", "/W4", "/w44265", "/w44289", "/w44296", "/w45263", "/w44738", "/w45204")
        add_cxflags(
            "/EHs",
            "-Wno-microsoft-cast",
            "-Wno-invalid-offsetof",
            "-Wno-c++2b-extensions",
            "-Wno-microsoft-include",
            "-Wno-overloaded-virtual",
            "-Wno-ignored-qualifiers",
            "-Wno-missing-field-initializers",
            "-Wno-potentially-evaluated-expression",
            "-Wno-pragma-system-header-outside-header",
            {tools = {"clang_cl"}}
        )
        set_toolchains("clang-cl")
    end
    add_packages("levilamina")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    if ll_version == "26.51.9" then
        add_defines("URDE_LL_2651")
    end
    add_headerfiles("src/**.h")
    add_files("src/**.cpp")
    add_includedirs("src")
    if is_config("target_type", "server") then
        add_defines("URDE_SERVER")
        add_includedirs("src-server")
        add_files("src-server/**.cpp")
    else
        add_defines("URDE_CLIENT")
        add_includedirs("src-client")
        add_files("src-client/**.cpp")
    end

-- Tiny game-independent checks; not part of the default mod/package build.
target("urde-checks")
    set_default(false)
    set_kind("binary")
    set_languages("c++20")
    set_toolchains("clang-cl")
    add_cxflags("/EHsc", "/utf-8", "/UNDEBUG")
    add_includedirs("src", "src-client")
    add_packages("nlohmann_json")
    add_defines("NOMINMAX", "UNICODE")
    add_files("tests/RangeChecks.cpp", "src/range/Config.cpp")

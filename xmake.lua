-- ChatHeads (LeviLamina client native mod) + standalone core tests.
--
-- Targets:
--  * chatheads_core:  pure C++20 logic (skin face extraction, sender matching). No LeviLamina.
--  * chatheads_tests: standalone unit test suite (`xmake run chatheads_tests`).
--  * ChatHeads:       LeviLamina 26.60.8 client mod DLL exporting the ChatHeads C API.
set_xmakever("3.0.0")
add_rules("mode.release", "mode.debug")

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

option("with_mod")
    set_default(true)
    set_showmenu(true)
    set_description("Build the LeviLamina client mod DLL")
option_end()

if has_config("with_mod") then
    add_requires("levilamina 26.60.8", {configs = {target_type = "client"}})
    add_requires("levibuildscript")
end

target("chatheads_core")
    set_kind("static")
    set_languages("c++20")
    add_files("src/core/*.cpp")
    add_includedirs("src", "include", {public = true})
    if is_plat("windows") then
        set_runtimes("MD")
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
        add_cxflags("/utf-8")
    end

target("chatheads_tests")
    set_kind("binary")
    set_languages("c++20")
    set_default(true)
    add_files("tests/test_chatheads.cpp")
    add_deps("chatheads_core")
    if is_plat("windows") then
        set_runtimes("MD")
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
        add_cxflags("/utf-8")
    end

if has_config("with_mod") then
target("ChatHeads")
    set_kind("shared")
    set_languages("c++20")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {
        modName = "ChatHeads",
        modFile = "ChatHeads.dll",
        modVersion = "1.0.0",
        modPlatform = "client"
    })
    add_files("src/core/*.cpp", "src/mod/*.cpp")
    add_includedirs("src", "include")
    add_packages("levilamina")
    add_defines("CHATHEADS_EXPORTS")
    set_symbols("debug")
    if is_plat("windows") then
        set_toolchains("clang-cl")
        set_runtimes("MD")
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1", "LL_PLAT_C")
        add_cxflags("/utf-8")
        add_shflags("/PDBALTPATH:%_PDB%", {force = true})
    end
end

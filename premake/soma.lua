-- Soma game executable project. Asset staging lives in deploy.sh.
local SOMA = ROOT .. "/soma"

-- Short git hash used for SOMA_TAG.
local git_tag = os.outputof('git -C "' .. ROOT .. '" log -1 --format=%h') or "unknown"
git_tag = git_tag:gsub("%s+", "")
if git_tag == "" then git_tag = "unknown" end
local build_version = _OPTIONS["build-version"] or "V0000"

project "Soma"
    language "C++"
    set_output("runtime")
    filter "system:windows"
        kind "WindowedApp"
    filter "system:not windows"
        kind "ConsoleApp"
    filter {}

    files { SOMA .. "/src/game/*.cpp", SOMA .. "/src/game/*.h" }

    includedirs {
        ROOT .. "/HPL2/core/include",
        SOMA .. "/slang",
        SOMA .. "/glsl",
        ANGELSCRIPT_INCLUDE,
        ANGELSCRIPT_ADDON_INCLUDE,
        DEPS_EXTERN .. "/tinyxml2",
    }
    generated_includes()
    deps_public_includes()   -- ogg/vorbis/stb/Newton/OALWrapper public headers
    vulkan_includes()
    mathlib_use()

    defines {
        "USERDIR_RESOURCES",
        "USE_GAMEPAD",
        'SOMA_VERSION="' .. build_version .. '"',
        'SOMA_TAG="' .. git_tag .. '"',
    }

    -- Tracy zones in game code. Defines must match HPL2's (premake/hpl2.lua),
    -- which compiles TracyClient.cpp.
    includedirs { DEPS_EXTERN .. "/tracy/public" }
    if _OPTIONS["with-tracy"] == "yes" then
        defines { "TRACY_ENABLE", "TRACY_ON_DEMAND" }
    end

    link_engine()      -- HPL2 + full dependency set (no transitive propagation in premake)

    -- Per-shader Slang -> SPIR-V build rules next to the executable (incremental,
    -- no python).
    -- macOS builds only the Metal backend (slang_metal_prebuild below), so
    -- SPIR-V is never loaded there; skipping it also avoids the NRD shader
    -- config that only NRD's CMake generates.
    if os.target() ~= "macosx" then slang_prebuild() end
    if os.target() == "windows" and _OPTIONS["with-d3d12"] == "yes" then
        defines { "DEVICE_SUPPORT_D3D12" }
        slang_dxil_production_prebuild()
    end
    if os.target() == "macosx" then slang_metal_prebuild() end

    -- RPATH so the colocated SDL3/OpenAL shared libs in ./libs are found.
    filter "system:linux"
        defines { "LINUX" }
        buildoptions { "-Wno-switch", "-Wno-undefined-var-template", "-Wno-extern-c-compat" }
        linkoptions { "-Wl,-rpath,'$$ORIGIN/libs'", "-Wl,-rpath,'$$ORIGIN'" }
        linkgroups "On"
    filter { "system:linux", "configurations:Release" }
        buildoptions { "-fno-strict-aliasing" }
    filter {}

-- macOS: SOMA's FMOD Ex event runtime ships for x86_64 only (the game's
-- Soma.app/Contents/Frameworks). This helper, built x86_64 and run by
-- Rosetta, loads it from ./libs and plays the events the arm64 game forwards
-- (soma/src/fmodhost/FmodHostProtocol.h).
if os.target() == "macosx" then
project "SomaFmodHost"
    language "C++"
    kind "ConsoleApp"
    set_output("runtime")
    files { SOMA .. "/src/fmodhost/*.cpp", SOMA .. "/src/fmodhost/*.h" }
    architecture "x86_64"
    removebuildoptions { "-arch arm64" }
    removelinkoptions { "-arch arm64" }
    buildoptions { "-arch x86_64" }
    linkoptions { "-arch x86_64", "-Wl,-rpath,@executable_path/libs" }
    links { "AudioUnit.framework", "AudioToolbox.framework", "CoreServices.framework" }
    buildoptions { "-Wno-deprecated-declarations" }
end

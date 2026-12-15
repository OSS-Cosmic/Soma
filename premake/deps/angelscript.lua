-- AngelScript (scripting) -- explicit source list, not a glob.
-- 2.38.0. Retail SOMA shipped 2.28.1, but its game logic is .hps source that
-- this version compiles. Local patch: as_string.cpp asCString::Format (marked
-- "HPL"). The x64 MSVC assembly callfunc is added (and assembled via MASM)
-- only on VS. Each arm64 assembly file assembles to an empty object on other
-- architectures.

ANGELSCRIPT_DIR = DEPS_SOURCES .. "/AngelScript_2.38.0"
ANGELSCRIPT_INCLUDE = ANGELSCRIPT_DIR .. "/include"
-- scriptarray add-on: 2.20+ moved arrays out of the core library. HPL2
-- registers it as the default array type so `T[]` keeps working in scripts.
ANGELSCRIPT_ADDON_INCLUDE = ANGELSCRIPT_DIR .. "/add_on/scriptarray"

local function angelscript_project(name, dir, names)
project(name)
    kind "StaticLib"
    language "C++"
    set_output("static")

    local sd = dir .. "/sources/"
    for _, n in ipairs(names) do files { sd .. n .. ".cpp" } end
    files { dir .. "/add_on/scriptarray/scriptarray.cpp" }
    includedirs { dir .. "/include", dir .. "/add_on/scriptarray" }
    -- array<T>.length as a property (2.28 registered it unconditionally).
    defines { "AS_USE_ACCESSORS=1" }

    filter "system:windows"
        files { sd .. "as_callfunc_x64_msvc_asm.asm" }
    filter "system:macosx"
        files { sd .. "as_callfunc_arm64_xcode.S" }
    filter { "system:linux", "architecture:ARM64" }
        files { sd .. "as_callfunc_arm64_gcc.S" }
    filter { "system:windows", "files:**as_callfunc_x64_msvc_asm.asm" }
        defines { "_M_X64" }
    filter {}
end

angelscript_project("AngelScript", ANGELSCRIPT_DIR, {
    "as_atomic", "as_builder", "as_bytecode",
    "as_callfunc_arm", "as_callfunc_arm64", "as_callfunc_e2k", "as_callfunc_mips",
    "as_callfunc_ppc_64", "as_callfunc_ppc", "as_callfunc_riscv64", "as_callfunc_sh4",
    "as_callfunc_x64_gcc", "as_callfunc_x64_mingw", "as_callfunc_x64_msvc",
    "as_callfunc_x86", "as_callfunc_xenon",
    "as_callfunc", "as_compiler", "as_configgroup", "as_context",
    "as_datatype", "as_gc", "as_generic", "as_globalproperty", "as_memory",
    "as_module", "as_objecttype", "as_outputbuffer", "as_parser",
    "as_restore", "as_scriptcode", "as_scriptengine", "as_scriptfunction",
    "as_scriptnode", "as_scriptobject", "as_string_util", "as_string",
    "as_thread", "as_tokenizer", "as_typeinfo", "as_variablescope",
})

-- OALWrapper -- wraps OpenAL + ogg/vorbis + SDL3 (threads/mutexes).
project "OALWrapper"
    kind "StaticLib"
    language "C++"
    set_output("static")

    files { DEPS_SOURCES .. "/OpenAL/*.cpp" }
    filter "system:windows"
        defines { "AL_LIBTYPE_STATIC" }
    filter {}
    includedirs {
        CONFIG_DIR .. "/common",            -- generated <ogg/config_types.h>
        DEPS_EXTERN .. "/ogg/include",      -- <ogg/*.h>
        DEPS_EXTERN .. "/vorbis/include",   -- <vorbis/*.h>
        DEPS_SOURCES .. "/OpenAL",          -- sources + public "OpenAL/OAL_*.h"
        DEPS_SOURCES .. "/freealut",        -- <AL/EFX-Util.h>, <AL/xram.h>, <AL/alut.h>
        ROOT .. "/HPL2/core/include",
    }
    links { "ogg", "vorbisfile", "vorbis", "freealut" }

    -- SDL3 + OpenAL headers/links (built via HPL2/extern/SDL/CMakeLists.txt and
    -- HPL2/extern/openal-soft/CMakeLists.txt).
    link_sdl3()
    link_openal()

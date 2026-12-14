// ALTERED SOURCE VERSION of the AngelScript 2.28.1 scriptstdstring add-on:
// registers std::string under SOMA's (HPL3) type name `tString` instead of
// `string`. The engine's script functions use `tString` (Amnesia-era
// declarations written with `string` are rewritten by
// cLowLevelSystemSDL::AddScriptFunc).
//
// Script std::string
//
// This function registers the std::string type with AngelScript to be used as the default string type.
//
// The string type is registered as a value type, thus may have performance issues if a lot of 
// string operations are performed in the script. However, for relatively few operations, this should
// not cause any problem for most applications.
//

#ifndef SCRIPTTSTRING_H
#define SCRIPTTSTRING_H

#ifndef ANGELSCRIPT_H 
// Avoid having to inform include path if header is already include before
#include <angelscript.h>
#endif

#include <string>

//---------------------------
// Compilation settings
//

// The use of the string pool can improve performance quite drastically
// for scripts that work with a lot of literal string constants. 
//
//  1 = on
//  0 = off

#ifndef AS_USE_STRINGPOOL
#define AS_USE_STRINGPOOL 1
#endif

// Sometimes it may be desired to use the same method names as used by C++ STL.
// This may for example reduce time when converting code from script to C++ or
// back.
//
//  0 = off
//  1 = on

#ifndef AS_USE_STLNAMES
#define AS_USE_STLNAMES 0
#endif

BEGIN_AS_NAMESPACE

void RegisterScriptTString(asIScriptEngine *engine);

END_AS_NAMESPACE

#endif

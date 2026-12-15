# AngelScript 2.38.0 (vendored)

Official SDK from angelcode.com: `sdk/angelscript/include`, `sdk/angelscript/source`
(kept as `sources/`) and `sdk/add_on/scriptarray`.

Retail SOMA shipped AngelScript 2.28.1. Its game logic is `.hps` source compiled at
load, and those scripts are never modified. Instead, the engine property
`asEP_HPL_LEGACY_COMPAT` (set by `cLowLevelSystemSDL`) restores the 2.28 rules they
rely on. Every local change is marked `HPL:` in the source.

## Local patches

- `include/angelscript.h`, `sources/as_scriptengine.{h,cpp}`: `asEP_HPL_LEGACY_COMPAT`
  (default off).
- `sources/as_compiler.cpp`, with compat on:
  - A non-assignable expression passed to `&out` (a constant, a temporary, or a
    default such as `&out a = T()`) is evaluated and its output discarded.
  - `cond ? null : obj` becomes a handle expression when the type supports handles.
  - A const value may be passed to `&inout`; the callee changes a copy.
  - A call `obj.name()` resolves to the method when `name` is also a property
    accessor (`array<T>::length()` next to the `length` property).
- `sources/as_builder.cpp`, with compat on: a method may share a name with a
  virtual property.
- `sources/as_string.cpp`: `asCString::Format` measures with a copied `va_list`.
  Upstream reuses a consumed `va_list`, which is undefined on x86-64 Linux.

## Build configuration

- `premake/deps/angelscript.lua` defines `AS_USE_ACCESSORS=1`, so the array add-on
  registers the `length` property. `hpl::script::RegisterArrayType`
  (`HPL2/core/sources/impl/ScriptRegistrar.cpp`) adds the `length()` method too.

## Updating

Copy the new SDK folders over these, then reapply the `HPL:` patches above.

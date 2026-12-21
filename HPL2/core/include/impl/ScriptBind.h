#pragma once
// Generic-calling-convention binding helpers for AngelScript.
//
// Every hand-written function is bound through asCALL_GENERIC so no
// native ABI details (by-value structs with copy constructors, arm64 HFAs)
// matter. Usage:
//
//   float Abs(float x) { return std::fabs(x); }
//   RegFunc("float cMath_Abs(float afX)", &Gen<&Abs>);
//   float Len(const hpl::cVector3f *v) { return v->Length(); }
//   RegMethod("cVector3f", "float Length() const", &GenObj<&Len>);
//
// Argument mapping (C++ parameter type -> AngelScript argument):
//   arithmetic / enum      -> value (int, float, bool, tID-sized ints ...)
//   T& / const T& / T*     -> reference, by-value object or handle (all are
//                             passed as a pointer on the script stack)
// Return mapping: void, arithmetic, T& (reference), T* (handle), or T by
// value (constructed in the return location).

#include <memory>
#include <angelscript.h>

#include <cstring>
#include <new>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

namespace hpl::script {

// Size of the shared inert object stubs return for engine handles; fields of
// script-only reference types may be laid out inside it.
constexpr size_t kNullObjectSize = 4096;
// Handles to the inert object behave as null in bound functions.
void *NullObject();
bool IsNullObject(const void *p);

namespace detail {

// What a wrapper writes for its return value. CheckReturn compares it with the
// script declaration once per function and logs a mismatch: a C++ return that
// does not match (a reference for a by-value decl, a larger value type) leaves
// the script's return slot unbuilt or writes past it.
enum class RetKind { Void, Reference, Handle, Primitive, Value };
void CheckReturn(asIScriptGeneric *g, RetKind kind, size_t size,
                 const char *cppType);

template <class T> struct Arg {
  static T get(asIScriptGeneric *g, asUINT i) {
    using U = std::remove_cv_t<std::remove_reference_t<T>>;
    if constexpr (std::is_pointer_v<U>) {
      // Handles: the inert object stubs hand out arrives as null.
      void *p = *static_cast<void **>(g->GetAddressOfArg(i));
      return IsNullObject(p) ? nullptr : static_cast<U>(p);
    } else if constexpr (std::is_reference_v<T>) {
      return *static_cast<U *>(*static_cast<void **>(g->GetAddressOfArg(i)));
    } else if constexpr (std::is_arithmetic_v<U> || std::is_enum_v<U>) {
      return *static_cast<U *>(g->GetAddressOfArg(i));
    } else {
      // Object by value: asCGeneric::GetAddressOfArg already dereferences the
      // stack slot and returns the object's address.
      return *static_cast<U *>(g->GetAddressOfArg(i));
    }
  }
};

template <class R> constexpr RetKind KindOf() {
  if constexpr (std::is_void_v<R>)
    return RetKind::Void;
  else if constexpr (std::is_reference_v<R>)
    return RetKind::Reference;
  else if constexpr (std::is_pointer_v<R>)
    return RetKind::Handle;
  else if constexpr (std::is_arithmetic_v<R> || std::is_enum_v<R>)
    return RetKind::Primitive;
  else
    return RetKind::Value;
}
template <class R> constexpr size_t SizeOf() {
  if constexpr (std::is_void_v<R>)
    return 0;
  else
    return sizeof(std::remove_reference_t<R>);
}

template <class R> struct Ret {
  template <class F> static void set(asIScriptGeneric *g, F &&f) {
    CheckReturn(g, KindOf<R>(), SizeOf<R>(), __PRETTY_FUNCTION__);
    if constexpr (std::is_void_v<R>) {
      f();
    } else if constexpr (std::is_reference_v<R>) {
      auto &r = f();
      g->SetReturnAddress((void *)&r);
    } else if constexpr (std::is_pointer_v<R>) {
      g->SetReturnObject((void *)f());
    } else if constexpr (std::is_arithmetic_v<R> || std::is_enum_v<R>) {
      R v = f();
      std::memcpy(g->GetAddressOfReturnLocation(), &v, sizeof(R));
    } else {
      new (g->GetAddressOfReturnLocation()) R(f());
    }
  }
};

template <class Sig> struct Traits;
template <class R, class... A> struct Traits<R (*)(A...)> {
  using Ret = R;
  using Args = std::tuple<A...>;
  static constexpr size_t N = sizeof...(A);
};

template <auto F, size_t Offset, class R, class... A, size_t... I>
void CallImpl(asIScriptGeneric *g, std::index_sequence<I...>,
              std::tuple<A...> *, void *self) {
  Ret<R>::set(g, [&]() -> R {
    if constexpr (Offset == 1) {
      using Self = std::tuple_element_t<0, std::tuple<A...>>;
      return F(static_cast<Self>(self),
               Arg<std::tuple_element_t<I + 1, std::tuple<A...>>>::get(
                   g, (asUINT)I)...);
    } else {
      return F(
          Arg<std::tuple_element_t<I, std::tuple<A...>>>::get(g, (asUINT)I)...);
    }
  });
}

// Return value for a method called on the inert object: the call is skipped
// and the script gets a default instead.
void NullHandleReturn(asIScriptGeneric *g);
template <class R> void NullReturn(asIScriptGeneric *g) {
  if constexpr (std::is_void_v<R>) {
  } else if constexpr (std::is_reference_v<R>) {
    using V = std::remove_cv_t<std::remove_reference_t<R>>;
    if constexpr (std::is_default_constructible_v<V> &&
                  !std::is_abstract_v<V>) {
      // Keep only a pointer in static TLS. Large UI fallback objects otherwise
      // exhaust the stack budget of FMOD Ex's Linux streaming threads.
      static thread_local auto storage = std::make_unique<V>();
      V &v = *storage;
      if constexpr (std::is_move_assignable_v<V>)
        v = V{};
      g->SetReturnAddress((void *)&v);
    } else {
      g->SetReturnAddress(NullObject());
    }
  } else if constexpr (std::is_pointer_v<R>) {
    NullHandleReturn(g);
  } else if constexpr (std::is_arithmetic_v<R> || std::is_enum_v<R>) {
    std::memset(g->GetAddressOfReturnLocation(), 0, sizeof(asQWORD));
  } else if constexpr (std::is_default_constructible_v<R>) {
    new (g->GetAddressOfReturnLocation()) R();
  } else {
    std::memset(g->GetAddressOfReturnLocation(), 0, sizeof(R));
  }
}

} // namespace detail

// Global function wrapper.
template <auto F> void Gen(asIScriptGeneric *g) {
  using T = detail::Traits<decltype(F)>;
  detail::CallImpl<F, 0, typename T::Ret>(g, std::make_index_sequence<T::N>{},
                                          (typename T::Args *)nullptr, nullptr);
}

// Method wrapper: F's first parameter is the object pointer.
template <auto F> void GenObj(asIScriptGeneric *g) {
  using T = detail::Traits<decltype(F)>;
  static_assert(T::N >= 1, "GenObj needs the object as first parameter");
  void *self = g->GetObject();
  // Stubbed engine handles hand out the shared inert object. Never run real
  // C++ on it: members past its size would land in unrelated heap memory.
  if (IsNullObject(self)) {
    detail::NullReturn<typename T::Ret>(g);
    return;
  }
  detail::CallImpl<F, 1, typename T::Ret>(g,
                                          std::make_index_sequence<T::N - 1>{},
                                          (typename T::Args *)nullptr, self);
}

// Registration helpers. AngelScript marks the engine unusable after any
// failed registration, so RegisterWithProbe first runs every registration
// against a throwaway probe engine and then skips the ones that failed there.
// All registrations must go through these helpers for that to work. Each
// returns true when the declaration is registered (or already was).
bool RegType(const char *name, int size, asDWORD flags);
bool RegInterface(const char *name);
bool RegInterfaceMethod(const char *type, const char *decl);
bool RegEnum(const char *name);
bool RegEnumValue(const char *type, const char *name, int value);
bool RegFunc(const char *decl, asGENFUNC_t f);
bool RegMethod(const char *type, const char *decl, asGENFUNC_t f);
/** Registers array<T> (scriptarray add-on) plus the length() method SOMA's
 * scripts use. */
void RegisterArrayType(asIScriptEngine *engine);
bool RegBehave(const char *type, asEBehaviours b, const char *decl,
               asGENFUNC_t f);
bool RegProp(const char *type, const char *decl, int offset);
bool RegGlobalProp(const char *decl, void *p);
asIScriptEngine *RegEngine();

// Runs `registerAll` against a throwaway probe engine (array + tString
// add-ons, same language properties), then against `engine`, skipping every
// registration that failed on the probe and global functions that would only
// differ by return type from one already there. Logs counts and skips under
// `tag`. Returns the number of registrations that still failed.
int RegisterWithProbe(asIScriptEngine *engine,
                      void (*registerAll)(asIScriptEngine *), const char *tag);

} // namespace hpl::script

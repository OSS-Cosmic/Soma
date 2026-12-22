#pragma once

// Typed binding builder on top of IReflection (engine/Engine.h).

#include "engine/Engine.h"
#include "impl/ScriptBind.h"

#include <type_traits>

namespace hpl {
namespace script::detail {
// Keep the script-visible receiver even for inherited methods. C++ then
// adjusts the base pointer before dispatching virtual or inherited calls.
template<class T, auto Method, class Signature = decltype(Method)> struct Member;

template<class T, auto Method, class C, class R, class... Args>
struct Member<T, Method, R (C::*)(Args...)> {
  static R Invoke(T *self, Args... args) {
    return (self->*Method)(std::forward<Args>(args)...);
  }
};

template<class T, auto Method, class C, class R, class... Args>
struct Member<T, Method, R (C::*)(Args...) const>
    : Member<T, Method, R (C::*)(Args...)> {};

// Public data members exposed through script getter/setter methods.
template<class T, auto Field, class Signature = decltype(Field)> struct DataMember;

template<class T, auto Field, class C, class R>
struct DataMember<T, Field, R C::*> {
  using Arg = std::conditional_t<std::is_scalar_v<R>, R, const R &>;
  static Arg Get(T *self) { return self->*Field; }
  static void Set(T *self, Arg value) { self->*Field = value; }
};
} // namespace script::detail

// Null owner: the current pass does not bind members, every call is a no-op.
template<class T> class cReflectClass {
public:
  cReflectClass(IReflection &reflection, const char *owner)
      : reflection_(reflection), owner_(owner) {}

  template<auto F> cReflectClass &Method(const char *decl) {
    return Generic(decl, &script::GenObj<&script::detail::Member<T, F>::Invoke>);
  }

  // Getter/setter pair backed by a public field: Getter<&T::mX>("float GetX()").
  template<auto F> cReflectClass &Getter(const char *decl) {
    return Generic(decl, &script::GenObj<&script::detail::DataMember<T, F>::Get>);
  }
  template<auto F> cReflectClass &Setter(const char *decl) {
    return Generic(decl, &script::GenObj<&script::detail::DataMember<T, F>::Set>);
  }

  // Use a typed adapter when script and native representations differ.
  template<auto F> cReflectClass &Adapter(const char *decl) {
    return Generic(decl, &script::GenObj<+F>);
  }

  cReflectClass &Generic(const char *decl, asGENFUNC_t fn) {
    if (owner_) reflection_.RegMethod(owner_, decl, fn);
    return *this;
  }

  cReflectClass &Property(const char *decl, int offset) {
    if (owner_) reflection_.RegProp(owner_, decl, offset);
    return *this;
  }

  cReflectClass &Behaviour(asEBehaviours kind, const char *decl, asGENFUNC_t fn) {
    if (owner_) reflection_.RegBehave(owner_, kind, decl, fn);
    return *this;
  }

  template<class Base> cReflectClass &Cast(const char *base) {
    static_assert(std::is_base_of_v<Base, T>);
    if (!owner_) return *this;
    auto up = &script::GenObj<&Up<Base>>;
    auto down = &script::GenObj<&Down<Base>>;
    const std::string b(base), d(owner_);
    reflection_.RegMethod(owner_, (b + "@ opImplCast()").c_str(), up);
    reflection_.RegMethod(owner_, ("const " + b + "@ opImplCast() const").c_str(), up);
    reflection_.RegMethod(base, (d + "@ opCast()").c_str(), down);
    reflection_.RegMethod(base, ("const " + d + "@ opCast() const").c_str(), down);
    return *this;
  }

private:
  template<class Base> static Base *Up(T *p) { return p; }
  template<class Base> static T *Down(Base *p) {
    if constexpr (std::is_polymorphic_v<Base>) return dynamic_cast<T *>(p);
    else return static_cast<T *>(p);
  }
  IReflection &reflection_;
  const char *owner_;
};

class cReflectEnum {
public:
  cReflectEnum(IReflection &reflection, const char *name)
      : reflection_(reflection), name_(name) {}
  cReflectEnum &Value(const char *name, int value) {
    if (name_) reflection_.RegEnumValue(name_, name, value);
    return *this;
  }
private:
  IReflection &reflection_;
  const char *name_;
};

template<class T> cReflectClass<T> IReflection::Class(const char *name, unsigned int flags) {
  if (mPass == Pass::Declare)
    RegType(name, (flags & asOBJ_VALUE) ? sizeof(T) : 0, flags);
  return Existing<T>(name);
}

template<class T> cReflectClass<T> IReflection::Class(const char *name) {
  return Class<T>(name, asOBJ_REF | asOBJ_NOCOUNT);
}

template<class T> cReflectClass<T> IReflection::Existing(const char *name) {
  return cReflectClass<T>(*this, mPass == Pass::Bind ? name : nullptr);
}

template<auto F> void IReflection::Function(const char *decl) {
  if (mPass == Pass::Bind) RegFunc(decl, &script::Gen<+F>);
}

inline cReflectEnum IReflection::Enum(const char *name) {
  if (mPass == Pass::Declare) RegEnum(name);
  return cReflectEnum(*this, mPass == Pass::Bind ? name : nullptr);
}

// Per-system entry points (<system>/<System>Reflect.cpp), and all of them.
void ReflectAi(IReflection &reflection);
void ReflectInput(IReflection &reflection);
void ReflectScene(IReflection &reflection);
void ReflectGraphics(IReflection &reflection);
void ReflectMath(IReflection &reflection);
void ReflectResources(IReflection &reflection);
void ReflectGui(IReflection &reflection);
void ReflectSound(IReflection &reflection);
void ReflectSystem(IReflection &reflection);
void ReflectPhysics(IReflection &reflection);
void ReflectEngine(IReflection &reflection);
} // namespace hpl

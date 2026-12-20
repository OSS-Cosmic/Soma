#pragma once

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

// One context per pass inside RegisterWithProbe. No static registration or
// retained engine pointers, so the probe and live engine see the same API.
class ReflectContext {
public:
  enum class Pass { Declare, Bind };
  explicit ReflectContext(Pass pass) : pass_(pass) {}

  template<class T> class ClassBinding {
  public:
    explicit ClassBinding(const char *owner) : owner_(owner) {}

    template<auto F> ClassBinding &Method(const char *decl) {
      return Generic(decl, &script::GenObj<&script::detail::Member<T, F>::Invoke>);
    }

    // Getter/setter pair backed by a public field: Getter<&T::mX>("float GetX()").
    template<auto F> ClassBinding &Getter(const char *decl) {
      return Generic(decl, &script::GenObj<&script::detail::DataMember<T, F>::Get>);
    }
    template<auto F> ClassBinding &Setter(const char *decl) {
      return Generic(decl, &script::GenObj<&script::detail::DataMember<T, F>::Set>);
    }

    // Use a typed adapter when script and native representations differ.
    template<auto F> ClassBinding &Adapter(const char *decl) {
      return Generic(decl, &script::GenObj<+F>);
    }

    ClassBinding &Generic(const char *decl, asGENFUNC_t fn) {
      if (owner_) script::RegMethod(owner_, decl, fn);
      return *this;
    }

    ClassBinding &Property(const char *decl, int offset) {
      if (owner_) script::RegProp(owner_, decl, offset);
      return *this;
    }

    ClassBinding &Behaviour(asEBehaviours kind, const char *decl, asGENFUNC_t fn) {
      if (owner_) script::RegBehave(owner_, kind, decl, fn);
      return *this;
    }

    template<class Base> ClassBinding &Cast(const char *base) {
      static_assert(std::is_base_of_v<Base, T>);
      if (!owner_) return *this;
      auto up = &script::GenObj<&Up<Base>>;
      auto down = &script::GenObj<&Down<Base>>;
      const std::string b(base), d(owner_);
      script::RegMethod(owner_, (b + "@ opImplCast()").c_str(), up);
      script::RegMethod(owner_, ("const " + b + "@ opImplCast() const").c_str(), up);
      script::RegMethod(base, (d + "@ opCast()").c_str(), down);
      script::RegMethod(base, ("const " + d + "@ opCast() const").c_str(), down);
      return *this;
    }

  private:
    template<class Base> static Base *Up(T *p) { return p; }
    template<class Base> static T *Down(Base *p) {
      if constexpr (std::is_polymorphic_v<Base>) return dynamic_cast<T *>(p);
      else return static_cast<T *>(p);
    }
    const char *owner_;
  };

  template<class T> ClassBinding<T> Class(const char *name, asDWORD flags = asOBJ_REF | asOBJ_NOCOUNT) {
    if (pass_ == Pass::Declare)
      script::RegType(name, (flags & asOBJ_VALUE) ? sizeof(T) : 0, flags);
    return Existing<T>(name);
  }

  // Math and script-owned data types already have construction and lifetime
  // policies in the value-type registrar.
  template<class T> ClassBinding<T> Existing(const char *name) {
    return ClassBinding<T>(pass_ == Pass::Bind ? name : nullptr);
  }

  template<auto F> void Function(const char *decl) {
    if (pass_ == Pass::Bind) script::RegFunc(decl, &script::Gen<+F>);
  }

  class EnumBinding {
  public:
    explicit EnumBinding(const char *name) : name_(name) {}
    EnumBinding &Value(const char *name, int value) {
      if (name_) script::RegEnumValue(name_, name, value);
      return *this;
    }
  private:
    const char *name_;
  };

  EnumBinding Enum(const char *name) {
    if (pass_ == Pass::Declare) script::RegEnum(name);
    return EnumBinding(pass_ == Pass::Bind ? name : nullptr);
  }

private:
  Pass pass_;
};

void ReflectEngine(ReflectContext& context);
} // namespace hpl

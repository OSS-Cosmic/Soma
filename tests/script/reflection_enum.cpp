#include "engine/Engine.h"

#define RegEnumValue RegEnumValueA
#include "impl/Reflection.h"
#undef RegEnumValue

#include "utest.h"

namespace {
class TestReflection : public hpl::IReflection {
public:
  bool RegType(const char *, int, unsigned int) override { return true; }
  bool RegInterface(const char *) override { return true; }
  bool RegInterfaceMethod(const char *, const char *) override { return true; }
  bool RegEnum(const char *) override { return true; }
  bool RegEnumEntry(const char *type, const char *name, int value) override {
    enumType = type;
    enumName = name;
    enumValue = value;
    return true;
  }
  bool RegFunc(const char *, hpl::tReflectFunc) override { return true; }
  bool RegMethod(const char *, const char *, hpl::tReflectFunc) override {
    return true;
  }
  bool RegBehave(const char *, int, const char *, hpl::tReflectFunc) override {
    return true;
  }
  bool RegProp(const char *, const char *, int) override { return true; }
  bool RegGlobalProp(const char *, void *) override { return true; }
  asIScriptEngine *GetScriptEngine() override { return nullptr; }
  int Register(void (*)(hpl::IReflection &), const char *) override { return 0; }

  const char *enumType = nullptr;
  const char *enumName = nullptr;
  int enumValue = 0;
};
} // namespace

UTEST(ReflectionEnum, RegistersEntryWithWindowsRegistryMacroDefined) {
  TestReflection reflection;
  reflection.SetPass(hpl::IReflection::Pass::Bind);
  reflection.Enum("Mode").Value("Active", 4);
  ASSERT_STREQ("Mode", reflection.enumType);
  ASSERT_STREQ("Active", reflection.enumName);
  ASSERT_EQ(4, reflection.enumValue);
}

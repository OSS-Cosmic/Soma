#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "resources/ConfigFile.h"
#include "resources/Resources.h"

namespace hpl {

void cConfigFile::Reflect(IReflection& context) {
  auto binding = context.Class<cConfigFile>("cConfigFile");
  binding.Method<&cConfigFile::Load>("bool Load()");
  binding.Method<&cConfigFile::Save>("bool Save()");
  binding.Method<&cConfigFile::SetFileLocation>("void SetFileLocation(const tWString&in asFile)");
  binding.Method<&cConfigFile::GetFileLocation>("const tWString& GetFileLocation()");
  binding.Method<&cConfigFile::SetString>("void SetString(const tString&in asLevel, const tString&in asName, const tString&in asVal)");
  binding.Method<&cConfigFile::SetInt>("void SetInt(const tString&in asLevel, const tString&in asName, int alVal)");
  binding.Method<&cConfigFile::SetFloat>("void SetFloat(const tString&in asLevel, const tString&in asName, float afVal)");
  binding.Method<&cConfigFile::SetBool>("void SetBool(const tString&in asLevel, const tString&in asName, bool abVal)");
  binding.Method<&cConfigFile::SetVector2f>("void SetVector2f(const tString&in asLevel, const tString&in asName, const cVector2f&in avVal)");
  binding.Method<&cConfigFile::SetVector3f>("void SetVector3f(const tString&in asLevel, const tString&in asName, const cVector3f&in avVal)");
  binding.Method<&cConfigFile::SetVector2l>("void SetVector2l(const tString&in asLevel, const tString&in asName, const cVector2l&in avVal)");
  binding.Method<&cConfigFile::SetVector3l>("void SetVector3l(const tString&in asLevel, const tString&in asName, const cVector3l&in avVal)");
  binding.Method<&cConfigFile::EraseValue>("void EraseValue(const tString&in asLevel, const tString&in asName)");
  binding.Method<&cConfigFile::GetString>("tString GetString(const tString&in asLevel, const tString&in asName, const tString&in asDefault)");
  binding.Method<&cConfigFile::GetStringW>("tWString GetStringW(const tString&in asLevel, const tString&in asName, const tWString&in asDefault)");
  binding.Method<&cConfigFile::GetInt>("int GetInt(const tString&in asLevel, const tString&in asName, int alDefault)");
  binding.Method<&cConfigFile::GetFloat>("float GetFloat(const tString&in asLevel, const tString&in asName, float afDefault)");
  binding.Method<&cConfigFile::GetBool>("bool GetBool(const tString&in asLevel, const tString&in asName, bool abDefault)");
  binding.Method<&cConfigFile::GetVector2f>("cVector2f GetVector2f(const tString&in asLevel, const tString&in asName, const cVector2f&in avDefault)");
  binding.Method<&cConfigFile::GetVector3f>("cVector3f GetVector3f(const tString&in asLevel, const tString&in asName, const cVector3f&in avDefault)");
  binding.Method<&cConfigFile::GetVector2l>("cVector2l GetVector2l(const tString&in asLevel, const tString&in asName, const cVector2l&in avDefault)");
  binding.Method<&cConfigFile::GetVector3l>("cVector3l GetVector3l(const tString&in asLevel, const tString&in asName, const cVector3l&in avDefault)");
  binding.Method<&cConfigFile::GetColor>("cColor GetColor(const tString&in asLevel, const tString&in asName, const cColor&in aDefault)");
}

void cResourceVarsObject::Reflect(IReflection& context) {
  auto binding = context.Class<cResourceVarsObject>("cResourceVarsObject");
  binding.Method<&cResourceVarsObject::AddVarBool>("void AddVarBool(const tString&in asName, bool abDefault)");
  binding.Method<&cResourceVarsObject::AddVarInt>("void AddVarInt(const tString&in asName, int alDefault)");
  binding.Method<&cResourceVarsObject::AddVarFloat>("void AddVarFloat(const tString&in asName, float afDefault=0)");
  binding.Method<&cResourceVarsObject::AddVarVector2f>("void AddVarVector2f(const tString&in asName, const cVector2f&in avDefault)");
  binding.Method<&cResourceVarsObject::AddVarVector3f>("void AddVarVector3f(const tString&in asName, const cVector3f&in avDefault)");
  binding.Method<&cResourceVarsObject::AddVarColor>("void AddVarColor(const tString&in asName, const cColor&in aDefault)");
  binding.Method<&cResourceVarsObject::AddVarString>("void AddVarString(const tString&in asName, const tString&in alDefault)");
  binding.Method<&cResourceVarsObject::GetVarBool>("bool GetVarBool(const tString&in asName, bool abDefault)");
  binding.Method<&cResourceVarsObject::GetVarInt>("int GetVarInt(const tString&in asName, int alDefault)");
  binding.Method<&cResourceVarsObject::GetVarFloat>("float GetVarFloat(const tString&in asName, float afDefault)");
  binding.Method<&cResourceVarsObject::GetVarVector2f>("cVector2f GetVarVector2f(const tString&in asName, const cVector2f&in avDefault)");
  binding.Method<&cResourceVarsObject::GetVarVector3f>("cVector3f GetVarVector3f(const tString&in asName, const cVector3f&in avDefault)");
  binding.Method<&cResourceVarsObject::GetVarColor>("cColor GetVarColor(const tString&in asName, const cColor&in aDefault)");
  binding.Method<&cResourceVarsObject::GetVarString>("tString GetVarString(const tString&in asName, const tString&in asDefault)");
}

void ReflectResources(IReflection& context) {
  cConfigFile::Reflect(context);
  cResourceVarsObject::Reflect(context);
}

} // namespace hpl

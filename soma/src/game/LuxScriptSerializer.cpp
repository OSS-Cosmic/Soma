#include "LuxScriptSerializer.h"

#include <angelscript.h>
#include <cstring>

#include "ScriptStringSet.h"
#include "impl/ScriptBind.h"
#include "impl/scriptbuilder.h"
#include "scriptarray.h"

using hpl::script::tID;

namespace {

bool IsSavedMember(asITypeInfo *apType, const char *asMember) {
  // The tag is on the class that declares the member.
  for (asITypeInfo *t = apType; t; t = t->GetBaseType())
    if (CScriptBuilder::IsNoSaveMember(t->GetName(), asMember)) return false;
  return true;
}

} // namespace

void cLuxScriptSerializer::Object(asIScriptObject *apObject) {
  if (!apObject || !m_setVisited.insert(apObject).second) return;
  asITypeInfo *pType = apObject->GetObjectType();
  for (asUINT i = 0; i < apObject->GetPropertyCount(); ++i) {
    const char *sName = apObject->GetPropertyName(i);
    if (IsSavedMember(pType, sName))
      Value(apObject->GetEngine(), sName, apObject->GetPropertyTypeId(i), apObject->GetAddressOfProperty(i));
  }
}

void cLuxScriptSerializer::Value(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, void *apValue) {
  if (!apValue) return;
  if (!(alTypeId & asTYPEID_MASK_OBJECT)) {
    Primitive(apEngine, asName, alTypeId, apValue);
    return;
  }
  asITypeInfo *pType = apEngine->GetTypeInfoById(alTypeId);
  if (!pType || (pType->GetFlags() & asOBJ_FUNCDEF)) return;
  const bool bHandle = (alTypeId & asTYPEID_OBJHANDLE) != 0;

  if (alTypeId & asTYPEID_SCRIPTOBJECT) {
    if (bHandle) {
      ScriptHandle(apEngine, asName, alTypeId, static_cast<asIScriptObject **>(apValue));
    } else {
      cLuxStateArchive::cScope scope(mArchive, asName);
      Object(static_cast<asIScriptObject *>(apValue));
    }
    return;
  }

  const char *sType = pType->GetName();
  if (std::strcmp(sType, "array") == 0) {
    if (!bHandle) Array(apEngine, asName, static_cast<CScriptArray *>(apValue));
    return;
  }
  if (bHandle) {
    if (mLinks.IsEntityType(sType)) EntityHandle(apEngine, asName, alTypeId, static_cast<void **>(apValue));
    return;
  }
  if (std::strcmp(sType, "tString") == 0) {
    mArchive.Var(asName, *static_cast<std::string *>(apValue));
  } else if (std::strcmp(sType, "tWString") == 0) {
    mArchive.Var(asName, *static_cast<std::wstring *>(apValue));
  } else if (std::strcmp(sType, "cScriptStringSet") == 0) {
    auto &values = static_cast<hpl3script::cScriptStringSet *>(apValue)->values;
    std::vector<std::string> vValues(values.begin(), values.end());
    // Saves from before the set worked do not have it.
    mArchive.Var(asName, vValues);
    if (mArchive.IsLoading()) values = {vValues.begin(), vValues.end()};
  } else if (std::strcmp(sType, "tID") == 0) {
    if (!mArchive.IsLoading())
      mArchive.Set(asName, mLinks.DescribeID(*static_cast<tID *>(apValue)));
    else if (auto *p = mArchive.Get(asName))
      *static_cast<tID *>(apValue) = mLinks.ResolveID(*p);
  } else if (pType->GetFlags() & asOBJ_APP_CLASS_ALLFLOATS) {
    // The vector, colour and matrix types.
    auto *pX = static_cast<float *>(apValue);
    const size_t lNum = pType->GetSize() / sizeof(float);
    if (!mArchive.IsLoading())
      mArchive.Set(asName, cLuxStateArchive::FromFloats(pX, lNum));
    else if (auto *p = mArchive.Get(asName))
      cLuxStateArchive::ToFloats(*p, pX, lNum);
  } else if (pType->GetFlags() & asOBJ_APP_CLASS_ALLINTS) {
    auto *pX = static_cast<int *>(apValue);
    std::vector<int64_t> vX(pX, pX + pType->GetSize() / sizeof(int));
    if (!mArchive.IsLoading())
      mArchive.Set(asName, cLuxStateArchive::FromInts(vX.data(), vX.size()));
    else if (auto *p = mArchive.Get(asName); p && cLuxStateArchive::ToInts(*p, vX.data(), vX.size()))
      for (size_t i = 0; i < vX.size(); ++i) pX[i] = static_cast<int>(vX[i]);
  }
}

void cLuxScriptSerializer::Primitive(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, void *apValue) {
  switch (alTypeId) {
  case asTYPEID_BOOL: mArchive.Var(asName, *static_cast<bool *>(apValue)); break;
  case asTYPEID_INT8: mArchive.Var(asName, *static_cast<int8_t *>(apValue)); break;
  case asTYPEID_INT16: mArchive.Var(asName, *static_cast<int16_t *>(apValue)); break;
  case asTYPEID_INT32: mArchive.Var(asName, *static_cast<int32_t *>(apValue)); break;
  case asTYPEID_INT64: mArchive.Var(asName, *static_cast<int64_t *>(apValue)); break;
  case asTYPEID_UINT8: mArchive.Var(asName, *static_cast<uint8_t *>(apValue)); break;
  case asTYPEID_UINT16: mArchive.Var(asName, *static_cast<uint16_t *>(apValue)); break;
  case asTYPEID_UINT32: mArchive.Var(asName, *static_cast<uint32_t *>(apValue)); break;
  case asTYPEID_UINT64: mArchive.Var(asName, *static_cast<uint64_t *>(apValue)); break;
  case asTYPEID_FLOAT: mArchive.Var(asName, *static_cast<float *>(apValue)); break;
  case asTYPEID_DOUBLE: {
    float fX = static_cast<float>(*static_cast<double *>(apValue));
    mArchive.Var(asName, fX);
    if (mArchive.IsLoading()) *static_cast<double *>(apValue) = fX;
    break;
  }
  default: // enums
    if (alTypeId > asTYPEID_DOUBLE && apEngine->GetSizeOfPrimitiveType(alTypeId) == sizeof(int32_t))
      mArchive.Var(asName, *static_cast<int32_t *>(apValue));
    break;
  }
}

void cLuxScriptSerializer::Array(asIScriptEngine *apEngine, const std::string &asName, CScriptArray *apArray) {
  // Handles to things that are not saved would come back as an array of nulls.
  const int lElement = apArray->GetElementTypeId();
  if ((lElement & asTYPEID_OBJHANDLE) && !(lElement & asTYPEID_SCRIPTOBJECT)) {
    asITypeInfo *pElement = apEngine->GetTypeInfoById(lElement);
    if (!pElement || !mLinks.IsEntityType(pElement->GetName())) return;
  }

  cLuxStateArchive::cScope scope(mArchive, asName);
  int lNum = static_cast<int>(apArray->GetSize());
  if (!mArchive.IsLoading()) {
    mArchive.Var("num", lNum);
  } else {
    lNum = -1;
    mArchive.Var("num", lNum);
    if (lNum < 0) return;
    apArray->Resize(static_cast<asUINT>(lNum));
    lNum = static_cast<int>(apArray->GetSize()); // Resize refuses absurd sizes
  }
  for (int i = 0; i < lNum; ++i) Value(apEngine, std::to_string(i), lElement, apArray->At(i));
}

void cLuxScriptSerializer::ScriptHandle(asIScriptEngine *apEngine, const std::string &asName, int alTypeId,
                                        asIScriptObject **apHandle) {
  cLuxStateArchive::cScope scope(mArchive, asName);
  if (!mArchive.IsLoading()) {
    // The second handle to an object is not followed; its target is set up by the script.
    if (*apHandle && m_setVisited.count(*apHandle)) return;
    mArchive.Set("class", *apHandle ? (*apHandle)->GetObjectType()->GetName() : "");
    Object(*apHandle);
    return;
  }

  const std::string *pClass = mArchive.Get("class");
  if (!pClass) return;
  asITypeInfo *pHandleType = apEngine->GetTypeInfoById(alTypeId);
  asIScriptObject *pNew = nullptr;
  if (!pClass->empty()) {
    if (*apHandle && *pClass == (*apHandle)->GetObjectType()->GetName()) {
      Object(*apHandle);
      return;
    }
    asIScriptModule *pModule = pHandleType->GetModule();
    asITypeInfo *pType = pModule ? pModule->GetTypeInfoByName(pClass->c_str()) : nullptr;
    if (!pType || !(pType == pHandleType || pType->DerivesFrom(pHandleType) || pType->Implements(pHandleType))) return;
    pNew = static_cast<asIScriptObject *>(apEngine->CreateScriptObject(pType));
    if (!pNew) return;
  }
  if (*apHandle) (*apHandle)->Release();
  *apHandle = pNew;
  Object(pNew);
}

void cLuxScriptSerializer::EntityHandle(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, void **apHandle) {
  if (!mArchive.IsLoading()) {
    mArchive.Set(asName, hpl::script::IsNullObject(*apHandle) ? "" : mLinks.DescribeEntity(*apHandle));
    return;
  }
  const std::string *pText = mArchive.Get(asName);
  if (!pText) return;
  // Entity handles are not reference counted.
  *apHandle = pText->empty() ? nullptr : mLinks.ResolveEntity(*pText, apEngine->GetTypeInfoById(alTypeId)->GetName());
}

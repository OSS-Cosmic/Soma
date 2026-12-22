#ifndef LUX_SCRIPT_SERIALIZER_H
#define LUX_SCRIPT_SERIALIZER_H

// Saves and restores the member variables of a script class instance by name
// (retail cLuxSaveHandler::SaveScriptUserClass / LoadScriptUserClass).
//
// Handled: numbers, enums, strings, the math types, arrays, nested script objects
// and script object handles, tID and handles to entities. Members tagged [nosave]
// or [volatile], and handles to other engine objects, keep what the script's setup
// gave them. So do members whose type or name changed since the save was made.

#include <set>
#include <string>

#include "LuxStateArchive.h"
#include "impl/ScriptMathTypes.h"

class asIScriptEngine;
class asIScriptObject;
class CScriptArray;

/** Names for things that have a different address, or none, after a load. */
class iLuxScriptLinks {
public:
  virtual ~iLuxScriptLinks() = default;
  /** "" for an id that cannot be restored. */
  virtual std::string DescribeID(hpl::script::tID aID) = 0;
  virtual hpl::script::tID ResolveID(const std::string &asText) = 0;
  /** Is asType a handle type that can point at an entity? */
  virtual bool IsEntityType(const char *asType) = 0;
  /** "" for NULL. */
  virtual std::string DescribeEntity(void *apEntity) = 0;
  virtual void *ResolveEntity(const std::string &asText, const char *asType) = 0;
};

class cLuxScriptSerializer {
public:
  cLuxScriptSerializer(cLuxStateArchive &aArchive, iLuxScriptLinks &aLinks) : mArchive(aArchive), mLinks(aLinks) {}

  /** All members of apObject, in the archive's current scope. */
  void Object(asIScriptObject *apObject);

private:
  /** apValue: the value, the object itself for objects, the pointer variable for handles. */
  void Value(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, void *apValue);
  void Primitive(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, void *apValue);
  void Array(asIScriptEngine *apEngine, const std::string &asName, CScriptArray *apArray);
  void ScriptHandle(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, asIScriptObject **apHandle);
  void EntityHandle(asIScriptEngine *apEngine, const std::string &asName, int alTypeId, void **apHandle);

  cLuxStateArchive &mArchive;
  iLuxScriptLinks &mLinks;
  std::set<asIScriptObject *> m_setVisited; // handles can form loops
};

#endif // LUX_SCRIPT_SERIALIZER_H

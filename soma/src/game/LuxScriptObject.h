#ifndef LUX_SCRIPT_OBJECT_H
#define LUX_SCRIPT_OBJECT_H

// Native host for one HPL3 script class instance (cScrPlayer, cScrPlayerState_*,
// cScrMoveState_*, ...). Mirrors retail SOMA's iLuxUpdateable_ScriptInterface:
// the native object loads "file.hps", instantiates the class, hands itself to
// SetupBaseInterface(<NativeType>@) and then forwards engine callbacks to
// script methods. A missing method is skipped (bool callbacks default to true).
//
// Every loaded object is registered under a name so cScript_RunGlobalFunc(
// "<name>", "<class>", "_Global_Func") can reach it.

#include "LuxBase.h"

class asIScriptObject;
class asIScriptFunction;
class asIScriptContext;
namespace hpl { class cSqScript; }

class cLuxScriptObject
{
public:
	cLuxScriptObject();
	~cLuxScriptObject();

	/**
	 * Loads asFile, creates asClass and calls SetupBaseInterface(asBaseType@) with apNative,
	 * then Init(). asObjName registers the object for cScript_RunGlobalFunc ("" = none).
	 */
	bool Load(const tString& asObjName, const tString& asFile, const tString& asClass,
			  const tString& asBaseType, void *apNative);
	void Unload();

	bool IsLoaded() const { return mpObject != NULL; }
	asIScriptObject* GetObject() const { return mpObject; }
	const tString& GetObjName() const { return msObjName; }
	const tString& GetClassName() const { return msClassName; }
	const tString& GetFileName() const { return msFileName; }

	bool HasMethod(const char *asDecl);

	///////////////////////////////
	// Calls. Return false if the method does not exist.
	bool CallVoid(const char *asDecl);
	bool CallFloat(const char *asDecl, float afX);
	bool CallInt(const char *asDecl, int alX);
	bool CallIntBool(const char *asDecl, int alX, bool abX);
	bool CallString(const char *asDecl, const tString& asX);
	bool CallObject(const char *asDecl, void *apObject);
	bool CallIntString(const char *asDecl, int alX, const tString& asX);
	bool CallFloatIntString(const char *asDecl, float afX, int alX, const tString& asX);
	bool CallIntVector3(const char *asDecl, int alX, const cVector3f& avX);
	bool CallVector3FloatBool(const char *asDecl, const cVector3f& avX, float afX, bool abX);

	/** Bool returning callbacks; abDefault when the method is missing. */
	bool CallBoolIntBool(const char *asDecl, int alX, bool abX, bool abDefault);
	bool CallBoolIntVector3(const char *asDecl, int alX, const cVector3f& avX, bool abDefault);

	/** float DrawDebugOutput(cGuiSet@, iFontData@, float) style call. */
	float CallFloatGuiFont(const char *asDecl, void *apSet, void *apFont, float afX, float afDefault);

	///////////////////////////////
	// Registry
	static cLuxScriptObject* Find(const tString& asObjName);
	/** cScript_RunGlobalFunc: runs "void asFunc()" on the named object. */
	static bool RunGlobalFunc(const tString& asObjName, const tString& asClassName, const tString& asFunc);

private:
	struct cCall;
	asIScriptFunction* GetMethod(const char *asDecl);

	hpl::cSqScript *mpScript;
	SharedResourceHandle<iScript> mpScriptHandle;
	asIScriptObject *mpObject;

	tString msObjName;
	tString msClassName;
	tString msFileName;

	std::map<tString, asIScriptFunction*> m_mapMethods;
};

#endif // LUX_SCRIPT_OBJECT_H

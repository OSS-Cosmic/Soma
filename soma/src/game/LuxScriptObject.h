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
#include <set>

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
			  const tString& asBaseType, void *apNative, bool abSharedModule=false);
	void Unload();
	/** Replaces the object with a new one, set up as Load does. The compiled script
	 *  stays, and with it its global variables. */
	bool Recreate(const tString& asBaseType, void *apNative);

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

	///////////////////////////////
	// Generic call: up to 6 arguments of the kinds below.
	struct cArg
	{
		enum eKind { Int, Float, Bool, Object, QWord };
		eKind mKind;
		union { int l; float f; bool b; void *p; unsigned long long q; };
		static cArg I(int x)	{ cArg a; a.mKind=Int; a.l=x; return a; }
		static cArg F(float x)	{ cArg a; a.mKind=Float; a.f=x; return a; }
		static cArg B(bool x)	{ cArg a; a.mKind=Bool; a.b=x; return a; }
		static cArg Q(unsigned long long x) { cArg a; a.mKind=QWord; a.q=x; return a; }
		/** Handles (@) and references to values (const T&in). */
		static cArg O(const void *x) { cArg a; a.mKind=Object; a.p=const_cast<void*>(x); return a; }
	};
	/** Returns false if the method is missing or did not finish; apRet* receive the return value. */
	bool CallArgs(const char *asDecl, const cArg *apArgs, int alNum,
				  bool *apRetBool=NULL, int *apRetInt=NULL, float *apRetFloat=NULL);

	/** Runs a timer's callback: "void F(uint64)" as SOMA declares them, or
	 * "void F(const tString&in)", which gets the timer's name. */
	void CallTimer(const tString& asFunc, const tString& asTimer, uint64_t alId);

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
	std::set<tString> msetMissingTimerFuncs; // already reported
};

#endif // LUX_SCRIPT_OBJECT_H

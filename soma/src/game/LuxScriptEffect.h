#ifndef LUX_SCRIPT_EFFECT_H
#define LUX_SCRIPT_EFFECT_H

// HPL3 script effects (config/Effects.cfg: Shake, ToneMapping, ImageTrail, ...).
// Retail cLuxEffectHandler creates one script object per entry and hands it a
// cLuxEffect base object; scripts reach them with
// cLux_GetEffectHandler().GetEffect(eEffect_X).

#include "LuxBase.h"
#include "LuxScriptObject.h"

class asIScriptObject;
class cLuxScriptEffect;

// Native object behind the script's cLuxEffect@ (script layout: int mlId first).
struct cLuxScriptEffectBase
{
	int mlId;
	bool mbActive;
	cLuxScriptEffect *mpOwner;
};

class cLuxScriptEffect : public iLuxUpdateable
{
public:
	cLuxScriptEffect(const tString& asName, int alId);
	~cLuxScriptEffect();

	bool Load(const tString& asScriptFile, const tString& asScriptClass);
	asIScriptObject* GetScriptInstance() { return mScriptObject.GetObject(); }

	void SetActive(bool abX) { mBase.mbActive = abX; }
	bool IsActive() const { return mBase.mbActive; }

	///////////////////////////////
	// iUpdateable / iLuxUpdateable
	void OnStart();
	void Reset();
	void LoadUserConfig();
	void Update(float afTimeStep);
	void OnDraw(float afFrameTime);
	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);

	///////////////////////////////
	// Registry
	static cLuxScriptEffect* GetFromID(int alId);
	static const std::map<int, cLuxScriptEffect*>& GetAll();
	cLuxScriptObject* GetScriptObject() { return &mScriptObject; }
	static void CreateEffectsFromFile(const tString& asFile);

private:
	cLuxScriptEffectBase mBase;
	cLuxScriptObject mScriptObject;
};

#endif // LUX_SCRIPT_EFFECT_H

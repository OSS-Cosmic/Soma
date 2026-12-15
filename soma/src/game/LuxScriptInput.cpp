#include "LuxScriptInput.h"

#include "LuxBase.h"

namespace hpl3input {

namespace {
struct ActionPair { int mlLux; int mlScript; };
const ActionPair gvActionPairs[] = {
	{ eLuxAction_Forward,   eAction_Forward },
	{ eLuxAction_Backward,  eAction_Backward },
	{ eLuxAction_Left,      eAction_Left },
	{ eLuxAction_Right,     eAction_Right },
	{ eLuxAction_Jump,      eAction_Jump },
	{ eLuxAction_Crouch,    eAction_Crouch },
	{ eLuxAction_Run,       eAction_Run },
	{ eLuxAction_LeanRight, eAction_LeanRight },
	{ eLuxAction_LeanLeft,  eAction_LeanLeft },
	{ eLuxAction_Lean,      eAction_AnalogLean },
	{ eLuxAction_Lantern,   eAction_Flashlight },
	{ eLuxAction_Inventory, eAction_OpenInventory },
	{ eLuxAction_Journal,   eAction_Examine },
	{ eLuxAction_Interact,  eAction_Interact },
	// Retail binds the right mouse button to both InteractCancel and Throw
	// (script/base/InputHandler.hps default keys), in that order.
	{ eLuxAction_Attack,    eAction_InteractCancel },
	{ eLuxAction_Attack,    eAction_Throw },
	{ eLuxAction_Rotate,    eAction_InteractRotate },
	{ eLuxAction_ScrollUp,  eAction_ScrollUp },
	{ eLuxAction_ScrollDown,eAction_ScrollDown },
};
}

int LuxActionToScriptAction(int alLuxAction)
{
	for(const ActionPair& p : gvActionPairs) if(p.mlLux == alLuxAction) return p.mlScript;
	return -1;
}

int LuxActionToScriptActions(int alLuxAction, int* apOut, int alMax)
{
	int lCount = 0;
	for(const ActionPair& p : gvActionPairs)
		if(p.mlLux == alLuxAction && lCount < alMax) apOut[lCount++] = p.mlScript;
	return lCount;
}

int ScriptActionToLuxAction(int alScriptAction)
{
	for(const ActionPair& p : gvActionPairs) if(p.mlScript == alScriptAction) return p.mlLux;
	return -1;
}

} // namespace hpl3input

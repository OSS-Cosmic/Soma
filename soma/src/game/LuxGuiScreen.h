#ifndef LUX_GUI_SCREEN_H
#define LUX_GUI_SCREEN_H

// In-world prop screens (terminals, the handheld phone): the GUI that a prop's
// OnGui function draws is rendered into a texture that replaces the screen
// submesh's diffuse image.
//
// Retail SOMA (Soma.bin.x86_64) does this with hpl::cGuiSetEntity: a renderable
// built from a copy of the screen submesh's geometry (cGuiSetEntity::SetSubMesh
// 0xe44c90) that draws with the submesh's own material, the diffuse texture
// swapped for the GUI cache texture (cRendererDeferred::RenderGuiSetCache
// 0xbfefd0, GenerateSpatialGuiTexture 0xbd05e0). The screen is unlit, cleared
// to the set's clear colour each redraw, and mixed with the "offline" colour
// by the fade (cGuiSetEntity::GetFadeColor 0xe445d0).
//
// The port keeps the submesh (no separate entity) and gives it a per-screen
// copy of its material whose diffuse slot samples a render target owned by the
// screen. Retail packs far/small screens into a 16-slot atlas; here every
// screen has its own target at the GUI's virtual size (capped at 1024).

#include "LuxBase.h"

#include "graphics/Image.h"
#include "graphics/RISharedPointer.h"
#include "graphics/RITexture.h"

namespace hpl {
	class cGuiSet;
	class cGuiGfxElement;
	class cMaterial;
	class cSubMeshEntity;
}
class iLuxEntity;

class cLuxGuiScreen
{
public:
	cLuxGuiScreen(const tString& asSubMesh, const cColor& aColorMul, const cColor& aClearColor,
				  const cColor& aOfflineColor, const cVector2f& avScreenSize);
	~cLuxGuiScreen();

	/** At exit the frame deferral is never flushed before the resource managers
	 *  go: call after the GPU is idle so the destructor releases directly. */
	void SetReleaseImmediately() { mbReleaseImmediately = true; }

	/** Creates the render target and swaps the screen submesh's material. False if the prop has no such submesh. */
	bool Setup(iLuxEntity* apEntity);
	/** Gives the submesh its own material back (the entity may already be gone: pass NULL). */
	void Restore(iLuxEntity* apEntity);

	/** Renders the set's draws for this frame into the screen texture. Call outside any render pass. */
	void Render(cGuiSet* apSet);

	/** True if the screen submesh was drawn in the last rendered frame. */
	bool WasRenderedLastFrame(iLuxEntity* apEntity);

	/** Retail cGuiSetEntity::GetLocalGuiPosition (0xe43cd0): GUI virtual position where the line hits the screen. */
	bool GetLocalGuiPosition(iLuxEntity* apEntity, const cVector3f& avStart, const cVector3f& avEnd, cVector2f& avOutPos);

	///////////////////////////////
	// Fade (cGuiSetEntity::FadeIn/FadeOut/UpdateLogic 0xe44640/0xe446a0/0xe44710)
	void FadeIn(float afTime);
	void FadeOut(float afTime);
	/** Returns true while the fade is changing (the screen must be redrawn). */
	bool UpdateFade(float afTimeStep);
	bool IsVisible() const { return mbVisible; }
	/** Shows or hides the GUI without touching the fade. */
	void SetVisible(bool abX) { mbVisible = abX; }
	bool IsFading() const { return mfFadeSpeed != 0; }
	template <class A> void SerializeState(A &ar) { ar.Var("Fade", mfFade); ar.Var("FadeSpeed", mfFadeSpeed); ar.Var("Visible", mbVisible); }

	const cColor& GetClearColor() const { return mClearColor; }
	const cVector2f& GetScreenSize() const { return mvScreenSize; }

private:
	cSubMeshEntity* GetSubMesh(iLuxEntity* apEntity);
	bool CreateTarget();

	tString msSubMesh;
	cColor mColorMul;
	cColor mClearColor;
	cColor mOfflineColor;
	cVector2f mvScreenSize;

	float mfFade;
	float mfFadeSpeed;
	bool mbVisible;

	uint32_t mlWidth;
	uint32_t mlHeight;
	SharedResourceHandle<Image> mpImage;
	RISharedPointer<RITextureView> mAttachmentView;
	bool mbTargetWritten;
	SharedResourceHandle<cMaterial> mpMaterial;
	cGuiGfxElement* mpFadeGfx;
	bool mbReleaseImmediately;
};

#endif // LUX_GUI_SCREEN_H

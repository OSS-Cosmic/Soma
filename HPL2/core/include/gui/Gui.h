/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_GUI_H
#define HPL_GUI_H

#include <map>

#include "engine/Updateable.h"

#include "gui/GuiTypes.h"
#include "resources/ResourceBase.h"
#include "system/SystemTypes.h"

namespace hpl {
	
	class cResources;
	class cGraphics;
	class cSound;
	class cScene;
	class cInput;
	
	class cGuiSet;
	class cGuiSkin;
	class cGuiGfxElement;

	class iGuiMaterial;
	class Image;

	//------------------------------------------------

	typedef std::map<tString, cGuiSkin*> tGuiSkinMap;
	typedef tGuiSkinMap::iterator tGuiSkinMapIt;
	
	//-------------------------------------

	typedef std::map<tString, eGuiSkinGfx> tGuiSkinGfxMap;
	typedef tGuiSkinGfxMap::iterator tGuiSkinGfxMapIt;

	typedef std::map<tString, eGuiSkinFont> tGuiSkinFontMap;
	typedef tGuiSkinFontMap::iterator tGuiSkinFontMapIt;

	typedef std::map<tString, eGuiSkinAttribute> tGuiSkinAttributeMap;
	typedef tGuiSkinAttributeMap::iterator tGuiSkinAttributeMapIt;


	//------------------------------------------------

	class cGui : public iUpdateable
	{
	public:
		cGui();
		~cGui();

		///////////////////////////////
		// General

		void Init(	cResources *apResources, cGraphics* apGraphics,
					cSound *apSound, cScene *apScene, cInput *apInput);

		void Update(float afTimeStep);
		void OnDraw(float afFrameTime);
		void OnPostBufferSwap();

		iGuiMaterial* GetMaterial(eGuiMaterial aType);

		///////////////////////////////
		// Skins
		cGuiSkin* CreateSkin(const tString& asFile);
		
		eGuiSkinGfx GetSkinGfxFromString(const tString& asType);
		eGuiSkinFont GetSkinFontFromString(const tString& asType);
		eGuiSkinAttribute GetSkinAttributeFromString(const tString& asType);

		tString GetSkinGfxString(eGuiSkinGfx aType);
		tString GetSkinFontString(eGuiSkinFont aType);
		tString GetSkinAttributeString(eGuiSkinAttribute aType);

		///////////////////////////////
		// Sets
		cGuiSet* CreateSet(const tString& asName, cGuiSkin *apSkin);
		cGuiSet* GetSetFromName(const tString& asName);
		void SetFocus(cGuiSet* apSet);
		void SetFocusByName(const tString& asSetName);
		cGuiSet* GetFocusedSet(){return mpSetInFocus;}
		void DestroySet(cGuiSet *apSet);

		///////////////////////////////
		// Graphics creation
		cGuiGfxElement* CreateGfxFilledRect(const cColor& aColor, eGuiMaterial aMaterial, bool abAddToList=true);
		
		cGuiGfxElement* CreateGfxImage(	const tString &asFile,eGuiMaterial aMaterial,
										const cColor& aColor=cColor(1,1), bool abAddToList=true);
		
		cGuiGfxElement* CreateGfxTexture(	const tString &asFile,eGuiMaterial aMaterial,
											eTextureType aTextureType = eTextureType_2D,
											const cColor& aColor=cColor(1,1), 
											bool abMipMaps=false,
											bool abAddToList=true);
		
		cGuiGfxElement* CreateGfxTexture(	Image* apTexture, bool abAutoDestroyTexture, 
											eGuiMaterial aMaterial,
											const cColor& aColor=cColor(1,1),bool abAddToList=true,
											const cVector2f& avStartUV=0, const cVector2f& avEndUV=1, bool filpUVY = false);
		
		
		/**
		 * Loads several images asFile+00, etc. Used for animations.Must have extension!
		 */
		cGuiGfxElement* CreateGfxImageBuffer(	const tString &asFile,eGuiMaterial aMaterial,
												bool abCreateAnimation=true,
												const cColor& aColor=cColor(1,1), bool abAddToList=true);
		
		void DestroyGfx(cGuiGfxElement* apGfx);

		///////////////////////////////
		// Special textures: images made at runtime that ImGui draws by name
		// (eImGuiGfx_Special).
		/** An empty image keeps the name known but draws nothing. */
		void SetSpecialTexture(const tString& asName, const SharedResourceHandle<Image>& apImage);
		void RemoveSpecialTexture(const tString& asName);
		/** Marks the texture as used now. NULL if there is no such texture, or no image yet. */
		Image* UseSpecialTexture(const tString& asName);
		/** Application time of the last use, 0 if never. */
		unsigned long GetSpecialTextureUseTime(const tString& asName);
		/** Off while drawing a GUI nobody can see: its uses do not count for GetSpecialTextureUseTime. */
		void SetCountSpecialTextureUses(bool abX) { mbCountSpecialTextureUses = abX; }
		/** Goes up with every UseSpecialTexture that finds its texture, counted or not. */
		unsigned int GetSpecialTextureDraws() const { return mlSpecialTextureDraws; }
		
		///////////////////////////////
		// Input sending TODO (need some other way to pass key modifiers, but this will do now)
		bool SendMousePos(const cVector2l &avPos, const cVector2l &avRel);
		bool SendMouseClickDown(eGuiMouseButton aButton, int alKeyModifiers=0);
		bool SendMouseClickUp(eGuiMouseButton aButton, int alKeyModifiers=0);
		bool SendMouseDoubleClick(eGuiMouseButton aButton, int alKeyModifiers=0);

		bool SendKeyPress(const cKeyPress& keyPress);
		bool SendKeyRelease(const cKeyPress& keyPress);

		bool SendGamepadInput(const cGamepadInputData& aInput);
		
		bool SendUIArrowPress(eUIArrow aX);
		bool SendUIArrowRelease(eUIArrow aX);

		bool SendUIButtonPress(eUIButton aX);
		bool SendUIButtonRelease(eUIButton aX);
		bool SendUIButtonDoublePress(eUIButton aX);

		eMouseButton TranslateGuiMouseToMouse(eGuiMouseButton aButton);
		eGuiMouseButton TranslateMouseToGuiMouse(eMouseButton aButton);

		///////////////////////////////
		// Properties
		cResources* GetResources(){ return mpResources;}
		cInput*	GetInput() { return mpInput; }




		static cGuiGfxElement* mpGfxRect;

	private:
		void GenerateSkinTypeStrings();
		// True while an editable text box in the focused set has focus.
		bool WantsTextInput();

		cResources *mpResources;
		cGraphics *mpGraphics;
		cSound *mpSound;
		cScene *mpScene;
		cInput *mpInput;

		cGuiSet *mpSetInFocus;

		tGuiSetMap m_mapSets;
		tGuiSkinMap m_mapSkins;

		iGuiMaterial *mvMaterials[eGuiMaterial_LastEnum];

		struct cSpecialTexture { SharedResourceHandle<Image> mpImage; unsigned long mlUseTime = 0; };
		std::map<tString, cSpecialTexture> m_mapSpecialTextures;
		bool mbCountSpecialTextureUses = true;
		unsigned int mlSpecialTextureDraws = 0;

		tGuiGfxElementList mlstGfxElements;
		tGuiGfxElementList mlstToBeDestroyedGfxElements;

		tGuiSkinGfxMap m_mapSkinGfxStrings;
		tGuiSkinFontMap m_mapSkinFontStrings;
		tGuiSkinAttributeMap m_mapSkinAttributeStrings;

		unsigned long mlLastRenderTime;
	};

};
#endif // HPL_GUI_H

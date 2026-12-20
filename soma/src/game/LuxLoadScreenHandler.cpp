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

#include "LuxLoadScreenHandler.h"

#include "LuxHelpFuncs.h"
#include "LuxInputHandler.h"

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxLoadScreenHandler::cLuxLoadScreenHandler() : iLuxUpdateable("LuxLoadScreenHandler")
{
	///////////////////////////////
	//Get Engine
	mpGui = Interface<cEngine>::Get()->GetGui();
	mpScene = Interface<cEngine>::Get()->GetScene();
	mpGraphics = Interface<cEngine>::Get()->GetGraphics();

	///////////////////////////////
	//Setup GUI stuff
	mpGuiSkin = mpGui->CreateSkin("gui_main_menu.skin");
	mpGuiSet = mpGui->CreateSet("LoadScreen",mpGuiSkin);

	mvGuiSetCenterSize = cVector2f(800, 600);
	LuxCalcGuiSetScreenOffset(mvGuiSetCenterSize, mvGuiSetSize, mvGuiSetOffset);
	mvGuiSetStartPos = cVector3f(-mvGuiSetOffset.x,-mvGuiSetOffset.y,0);

	mpGuiSet->SetVirtualSize(mvGuiSetSize, -1000,1000, mvGuiSetOffset);

	// Re-apply the pinned virtual size/offset on a swapchain resize.
	mScreenSizeChangedHandler = EventHandler<const cVector2l&>(
		[this](const cVector2l& avSize){ OnScreenSizeChange(avSize); });
	mScreenSizeChangedHandler.Connect(Interface<cWindow>::Get()->OnScreenSizeChanged());
	mpGuiSet->SetActive(false);

	///////////////////////////////
	//Create Viewport
	mpViewport = mpScene->CreateViewport();
	mpViewport->SetActive(false);
	mpViewport->SetVisible(false);

	mpViewport->AddGuiSet(mpGuiSet);

	///////////////////////////////
	//Load graphics
	mpWhiteGfx = mpGui->CreateGfxFilledRect(cColor(1,1), eGuiMaterial_Alpha);
	mpCurrentImage = NULL;

	///////////////////////////////
	//Load config
	cConfigFile *pMenuCfg = Interface<cLuxBase>::Get()->mpMenuCfg;

	mpFontDefault = NULL;

	mvLoadingFontSize = Interface<cLuxBase>::Get()->mpMenuCfg->GetVector2f("LoadScreen","LoadingFontSize", 0);
	mvTextFontSize = Interface<cLuxBase>::Get()->mpMenuCfg->GetVector2f("LoadScreen","TextFontSize", 0);
	mfLoadingY = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","LoadingY", 0);
	mfTextWithImageY = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","TextWithImageY", 0);
	mfTextAloneY = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","TextAloneY", 0);
	mfImageY = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","ImageY", 0);
	mfTextMaxWidth = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","TextMaxWidth", 0);

	mfFadeOutTime = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","FadeOutTime", 0);
	mfTextDurationMul = Interface<cLuxBase>::Get()->mpMenuCfg->GetFloat("LoadScreen","TextDurationMul", 0);
}

//-----------------------------------------------------------------------

cLuxLoadScreenHandler::~cLuxLoadScreenHandler()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::LoadFonts()
{
	tString sFontFile = Interface<cLuxBase>::Get()->mpMenuCfg->GetString("LoadScreen","DefaultFont","");
	mpFontDefault = LoadFont(sFontFile);
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::OnStart()
{
	
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::Reset()
{
	msLoadTextCat = "";
	msLoadTextEntry = "";
	msLoadTextImage = "";
	mlTextRandomNum = 0;
	mlPrevTextNumBitFlags = 0;

	mfLoadingAlpha = 1.0f;
	mfAlpha =0;
	mfExtraTime=0;
	mState = eLuxLoadScreenState_LastEnum;

	msCurrentGameScreenTextEntry = "";

	msGameScreenEndSound = "";

	msCurrentGameScreenImage = "";

	if(mpCurrentImage)
	{
		mpGui->DestroyGfx(mpCurrentImage);
		mpCurrentImage = NULL;
		msCurrentImage = "";
	}
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::Update(float afTimeStep)
{
	switch(mState)
	{
	case eLuxLoadScreenState_Game: UpdateGameState(afTimeStep); break;
	}
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::OnEnterContainer(const tString& asOldContainer)
{
	Interface<cLuxBase>::Get()->mpInputHandler->ChangeState(eLuxInputState_LoadScreen);

	mpViewport->SetActive(true);
	mpViewport->SetVisible(true);
	mpGuiSet->SetActive(true);
}

void cLuxLoadScreenHandler::OnLeaveContainer(const tString& asNewContainer)
{
	mpViewport->SetActive(false);
	mpViewport->SetVisible(false);
	mpGuiSet->SetActive(false);
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::OnDraw(float afFrameTime)
{
	switch(mState)
	{
	case eLuxLoadScreenState_Game: DrawGameState(afFrameTime); break;
	}
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::GameScreenLoadDone(const tString& asEndSound ,float afLoadTime)
{
	/////////////////////////////
	// Init variables
	mfAlpha =1;
	mfExtraTime = 0;
	mfLoadingAlpha = 1.0f;
	mState = eLuxLoadScreenState_Game;
	msGameScreenEndSound = asEndSound;

	/////////////////////////////
	// Calculate extra time
	if(msCurrentGameScreenTextEntry!="")
	{
		tWString sLoadText = kTranslate(msLoadTextCat, msCurrentGameScreenTextEntry);
		float fTimeWanted = Interface<cLuxBase>::Get()->mpHelpFuncs->GetStringDuration(sLoadText)*mfTextDurationMul;
		if(fTimeWanted > afLoadTime)
		{
			mfExtraTime = fTimeWanted - afLoadTime;
		}

		//Log("TimeTaken: %f TimeWanted: %f\n", afLoadTime,fTimeWanted);
	}

	
	/////////////////////////////
	// Change State
	Interface<cEngine>::Get()->GetUpdater()->SetContainer("LoadScreen");

}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::SetupLoadText(const tString& asCat, const tString& asEntry, int alRandomNum, const tString& asImage)
{
	if(msLoadTextCat == asCat && msLoadTextEntry==asEntry && msLoadTextImage == asImage && mlTextRandomNum == alRandomNum)
	{
		return;
	}

	msLoadTextCat = asCat;
	msLoadTextEntry = asEntry;
	msLoadTextImage = asImage;
	mlTextRandomNum = alRandomNum;
	mlPrevTextNumBitFlags = 0;
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::DrawGameScreen()
{
	msCurrentGameScreenTextEntry = GetGameScreenTextEntry();
	msCurrentGameScreenImage = msLoadTextImage;

	mfLoadingAlpha = 1.0f;
	DrawGameScreen(Interface<cLuxBase>::Get()->mpHelpFuncs->GetSet());

	Interface<cLuxBase>::Get()->mpHelpFuncs->DrawSetToScreen();

}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::DrawMenuScreen()
{
	tWString sLoading = kTranslate("General", "Loading");

	cGuiSet *pSet = Interface<cLuxBase>::Get()->mpHelpFuncs->GetSet();

	//////////////////////
	//Load Image
	// SOMA: game.cfg General/SplashScreen (retail cLuxLoadHandler draws it
	// full screen while booting). Amnesia: menu_loading_screen.jpg, centered.
	tString sSplash = Interface<cLuxBase>::Get()->mpGameCfg ? Interface<cLuxBase>::Get()->mpGameCfg->GetString("General", "SplashScreen", "") : "";
	cGuiGfxElement *pImage = mpGui->CreateGfxTexture(sSplash.empty() ? "menu_loading_screen.jpg" : sSplash,
													 eGuiMaterial_Alpha, eTextureType_Rect);

	//////////////////////
	//Draw Image
	if(pImage && sSplash.empty()==false)
	{
		pSet->DrawGfx(pImage, cVector3f(-Interface<cLuxBase>::Get()->mvHudVirtualOffset.x, -Interface<cLuxBase>::Get()->mvHudVirtualOffset.y, 0), Interface<cLuxBase>::Get()->mvHudVirtualSize);
	}
	else if(pImage)
	{
		cVector2f vImageSize = pImage->GetImageSize();
		pSet->DrawGfx(pImage, cVector3f(400,300,0)- cVector3f(vImageSize.x/2.0f, vImageSize.y/2.0f, 0));
	}
	
	//////////////////////
	//Draw Text
	cVector2f vSize(20);
	cVector3f vPos(400, 530,1);
	if(mpFontDefault) pSet->DrawFont(sLoading, mpFontDefault, vPos, vSize, cColor(1,1), eFontAlign_Center);

	Interface<cLuxBase>::Get()->mpHelpFuncs->DrawSetToScreen();

	//////////////////////
	//Destroy Image
	if(pImage) mpGui->DestroyGfx(pImage);
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::DrawBlankScreen()
{

}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::ExitPressed()
{
	if(mState == eLuxLoadScreenState_Game)
	{
		mfExtraTime =0;
	}
	//Exit();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::Exit()
{
	if(mpCurrentImage)
	{
		mpGui->DestroyGfx(mpCurrentImage);
		mpCurrentImage = NULL;
		msCurrentImage = "";
	}

	Interface<cEngine>::Get()->GetUpdater()->SetContainer("Default");
	Interface<cLuxBase>::Get()->mpInputHandler->ChangeState(eLuxInputState_Game);

	if(mState == eLuxLoadScreenState_Game)
	{
		Interface<cLuxBase>::Get()->mpHelpFuncs->PlayGuiSoundData(msGameScreenEndSound, eSoundEntryType_Gui);
	}
}

//-----------------------------------------------------------------------

tString cLuxLoadScreenHandler::GetGameScreenTextEntry()
{
	if(msLoadTextCat == "" || msLoadTextEntry == "") return "";
	
	tString sEntry = msLoadTextEntry;
	if(mlTextRandomNum > 1)
	{
		int lNum = -1;
		int lIdx = cMath::RandRectl(0, mlTextRandomNum-1);
		for(int i=0; i<mlTextRandomNum; ++i)
		{
			if((cMath::GetFlagBit(lIdx) & mlPrevTextNumBitFlags)==0)
			{
				lNum = lIdx;
				break;
			}
			++lIdx; 
			if(lIdx >= mlTextRandomNum) lIdx =0;
		}

		//All area taken, just take random.
		if(lNum <0)
		{
			mlPrevTextNumBitFlags =0;
			lNum = cMath::RandRectl(0, mlTextRandomNum-1);
		}

		mlPrevTextNumBitFlags |= cMath::GetFlagBit(lNum);

		if(lNum <10)	sEntry += '0'+cString::ToString(lNum+1);
		else			sEntry += cString::ToString(lNum+1);
	}
	return sEntry;
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::LoadCurrentImage(const tString &asImage)
{
	if(mpCurrentImage && msCurrentImage == asImage) return;

	msCurrentImage = asImage;
	mpCurrentImage = mpGui->CreateGfxTexture(asImage, eGuiMaterial_Alpha, eTextureType_Rect);
}

//-----------------------------------------------------------------------


void cLuxLoadScreenHandler::UpdateGameState(float afTimeStep)
{
	////////////////////////////
	// LoadAlpha
	if(mfLoadingAlpha >0)
	{
		mfLoadingAlpha -= afTimeStep*0.33f;
		if(mfLoadingAlpha<0)mfLoadingAlpha =0;
	}

	////////////////////////////
	// Update extra time
	if(mfExtraTime > 0)
	{
		mfExtraTime -= afTimeStep;
		return;
	}
	
	////////////////////////////
	// Alpha
    mfAlpha -= afTimeStep * (1.0f/mfFadeOutTime);
	if(mfAlpha<0)
	{
		mfAlpha =0;
		Exit();
	}
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::DrawGameState(float afFrameTime)
{
	mpGuiSet->DrawGfx(mpWhiteGfx, cVector3f(mvGuiSetStartPos.x,mvGuiSetStartPos.y,-1), mvGuiSetSize, cColor(0, 1));

	DrawGameScreen(mpGuiSet);

	mpGuiSet->DrawGfx(mpWhiteGfx, cVector3f(mvGuiSetStartPos.x,mvGuiSetStartPos.y,40), mvGuiSetSize, cColor(0, 1.0f-mfAlpha));
}

//-----------------------------------------------------------------------

void cLuxLoadScreenHandler::DrawGameScreen(cGuiSet *apSet)
{
	//////////////////////
	//Load Image
	LoadCurrentImage(msCurrentGameScreenImage);

	//////////////////////
	//Draw Image
	if(mpCurrentImage)
	{
		cVector3f vPos(0,mfImageY, 0.5f);
		vPos.x = 400 - mpCurrentImage->GetImageSize().x/2.0f;

		apSet->DrawGfx(mpCurrentImage, vPos,-1, cColor(1,1,1,mfLoadingAlpha));
	}

	//////////////////////
	//Draw Text
	if(msCurrentGameScreenTextEntry != "")
	{
		///////////////////
		//Text
		tWStringVec vTextRows;
		mpFontDefault->GetWordWrapRows(mfTextMaxWidth, mvTextFontSize.y, mvTextFontSize, kTranslate(msLoadTextCat, msCurrentGameScreenTextEntry),&vTextRows);

		float fT = cMath::SmoothCurve(mfLoadingAlpha);
		float fY = mfTextWithImageY*fT + mfTextAloneY*(1.0f-fT);
		cVector3f vTextPos(400-mfTextMaxWidth/2,fY,1);
		for(size_t i=0; i<vTextRows.size(); ++i)
		{
			apSet->DrawFont(vTextRows[i], mpFontDefault, vTextPos, mvTextFontSize, cColor(1,1));
			vTextPos.y += mvTextFontSize.y+2;
		}

		///////////////////
		//Loading
		tWString sLoading = kTranslate("General", "Loading");
		cVector3f vPos(400, mfLoadingY,1);

		apSet->DrawFont(sLoading, mpFontDefault, vPos, mvLoadingFontSize, cColor(1,0,0,mfLoadingAlpha), eFontAlign_Center);
	}
	//////////////////////
	//Draw loading only
	else
	{
		tWString sLoading = kTranslate("General", "Loading");
		cVector3f vPos(400, 300-mvLoadingFontSize.y/2,1);

		apSet->DrawFont(sLoading, mpFontDefault, vPos, mvLoadingFontSize, cColor(1,1), eFontAlign_Center);
	}
}

//-----------------------------------------------------------------------

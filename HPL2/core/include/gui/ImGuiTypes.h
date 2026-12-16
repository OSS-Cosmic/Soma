/*
 * HPL3 immediate-mode GUI data types (retail hpl::cImGui* in Soma.bin.x86_64).
 *
 * Member names, types and order match SOMA's script API (hps_api.hps), so the
 * script value types alias these classes directly. Defaults follow the retail
 * constructors: colours white, UVs 0..1, Gfx on the Alpha material, fonts on
 * FontNormal at 16x16; a widget default size of -1 means "use the gfx size".
 */
#pragma once

#include "graphics/Color.h"
#include "gui/GuiTypes.h"
#include "math/MathTypes.h"
#include "system/SystemTypes.h"

namespace hpl {

	enum eImGuiAction
	{
		eImGuiAction_MouseRight,
		eImGuiAction_MouseLeft,
		eImGuiAction_Confirm,
		eImGuiAction_Cancel,
		eImGuiAction_Up,
		eImGuiAction_Down,
		eImGuiAction_Right,
		eImGuiAction_Left,
		eImGuiAction_ScrollUp,
		eImGuiAction_ScrollDown,
		eImGuiAction_LastEnum
	};

	enum eImGuiAlign
	{
		eImGuiAlign_TopLeft,
		eImGuiAlign_BottomLeft,
		eImGuiAlign_CenterLeft,
		eImGuiAlign_TopRight,
		eImGuiAlign_BottomRight,
		eImGuiAlign_CenterRight,
		eImGuiAlign_CenterCenter,
		eImGuiAlign_TopCenter,
		eImGuiAlign_BottomCenter,
		eImGuiAlign_LastEnum
	};

	enum eImGuiWrap { eImGuiWrap_None, eImGuiWrap_X, eImGuiWrap_Y, eImGuiWrap_XY, eImGuiWrap_LastEnum };

	enum eImGuiGfx
	{
		eImGuiGfx_Image,
		eImGuiGfx_ImageAnimated,
		eImGuiGfx_Texture,
		eImGuiGfx_TextureAnimated,
		eImGuiGfx_Special,
		eImGuiGfx_LastEnum
	};

	enum eImGuiWrapMode { eImGuiWrapMode_Wrap, eImGuiWrapMode_Mirror, eImGuiWrapMode_LastEnum };

	enum eImGuiLayout { eImGuiLayout_XY, eImGuiLayout_X, eImGuiLayout_X_Tabbed, eImGuiLayout_Y, eImGuiLayout_LastEnum };

	enum eImGuiWindowHeader { eImGuiWindowHeader_Full, eImGuiWindowHeader_FitCaption };

	enum eImGuiGaugeOrientation { eImGuiGaugeOrientation_Hori, eImGuiGaugeOrientation_Vert };

	enum eEasing
	{
		eEasing_Linear,
		eEasing_SineIn, eEasing_SineOut, eEasing_SineInOut,
		eEasing_QuadIn, eEasing_QuadOut, eEasing_QuadInOut,
		eEasing_CubicIn, eEasing_CubicOut, eEasing_CubicInOut,
		eEasing_QuartIn, eEasing_QuartOut, eEasing_QuartInOut,
		eEasing_QuintIn, eEasing_QuintOut, eEasing_QuintInOut,
		eEasing_ExpoIn, eEasing_ExpoOut, eEasing_ExpoInOut,
		eEasing_CircIn, eEasing_CircOut, eEasing_CircInOut,
		eEasing_BackIn, eEasing_BackOut, eEasing_BackInOut,
		eEasing_ElasticIn, eEasing_ElasticOut, eEasing_ElasticInOut,
		eEasing_BounceIn, eEasing_BounceOut, eEasing_BounceInOut,
		eEasing_LastEnum
	};

	class cImGuiFont
	{
	public:
		cImGuiFont() = default;
		cImGuiFont(const tString& asFile, const cVector2f& avSize) : mvSize(avSize), msFile(asFile) {}

		void SetFile(const tString& asFile){ msFile = asFile; }
		const tString& GetFile() const { return msFile; }

		eGuiMaterial mMaterial = eGuiMaterial_FontNormal;
		cColor mColor = cColor(1,1,1,1);
		cVector2f mvSize = cVector2f(16.0f,16.0f);
		tString msFile;
	};

	class cImGuiGfx
	{
	public:
		cImGuiGfx() = default;
		explicit cImGuiGfx(const tString& asFile, eGuiMaterial aMaterial=eGuiMaterial_Alpha, eImGuiGfx aType=eImGuiGfx_Image) : mMaterial(aMaterial), mType(aType), msFile(asFile) {}
		cImGuiGfx(const tString& asFile, eImGuiGfx aType) : mType(aType), msFile(asFile) {}

		void SetFile(const tString& asFile){ msFile = asFile; }
		const tString& GetFile() const { return msFile; }

		eGuiMaterial mMaterial = eGuiMaterial_Alpha;
		cColor mColor = cColor(1,1,1,1);
		eImGuiGfx mType = eImGuiGfx_Image;
		eImGuiWrapMode mWrapMode = eImGuiWrapMode_Wrap;
		cVector3f mvOffset;
		float mfAnimationTime = 1.0f;
		bool mbCrossfadeAnimation = false;
		cVector2f mvUVMin;
		cVector2f mvUVMax = cVector2f(1.0f,1.0f);
		bool mbUVFlipH = false;
		bool mbUVFlipV = false;
		cColor mColorCornerTopLeft = cColor(1,1,1,1);
		cColor mColorCornerTopRight = cColor(1,1,1,1);
		cColor mColorCornerBotRight = cColor(1,1,1,1);
		cColor mColorCornerBotLeft = cColor(1,1,1,1);
		tString msFile;
	};

	class cImGuiFrameGfx
	{
	public:
		cImGuiGfx mGfxBackground;
		cImGuiGfx mGfxCornerTopRight;
		cImGuiGfx mGfxCornerBottomRight;
		cImGuiGfx mGfxCornerBottomLeft;
		cImGuiGfx mGfxCornerTopLeft;
		cImGuiGfx mGfxBorderTop;
		cImGuiGfx mGfxBorderRight;
		cImGuiGfx mGfxBorderBottom;
		cImGuiGfx mGfxBorderLeft;
		cColor mColorCornerTopLeft = cColor(1,1,1,1);
		cColor mColorCornerTopRight = cColor(1,1,1,1);
		cColor mColorCornerBotRight = cColor(1,1,1,1);
		cColor mColorCornerBotLeft = cColor(1,1,1,1);
	};

	class cImGuiButtonData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		bool mbUseFrame = false;
		cImGuiFrameGfx mGfxFrame;
		bool mbUseInFocusColor = false;
		cColor mColorInFocus = cColor(1,1,1,1);
		bool mbUseInFocusGfx = false;
		cImGuiGfx mGfxInFocus;
		bool mbUseTriggeredColor = false;
		cColor mColorTriggered = cColor(1,1,1,1);
		bool mbUseTriggeredGfx = false;
		cImGuiGfx mGfxTriggered;
		bool mbUseTriggeredAndInFocusColor = false;
		cColor mColorTriggeredAndInFocus = cColor(1,1,1,1);
		bool mbClipText = false;
		float mfClipAreaPaddingLeft = 0;
		float mfClipAreaPaddingRight = 0;
		float mfScrollSpeed = 0;
		float mfScrollStartDelay = 0;
		float mfScrollResetDelay = 0;
	};

	class cImGuiWindowData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		eImGuiWindowHeader mHeaderType = eImGuiWindowHeader_Full;
		cImGuiFrameGfx mGfxWindowData;
		bool mbUseHeader = true;      // retail default
		cVector3f mvLabelOffset;
		float mfCaptionSizeMul = 1.0f; // retail default
		cImGuiFrameGfx mGfxLabelData;
		float mfLabelPaddingTop = 0;
		float mfLabelPaddingRight = 0;
		float mfLabelPaddingBottom = 0;
		float mfLabelPaddingLeft = 0;
		float mfLabelMinWidth = 0;
		float mfPaddingTop = 0;
		float mfPaddingRight = 0;
		float mfPaddingBottom = 0;
		float mfPaddingLeft = 0;
	};

	class cImGuiLabelData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		// Left: SOMA scripts lay labels out in full-width boxes at a column
		// (e.g. the laptop mail "FROM:" / value pairs) and set Center/Right
		// explicitly where they want it.
		eFontAlign mFontAlign = eFontAlign_Left;
		bool mbUseDisabledColor = false;
		float mbScrolling = 0;
		float mfScrollSpeed = 0;
		float mfScrollStartDelay = 0;
		float mfScrollResetDelay = 0;
	};

	class cImGuiSliderData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		bool mbUseButtonGfx = false;
		cImGuiGfx mGfxButton;
		cVector2f mvButtonSize;
		bool mbUseBaseInFocusGfx = false;
		cImGuiGfx mGfxBaseInFocus;
		bool mbUseButtonInFocusGfx = false;
		cImGuiGfx mGfxButtonInFocus;
		bool mbUseButtonTriggeredGfx = false;
		cImGuiGfx mGfxButtonTriggered;
		float mfRepeatDelay = 0;
		float mfDefaultStepSize = 0;
	};

	class cImGuiTextFrameData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
	};

	class cImGuiMultiSelectData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		bool mbUseBackgroundInFocusGfx = false;
		cImGuiGfx mGfxBackgroundInFocus;
		cVector2f mvArrowSize;
		bool mbUseArrowInFocusGfx = false;
		cImGuiGfx mGfxArrowRight;
		cImGuiGfx mGfxArrowRightInFocus;
		cImGuiGfx mGfxArrowLeft;
		cImGuiGfx mGfxArrowLeftInFocus;
	};

	class cImGuiGaugeData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		cImGuiFrameGfx mGfxFrame;
		bool mbUseFrame = false;
		cImGuiGfx mGfxFill;
		bool mbUseFillUV = false;
		eImGuiGaugeOrientation mOrientation = eImGuiGaugeOrientation_Hori;
		cVector2f mvPadding;
	};

	class cImGuiFrameData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		cImGuiFrameGfx mFrameGfx;
	};

	class cImGuiCheckBoxData
	{
	public:
		cColor mColorBase = cColor(1,1,1,1);
		cColor mColorText = cColor(1,1,1,1);
		cColor mColorDisabled = cColor(1,1,1,1);
		cVector2f mvDefaultSize = cVector2f(-1.0f,-1.0f);
		bool mbUseBackgroundGfx = false;
		cImGuiGfx mGfxBackground;
		cImGuiFont mFont;
		eFontAlign mFontAlign = eFontAlign_Center;
		bool mbUseDisabledColor = false;
		bool mbUseBackgroundInFocusGfx = false;
		cImGuiGfx mGfxBackgroundInFocus;
		cVector2f mvBoxSize;
		cImGuiGfx mGfxBox;
		cVector2f mvCheckOverlaySize;
		cImGuiGfx mGfxCheckOverlay;
		bool mbUseBoxInFocusGfx = false;
		cImGuiGfx mGfxBoxInFocus;
	};

}

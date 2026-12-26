#include "gui/GuiGfxElement.h"
#include "gui/GuiMaterial.h"
#include "gui/GuiPopUp.h"
#include "gui/GuiPopUpColorPicker.h"
#include "gui/GuiPopUpFilePicker.h"
#include "gui/GuiPopUpMessageBox.h"
#include "gui/GuiSet.h"
#include "gui/GuiSkin.h"
#include "gui/ImGui.h"
#include "gui/Widget.h"
#include "gui/WidgetBaseClasses.h"
#include "gui/WidgetButton.h"
#include "gui/WidgetCheckBox.h"
#include "gui/WidgetComboBox.h"
#include "gui/WidgetContextMenu.h"
#include "gui/WidgetDummy.h"
#include "gui/WidgetFrame.h"
#include "gui/WidgetGroup.h"
#include "gui/WidgetImage.h"
#include "gui/WidgetLabel.h"
#include "gui/WidgetListBox.h"
#include "gui/WidgetMainMenu.h"
#include "gui/WidgetMenu.h"
#include "gui/WidgetMenuItem.h"
#include "gui/WidgetMultiPropertyListBox.h"
#include "gui/WidgetSlider.h"
#include "gui/WidgetTabFrame.h"
#include "gui/WidgetTextBox.h"
#include "gui/WidgetWindow.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "scriptarray.h"

namespace hpl {

template<class T>
static void BindWidgetMethods(cReflectClass<T> binding) {
  binding.template Method<&T::Update>("void Update(float afTimeStep)");
  binding.template Method<&T::Init>("void Init()");
  binding.template Method<&T::SetToolTip>("void SetToolTip(const tWString&in asToolTip)");
  binding.template Method<&T::GetToolTip>("const tWString& GetToolTip()");
  binding.template Method<&T::SetToolTipEnabled>("void SetToolTipEnabled(bool abX)");
  binding.template Method<&T::AttachChild>("void AttachChild(iWidget@ apChild)");
  binding.template Method<&T::RemoveChild>("void RemoveChild(iWidget@ apChild)");
  binding.template Method<&T::GetSet>("cGuiSet@ GetSet()");
  binding.template Method<&T::GetParent>("iWidget@ GetParent()");
  binding.template Method<&T::SetEnabled>("void SetEnabled(bool abX)");
  binding.template Method<&T::IsEnabled>("bool IsEnabled()");
  binding.template Method<&T::SetVisible>("void SetVisible(bool abX)");
  binding.template Method<&T::IsVisible>("bool IsVisible()");
  binding.template Method<&T::HasFocus>("bool HasFocus()");
  binding.template Method<&T::SetName>("void SetName(const tString&in asName)");
  binding.template Method<&T::GetName>("const tString& GetName() const");
  binding.template Method<&T::SetText>("void SetText(const tWString&in asText)");
  binding.template Method<&T::GetText>("const tWString& GetText() const");
  binding.template Method<&T::GetDefaultFontType>("iFontData@ GetDefaultFontType() const");
  binding.template Method<&T::SetDefaultFontType>("void SetDefaultFontType(iFontData@ apFont)");
  binding.template Method<&T::GetDefaultFontColor>("const cColor& GetDefaultFontColor() const");
  binding.template Method<&T::SetDefaultFontColor>("void SetDefaultFontColor(const cColor&in aColor)");
  binding.template Method<&T::GetDefaultFontSize>("const cVector2f& GetDefaultFontSize() const");
  binding.template Method<&T::SetDefaultFontSize>("void SetDefaultFontSize(const cVector2f&in avSize)");
  binding.template Method<&T::SetClipActive>("void SetClipActive(bool abX)");
  binding.template Method<&T::GetClipActive>("bool GetClipActive() const");
  binding.template Method<&T::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.template Method<&T::SetGlobalPosition>("void SetGlobalPosition(const cVector3f&in avPos)");
  binding.template Method<&T::GetLocalPosition>("const cVector3f& GetLocalPosition() const");
  binding.template Method<&T::GetGlobalPosition>("const cVector3f& GetGlobalPosition()");
  binding.template Method<&T::SetChildrenOffset>("void SetChildrenOffset(const cVector3f&in)");
  binding.template Method<&T::GetChildrenOffset>("const cVector3f& GetChildrenOffset() const");
  binding.template Method<&T::SetAffectedByScroll>("void SetAffectedByScroll(bool abX)");
  binding.template Method<&T::SetScrollAmount>("void SetScrollAmount(const cVector3f&in avX)");
  binding.template Method<&T::GetScrollAmount>("const cVector3f& GetScrollAmount() const");
  binding.template Method<&T::CenterGlobalPositionInSet>("void CenterGlobalPositionInSet()");
  binding.template Method<&T::SetSize>("void SetSize(const cVector2f&in avSize)");
  binding.template Method<&T::SetColorMul>("void SetColorMul(const cColor&in aColor)");
  binding.template Method<&T::GetColorMul>("const cColor& GetColorMul() const");
  binding.template Method<&T::ClipsGraphics>("bool ClipsGraphics()");
  binding.template Method<&T::GetMouseIsOver>("bool GetMouseIsOver() const");
  binding.template Method<&T::IsConnectedTo>("bool IsConnectedTo(iWidget@ apWidget, bool abIsStartWidget=true)");
  binding.template Method<&T::IsConnectedToChildren>("bool IsConnectedToChildren()");
  binding.template Method<&T::SetConnectedToChildren>("void SetConnectedToChildren(bool abX)");
  binding.template Method<&T::GetPointerGfx>("cGuiGfxElement@ GetPointerGfx()");
  binding.template Method<&T::SetGlobalKeyPressListener>("void SetGlobalKeyPressListener(bool abX)");
  binding.template Method<&T::IsGlobalKeyPressListener>("bool IsGlobalKeyPressListener() const");
  binding.template Method<&T::SetUserValue>("void SetUserValue(int alX)");
  binding.template Method<&T::GetUserValue>("int GetUserValue() const");
  binding.template Method<&T::SetCallbacksDisabled>("void SetCallbacksDisabled(bool abX)");
  binding.template Method<&T::GetCallbacksDisabled>("bool GetCallbacksDisabled() const");
  binding.template Method<&T::HasFocusNavigation>("bool HasFocusNavigation()");
  binding.template Method<&T::SetGlobalUIInputListener>("void SetGlobalUIInputListener(bool abX)");
  binding.template Method<&T::IsGlobalUIInputListener>("bool IsGlobalUIInputListener()");
}

template<class T>
static void BindWidgetMenuMethods(cReflectClass<T> binding) {
  binding.template Method<&T::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.template Method<&T::AddMenuItem>("cWidgetMenuItem@ AddMenuItem(const tWString&in asText)");
  binding.template Method<&T::AddSeparator>("void AddSeparator()");
  binding.template Method<&T::ClearMenuItems>("void ClearMenuItems()");
  binding.template Method<&T::SetParentItem>("void SetParentItem( cWidgetMenuItem@ apParentItem )");
  binding.template Method<&T::GetParentItem>("cWidgetMenuItem@ GetParentItem()");
  binding.template Method<&T::GetParentMenu>("iWidgetMenu@ GetParentMenu()");
  binding.template Method<&T::SetPrevAttention>("void SetPrevAttention(iWidget@ apWidget)");
  binding.template Method<&T::SetHighlightedItem>("void SetHighlightedItem( cWidgetMenuItem@ apItem )");
  binding.template Method<&T::Hide>("void Hide()");
  binding.template Method<&T::SetMustHide>("void SetMustHide(bool abX)");
  binding.template Method<&T::IsSubmenuOpen>("bool IsSubmenuOpen()");
  binding.template Method<&T::GetTopMostMenu>("iWidgetMenu@ GetTopMostMenu()");
  binding.template Method<&T::SetTextPos>("void SetTextPos(const cVector3f&in avPos)");
  binding.template Method<&T::SetArrowPos>("void SetArrowPos(const cVector3f&in avPos)");
  binding.template Method<&T::SetCheckPos>("void SetCheckPos(const cVector3f&in avPos)");
  binding.template Method<&T::GetTextOffset>("const cVector3f& GetTextOffset()");
  binding.template Method<&T::GetArrowOffset>("const cVector3f& GetArrowOffset()");
  binding.template Method<&T::GetCheckOffset>("const cVector3f& GetCheckOffset()");
  binding.template Method<&T::GetMenuItemWidth>("float GetMenuItemWidth()");
}

template<class T>
static void BindGuiPopUpMethods(cReflectClass<T> binding) {
  binding.template Method<&T::SetKillOnEscapeKey>("void SetKillOnEscapeKey(bool abX)");
  binding.template Method<&T::GetKillOnEscapeKey>("bool GetKillOnEscapeKey()");
  binding.template Method<&T::SetNextFocusWidget>("void SetNextFocusWidget(iWidget@ apNewFocused)");
}

void cGuiGfxAnimation::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiGfxAnimation>("cGuiGfxAnimation");
  binding.Method<&cGuiGfxAnimation::AddFrame>("void AddFrame(int alNum)");
  binding.Method<&cGuiGfxAnimation::SetFrameLength>("void SetFrameLength(float afLength)");
}

void cGuiGfxElement::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiGfxElement>("cGuiGfxElement");
  binding.Method<&cGuiGfxElement::SetOffset>("void SetOffset(const cVector3f&in avOffset)");
  binding.Method<&cGuiGfxElement::GetOffset>("const cVector3f& GetOffset()");
  binding.Method<&cGuiGfxElement::SetActiveSize>("void SetActiveSize(const cVector2f&in avSize)");
  binding.Method<&cGuiGfxElement::GetActiveSize>("const cVector2f& GetActiveSize()");
  binding.Method<&cGuiGfxElement::CreateAnimtion>("cGuiGfxAnimation@ CreateAnimtion(const tString&in asName)");
  binding.Method<&cGuiGfxElement::PlayAnimation>("void PlayAnimation(int alNum)");
  binding.Method<&cGuiGfxElement::GetAnimation>("cGuiGfxAnimation@ GetAnimation(int alIdx)");
  binding.Method<&cGuiGfxElement::SetAnimationTime>("void SetAnimationTime(float afTime)");
  binding.Method<&cGuiGfxElement::SetAnimationPaused>("void SetAnimationPaused(bool abX)");
  binding.Method<&cGuiGfxElement::SetColor>("void SetColor(const cColor &in aColor)");
  binding.Method<&cGuiGfxElement::SetFlipUvYAxis>("void SetFlipUvYAxis(bool abX)");
  binding.Method<&cGuiGfxElement::GetFlipUvYAxis>("bool GetFlipUvYAxis()");
  binding.Adapter<[](cGuiGfxElement* self) -> const cVector2f& { // HPL2 returns it by value
    static thread_local cVector2f vSize;
    vSize = self->GetImageSize();
    return vSize;
  }>("const cVector2f& GetImageSize()");
}

void cGuiGlobalShortcut::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiGlobalShortcut>("cGuiGlobalShortcut");
  binding.Method<&cGuiGlobalShortcut::IsEnabled>("bool IsEnabled()");
  binding.Method<&cGuiGlobalShortcut::SetEnabled>("void SetEnabled(bool abX)");
  binding.Method<&cGuiGlobalShortcut::Exec>("bool Exec()");
  binding.Method<&cGuiGlobalShortcut::ToString>("tString ToString()");
}

void cGuiPopUpColorPicker::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiPopUpColorPicker>("cGuiPopUpColorPicker");
  binding.Cast<iGuiPopUp>("iGuiPopUp");
  BindGuiPopUpMethods(binding);
  binding.Method<&cGuiPopUpColorPicker::SetColor>("void SetColor(const cColor&in aX)");
  binding.Method<&cGuiPopUpColorPicker::GetColor>("const cColor& GetColor()");
  binding.Method<&cGuiPopUpColorPicker::GetHSB>("const cVector3f& GetHSB()");
  binding.Method<&cGuiPopUpColorPicker::GetOldColor>("const cColor& GetOldColor()");
  binding.Method<&cGuiPopUpColorPicker::SetShowTransPreview>("void SetShowTransPreview(bool abX)");
}

void cGuiPopUpFilePicker::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiPopUpFilePicker>("cGuiPopUpFilePicker");
  binding.Cast<iGuiPopUp>("iGuiPopUp");
  BindGuiPopUpMethods(binding);
  binding.Method<&cGuiPopUpFilePicker::Init>("void Init()");
}

void cGuiPopUpMessageBox::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiPopUpMessageBox>("cGuiPopUpMessageBox");
  binding.Cast<iGuiPopUp>("iGuiPopUp");
  BindGuiPopUpMethods(binding);
}

void cGuiSet::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiSet>("cGuiSet");
  binding.Method<&cGuiSet::DestroyAllWidgets>("void DestroyAllWidgets()");
  binding.Method<&cGuiSet::ResetMouseOver>("void ResetMouseOver()");
  binding.Adapter<[](cGuiSet* self, cGuiGfxElement* a0, const cVector3f& a1) -> void { self->DrawGfx(a0, a1); }>("void DrawGfx(cGuiGfxElement@ apGfx, const cVector3f &in avPos)");
  binding.Adapter<[](cGuiSet* self, cGuiGfxElement* a0, const cVector3f& a1, const cVector2f& a2, const cColor& a3) -> void { self->DrawGfx(a0, a1, a2, a3); }>("void DrawGfx(cGuiGfxElement@ apGfx, const cVector3f &in avPos, const cVector2f &in avSize, const cColor&in aColor)");
  binding.Method<&cGuiSet::DrawGfx>("void DrawGfx(cGuiGfxElement@ apGfx, const cVector3f &in avPos, const cVector2f &in avSize, const cColor&in aColor, eGuiMaterial aMaterial, float afRotationAngle, bool abUseCustomPivot, const cVector3f&in avCustomPivot)");
  binding.Adapter<[](cGuiSet* self, const std::wstring& text, iFontData* font, const cVector3f& pos, const cVector2f& size, const cColor& color, eFontAlign align, eGuiMaterial material) {
    if (font) self->DrawFont(text, font, pos, size, color, align, material);
  }>("void DrawFontEx(const tWString &in asText, iFontData @apFont, const cVector3f &in avPos, const cVector2f &in avSize, const cColor&in aColor, eFontAlign aAlign, eGuiMaterial aMaterial)");
  binding.Adapter<[](cGuiSet* self, const std::wstring& a0, iFontData* a1, const cVector3f& a2, const cVector2f& a3, const cColor& a4) -> void { self->DrawFont(a0, a1, a2, a3, a4); }>("void DrawFont(const tWString &in asText, iFontData @apFont, const cVector3f &in avPos, const cVector2f &in avSize, const cColor&in aColor)");
  binding.Adapter<[](cGuiSet* self, int a0, const cVector3f& a1, const cVector2f& a2, const std::wstring& a3, iWidget* a4, const std::string& a5) -> cWidgetWindow* { return self->CreateWidgetWindow(a0, a1, a2, a3, a4, a5); }>("cWidgetWindow@ CreateWidgetWindow(int alFlags, const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetFrame>("cWidgetFrame@ CreateWidgetFrame( const cVector3f &in avLocalPos, const cVector2f &in avSize, bool abDrawFrame, iWidget @apParent, bool abHScrollBar, bool abVScrollBar, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetButton>("cWidgetButton@ CreateWidgetButton(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, bool abToggleable, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetLabel>("cWidgetLabel@ CreateWidgetLabel(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetTextBox>("cWidgetTextBox@ CreateWidgetTextBox(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, eWidgetTextBoxInputType aeType, float afNumericAdd, bool abShowButtons, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetCheckBox>("cWidgetCheckBox@ CreateWidgetCheckBox(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetImage>("cWidgetImage@ CreateWidgetImage(const tString &in asFile, const cVector3f &in avLocalPos, const cVector2f &in avSize, eGuiMaterial aMaterial, bool abAnimate, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetListBox>("cWidgetListBox@ CreateWidgetListBox(const cVector3f &in avLocalPos, const cVector2f &in avSize, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetMultiPropertyListBox>("cWidgetMultiPropertyListBox@ CreateWidgetMultiPropertyListBox(const cVector3f&in avLocalPos, const cVector2f&in avSize, iWidget@ apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetComboBox>("cWidgetComboBox@ CreateWidgetComboBox(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetMenuItem>("cWidgetMenuItem@ CreateWidgetMenuItem(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetContextMenu>("cWidgetContextMenu@ CreateWidgetContextMenu(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetMainMenu>("cWidgetMainMenu@ CreateWidgetMainMenu(iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetTabFrame>("cWidgetTabFrame@ CreateWidgetTabFrame(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, bool abAllowHScroll, bool abAllowVScroll, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetGroup>("cWidgetGroup@ CreateWidgetGroup(const cVector3f &in avLocalPos, const cVector2f &in avSize, const tWString &in asText, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::CreateWidgetDummy>("cWidgetDummy@ CreateWidgetDummy(const cVector3f &in avLocalPos, iWidget @apParent, const tString&in asName )");
  binding.Method<&cGuiSet::GetWidgetFromName>("iWidget@ GetWidgetFromName(const tString&in asName)");
  binding.Method<&cGuiSet::DestroyWidget>("void DestroyWidget(iWidget @apWidget, bool abDestroyChildren)");
  binding.Method<&cGuiSet::IsValidWidget>("bool IsValidWidget(iWidget @apWidget)");
  binding.Method<&cGuiSet::ShowContextMenu>("void ShowContextMenu( cWidgetContextMenu@ apMenu, const cVector3f&in avPosition )");
  binding.Method<&cGuiSet::RemoveWindow>("void RemoveWindow(cWidgetWindow@ apWin)");
  binding.Method<&cGuiSet::SetLastWindowZ>("void SetLastWindowZ(float afX)");
  binding.Method<&cGuiSet::SetWindowOnTop>("void SetWindowOnTop(cWidgetWindow@ apWin)");
  binding.Method<&cGuiSet::SetActive>("void SetActive(bool abX)");
  binding.Method<&cGuiSet::IsActive>("bool IsActive()");
  binding.Method<&cGuiSet::GetName>("const tString& GetName()");
  binding.Method<&cGuiSet::SetDrawMouse>("void SetDrawMouse(bool abX)");
  binding.Method<&cGuiSet::GetDrawMouse>("bool GetDrawMouse()");
  binding.Method<&cGuiSet::SetMouseZ>("void SetMouseZ(float afZ)");
  binding.Method<&cGuiSet::GetMouseZ>("float GetMouseZ()");
  binding.Method<&cGuiSet::SetMouseMovementEnabled>("void SetMouseMovementEnabled(bool abX)");
  binding.Method<&cGuiSet::GetMouseMovementEnabled>("bool GetMouseMovementEnabled()");
  binding.Method<&cGuiSet::GetMousePos>("const cVector2f& GetMousePos()");
  binding.Method<&cGuiSet::SetRootWidgetClips>("void SetRootWidgetClips(bool abX)");
  binding.Method<&cGuiSet::GetRootWidgetClips>("bool GetRootWidgetClips()");
  binding.Method<&cGuiSet::SetVirtualSize>("void SetVirtualSize(const cVector2f&in avSize, float afMinZ, float afMaxZ, const cVector2f&in avOffset)");
  binding.Method<&cGuiSet::GetVirtualSizeOffset>("const cVector2f& GetVirtualSizeOffset()");
  binding.Method<&cGuiSet::SetFocusedWidget>("void SetFocusedWidget(iWidget@ apWidget, bool abCheckForValidity=false)");
  binding.Method<&cGuiSet::GetFocusedWidget>("iWidget@ GetFocusedWidget()");
  binding.Adapter<[](cGuiSet* self, iWidget* a0, bool a1) -> void { self->SetAttentionWidget(a0, a1); }>("void SetAttentionWidget(iWidget @apWidget, bool abClearFocus)");
  binding.Method<&cGuiSet::GetAttentionWidget>("iWidget@ GetAttentionWidget()");
  binding.Method<&cGuiSet::SetIs3D>("void SetIs3D(bool abX)");
  binding.Method<&cGuiSet::Is3D>("bool Is3D()");
  binding.Method<&cGuiSet::GetDrawPriority>("int GetDrawPriority()");
  binding.Method<&cGuiSet::SetDrawPriority>("void SetDrawPriority(int alPrio)");
  binding.Method<&cGuiSet::SetCurrentPointer>("void SetCurrentPointer(cGuiGfxElement @apGfx)");
  binding.Method<&cGuiSet::GetCurrentPointer>("cGuiGfxElement@ GetCurrentPointer()");
  binding.Method<&cGuiSet::Set3DSize>("void Set3DSize(const cVector3f&in avSize)");
  binding.Method<&cGuiSet::Get3DSize>("const cVector3f& Get3DSize()");
  binding.Method<&cGuiSet::SetCullBackface>("void SetCullBackface(bool abX)");
  binding.Method<&cGuiSet::GetCullBackface>("bool GetCullBackface()");
  binding.Adapter<[](cGuiSet* self, const script::ScriptMatrix& a0) -> void { self->Set3DTransform(a0); }>("void Set3DTransform(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cGuiSet* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->Get3DTransform())); return m; }>("const cMatrixf& Get3DTransform()");
  binding.Method<&cGuiSet::HasFocus>("bool HasFocus()");
  binding.Method<&cGuiSet::SetSkin>("void SetSkin(cGuiSkin@ apSkin)");
  binding.Method<&cGuiSet::GetSkin>("cGuiSkin@ GetSkin()");
  binding.Adapter<[](cGuiSet* self) -> const cVector2f& { // HPL2 returns it by value
    static thread_local cVector2f vSize;
    vSize = self->GetVirtualSize();
    return vSize;
  }>("const cVector2f& GetVirtualSize()");
}

void cGuiSkin::Reflect(IReflection& context) {
  auto binding = context.Class<cGuiSkin>("cGuiSkin");
  binding.Method<&cGuiSkin::GetName>("const tString& GetName()");
  binding.Method<&cGuiSkin::LoadFromFile>("bool LoadFromFile(const tWString&in asFile)");
}

// void GetFontWordWrapRows(const cImGuiFont&in, float, const tWString&in, float,
//                          array<tWString>&out, array<bool>&out)
static void ImGuiFontWordWrapRows(asIScriptGeneric *g) {
  auto *self = static_cast<cImGui *>(g->GetObject());
  const cImGuiFont &font = **static_cast<cImGuiFont **>(g->GetAddressOfArg(0));
  float sizeMul = g->GetArgFloat(1);
  const std::wstring &text = **static_cast<std::wstring **>(g->GetAddressOfArg(2));
  float lineWidth = g->GetArgFloat(3);
  auto *outLines = *static_cast<CScriptArray **>(g->GetAddressOfArg(4));
  auto *outNewLine = g->GetArgCount() > 5 ? *static_cast<CScriptArray **>(g->GetAddressOfArg(5)) : nullptr;
  if (self == nullptr || script::IsNullObject(self)) return;
  std::vector<tWString> lines;
  std::vector<bool> newLines;
  self->GetFontWordWrapRows(font, sizeMul, text, lineWidth, lines, newLines);
  if (outLines)
    for (auto &l : lines) outLines->InsertLast(&l);
  if (outNewLine)
    for (bool b : newLines) outNewLine->InsertLast(&b);
}

void cImGui::Reflect(IReflection& context) {
  auto binding = context.Class<cImGui>("cImGui");
  binding.Method<&cImGui::Begin>("void Begin(float afTimeStep)");
  binding.Method<&cImGui::End>("void End()");
  binding.Method<&cImGui::DestroyAssets>("void DestroyAssets()");
  binding.Method<&cImGui::ClearStates>("void ClearStates()");
  binding.Method<&cImGui::SendMousePosition>("void SendMousePosition(const cVector2l&in avPos, const cVector2l&in avRel)");
  binding.Method<&cImGui::SendMouseVirtualPosition>("void SendMouseVirtualPosition(const cVector2f&in avPos, const cVector2f&in avRel)");
  binding.Method<&cImGui::SendAction>("void SendAction(eImGuiAction aAction, bool abDown, bool abTriggered)");
  binding.Method<&cImGui::ActionTriggered>("bool ActionTriggered(eImGuiAction aAction, bool abCheckIfUsed=false)");
  binding.Method<&cImGui::ActionIsDown>("bool ActionIsDown(eImGuiAction aAction, bool abCheckIfUsed=false)");
  binding.Method<&cImGui::GetMouseRel>("const cVector2f& GetMouseRel()");
  binding.Method<&cImGui::GetMouseRel3D>("cVector3f GetMouseRel3D()");
  binding.Method<&cImGui::GetMousePosition>("const cVector2f& GetMousePosition()");
  binding.Method<&cImGui::GetMousePosition3D>("cVector3f GetMousePosition3D()");
  binding.Method<&cImGui::CheckMouseHasMoved>("bool CheckMouseHasMoved()");
  binding.Method<&cImGui::SetFocus>("void SetFocus(const tString&in asWidgetName)");
  binding.Method<&cImGui::SetAlignment>("void SetAlignment(eImGuiAlign aAlign)");
  binding.Method<&cImGui::SetUIMoveGroupFlags>("void SetUIMoveGroupFlags(int alGroupFlags)");
  binding.Method<&cImGui::SetUIMoveWrapMode>("void SetUIMoveWrapMode(eImGuiWrap aWrap)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, int a1) -> int { return self->GetStateInt(a0, a1); }>("int GetStateInt(uint64 alId, int alDefault=0)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1) -> int { return self->GetStateInt(a0, a1); }>("int GetStateInt(const tString&in asVarName, int alDefault=0)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, float a1) -> float { return self->GetStateFloat(a0, a1); }>("float GetStateFloat(uint64 alId, float afDefault=0.0f)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1) -> float { return self->GetStateFloat(a0, a1); }>("float GetStateFloat(const tString&in asVarName, float afDefault=0.0f)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, const cVector3f& a1) -> cVector3f { return self->GetStateVector3f(a0, a1); }>("cVector3f GetStateVector3f(uint64 alId, const cVector3f&in avDefault=0.0f)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const cVector3f& a1) -> cVector3f { return self->GetStateVector3f(a0, a1); }>("cVector3f GetStateVector3f(const tString&in asVarName, const cVector3f&in avDefault=cVector3f(0.0f))");
  binding.Adapter<[](cImGui* self, unsigned long long a0, const cColor& a1) -> cColor { return self->GetStateColor(a0, a1); }>("cColor GetStateColor(uint64 alId, const cColor&in aDefault=cColor(1, 1))");
  binding.Adapter<[](cImGui* self, const std::string& a0, const cColor& a1) -> cColor { return self->GetStateColor(a0, a1); }>("cColor GetStateColor(const tString&in asVarName, const cColor&in aDefault=cColor(1, 1))");
  binding.Adapter<[](cImGui* self, unsigned long long a0, int a1) -> void { self->SetStateInt(a0, a1); }>("void SetStateInt(uint64 alId, int alVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1) -> void { self->SetStateInt(a0, a1); }>("void SetStateInt(const tString&in asVarName , int alVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, float a1) -> void { self->SetStateFloat(a0, a1); }>("void SetStateFloat(uint64 alId, float afVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1) -> void { self->SetStateFloat(a0, a1); }>("void SetStateFloat(const tString&in asVarName , float afVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, const cVector3f& a1) -> void { self->SetStateVector3f(a0, a1); }>("void SetStateVector3f(uint64 alId, const cVector3f&in avVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const cVector3f& a1) -> void { self->SetStateVector3f(a0, a1); }>("void SetStateVector3f(const tString&in asVarName , const cVector3f&in avVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, const cColor& a1) -> void { self->SetStateColor(a0, a1); }>("void SetStateColor(uint64 alId, const cColor&in aVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const cColor& a1) -> void { self->SetStateColor(a0, a1); }>("void SetStateColor(const tString&in asVarName , const cColor&in aVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, int a1) -> void { self->IncStateInt(a0, a1); }>("void IncStateInt(uint64 alId, int alVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1) -> void { self->IncStateInt(a0, a1); }>("void IncStateInt(const tString&in asVarName , int alVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, float a1) -> void { self->IncStateFloat(a0, a1); }>("void IncStateFloat(uint64 alId, float afVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1) -> void { self->IncStateFloat(a0, a1); }>("void IncStateFloat(const tString&in asVarName , float afVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, const cVector3f& a1) -> void { self->IncStateVector3f(a0, a1); }>("void IncStateVector3f(uint64 alId, const cVector3f&in avVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const cVector3f& a1) -> void { self->IncStateVector3f(a0, a1); }>("void IncStateVector3f(const tString&in asVarName , const cVector3f&in avVal)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, const cColor& a1) -> void { self->IncStateColor(a0, a1); }>("void IncStateColor(uint64 alId, const cColor&in aVal)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const cColor& a1) -> void { self->IncStateColor(a0, a1); }>("void IncStateColor(const tString&in asVarName , const cColor&in aVal)");
  binding.Method<&cImGui::FadeStateFloat>("void FadeStateFloat(const tString&in asVarName, float afGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)");
  binding.Method<&cImGui::FadeStateVector3f>("void FadeStateVector3f(const tString&in asVarName, const cVector3f&in avGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)");
  binding.Method<&cImGui::FadeStateColor>("void FadeStateColor(const tString&in asVarName, const cColor&in aGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)");
  binding.Method<&cImGui::StopFade>("void StopFade(const tString&in asVarName)");
  binding.Method<&cImGui::FadeOver>("bool FadeOver(const tString&in asVarName)");
  binding.Method<&cImGui::IsFading>("bool IsFading(const tString&in asVarName)");
  binding.Method<&cImGui::FadeOscillateFloat>("float FadeOscillateFloat(const tString&in asVarName, float afStart, float afGoal, float afTime, eEasing aType=eEasing_QuadInOut)");
  binding.Method<&cImGui::FadeOscillateVector3f>("cVector3f FadeOscillateVector3f(const tString&in asVarName, const cVector3f&in avStart, const cVector3f&in avGoal, float afTime, eEasing aType=eEasing_QuadInOut)");
  binding.Method<&cImGui::FadeOscillateColor>("cColor FadeOscillateColor(const tString&in asVarName, const cColor&in aStart, const cColor&in aGoal, float afTime, eEasing aType=eEasing_QuadInOut)");
  binding.Method<&cImGui::AddTimer>("void AddTimer(const tString&in asName, float afTime)");
  binding.Method<&cImGui::RepeatTimer>("bool RepeatTimer(const tString&in asName, float afTime)");
  binding.Method<&cImGui::StopTimer>("void StopTimer(const tString&in asName)");
  binding.Method<&cImGui::TimerOver>("bool TimerOver(const tString&in asName)");
  binding.Method<&cImGui::TimerExists>("bool TimerExists(const tString&in asName)");
  binding.Method<&cImGui::SetModColorMul>("void SetModColorMul(const cColor&in aCol)");
  binding.Method<&cImGui::SetModTextColorMul>("void SetModTextColorMul(const cColor&in aCol)");
  binding.Method<&cImGui::SetModUseUIPos>("void SetModUseUIPos(bool abX)");
  binding.Method<&cImGui::SetModUseInput>("void SetModUseInput(bool abX)");
  binding.Method<&cImGui::SetModUISizeHoriExpansion>("void SetModUISizeHoriExpansion(float afNeg, float afPos)");
  binding.Method<&cImGui::SetModUISizeVertExpansion>("void SetModUISizeVertExpansion(float afNeg, float afPos)");
  binding.Method<&cImGui::SetModRotateAngle>("void SetModRotateAngle(float afX)");
  binding.Method<&cImGui::SetModRotateCustomPivot>("void SetModRotateCustomPivot(bool abX)");
  binding.Method<&cImGui::SetModRotatePivot>("void SetModRotatePivot(const cVector2f&in avPivot)");
  binding.Method<&cImGui::SetModGfx>("void SetModGfx(const cImGuiGfx&in aGfx)");
  binding.Method<&cImGui::ResetModifiers>("void ResetModifiers()");
  binding.Method<&cImGui::PushModifiers>("void PushModifiers()");
  binding.Method<&cImGui::PopModifiers>("void PopModifiers()");
  binding.Method<&cImGui::PrevPressed>("bool PrevPressed()");
  binding.Method<&cImGui::PrevBecamePressed>("bool PrevBecamePressed()");
  binding.Method<&cImGui::PrevInFocus>("bool PrevInFocus()");
  binding.Method<&cImGui::PrevPosition>("const cVector3f& PrevPosition()");
  binding.Method<&cImGui::PrevSize>("const cVector2f& PrevSize()");
  binding.Method<&cImGui::PrevBecameInFocus>("bool PrevBecameInFocus()");
  binding.Method<&cImGui::PrevWasInFocus>("bool PrevWasInFocus()");
  binding.Method<&cImGui::PrevMouseOver>("bool PrevMouseOver()");
  binding.Method<&cImGui::PrevUpdated>("bool PrevUpdated()");
  binding.Method<&cImGui::ClearPrevData>("void ClearPrevData()");
  binding.Method<&cImGui::GroupBegin>("void GroupBegin(const cVector3f&in avPos, const cVector2f&in avSize=0, bool abClip=false)");
  binding.Method<&cImGui::GroupEnd>("void GroupEnd()");
  binding.Method<&cImGui::GetCurrentGroupPos>("const cVector3f& GetCurrentGroupPos()");
  binding.Method<&cImGui::GetCurrentGroupSize>("const cVector2f& GetCurrentGroupSize()");
  binding.Method<&cImGui::ClipAreaBegin>("void ClipAreaBegin(const cVector3f&in avPos, const cVector2f&in avSize)");
  binding.Method<&cImGui::ClipAreaEnd>("void ClipAreaEnd()");
  binding.Method<&cImGui::LayoutBegin>("void LayoutBegin(eImGuiLayout aType, const cVector3f&in avPos=0, const cVector2f&in avSize=-1, const cVector2f&in avSpacing=0)");
  binding.Method<&cImGui::LayoutEnd>("void LayoutEnd()");
  binding.Method<&cImGui::AddLayoutHorizontalSpace>("void AddLayoutHorizontalSpace(float afWidth, float afHeight=0)");
  binding.Method<&cImGui::AddLayoutVerticalSpace>("void AddLayoutVerticalSpace(float afHeight)");
  binding.Method<&cImGui::AddItemString>("void AddItemString(const tWString&in asStr)");
  binding.Method<&cImGui::AddItemStringList>("void AddItemStringList(const tWString&in asStrList)");
  binding.Method<&cImGui::AddItemGfx>("void AddItemGfx(const cImGuiGfx&in aGfx)");
  binding.Method<&cImGui::ClearItems>("void ClearItems()");
  binding.Method<&cImGui::DoMouse>("void DoMouse(const cImGuiGfx &in aGfx, const cVector3f&in avOffset=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, const cImGuiButtonData& a2, const cVector3f& a3, const cVector2f& a4) -> bool { return self->DoButton(a0, a1, a2, a3, a4); }>("bool DoButton(const tString&in asName, const tWString&in asText, const cImGuiButtonData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, const cVector3f& a2, const cVector2f& a3) -> bool { return self->DoButton(a0, a1, a2, a3); }>("bool DoButton(const tString&in asName, const tWString&in asText, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, const cImGuiButtonData& a2, const cVector3f& a3, const cVector2f& a4) -> bool { return self->DoRepeatButton(a0, a1, a2, a3, a4); }>("bool DoRepeatButton(const tString&in asName, const tWString&in asText, const cImGuiButtonData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, const cVector3f& a2, const cVector2f& a3) -> bool { return self->DoRepeatButton(a0, a1, a2, a3); }>("bool DoRepeatButton(const tString&in asName, const tWString&in asText, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, bool a2, const cImGuiButtonData& a3, const cVector3f& a4, const cVector2f& a5) -> bool { return self->DoToggleButton(a0, a1, a2, a3, a4, a5); }>("bool DoToggleButton(const tString&in asName, const tWString&in asText, bool abDefaultChecked, const cImGuiButtonData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, bool a2, const cVector3f& a3, const cVector2f& a4) -> bool { return self->DoToggleButton(a0, a1, a2, a3, a4); }>("bool DoToggleButton(const tString&in asName, const tWString&in asText, bool abDefaultChecked, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1, float a2, float a3, float a4, const cImGuiSliderData& a5, const cVector3f& a6, const cVector2f& a7) -> float { return self->DoSliderHorizontal(a0, a1, a2, a3, a4, a5, a6, a7); }>("float DoSliderHorizontal(const tString&in asName, float afDefaultValue, float afMin, float afMax, float afStepSize, const cImGuiSliderData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1, float a2, float a3, float a4, const cVector3f& a5, const cVector2f& a6) -> float { return self->DoSliderHorizontal(a0, a1, a2, a3, a4, a5, a6); }>("float DoSliderHorizontal(const tString&in asName, float afDefaultValue, float afMin, float afMax, float afStepSize=-1, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1, float a2, float a3, float a4, const cImGuiSliderData& a5, const cVector3f& a6, const cVector2f& a7) -> float { return self->DoSliderVertical(a0, a1, a2, a3, a4, a5, a6, a7); }>("float DoSliderVertical(const tString&in asName, float afDefaultValue, float afMin, float afMax, float afStepSize, const cImGuiSliderData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, float a1, float a2, float a3, float a4, const cVector3f& a5, const cVector2f& a6) -> float { return self->DoSliderVertical(a0, a1, a2, a3, a4, a5, a6); }>("float DoSliderVertical(const tString&in asName, float afDefaultValue, float afMin, float afMax, float afStepSize=-1, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::wstring& a0, const cImGuiLabelData& a1, const cVector3f& a2, const cVector2f& a3, float a4) -> void { self->DoLabel(a0, a1, a2, a3, a4); }>("void DoLabel(const tWString&in asText, const cImGuiLabelData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1, float afFontSizeMul=1)");
  binding.Adapter<[](cImGui* self, const std::wstring& a0, const cVector3f& a1, const cVector2f& a2, float a3) -> void { self->DoLabel(a0, a1, a2, a3); }>("void DoLabel(const tWString&in asText, const cVector3f&in avPos=0, const cVector2f&in avSize=-1, float afFontSizeMul=1)");
  binding.Method<&cImGui::DoImage>("void DoImage(const cImGuiGfx&in aGfxImage, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1, unsigned int a2, const cVector2f& a3, const cImGuiButtonData& a4, const cVector3f& a5, const cVector2f& a6) -> int { return self->DoMultiToggle(a0, a1, a2, a3, a4, a5, a6); }>("int DoMultiToggle(const tString&in asName, int alDefaultSelectedItem, uint alColumnNum, const cVector2f&in avSpacing, const cImGuiButtonData &in aData, const cVector3f&in avPos, const cVector2f&in avSize)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1, unsigned int a2, const cVector2f& a3, const cVector3f& a4, const cVector2f& a5) -> int { return self->DoMultiToggle(a0, a1, a2, a3, a4, a5); }>("int DoMultiToggle(const tString&in asName, int alDefaultSelectedItem, uint alColumnNum, const cVector2f&in avSpacing, const cVector3f&in avPos, const cVector2f&in avSize)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, bool a2, const cImGuiCheckBoxData& a3, const cVector3f& a4, const cVector2f& a5) -> bool { return self->DoCheckBox(a0, a1, a2, a3, a4, a5); }>("bool DoCheckBox(const tString&in asName, const tWString&in asText, bool abDefaultChecked, const cImGuiCheckBoxData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, const std::wstring& a1, bool a2, const cVector3f& a3, const cVector2f& a4) -> bool { return self->DoCheckBox(a0, a1, a2, a3, a4); }>("bool DoCheckBox(const tString&in asName, const tWString&in asText, bool abDefaultChecked, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::wstring& a0, const cVector2f& a1, float a2, float a3, const cImGuiTextFrameData& a4, const cVector3f& a5, const cVector2f& a6) -> float { return self->DoTextFrame(a0, a1, a2, a3, a4, a5, a6); }>("float DoTextFrame(const tWString&in asText, const cVector2f&in avEdgeSpacing, float afRowSpace, float afStartRowOffset, const cImGuiTextFrameData &in aData, const cVector3f&in avPos, const cVector2f&in avSize)");
  binding.Adapter<[](cImGui* self, const std::wstring& a0, const cVector2f& a1, float a2, float a3, const cVector3f& a4, const cVector2f& a5) -> float { return self->DoTextFrame(a0, a1, a2, a3, a4, a5); }>("float DoTextFrame(const tWString&in asText, const cVector2f&in avEdgeSpacing, float afRowSpace, float afStartRowOffset, const cVector3f&in avPos, const cVector2f&in avSize)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1, const cImGuiMultiSelectData& a2, const cVector3f& a3, const cVector2f& a4) -> int { return self->DoMultiSelect(a0, a1, a2, a3, a4); }>("int DoMultiSelect(const tString&in asName, int alDefaultSelectedItem, const cImGuiMultiSelectData &in aData, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1, const cVector3f& a2, const cVector2f& a3) -> int { return self->DoMultiSelect(a0, a1, a2, a3); }>("int DoMultiSelect(const tString&in asName, int alDefaultSelectedItem, const cVector3f&in avPos=0, const cVector2f&in avSize=-1)");
  binding.Adapter<[](cImGui* self, const cImGuiFrameData& a0, const cVector3f& a1, const cVector2f& a2) -> void { self->DoFrame(a0, a1, a2); }>("void DoFrame(const cImGuiFrameData &in aData, const cVector3f &in avPos=0, const cVector2f &in avSize=-1)");
  binding.Adapter<[](cImGui* self, const cVector3f& a0, const cVector2f& a1) -> void { self->DoFrame(a0, a1); }>("void DoFrame(const cVector3f &in avPos=0, const cVector2f &in avSize=-1)");
  binding.Adapter<[](cImGui* self, const std::wstring& a0, const cImGuiWindowData& a1, const cVector3f& a2, const cVector2f& a3, bool a4) -> void { self->DoWindowStart(a0, a1, a2, a3, a4); }>("void DoWindowStart(const tWString &in asCaption, const cImGuiWindowData &in aData, const cVector3f &in avPos=0, const cVector2f &in avSize=-1, bool abClip=true)");
  binding.Adapter<[](cImGui* self, const std::wstring& a0, const cVector3f& a1, const cVector2f& a2, bool a3) -> void { self->DoWindowStart(a0, a1, a2, a3); }>("void DoWindowStart(const tWString &in asCaption, const cVector3f &in avPos=0, const cVector2f &in avSize=-1, bool abClip=true)");
  binding.Method<&cImGui::DoWindowEnd>("void DoWindowEnd()");
  binding.Adapter<[](cImGui* self, const cImGuiGaugeData& a0, float a1, const cVector3f& a2, const cVector2f& a3) -> void { self->DoGauge(a0, a1, a2, a3); }>("void DoGauge(const cImGuiGaugeData &in aData, float afFillAmount, const cVector3f &in avPos=0, const cVector2f &in avSize=-1)");
  binding.Adapter<[](cImGui* self, float a0, const cVector3f& a1, const cVector2f& a2) -> void { self->DoGauge(a0, a1, a2); }>("void DoGauge(float afFillAmount, const cVector3f &in avPos=0, const cVector2f &in avSize=-1)");
  binding.Method<&cImGui::SetDefaultButton>("void SetDefaultButton(const cImGuiButtonData &in aData)");
  binding.Method<&cImGui::GetDefaultButton>("const cImGuiButtonData& GetDefaultButton()");
  binding.Method<&cImGui::SetDefaultSliderHorizontal>("void SetDefaultSliderHorizontal(const cImGuiSliderData &in aData)");
  binding.Method<&cImGui::GetDefaultSliderHorizontal>("const cImGuiSliderData& GetDefaultSliderHorizontal()");
  binding.Method<&cImGui::SetDefaultSliderVertical>("void SetDefaultSliderVertical(const cImGuiSliderData &in aData)");
  binding.Method<&cImGui::GetDefaultSliderVertical>("const cImGuiSliderData& GetDefaultSliderVertical()");
  binding.Method<&cImGui::SetDefaultLabel>("void SetDefaultLabel(const cImGuiLabelData &in aData)");
  binding.Method<&cImGui::GetDefaultLabel>("const cImGuiLabelData& GetDefaultLabel()");
  binding.Method<&cImGui::SetDefaultCheckBox>("void SetDefaultCheckBox(const cImGuiCheckBoxData &in aData)");
  binding.Method<&cImGui::GetDefaultCheckBox>("const cImGuiCheckBoxData& GetDefaultCheckBox()");
  binding.Method<&cImGui::SetDefaultTextFrame>("void SetDefaultTextFrame(const cImGuiTextFrameData &in aData)");
  binding.Method<&cImGui::GetDefaultTextFrame>("const cImGuiTextFrameData& GetDefaultTextFrame()");
  binding.Method<&cImGui::SetDefaultMultiSelect>("void SetDefaultMultiSelect(const cImGuiMultiSelectData &in aData)");
  binding.Method<&cImGui::GetDefaultMultiSelect>("const cImGuiMultiSelectData& GetDefaultMultiSelect()");
  binding.Method<&cImGui::SetDefaultFrame>("void SetDefaultFrame(const cImGuiFrameData &in aData)");
  binding.Method<&cImGui::GetDefaultFrame>("const cImGuiFrameData& GetDefaultFrame()");
  binding.Method<&cImGui::SetDefaultWindow>("void SetDefaultWindow(const cImGuiWindowData &in aData)");
  binding.Method<&cImGui::GetDefaultWindow>("const cImGuiWindowData& GetDefaultWindow()");
  binding.Method<&cImGui::SetDefaultGauge>("void SetDefaultGauge(const cImGuiGaugeData &in aData)");
  binding.Method<&cImGui::GetDefaultGauge>("const cImGuiGaugeData& GetDefaultGauge()");
  binding.Method<&cImGui::GetName>("const tString& GetName()");
  binding.Method<&cImGui::GetSet>("cGuiSet@ GetSet()");
  binding.Method<&cImGui::SetShowMouseAutomatically>("void SetShowMouseAutomatically(bool abX)");
  binding.Method<&cImGui::GetShowMouseAutomatically>("bool GetShowMouseAutomatically()");
  binding.Method<&cImGui::SetShowMouse>("void SetShowMouse(bool abX)");
  binding.Method<&cImGui::GetShowMouse>("bool GetShowMouse()");
  binding.Method<&cImGui::IsFirstRun>("bool IsFirstRun()");
  binding.Method<&cImGui::SetDefaultMouse>("void SetDefaultMouse(const cImGuiGfx&in aGfx)");
  binding.Method<&cImGui::SetDefaultFont>("void SetDefaultFont(const cImGuiFont&in aFont)");
  binding.Method<&cImGui::GetTimeStep>("float GetTimeStep()");
  binding.Method<&cImGui::GetTimeCount>("float GetTimeCount()");
  binding.Method<&cImGui::SetDrawUIDebugBoxes>("void SetDrawUIDebugBoxes(bool abX)");
  binding.Method<&cImGui::DrawLine>("void DrawLine(const cVector2f&in avStart, const cVector2f&in avEnd, float afZ, float afThickness=1.0f, const cColor&in aCol=cColor(1, 1), const cImGuiGfx &in aGfx=cImGuiGfx())");
  binding.Adapter<[](cImGui* self, const cImGuiGfx& a0, const cVector3f& a1, const cVector2f& a2, const cColor& a3, const cColor& a4, const cColor& a5, const cColor& a6, const cColor& a7) -> void { self->DrawGfx(a0, a1, a2, a3, a4, a5, a6, a7); }>("void DrawGfx(const cImGuiGfx &in aGfx, const cVector3f&in avPos, const cVector2f&in avSize=-1, const cColor&in aCol=cColor(1, 1), const cColor&in aColTopLeft=cColor(1, 1), const cColor&in aColTopRight=cColor(1, 1), const cColor&in aColBotRight=cColor(1, 1), const cColor&in aColBotLeft=cColor(1, 1))");
  binding.Adapter<[](cImGui* self, const cImGuiGfx& a0, const cVector3f& a1, eImGuiAlign a2, const cVector2f& a3, const cColor& a4, const cColor& a5, const cColor& a6, const cColor& a7, const cColor& a8) -> void { self->DrawAlignedGfx(a0, a1, a2, a3, a4, a5, a6, a7, a8); }>("void DrawAlignedGfx(const cImGuiGfx &in aGfx, const cVector3f &in avPos, eImGuiAlign aAlignment, const cVector2f&in avSize=-1, const cColor &in aCol=cColor(1, 1), const cColor&in aColTopLeft=cColor(1, 1), const cColor&in aColTopRight=cColor(1, 1), const cColor&in aColBotRight=cColor(1, 1), const cColor&in aColBotLeft=cColor(1, 1))");
  binding.Method<&cImGui::DrawFont>("void DrawFont(const tWString&in asText, const cImGuiFont &in aFont, const cVector3f&in avPos, eFontAlign aAlign, const cVector2f&in avSizeMul=1, const cColor&in aColMul=cColor(1, 1))");
  binding.Method<&cImGui::DrawFrame>("void DrawFrame(const cImGuiFrameGfx &in aGfx, const cVector3f&in avPos, const cVector2f&in avSize=-1, const cColor&in aCol=cColor(1, 1))");
  binding.Method<&cImGui::AddLineStripVertex>("void AddLineStripVertex(const cVector2f &in avVertex)");
  binding.Method<&cImGui::DrawAndClearLineStrip>("void DrawAndClearLineStrip(float afZ, float afThickness, const cColor &in aCol=cColor_White, const cImGuiGfx &in aGfx=cImGuiGfx())");
  binding.Method<&cImGui::CheckCurrentWidgetBecamePressed>("bool CheckCurrentWidgetBecamePressed(const tString&in asName, bool abCheckConfirm, bool abCheckMouseLeft)");
  binding.Method<&cImGui::CheckCurrentWidgetIsPressed>("bool CheckCurrentWidgetIsPressed(const tString&in asName, bool abCheckConfirm, bool abCheckMouseLeft)");
  binding.Method<&cImGui::CheckIsPressedAction>("bool CheckIsPressedAction(bool abCheckConfirm, bool abCheckMouseLeft)");
  binding.Method<&cImGui::CheckBecamePressedAction>("bool CheckBecamePressedAction(bool abCheckConfirm, bool abCheckMouseLeft)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, unsigned long long a1, int a2) -> int { return self->GetDefaultOrCurrentInt(a0, a1, a2); }>("int GetDefaultOrCurrentInt(uint64 alDefaultVarId, uint64 alCurrentVarId, int alDefaultValue)");
  binding.Adapter<[](cImGui* self, unsigned long long a0, unsigned long long a1, float a2) -> float { return self->GetDefaultOrCurrentFloat(a0, a1, a2); }>("float GetDefaultOrCurrentFloat(uint64 alDefaultVarId, uint64 alCurrentVarId, float afDefaultValue)");
  binding.Method<&cImGui::LockMouseFocus>("void LockMouseFocus()");
  binding.Method<&cImGui::MouseFocusIsLocked>("bool MouseFocusIsLocked()");
  binding.Method<&cImGui::CalcWidgetSize>("cVector2f CalcWidgetSize(const cVector2f&in avArgSize, const cVector2f&in avDefaultSize)");
  binding.Method<&cImGui::SetupWidgetRect>("void SetupWidgetRect(const cVector3f&in avInPos, const cVector2f&in avInSize, cVector3f&out avOutPos, cVector2f&out avOutSize, const cVector2f&in avDefaultSize, const cImGuiGfx &in aGfx)");
  binding.Method<&cImGui::SetUpAlignment>("void SetUpAlignment(const cVector3f &in avPos, const cVector2f &in avSize, cVector3f &out avAlignedPos, eImGuiAlign aAlignment)");
  binding.Method<&cImGui::CheckMouseOver>("bool CheckMouseOver(const cVector3f&in avPos, const cVector2f &in avSize)");
  binding.Method<&cImGui::GetUsedGfxSize>("cVector2f GetUsedGfxSize(const cImGuiGfx&in aGfx, const cVector2f&in avCustomSize)");
  binding.Method<&cImGui::GetGfxSize>("cVector2f GetGfxSize(const cImGuiGfx&in aGfx)");
  binding.Method<&cImGui::GetFontLength>("float GetFontLength(const cImGuiFont&in aFont, float afSizeMul, const tWString&in asText)");
  binding.Method<&cImGui::GetUsedFontSize>("const cVector2f& GetUsedFontSize(const cImGuiFont&in aFont)");
  binding.Adapter<[](cImGui* self, const std::string& a0, int a1) -> unsigned long long { return self->GetIdFromNameAndCheckCollision(a0, a1); }>("uint64 GetIdFromNameAndCheckCollision(const tString&in asName, int alTableIdx)");
  binding.Method<&cImGui::DrawAll>("void DrawAll()");
  binding.Generic("void GetFontWordWrapRows(const cImGuiFont&in aFont, float afSizeMul, const tWString&in asText, float afLineWidth, "
                  "array<tWString> &out avLines, array<bool> &out avRowEndedWithNewLine=array<bool>())",
                  &ImGuiFontWordWrapRows);
}

void cWidgetButton::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetButton>("cWidgetButton");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetButton::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetButton::SetImage>("void SetImage(cGuiGfxElement@ apImage, bool abDestroyImage=true)");
  binding.Method<&cWidgetButton::GetImage>("cGuiGfxElement@ GetImage()");
  binding.Method<&cWidgetButton::SetRepeatActive>("void SetRepeatActive(bool abX)");
  binding.Method<&cWidgetButton::GetRepeatActive>("bool GetRepeatActive()");
  binding.Method<&cWidgetButton::SetRepeatFreq>("void SetRepeatFreq(float afFreq)");
  binding.Method<&cWidgetButton::SetToggleable>("void SetToggleable(bool abX)");
  binding.Method<&cWidgetButton::IsToggleable>("bool IsToggleable()");
  binding.Method<&cWidgetButton::SetPressed>("void SetPressed(bool abX, bool abGenCallback=true)");
  binding.Method<&cWidgetButton::IsPressed>("bool IsPressed()");
}

void cWidgetCheckBox::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetCheckBox>("cWidgetCheckBox");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetCheckBox::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetCheckBox::SetChecked>("void SetChecked(bool abX, bool abGenCallback=true)");
  binding.Method<&cWidgetCheckBox::IsChecked>("bool IsChecked()");
}

void cWidgetComboBox::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetComboBox>("cWidgetComboBox");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetComboBox::SetSelectedItem>("void SetSelectedItem(int alX, bool abMoveList=false, bool abGenCallback=true)");
  binding.Method<&cWidgetComboBox::GetSelectedItem>("int GetSelectedItem()");
  binding.Method<&cWidgetComboBox::SetCanEdit>("void SetCanEdit(bool abX)");
  binding.Method<&cWidgetComboBox::GetCanEdit>("bool GetCanEdit()");
  binding.Method<&cWidgetComboBox::SetMaxShownItems>("void SetMaxShownItems(int alX)");
  binding.Method<&cWidgetComboBox::GetMaxShownItems>("int GetMaxShownItems()");
}

void cWidgetContextMenu::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetContextMenu>("cWidgetContextMenu");
  binding.Cast<iWidgetMenu>("iWidgetMenu");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  BindWidgetMenuMethods(binding);
  binding.Method<&cWidgetContextMenu::SavePrevAttentionWidget>("void SavePrevAttentionWidget()");
}

void cWidgetDummy::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetDummy>("cWidgetDummy");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetDummy::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetDummy::SetEncloseChildren>("void SetEncloseChildren(bool abX)");
}

void cWidgetFrame::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetFrame>("cWidgetFrame");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetFrame::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetFrame::SetDrawFrame>("void SetDrawFrame(bool abX)");
  binding.Method<&cWidgetFrame::GetDrawFrame>("bool GetDrawFrame()");
  binding.Method<&cWidgetFrame::SetDrawBackground>("void SetDrawBackground(bool abX)");
  binding.Method<&cWidgetFrame::GetDrawBackground>("bool GetDrawBackground()");
  binding.Method<&cWidgetFrame::SetBackgroundZ>("void SetBackgroundZ(float afZ)");
  binding.Method<&cWidgetFrame::GetBackgroundZ>("float GetBackgroundZ()");
  binding.Method<&cWidgetFrame::SetBackGroundColor>("void SetBackGroundColor(const cColor&in aColor)");
  binding.Method<&cWidgetFrame::GetBackGroundColor>("const cColor& GetBackGroundColor()");
  binding.Method<&cWidgetFrame::ScrollToPosition>("void ScrollToPosition(const cVector2f&in avPos)");
}

void cWidgetGroup::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetGroup>("cWidgetGroup");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetGroup::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
}

void cWidgetImage::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetImage>("cWidgetImage");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetImage::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetImage::SetImage>("void SetImage(cGuiGfxElement @apGfx)");
  binding.Method<&cWidgetImage::GetImage>("cGuiGfxElement@ GetImage()");
}

void cWidgetItem::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetItem>("cWidgetItem");
  binding.Method<&cWidgetItem::SetIndex>("void SetIndex(int alIdx)");
  binding.Method<&cWidgetItem::GetIndex>("int GetIndex()");
  binding.Method<&cWidgetItem::GetText>("const tWString& GetText() const");
  binding.Adapter<[](cWidgetItem* self, const std::wstring& a0) -> void { self->AddProperty(a0); }>("void AddProperty(const tWString&in asText)");
  binding.Adapter<[](cWidgetItem* self, cGuiGfxElement* a0) -> void { self->AddProperty(a0); }>("void AddProperty(const cGuiGfxElement@ apGfx)");
  binding.Method<&cWidgetItem::GetPropertyNum>("int GetPropertyNum()");
  binding.Method<&cWidgetItem::IsSelectable>("bool IsSelectable()");
  binding.Method<&cWidgetItem::SetSelectable>("void SetSelectable(bool abX)");
  binding.Method<&cWidgetItem::IsSelected>("bool IsSelected()");
  binding.Method<&cWidgetItem::SetSelected>("void SetSelected(bool abX)");
  binding.Method<&cWidgetItem::SetText>("void SetText(const tWString&in asText)");
  binding.Method<&cWidgetItem::SetUserValue>("void SetUserValue(int alValue)");
  binding.Method<&cWidgetItem::GetUserValue>("int GetUserValue()");
}

void cWidgetLabel::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetLabel>("cWidgetLabel");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetLabel::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetLabel::SetTextAlign>("void SetTextAlign(eFontAlign aType)");
  binding.Method<&cWidgetLabel::GetTextAlign>("eFontAlign GetTextAlign()");
  binding.Method<&cWidgetLabel::GetWordWrap>("bool GetWordWrap()");
  binding.Method<&cWidgetLabel::SetWordWrap>("void SetWordWrap(bool abX)");
  binding.Method<&cWidgetLabel::SetMaxTextLength>("void SetMaxTextLength(int alLength)");
  binding.Method<&cWidgetLabel::GetMaxTextLength>("int GetMaxTextLength()");
  binding.Method<&cWidgetLabel::SetAutogenerateSize>("void SetAutogenerateSize(bool abX)");
  binding.Method<&cWidgetLabel::GetAutogenerateSize>("bool GetAutogenerateSize()");
  binding.Method<&cWidgetLabel::SetDrawBackGround>("void SetDrawBackGround(bool abX)");
  binding.Method<&cWidgetLabel::GetDrawBackGround>("bool GetDrawBackGround()");
  binding.Method<&cWidgetLabel::SetBackGroundColor>("void SetBackGroundColor(const cColor&in aColor)");
  binding.Method<&cWidgetLabel::GetBackGroundColor>("const cColor& GetBackGroundColor()");
  binding.Method<&cWidgetLabel::SetScrollWaitTime>("void SetScrollWaitTime(float afX)");
  binding.Method<&cWidgetLabel::GetScrollWaitTime>("float GetScrollWaitTime()");
  binding.Method<&cWidgetLabel::SetScrollOffset>("void SetScrollOffset(float afX)");
  binding.Method<&cWidgetLabel::SetScrollSpeedMul>("void SetScrollSpeedMul(float afX)");
  binding.Method<&cWidgetLabel::GetScrollSpeedMul>("float GetScrollSpeedMul()");
}

void cWidgetListBox::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetListBox>("cWidgetListBox");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetListBox::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
}

void cWidgetMainMenu::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetMainMenu>("cWidgetMainMenu");
  binding.Cast<iWidgetMenu>("iWidgetMenu");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  BindWidgetMenuMethods(binding);
}

void cWidgetMenuItem::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetMenuItem>("cWidgetMenuItem");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetMenuItem::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetMenuItem::AddMenuItem>("cWidgetMenuItem@ AddMenuItem(const tWString&in asText, const tWString&in asIconFilename = _W)");
  binding.Method<&cWidgetMenuItem::AddSeparator>("void AddSeparator()");
  binding.Method<&cWidgetMenuItem::ClearMenuItems>("void ClearMenuItems()");
  binding.Method<&cWidgetMenuItem::IsParent>("bool IsParent()");
  binding.Method<&cWidgetMenuItem::IsChecked>("bool IsChecked()");
  binding.Method<&cWidgetMenuItem::SetChecked>("void SetChecked(bool abX)");
  binding.Method<&cWidgetMenuItem::IsDefault>("bool IsDefault()");
  binding.Method<&cWidgetMenuItem::SetDefault>("void SetDefault(bool abX)");
  binding.Method<&cWidgetMenuItem::GetParentMenu>("iWidgetMenu@ GetParentMenu()");
  binding.Method<&cWidgetMenuItem::GetChildMenu>("iWidgetMenu@ GetChildMenu()");
  binding.Method<&cWidgetMenuItem::IsMenuOpen>("bool IsMenuOpen()");
  binding.Method<&cWidgetMenuItem::IsSeparator>("bool IsSeparator()");
  binding.Method<&cWidgetMenuItem::GetShortcutText>("const tWString& GetShortcutText()");
  binding.Method<&cWidgetMenuItem::GetTextLength>("float GetTextLength()");
}

void cWidgetMultiPropertyListBox::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetMultiPropertyListBox>("cWidgetMultiPropertyListBox");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetMultiPropertyListBox::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetMultiPropertyListBox::AddColumn>("void AddColumn(const tString&in asName, const int alIndex, eFontAlign aAlign=eFontAlign_Left)");
  binding.Method<&cWidgetMultiPropertyListBox::SetColumnWidth>("void SetColumnWidth(const int alIdx, float afWidth)");
  binding.Method<&cWidgetMultiPropertyListBox::GetItemStartPos>("cVector3f GetItemStartPos()");
}

void cWidgetSlider::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetSlider>("cWidgetSlider");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetSlider::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetSlider::GetValue>("int GetValue()");
  binding.Method<&cWidgetSlider::SetValue>("void SetValue(int alValue, bool abGenCallback=true)");
  binding.Method<&cWidgetSlider::GetMaxValue>("int GetMaxValue()");
  binding.Method<&cWidgetSlider::SetMaxValue>("void SetMaxValue(int alMax)");
  binding.Method<&cWidgetSlider::GetButtonValueAdd>("int GetButtonValueAdd()");
  binding.Method<&cWidgetSlider::SetButtonValueAdd>("void SetButtonValueAdd(int alAdd)");
  binding.Method<&cWidgetSlider::GetBarClickValueAdd>("int GetBarClickValueAdd()");
  binding.Method<&cWidgetSlider::SetBarClickValueAdd>("void SetBarClickValueAdd(int alAdd)");
  binding.Method<&cWidgetSlider::GetBarValueSize>("int GetBarValueSize()");
  binding.Method<&cWidgetSlider::SetBarValueSize>("void SetBarValueSize(int alSize)");
  binding.Method<&cWidgetSlider::GetButtonSize>("float GetButtonSize()");
}

void cWidgetTab::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetTab>("cWidgetTab");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetTab::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetTab::GetIndex>("int GetIndex()");
  binding.Method<&cWidgetTab::SetLabelPosX>("void SetLabelPosX(float afPosX)");
  binding.Method<&cWidgetTab::SetIcon>("void SetIcon(cGuiGfxElement@ apIcon)");
  binding.Method<&cWidgetTab::GetParentTabFrame>("cWidgetTabFrame@ GetParentTabFrame()");
}

void cWidgetTabFrame::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetTabFrame>("cWidgetTabFrame");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetTabFrame::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetTabFrame::AddTab>("cWidgetTab@ AddTab(const tWString&in asTabCaption)");
  binding.Method<&cWidgetTabFrame::ClearTabs>("void ClearTabs()");
  binding.Method<&cWidgetTabFrame::GetTabNum>("int GetTabNum()");
  binding.Adapter<[](cWidgetTabFrame* self, int a0) -> cWidgetTab* { return self->GetTab(a0); }>("cWidgetTab@ GetTab(int alIdx)");
  binding.Adapter<[](cWidgetTabFrame* self, const std::wstring& a0) -> cWidgetTab* { return self->GetTab(a0); }>("cWidgetTab@ GetTab(const tWString&in asTabCaption)");
  binding.Method<&cWidgetTabFrame::SetBackgroundZ>("void SetBackgroundZ(float afZ)");
  binding.Method<&cWidgetTabFrame::GetBackgroundZ>("float GetBackgroundZ()");
  binding.Method<&cWidgetTabFrame::SetForegroundZ>("void SetForegroundZ(float afZ)");
  binding.Method<&cWidgetTabFrame::GetForegroundZ>("float GetForegroundZ()");
  binding.Method<&cWidgetTabFrame::GetTabOnTopIndex>("int GetTabOnTopIndex()");
}

void cWidgetTextBox::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetTextBox>("cWidgetTextBox");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetTextBox::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetTextBox::SetCallbackOnLostFocus>("void SetCallbackOnLostFocus(bool abX)");
  binding.Method<&cWidgetTextBox::GetCallbackOnLostFocus>("bool GetCallbackOnLostFocus()");
  binding.Method<&cWidgetTextBox::SetForceCallBackOnEnter>("void SetForceCallBackOnEnter(bool abX)");
  binding.Method<&cWidgetTextBox::GetForceCallBackOnEnter>("bool GetForceCallBackOnEnter()");
  binding.Method<&cWidgetTextBox::SetMaxTextLength>("void SetMaxTextLength(int alLength)");
  binding.Method<&cWidgetTextBox::GetMaxTextLength>("int GetMaxTextLength()");
  binding.Method<&cWidgetTextBox::SetSelectedText>("void SetSelectedText(int alStart=0, int alCount=-1)");
  binding.Method<&cWidgetTextBox::GetBackgroundSize>("cVector2f GetBackgroundSize()");
  binding.Method<&cWidgetTextBox::SetMaxTextSizeNeg>("void SetMaxTextSizeNeg(float afX)");
  binding.Method<&cWidgetTextBox::SetCanEdit>("void SetCanEdit(bool abX)");
  binding.Method<&cWidgetTextBox::GetCanEdit>("bool GetCanEdit()");
  binding.Method<&cWidgetTextBox::SetShowButtons>("void SetShowButtons(bool abX)");
  binding.Method<&cWidgetTextBox::SetNumericAdd>("void SetNumericAdd(float afX)");
  binding.Method<&cWidgetTextBox::GetNumericAdd>("float GetNumericAdd()");
  binding.Method<&cWidgetTextBox::SetNumericValue>("void SetNumericValue(float afX)");
  binding.Method<&cWidgetTextBox::GetNumericValue>("float GetNumericValue()");
  binding.Method<&cWidgetTextBox::SetLowerBound>("void SetLowerBound(bool abX, float afValue=0)");
  binding.Method<&cWidgetTextBox::GetLowerBound>("float GetLowerBound()");
  binding.Method<&cWidgetTextBox::SetUpperBound>("void SetUpperBound(bool abX, float afValue=0)");
  binding.Method<&cWidgetTextBox::GetUpperBound>("float GetUpperBound()");
  binding.Method<&cWidgetTextBox::SetDecimals>("void SetDecimals(int alX)");
  binding.Method<&cWidgetTextBox::GetDecimals>("int GetDecimals()");
  binding.Method<&cWidgetTextBox::SetIllegalChars>("void SetIllegalChars(const tWString&in asIllegalChars)");
  binding.Method<&cWidgetTextBox::GetIllegalChars>("const tWString& GetIllegalChars()");
  binding.Method<&cWidgetTextBox::SetLegalCharCodeLimitEnabled>("void SetLegalCharCodeLimitEnabled(bool abX)");
  binding.Method<&cWidgetTextBox::GetLegalCharCodeLimitEnabled>("bool GetLegalCharCodeLimitEnabled()");
}

void cWidgetWindow::Reflect(IReflection& context) {
  auto binding = context.Class<cWidgetWindow>("cWidgetWindow");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&cWidgetWindow::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
  binding.Method<&cWidgetWindow::SetStatic>("void SetStatic(bool abX)");
  binding.Method<&cWidgetWindow::GetStatic>("bool GetStatic()");
  binding.Method<&cWidgetWindow::SetDrawLabel>("void SetDrawLabel(bool abX)");
  binding.Method<&cWidgetWindow::SetCloseButtonDisablesWindow>("void SetCloseButtonDisablesWindow(bool abX)");
  binding.Method<&cWidgetWindow::GetCloseButtonDisablesWindow>("bool GetCloseButtonDisablesWindow()");
  binding.Method<&cWidgetWindow::SetEscapeKeyClosesWindow>("void SetEscapeKeyClosesWindow(bool abX)");
  binding.Method<&cWidgetWindow::GetEscapeKeyClosesWindow>("bool GetEscapeKeyClosesWindow()");
}

void iGuiMaterial::Reflect(IReflection& context) {
  auto binding = context.Class<iGuiMaterial>("iGuiMaterial");
  binding.Method<&iGuiMaterial::GetName>("const tString& GetName()");
}

void iGuiPopUp::Reflect(IReflection& context) {
  auto binding = context.Class<iGuiPopUp>("iGuiPopUp");
  BindGuiPopUpMethods(binding);
}

void iWidget::Reflect(IReflection& context) {
  auto binding = context.Class<iWidget>("iWidget");
  BindWidgetMethods(binding);
  binding.Method<&iWidget::PointIsInside>("bool PointIsInside(const cVector2f&in avPoint, bool abOnlyClipped)");
}

void iWidgetMenu::Reflect(IReflection& context) {
  auto binding = context.Class<iWidgetMenu>("iWidgetMenu");
  binding.Cast<iWidget>("iWidget");
  BindWidgetMethods(binding);
  BindWidgetMenuMethods(binding);
}

void ReflectGui(IReflection& context) {
  cGuiGfxAnimation::Reflect(context);
  cGuiGfxElement::Reflect(context);
  cGuiGlobalShortcut::Reflect(context);
  cGuiPopUpColorPicker::Reflect(context);
  cGuiPopUpFilePicker::Reflect(context);
  cGuiPopUpMessageBox::Reflect(context);
  cGuiSet::Reflect(context);
  cGuiSkin::Reflect(context);
  cImGui::Reflect(context);
  cWidgetButton::Reflect(context);
  cWidgetCheckBox::Reflect(context);
  cWidgetComboBox::Reflect(context);
  cWidgetContextMenu::Reflect(context);
  cWidgetDummy::Reflect(context);
  cWidgetFrame::Reflect(context);
  cWidgetGroup::Reflect(context);
  cWidgetImage::Reflect(context);
  cWidgetItem::Reflect(context);
  cWidgetLabel::Reflect(context);
  cWidgetListBox::Reflect(context);
  cWidgetMainMenu::Reflect(context);
  cWidgetMenuItem::Reflect(context);
  cWidgetMultiPropertyListBox::Reflect(context);
  cWidgetSlider::Reflect(context);
  cWidgetTab::Reflect(context);
  cWidgetTabFrame::Reflect(context);
  cWidgetTextBox::Reflect(context);
  cWidgetWindow::Reflect(context);
  iGuiMaterial::Reflect(context);
  iGuiPopUp::Reflect(context);
  iWidget::Reflect(context);
  iWidgetMenu::Reflect(context);
}

} // namespace hpl

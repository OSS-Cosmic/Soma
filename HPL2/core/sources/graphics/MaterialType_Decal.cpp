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

#include "graphics/MaterialType_Decal.h"

#include "system/LowLevelSystem.h"
#include "system/PreprocessParser.h"

#include "resources/Resources.h"

#include "math/Math.h"
#include "math/Frustum.h"

#include "graphics/Graphics.h"
#include "graphics/Material.h"
#include "graphics/Renderable.h"
#include "graphics/Renderer.h"

namespace hpl {

//////////////////////////////////////////////////////////////////////////
// DECAL
//////////////////////////////////////////////////////////////////////////

cMaterialType_Decal::cMaterialType_Decal(cGraphics *apGraphics,
                                         cResources *apResources)
    : iMaterialType(apGraphics, apResources) {
  mbIsTranslucent = true;
  mbIsDecal = true;

  AddUsedTexture(eMaterialTexture_Diffuse);
  AddUsedTexture(eMaterialTexture_NMap);
  AddUsedTexture(eMaterialTexture_Specular);
  AddUsedTexture(eMaterialTexture_DetailDiffuse);

  AddVarVec2("DetailUvMul", cVector2f(4.0f), "UV scale of the detail texture.");
  AddVarFloat("DetailWeight", 1.0f, "Detail diffuse strength. 0-1.");
  AddVarFloat("DetailFadeStart", 5.0f,
              "View distance where the detail layer starts to fade.");
  AddVarFloat("DetailFadeEnd", 10.0f,
              "View distance where the detail layer is gone.");
}

cMaterialType_Decal::~cMaterialType_Decal() {}

void cMaterialType_Decal::LoadVariables(cMaterial *apMaterial,
                                        cResourceVarsObject *apVars) {
  // Textures are bound by the loader (cMaterial::SlotForTexture) and the
  // blend mode lives in cMaterial's pipeline-settings bucket. SOMA's
  // HeightMapScale/Bias (decal parallax) and Frensel vars are not used.
  if (MaterialDecal *pData = std::get_if<MaterialDecal>(&apMaterial->Data())) {
    const cVector2f vDetailUvMul =
        apVars->GetVarVector2f("DetailUvMul", cVector2f(4.0f));
    pData->m_detailUvMulX = vDetailUvMul.x;
    pData->m_detailUvMulY = vDetailUvMul.y;
    pData->m_detailWeight = apVars->GetVarFloat("DetailWeight", 1.0f);
    pData->m_detailFadeStart = apVars->GetVarFloat("DetailFadeStart", 5.0f);
    pData->m_detailFadeEnd = apVars->GetVarFloat("DetailFadeEnd", 10.0f);
  }
  apMaterial->IncreaseGeneration();
}

void cMaterialType_Decal::GetVariableValues(cMaterial *apMaterial,
                                            cResourceVarsObject *apVars) {
  const MaterialDecal *pData = std::get_if<MaterialDecal>(&apMaterial->Data());
  if (pData == nullptr)
    return;
  apVars->AddVarVector2f("DetailUvMul",
                         cVector2f(pData->m_detailUvMulX, pData->m_detailUvMulY));
  apVars->AddVarFloat("DetailWeight", pData->m_detailWeight);
  apVars->AddVarFloat("DetailFadeStart", pData->m_detailFadeStart);
  apVars->AddVarFloat("DetailFadeEnd", pData->m_detailFadeEnd);
}
} // namespace hpl

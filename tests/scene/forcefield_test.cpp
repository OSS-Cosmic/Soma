#include "scene/ForceField.h"
#include "system/Trace.h"
#include "scene/World.h"
#include "graphics/Material.h"
#include "graphics/MaterialType.h"
#include "graphics/GlobalManagedSets.h"
#include <cassert>
#include <cmath>
using namespace hpl;
static void near(float actual,float expected) { HPL_Assert(std::abs(actual-expected)<0.0001f); }
class TestMaterialType : public iMaterialType {
public:
 TestMaterialType():iMaterialType(nullptr,nullptr) {}
 bool SupportsHWSkinning() override { return false; }
 void LoadData() override {} void DestroyData() override {}
 void LoadVariables(cMaterial*,cResourceVarsObject*) override {}
 void GetVariableValues(cMaterial*,cResourceVarsObject*) override {}
};
int main() {
 cForceField f("test");
 near(f.GetRadius(),0); near(f.mForce,0); near(f.mFreq,0);
 f.mFreq=4; f.mForce=8; f.SetRadius(3); f.FadeOut(2); f.UpdateLogic(.5f);
 near(f.GetT(),2); near(f.GetFinalFreq(),3); near(f.GetFinalForce(),6); near(f.GetFinalRadius(),3);
 f.UpdateLogic(10); HPL_Assert(f.IsDead()); near(f.GetFinalFreq(),0);
 f.SetStatic(true); HPL_Assert(f.IsStatic()); f.SetScriptableIsSaved(false); HPL_Assert(!f.GetScriptableIsSaved());
 f.FadeTo(1,0); f.UpdateLogic(.1f); HPL_Assert(!f.IsDead());
 f.mRadiusMin=cVector2f(1); f.SetPulsateRadiusMulMax(cVector2f(3));
 f.mForceMin=cVector2f(2); f.mForceMax=cVector2f(4);
 f.SetPulsateActive(true); f.UpdateLogic(.5f);
 near(f.GetFinalRadius(),6); near(f.GetFinalForce(),24);
 f.UpdateLogic(.5f); near(f.GetFinalRadius(),9); near(f.GetFinalForce(),32);
 f.UpdateLogic(.5f); near(f.GetFinalRadius(),6); near(f.GetFinalForce(),24);
 f.SetPulsateActive(false); f.UpdateLogic(1); near(f.GetFinalRadius(),6);
 f.SetWorldPosition(cVector3f(2,3,4)); near(f.GetWorldPosition().x,2);
 cWorld world("test",nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
 auto a=world.CreateForceField("a",false,true); a->SetRadius(1); a->mForce=1; auto id=a->mID;
 HPL_Assert(world.GetForceFieldFromID(id)==a && world.GetEntityFromID(id)==a);
 HPL_Assert(a->IsStatic() && a->IsSaved());
 auto it=world.GetForceFieldIterator(); HPL_Assert(it.HasNext() && it.PeekNext()==a && it.Next()==a && !it.HasNext());
 world.SetCurrentIDSpace(1); auto b=world.CreateForceField("b",false,false);
 HPL_Assert(b->mID!=id); HPL_Assert(world.SetEntityID(b,id)==UINT64_MAX);
 TestMaterialType type; cMaterial material("test",L"",nullptr,nullptr,&type);
 material.SetForceFieldSway(true,0.3f,0.6f);
 b->SetRadius(5); b->mForce=2; b->mFalloff=1;
 ObjectSubmitDesc data; world.FillForceFieldData(data,&material,b->GetBoundingVolume());
 HPL_Assert(data.forceFieldConfig.z==2); near(data.forceFieldConfig.x,0.6f);
 near(data.forceFieldProperties[0].x,1); near(data.forceFieldProperties[0].y,4);
 near(data.forceFieldProperties[0].z,0.6f);
 b->SetActive(false); ObjectSubmitDesc inactive;
 world.FillForceFieldData(inactive,&material,b->GetBoundingVolume()); HPL_Assert(inactive.forceFieldConfig.z==1);
 material.SetForceFieldSway(false,0.3f,0.6f); ObjectSubmitDesc disabled;
 world.FillForceFieldData(disabled,&material,b->GetBoundingVolume()); HPL_Assert(disabled.forceFieldConfig.z==0);
 auto replacement=world.SetEntityID(a,3,4,5); HPL_Assert(world.GetEntityFromID(id)==nullptr);
 HPL_Assert(world.GetForceFieldFromID(replacement)==a);
 world.DestroyForceField(a); HPL_Assert(world.GetEntityFromID(replacement)==nullptr);
 cWorld other("other",nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
 auto c=other.CreateForceField("c",false,false); HPL_Assert(c->mID!=b->mID);
 HPL_Assert(world.GetForceFieldFromID(c->mID)==nullptr);
 auto transient=world.CreateForceField("transient",true,false); auto gone=transient->mID;
 transient->FadeOut(0); world.Update(.01f); HPL_Assert(world.GetForceFieldFromID(gone)==nullptr);
 world.DestroyAllEntities(0); HPL_Assert(!world.GetForceFieldIterator().HasNext());
}

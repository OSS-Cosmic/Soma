#include "graphics/StandardOpaqueDraw.h"
#include "system/Trace.h"
#include "scene/DummyRenderable.h"

#include <cassert>

using namespace hpl;

int main() {
  cDummyRenderable mesh("opaque");
  cVertexBuffer vb(eVertexBufferType_Software, eVertexBufferDrawType_Tri,
                   eVertexBufferUsageType_Static, 0, 0);
  GlobalManagedSets::ObjectSlotState state;
  state.onDestroy = EventHandler<>([] {});
  state.onDestroy.Connect(vb.OnDestroyed());
  state.vertexBuffer = &vb;
  state.streamVersion = vb.StreamAllocationVersion();
  state.meshMaterial = 7;
  state.transformRevision = mesh.GetTransformUpdateCount();
  state.drawRevision = mesh.GetDrawRevision();
  auto reusable = [&] { return CanReuseOpaqueMesh(state, mesh, vb, 7); };
  HPL_Assert(!reusable());
  state.meshReusable = true;
  HPL_Assert(reusable());
  HPL_Assert(!CanReuseOpaqueMesh(state, mesh, vb, 8));

  auto checkEdit = [&](auto edit) {
    edit();
    HPL_Assert(!reusable());
    state.transformRevision = mesh.GetTransformUpdateCount();
    state.drawRevision = mesh.GetDrawRevision();
    HPL_Assert(reusable());
    edit();
    HPL_Assert(reusable());
  };
  checkEdit([&] { mesh.SetStatic(true); });
  checkEdit([&] { mesh.SetIlluminationAmount(0.5f); });
  checkEdit([&] { mesh.SetColorMul(cColor(0.2f, 1)); });
  checkEdit([&] { mesh.SetIllumColor(cColor(0.3f, 1)); });
  checkEdit([&] { mesh.SetCoverageAmount(0.75f); });
  checkEdit([&] { mesh.SetDecalList(123, 4); });
  checkEdit([&] { mesh.SetRenderFlagBit(eRenderableFlag_ShadowCaster, false); });
  const auto desc = BuildStandardObjectDesc(mesh, 7);
  HPL_Assert(desc.materialId == 7 && desc.decalList == (123u << 8 | 4u));
  HPL_Assert((desc.renderFlags & kObjectFlagStatic) != 0);
  HPL_Assert(desc.dissolveAmount == 0.75f && desc.illuminationAmount == 0.5f);
  HPL_Assert(desc.colorMul == mesh.GetColorMul() && desc.illumColor == mesh.GetIllumColor());

  mesh.SetWorldPosition(cVector3f(1, 2, 3));
  HPL_Assert(!reusable());
  state.transformRevision = mesh.GetTransformUpdateCount();
  HPL_Assert(reusable());
  HPL_Assert(OpaqueMotionSettled(state));
  state.curModelMat[3] = 1;
  state.lastPayload.modelMat[3] = 1;
  HPL_Assert(!OpaqueMotionSettled(state));
  state.prevModelMat[3] = 1;
  HPL_Assert(OpaqueMotionSettled(state));
  state.lastPayload.modelMat[3] = 2;
  HPL_Assert(!OpaqueMotionSettled(state));

  ++state.streamVersion;
  HPL_Assert(!reusable());
  --state.streamVersion;
  vb.AddIndex(0);
  HPL_Assert(!reusable());
  state.indexCount = 1;
  HPL_Assert(reusable());
  state.onDestroy.Disconnect();
  HPL_Assert(!reusable());
}

// Unshadowed variant: no radiance-cascade geometry this frame.
#include "VolumetricInject.h"
[shader("compute")]
[numthreads(kVolumetricGroup, kVolumetricGroup, kVolumetricGroup)]
void volumetricInject(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex, uint3 group : SV_GroupID)
{
    volumetricInjectBody(id, lane, group);
}

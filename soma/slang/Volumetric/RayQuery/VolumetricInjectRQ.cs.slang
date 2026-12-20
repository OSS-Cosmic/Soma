// Shadowed variant tracing the TLAS with ray queries.
#define RC_HARDWARE 1
#define VOLUMETRIC_SHADOWS 1
#include "../VolumetricInject.h"
[shader("compute")]
[numthreads(kVolumetricGroup, kVolumetricGroup, kVolumetricGroup)]
void volumetricInject(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex, uint3 group : SV_GroupID)
{
    volumetricInjectBody(id, lane, group);
}

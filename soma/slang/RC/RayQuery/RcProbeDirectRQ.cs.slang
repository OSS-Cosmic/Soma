#define RC_HARDWARE 1
#define RC_PROBE_DIRECT 1
#include "../RcProbeCommon.h"

[shader("compute")]
[numthreads(kLightProbeSampleCount, 1, 1)]
void rcProbeDirect(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    rcProbeBody(group.x, lane);
}

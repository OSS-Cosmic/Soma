#define RC_HARDWARE 1
#include "../RcSplit.h"

[shader("compute")]
[numthreads(kRcMaxRays,1,1)]
void rcDepositRays(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    rcSplitBody(group,lane);
}

[shader("compute")]
[numthreads(kRcTraceGroup,1,1)]
void rcPixelRayTrace(uint3 id : SV_DispatchThreadID)
{
    rcPixelRayTraceBody(id.x);
}

#include "RcSplit.h"

[shader("compute")]
[numthreads(kRcDepositGroup,1,1)]
void rcDepositRays(uint3 id : SV_DispatchThreadID)
{
    rcSplitBody(id.x);
}

[shader("compute")]
[numthreads(kRcClaimGroup,1,1)]
void rcPixelRayClaim(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex)
{
    rcPixelRayClaimBody(id.x + id.y * kRcRequestGroupsX * kRcClaimGroup, lane);
}

[shader("compute")]
[numthreads(kRcTraceGroup,1,1)]
void rcPixelRayTrace(uint3 id : SV_DispatchThreadID)
{
    rcPixelRayTraceBody(id.x);
}

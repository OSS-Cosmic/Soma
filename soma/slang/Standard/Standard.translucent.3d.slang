#include "StandardTranslucent.slang"

[shader("vertex")]
V vsMain(I x, uint drawInst:SV_InstanceID, uint baseInst:SV_StartInstanceLocation)
{
    return translucentVertex(x,drawInst,baseInst);
}

[shader("pixel")]
float4 psMain(V v):SV_TARGET0
{
    float3 transmit;
    return translucentShade(v,false,transmit);
}

[shader("pixel")]
RefractOutput psRefract(V v)
{
    RefractOutput o;
    float3 transmit;
    o.add=translucentShade(v,true,transmit);
    o.transmit=float4(transmit,1.0f);
    return o;
}

// Calls production math; expected values live independently in the CPU runner.
import Standard.StandardLighting;
import Translucent.WaterCommon;
import Utils.Color.ColorHelpers;
import SceneTypes;
import Water.WaterSurface;
RWStructuredBuffer<float4> output : register(u0);
[shader("compute")]
[numthreads(1,1,1)]
void CSMain()
{
    output[0]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[1]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[2]=float4(0); // retired (Amnesia/AMFP-only helper)
    float4x4 rotation=float4x4(0,0,1,0, 0,1,0,0, -1,0,0,0, 0,0,0,1);
    output[3]=float4(standardPointGoboDirection(rotation,float3(1,0,0)),1);
    rotation[0][3]=1000;rotation[1][3]=-500;rotation[2][3]=17;
    output[4]=float4(standardPointGoboDirection(rotation,float3(1,0,0)),1);
    output[5]=float4(waterSurfaceColor(float3(.2,.4,.6),float3(1),float3(0),0),1);
    output[6]=float4(waterSurfaceColor(float3(.2,.4,.6),float3(.5),float3(.1,.2,.3),.25),1);
    output[7]=float4(waterRefractionOffset(float2(.2,.4),.1,-2,1,1),0,1);
    output[8]=float4(waterRefractionOffset(float2(.2,.4),.1,-2,2,1),0,1);
    output[9]=float4(waterRefractionOffset(float2(.2,.4),0,-2,2,1),0,1);
    output[10]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[11]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[12]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[13]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[14]=float4(float3(.2,2,8)*kWaterRefractionExposure,1);
    output[15]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[16]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[17]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[18]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[19]=float4(0); // retired (Amnesia/AMFP-only helper)
    output[20]=float4(waterReflectionWeight(.8,.5,true),waterReflectionWeight(.8,.5,false),0,1);
    WaterSurfaceFrame f=waterSurfaceFrame(float3(1,0,0),float3(0,0,1),float2(1,0),float2(0,1),float3(0,-1,0));
    output[21]=float4(f.T,1);
    f=waterSurfaceFrame(float3(0,0,1),float3(-1,0,0),float2(0,1),float2(-1,0),float3(0,-1,0));
    output[22]=float4(f.T,1);
    f=waterSurfaceFrame(float3(1,0,0),float3(0,0,1),float2(-1,0),float2(0,1),float3(0,-1,0));
    output[23]=float4(f.T,1);
    output[24]=float4(f.B,1);
    f=waterSurfaceFrame(float3(1,0,0),float3(0,0,1),float2(0),float2(0),float3(0,-1,0));
    output[25]=float4(length(f.T),length(f.B),dot(f.T,f.B),1);
    output[26]=float4(0); // retired (Amnesia/AMFP-only helper)
}

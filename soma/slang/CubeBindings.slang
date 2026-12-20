// The environment pass needs the same descriptors as material shading,
// without importing the ray tracing acceleration structure on Vulkan.
#include "Constants.h"
#include "BindlessAccess.h"
import SceneTypes;
#if !defined(METAL)
[vk::binding(kBindingTexturesCube, 0)]
public TextureCube gTexturesCube[] HPL_REGISTER(t0, space33);
[vk::binding(kBindingMaterialSampler, 0)]
public SamplerState gMaterialSampler HPL_REGISTER(s0, space41);
#endif

// Device-free coverage for RI_STAGE_ALL_COMMANDS, the source stage used to
// discard a render target that an earlier frame may still be using.
#include "graphics/RIBarrier.h"

#include "utest.h"

#if (DEVICE_IMPL_VULKAN)

namespace {
VkPipelineStageFlags2 Stages(uint32_t stageBits, uint32_t state, bool *valid) {
  return ri_vk_RIStageBitsToVK(stageBits, state, RIBarrierCapabilities{}, valid);
}
} // namespace

UTEST(RIBarrierStages, DiscardWithAllCommandsWaitsForEarlierWork) {
  bool valid = false;
  EXPECT_TRUE(Stages(RI_STAGE_ALL_COMMANDS, RI_RESOURCE_STATE_UNDEFINED,
                     &valid) == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
  EXPECT_TRUE(valid);
  EXPECT_TRUE(ri_vk_RISourceAccess(RI_RESOURCE_STATE_UNDEFINED,
                                   RI_STAGE_ALL_COMMANDS) ==
              VK_ACCESS_2_MEMORY_WRITE_BIT);
}

UTEST(RIBarrierStages, DiscardWithoutStageStillWaitsForNothing) {
  bool valid = false;
  EXPECT_TRUE(Stages(RI_STAGE_NONE, RI_RESOURCE_STATE_UNDEFINED, &valid) ==
              VK_PIPELINE_STAGE_2_NONE);
  EXPECT_TRUE(valid);
  EXPECT_TRUE(ri_vk_RISourceAccess(RI_RESOURCE_STATE_UNDEFINED,
                                   RI_STAGE_NONE) == VK_ACCESS_2_NONE);
}

UTEST(RIBarrierStages, OtherStagesKeepTheStateAccess) {
  EXPECT_TRUE(ri_vk_RISourceAccess(RI_RESOURCE_STATE_COPY_DST, RI_STAGE_COPY) ==
              ri_vk_RIResourceStateToAccess(RI_RESOURCE_STATE_COPY_DST));
}

#endif

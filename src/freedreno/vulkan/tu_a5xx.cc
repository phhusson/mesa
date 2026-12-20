/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#include "tu_a5xx.h"
#include "tu_a5xx_hw.h"

#include "tu_buffer.h"
#include "tu_cmd_buffer.h"
#include "tu_cs.h"
#include "tu_device.h"
#include "tu_queue.h"

#include "common/freedreno_uuid.h"
#include "vk_device.h"
#include "vk_physical_device.h"

void
tu_a5xx_get_device_extensions(const struct tu_physical_device *device,
                              struct vk_device_extension_table *ext)
{
   *ext = (struct vk_device_extension_table) {
      .KHR_bind_memory2 = true,
      .KHR_copy_commands2 = true,
      .KHR_dedicated_allocation = true,
      .KHR_get_memory_requirements2 = true,
      .KHR_maintenance1 = true,
      .KHR_maintenance2 = true,
      .KHR_maintenance3 = true,
      .KHR_relaxed_block_layout = true,
      .KHR_storage_buffer_storage_class = true,
#ifdef TU_USE_WSI_PLATFORM
      .KHR_swapchain = true,
#endif
   };
}

void
tu_a5xx_get_features(struct tu_physical_device *pdevice,
                     struct vk_features *features)
{
   memset(features, 0, sizeof(*features));

   /* Vulkan 1.0 core */
   features->robustBufferAccess = true;
   features->independentBlend = true;
   features->logicOp = true;
   features->depthClamp = false;
   features->depthBiasClamp = true;
   features->fillModeNonSolid = true;
   features->samplerAnisotropy = true;
   features->textureCompressionETC2 = true;
   features->textureCompressionASTC_LDR = true;
   features->occlusionQueryPrecise = false;
   features->vertexPipelineStoresAndAtomics = true;
   features->fragmentStoresAndAtomics = true;
   features->shaderUniformBufferArrayDynamicIndexing = true;
   features->shaderSampledImageArrayDynamicIndexing = true;
   features->shaderStorageBufferArrayDynamicIndexing = true;
   features->shaderStorageImageArrayDynamicIndexing = true;
   features->shaderClipDistance = true;
   features->shaderCullDistance = true;

   /* Vulkan 1.1 core */
   features->storageBuffer16BitAccess = false;
   features->shaderDrawParameters = true;
}

void
tu_a5xx_get_properties(struct tu_physical_device *pdevice,
                       struct vk_properties *props)
{
   const uint32_t max_texture_size = 16384;
   const uint32_t max_ssbo_range = 1u << 27; /* 128 MiB */

   props->apiVersion = VK_MAKE_VERSION(1, 1, VK_HEADER_VERSION);
   props->driverVersion = vk_get_driver_version();
   props->vendorID = 0x5143;
   props->deviceID = pdevice->dev_id.chip_id;
   props->deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
   strncpy(props->deviceName, pdevice->name, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
   props->deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1] = '\0';

   memcpy(props->pipelineCacheUUID, pdevice->cache_uuid, VK_UUID_SIZE);
   memcpy(props->driverUUID, pdevice->driver_uuid, VK_UUID_SIZE);
   memcpy(props->deviceUUID, pdevice->device_uuid, VK_UUID_SIZE);

   /* Limits */
   props->maxImageDimension1D = max_texture_size;
   props->maxImageDimension2D = max_texture_size;
   props->maxImageDimension3D = 2048;
   props->maxImageDimensionCube = max_texture_size;
   props->maxImageArrayLayers = 2048;
   props->maxTexelBufferElements = 1u << 27;
   props->maxUniformBufferRange = MAX_UNIFORM_BUFFER_RANGE;
   props->maxStorageBufferRange = max_ssbo_range;
   props->maxPushConstantsSize = MAX_PUSH_CONSTANTS_SIZE;
   props->maxMemoryAllocationCount = 4096;
   props->maxSamplerAllocationCount = 4096;
   props->bufferImageGranularity = 64;
   props->sparseAddressSpaceSize = 0;
   props->maxBoundDescriptorSets = 4;
   props->maxPerStageDescriptorSamplers = 16;
   props->maxPerStageDescriptorUniformBuffers = 16;
   props->maxPerStageDescriptorStorageBuffers = 16;
   props->maxPerStageDescriptorSampledImages = 16;
   props->maxPerStageDescriptorStorageImages = 8;
   props->maxPerStageDescriptorInputAttachments = 8;
   props->maxPerStageResources = 128;
   props->maxDescriptorSetSamplers = 64;
   props->maxDescriptorSetUniformBuffers = 64;
   props->maxDescriptorSetUniformBuffersDynamic = 8;
   props->maxDescriptorSetStorageBuffers = 64;
   props->maxDescriptorSetStorageBuffersDynamic = 4;
   props->maxDescriptorSetSampledImages = 64;
   props->maxDescriptorSetStorageImages = 32;
   props->maxDescriptorSetInputAttachments = 8;
   props->maxVertexInputAttributes = 16;
   props->maxVertexInputBindings = 16;
   props->maxVertexInputAttributeOffset = 2047;
   props->maxVertexInputBindingStride = 2048;
   props->maxVertexOutputComponents = 64;
   props->maxFragmentInputComponents = 64;
   props->maxFragmentOutputAttachments = 8;
   props->maxFragmentDualSrcAttachments = 1;
   props->maxFragmentCombinedOutputResources = 16;
   props->maxComputeSharedMemorySize = pdevice->info->cs_shared_mem_size;
   props->maxComputeWorkGroupCount[0] = 65535;
   props->maxComputeWorkGroupCount[1] = 65535;
   props->maxComputeWorkGroupCount[2] = 65535;
   props->maxComputeWorkGroupInvocations = 1024;
   props->maxComputeWorkGroupSize[0] = 1024;
   props->maxComputeWorkGroupSize[1] = 1024;
   props->maxComputeWorkGroupSize[2] = 64;
   props->subPixelPrecisionBits = 8;
   props->subTexelPrecisionBits = 8;
   props->mipmapPrecisionBits = 8;
   props->maxDrawIndexedIndexValue = UINT32_MAX;
   props->maxDrawIndirectCount = UINT32_MAX;
   props->maxSamplerLodBias = 16.0f;
   props->maxSamplerAnisotropy = 16.0f;
   props->maxViewports = 1;
   props->maxViewportDimensions[0] = MAX_VIEWPORT_SIZE;
   props->maxViewportDimensions[1] = MAX_VIEWPORT_SIZE;
   props->viewportBoundsRange[0] = -32768.0f;
   props->viewportBoundsRange[1] = 32767.0f;
   props->viewportSubPixelBits = 8;
   props->minMemoryMapAlignment = 64;
   props->minTexelBufferOffsetAlignment = 64;
   props->minUniformBufferOffsetAlignment = 64;
   props->minStorageBufferOffsetAlignment = 64;
   props->minTexelOffset = -8;
   props->maxTexelOffset = 7;
   props->minTexelGatherOffset = -8;
   props->maxTexelGatherOffset = 7;
   props->minInterpolationOffset = -0.5f;
   props->maxInterpolationOffset = 0.4375f;
   props->subPixelInterpolationOffsetBits = 4;
   props->maxFramebufferWidth = max_texture_size;
   props->maxFramebufferHeight = max_texture_size;
   props->maxFramebufferLayers = 2048;
   props->framebufferColorSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->framebufferDepthSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->framebufferStencilSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->framebufferNoAttachmentsSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->maxColorAttachments = MAX_RTS;
   props->sampledImageColorSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->sampledImageIntegerSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->sampledImageDepthSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->sampledImageStencilSampleCounts = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
   props->storageImageSampleCounts = VK_SAMPLE_COUNT_1_BIT;
   props->maxSampleMaskWords = 1;
   props->timestampComputeAndGraphics = true;
   props->timestampPeriod = 1000000000.0f / 19200000.0f;
   props->maxClipDistances = 8;
   props->maxCullDistances = 8;
   props->maxCombinedClipAndCullDistances = 8;
   props->discreteQueuePriorities = 2;
   props->pointSizeRange[0] = 1.0f;
   props->pointSizeRange[1] = 4092.0f;
   props->lineWidthRange[0] = 1.0f;
   props->lineWidthRange[1] = 1.0f;
   props->pointSizeGranularity = 0.0625f;
   props->lineWidthGranularity = 0.0f;
   props->strictLines = true;
   props->standardSampleLocations = true;
   props->optimalBufferCopyOffsetAlignment = 64;
   props->optimalBufferCopyRowPitchAlignment = 64;
   props->nonCoherentAtomSize = 64;

   /* Vulkan 1.1 */
   props->subgroupSize = 32;
   props->subgroupSupportedStages = VK_SHADER_STAGE_COMPUTE_BIT;
   props->subgroupSupportedOperations = VK_SUBGROUP_FEATURE_BASIC_BIT;
   props->subgroupQuadOperationsInAllStages = false;
   props->maxMemoryAllocationSize = 1ull << 30; /* 1 GiB */
   props->maxBufferSize = 1ull << 30;

   /* Driver info */
   props->driverID = VK_DRIVER_ID_MESA_TURNIP;
   snprintf(props->driverName, VK_MAX_DRIVER_NAME_SIZE, "turnip Mesa driver (a5xx)");
   snprintf(props->driverInfo, VK_MAX_DRIVER_INFO_SIZE, "Mesa " PACKAGE_VERSION " (a5xx bring-up)");
   props->conformanceVersion = (VkConformanceVersion) {
      .major = 0,
      .minor = 0,
      .subminor = 0,
      .patch = 0,
   };
}

void
tu_a5xx_emit_preamble(struct tu_device *device, struct tu_cs *cs)
{
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_preamble(tmp, device->physical_device->info->highest_bank_bit);
   tu_cs_reserve_space(cs, ndw);
   for (unsigned i = 0; i < ndw; i++)
      tu_cs_emit(cs, tmp[i]);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdFillBuffer(VkCommandBuffer commandBuffer,
                      VkBuffer dstBuffer,
                      VkDeviceSize dstOffset,
                      VkDeviceSize fillSize,
                      uint32_t data)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, dst, dstBuffer);
   struct tu_cs *cs = &cmd->cs;

   if (fillSize == VK_WHOLE_SIZE)
      fillSize = dst->vk.size - dstOffset;

   fillSize &= ~3ull;
   if (fillSize == 0)
      return;

   uint64_t addr = dst->vk.device_address + dstOffset;

   /* Use CP_MEM_WRITE directly for small/initial bring-up fills. */
   const uint32_t max_words_per_pkt = 64;
   uint64_t remaining_words = fillSize / 4;
   uint32_t tmp[2 + 65];
   while (remaining_words > 0) {
      uint32_t chunk = (uint32_t)MIN2(remaining_words, max_words_per_pkt);
      unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, addr, data, chunk);
      tu_cs_reserve_space(cs, ndw);
      for (unsigned i = 0; i < ndw; i++)
         tu_cs_emit(cs, tmp[i]);
      addr += (uint64_t)chunk * 4;
      remaining_words -= chunk;
   }

   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_cs_reserve_space(cs, ndw);
   for (unsigned i = 0; i < ndw; i++)
      tu_cs_emit(cs, tmp[i]);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_EndCommandBuffer(VkCommandBuffer commandBuffer)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   uint32_t tmp[4];
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_cs_reserve_space(&cmd->cs, ndw);
   for (unsigned i = 0; i < ndw; i++)
      tu_cs_emit(&cmd->cs, tmp[i]);
   tu_cs_end(&cmd->cs);
   tu_cs_end(&cmd->draw_cs);
   tu_cs_end(&cmd->draw_epilogue_cs);
   return vk_command_buffer_end(&cmd->vk);
}

void
tu_a5xx_create_device_dispatch(struct vk_device_dispatch_table *dispatch_table)
{
   dispatch_table->CmdFillBuffer = tu_a5xx_CmdFillBuffer;
   dispatch_table->EndCommandBuffer = tu_a5xx_EndCommandBuffer;
}

VkResult
tu_a5xx_device_init(struct tu_device *device)
{
   struct tu_cs cs;
   tu_cs_init(&cs, device, TU_CS_MODE_GROW, 64, "a5xx_preamble");
   tu_cs_begin(&cs);
   tu_a5xx_emit_preamble(device, &cs);
   tu_cs_end(&cs);
   tu_cs_finish(&cs);
   return VK_SUCCESS;
}

void
tu_a5xx_device_finish(struct tu_device *device)
{
   (void)device;
}

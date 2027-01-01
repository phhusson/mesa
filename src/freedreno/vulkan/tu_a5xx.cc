/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#include "tu_a5xx_internal.h"
#include "nir/nir_xfb_info.h"

static bool tu_a5xx_ensure_tess_bos(struct tu_device *device);

struct tu_a5xx_cmd_state *
tu_a5xx_get_cmd_state(VkCommandBuffer commandBuffer, bool create)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = (struct tu_a5xx_cmd_state *)cmd->a5xx_state;
   if (!st && create) {
      st = (struct tu_a5xx_cmd_state *)calloc(1, sizeof(*st));
      cmd->a5xx_state = st;
   }
   return st;
}

/* -------------------------------------------------------------------------
 * Physical device extensions / features / properties
 * ------------------------------------------------------------------------- */

void
tu_a5xx_get_device_extensions(const struct tu_physical_device *device,
                              struct vk_device_extension_table *ext)
{
   *ext = (struct vk_device_extension_table) {
      .KHR_bind_memory2 = true,
      .KHR_buffer_device_address = true,
      .KHR_copy_commands2 = true,
      .KHR_create_renderpass2 = true,
      .KHR_dedicated_allocation = true,
      .KHR_depth_stencil_resolve = true,
      .KHR_draw_indirect_count = true,
      .KHR_driver_properties = true,
      .KHR_dynamic_rendering = true,
      .KHR_external_memory = true,
      .KHR_external_memory_fd = true,
      .KHR_format_feature_flags2 = true,
      .KHR_get_memory_requirements2 = true,
      .KHR_image_format_list = true,
      .KHR_imageless_framebuffer = true,
      .KHR_maintenance1 = true,
      .KHR_maintenance2 = true,
      .KHR_maintenance3 = true,
      .KHR_maintenance4 = true,
      .KHR_multiview = true,
      .KHR_relaxed_block_layout = true,
      .KHR_sampler_mirror_clamp_to_edge = true,
      .KHR_separate_depth_stencil_layouts = true,
      .KHR_shader_float_controls = true,
      .KHR_shader_integer_dot_product = true,
      .KHR_shader_non_semantic_info = true,
      .KHR_shader_subgroup_extended_types = true,
      .KHR_shader_terminate_invocation = true,
      .KHR_spirv_1_4 = true,
      .KHR_storage_buffer_storage_class = true,
#ifdef TU_USE_WSI_PLATFORM
      .KHR_swapchain = true,
#endif
      .KHR_synchronization2 = true,
      .KHR_timeline_semaphore = true,
      .KHR_uniform_buffer_standard_layout = true,
      .KHR_vulkan_memory_model = true,
      .KHR_zero_initialize_workgroup_memory = true,
      .EXT_custom_border_color = true,
      .EXT_depth_clip_enable = true,
      .EXT_descriptor_indexing = true,
      .EXT_extended_dynamic_state = true,
      .EXT_extended_dynamic_state2 = true,
      .EXT_extended_dynamic_state3 = true,
      .EXT_external_memory_dma_buf = true,
      .EXT_host_query_reset = true,
      .EXT_image_robustness = true,
      .EXT_inline_uniform_block = true,
      .EXT_pipeline_creation_cache_control = true,
      .EXT_private_data = true,
      .EXT_robustness2 = true,
      .EXT_scalar_block_layout = true,
      .EXT_separate_stencil_usage = true,
      .EXT_shader_demote_to_helper_invocation = true,
      .EXT_subgroup_size_control = true,
      .EXT_texel_buffer_alignment = true,
      .EXT_transform_feedback = true,
   };
}

void
tu_a5xx_get_features(struct tu_physical_device *pdevice,
                     struct vk_features *features)
{
   memset(features, 0, sizeof(*features));

   /* Vulkan 1.0 core */
   features->robustBufferAccess = true;
   features->imageCubeArray = true;
   features->independentBlend = true;
   features->dualSrcBlend = true;
   features->geometryShader = true;
   features->sampleRateShading = true;
   features->logicOp = true;
   features->multiDrawIndirect = true;
   features->alphaToOne = true;
   features->depthClamp = true;
   features->depthBiasClamp = true;
   features->fillModeNonSolid = true;
   features->largePoints = true;
   features->wideLines = true;
   features->samplerAnisotropy = true;
   features->textureCompressionETC2 = true;
   features->textureCompressionASTC_LDR = true;
   features->textureCompressionBC = true;
   features->occlusionQueryPrecise = false;
   features->vertexPipelineStoresAndAtomics = true;
   features->fragmentStoresAndAtomics = true;
   features->shaderImageGatherExtended = true;
   features->shaderStorageImageExtendedFormats = true;
   features->shaderUniformBufferArrayDynamicIndexing = true;
   features->shaderSampledImageArrayDynamicIndexing = true;
   features->shaderStorageBufferArrayDynamicIndexing = true;
   features->shaderStorageImageArrayDynamicIndexing = true;
   features->shaderClipDistance = true;
   features->shaderCullDistance = true;
   features->tessellationShader = true;

   /* Vulkan 1.1 core */
   features->storageBuffer16BitAccess = false;
   features->multiview = true;
   features->shaderDrawParameters = true;
   features->hostQueryReset = true;

   /* Vulkan 1.2 */
   features->drawIndirectCount = true;
   features->samplerMirrorClampToEdge = true;
   features->timelineSemaphore = true;
   features->bufferDeviceAddress = true;
   features->scalarBlockLayout = true;
   features->uniformBufferStandardLayout = true;
   features->vulkanMemoryModel = true;
   features->vulkanMemoryModelDeviceScope = true;
   features->vulkanMemoryModelAvailabilityVisibilityChains = true;
   features->shaderSubgroupExtendedTypes = true;
   features->imagelessFramebuffer = true;
   features->separateDepthStencilLayouts = true;
   features->subgroupBroadcastDynamicId = true;

   /* Vulkan 1.3 */
   features->robustImageAccess = true;
   features->pipelineCreationCacheControl = true;
   features->privateData = true;
   features->shaderDemoteToHelperInvocation = true;
   features->shaderTerminateInvocation = true;
   features->subgroupSizeControl = true;
   features->computeFullSubgroups = true;
   features->synchronization2 = true;
   features->dynamicRendering = true;
   features->shaderZeroInitializeWorkgroupMemory = true;
   features->shaderIntegerDotProduct = true;
   features->maintenance4 = true;
   features->inlineUniformBlock = true;
   features->texelBufferAlignment = true;

   /* Zink requirements/nice-to-haves */
   features->extendedDynamicState = true;
   features->extendedDynamicState2 = true;
   features->extendedDynamicState2LogicOp = true;
   features->extendedDynamicState3PolygonMode = true;
   features->extendedDynamicState3DepthClampEnable = true;
   features->extendedDynamicState3DepthClipEnable = true;
   features->extendedDynamicState3SampleMask = true;
   features->extendedDynamicState3AlphaToCoverageEnable = true;
   features->extendedDynamicState3AlphaToOneEnable = true;
   features->extendedDynamicState3ColorBlendEnable = true;
   features->extendedDynamicState3ColorBlendEquation = true;
   features->extendedDynamicState3ColorWriteMask = true;
   features->extendedDynamicState3LogicOpEnable = true;
   features->depthClipEnable = true;
   features->nullDescriptor = true;
   features->customBorderColors = true;
   features->customBorderColorWithoutFormat = true;
   features->transformFeedback = true;
   features->geometryStreams = false;

   /* VK_EXT_descriptor_indexing */
   features->descriptorIndexing = true;
   features->shaderUniformTexelBufferArrayDynamicIndexing = true;
   features->shaderStorageTexelBufferArrayDynamicIndexing = true;
   features->shaderUniformBufferArrayNonUniformIndexing = true;
   features->shaderSampledImageArrayNonUniformIndexing = true;
   features->shaderStorageBufferArrayNonUniformIndexing = true;
   /* On A5xx (ir3 < a6xx), storage image slots are mapped statically via
    * image_mapping and hit nir_src_as_uint() in ir3_compiler_nir.c.
    */
   features->shaderStorageImageArrayNonUniformIndexing = false;
   features->shaderUniformTexelBufferArrayNonUniformIndexing = true;
   features->shaderStorageTexelBufferArrayNonUniformIndexing = false;
   features->descriptorBindingSampledImageUpdateAfterBind = true;
   features->descriptorBindingStorageImageUpdateAfterBind = true;
   features->descriptorBindingStorageBufferUpdateAfterBind = true;
   features->descriptorBindingUniformTexelBufferUpdateAfterBind = true;
   features->descriptorBindingStorageTexelBufferUpdateAfterBind = true;
   features->descriptorBindingInlineUniformBlockUpdateAfterBind = true;
   features->descriptorBindingPartiallyBound = true;
   features->descriptorBindingVariableDescriptorCount = true;
   features->descriptorBindingUpdateUnusedWhilePending = true;
   features->runtimeDescriptorArray = true;
}

void
tu_a5xx_get_properties(struct tu_physical_device *pdevice,
                       struct vk_properties *props)
{
   const uint32_t max_texture_size = 16384;
   const uint32_t max_ssbo_range = 1u << 27; /* 128 MiB */

   props->apiVersion = VK_MAKE_VERSION(1, 3, VK_HEADER_VERSION);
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
   props->maxBoundDescriptorSets = TU_A5XX_MAX_SETS;
   props->maxPerStageDescriptorSamplers = 16;
   props->maxPerStageDescriptorUniformBuffers = 16;
   props->maxPerStageDescriptorStorageBuffers = TU_A5XX_MAX_SSBOS;
   props->maxPerStageDescriptorSampledImages = 16;
   props->maxPerStageDescriptorStorageImages = 8;
   props->maxPerStageDescriptorInputAttachments = 8;
   props->maxPerStageResources = 128;
   props->maxDescriptorSetSamplers = 96;
   props->maxDescriptorSetUniformBuffers = 72;
   props->maxDescriptorSetUniformBuffersDynamic = 8;
   props->maxDescriptorSetStorageBuffers = 64;
   props->maxDescriptorSetStorageBuffersDynamic = 4;
   props->maxDescriptorSetSampledImages = 96;
   props->maxDescriptorSetStorageImages = 32;
   props->maxDescriptorSetInputAttachments = 8;
   props->maxUpdateAfterBindDescriptorsInAllPools = 500000;
   props->shaderUniformBufferArrayNonUniformIndexingNative = false;
   props->shaderSampledImageArrayNonUniformIndexingNative = false;
   props->shaderStorageBufferArrayNonUniformIndexingNative = false;
   props->shaderStorageImageArrayNonUniformIndexingNative = false;
   props->shaderInputAttachmentArrayNonUniformIndexingNative = false;
   props->robustBufferAccessUpdateAfterBind = false;
   props->quadDivergentImplicitLod = false;
   props->maxPerStageDescriptorUpdateAfterBindSamplers = 500000;
   props->maxPerStageDescriptorUpdateAfterBindUniformBuffers = 16;
   props->maxPerStageDescriptorUpdateAfterBindStorageBuffers = 500000;
   props->maxPerStageDescriptorUpdateAfterBindSampledImages = 500000;
   props->maxPerStageDescriptorUpdateAfterBindStorageImages = 500000;
   props->maxPerStageDescriptorUpdateAfterBindInputAttachments = 8;
   props->maxPerStageUpdateAfterBindResources = 500000;
   props->maxDescriptorSetUpdateAfterBindSamplers = 500000;
   props->maxDescriptorSetUpdateAfterBindUniformBuffers = 72;
   props->maxDescriptorSetUpdateAfterBindUniformBuffersDynamic = 8;
   props->maxDescriptorSetUpdateAfterBindStorageBuffers = 500000;
   props->maxDescriptorSetUpdateAfterBindStorageBuffersDynamic = 4;
   props->maxDescriptorSetUpdateAfterBindSampledImages = 500000;
   props->maxDescriptorSetUpdateAfterBindStorageImages = 500000;
   props->maxDescriptorSetUpdateAfterBindInputAttachments = 8;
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
   props->maxComputeWorkGroupInvocations =
      MIN2(256u, pdevice->info->threadsize_base * pdevice->info->max_wg_waves);
   props->maxComputeWorkGroupSize[0] = props->maxComputeWorkGroupInvocations;
   props->maxComputeWorkGroupSize[1] = props->maxComputeWorkGroupInvocations;
   props->maxComputeWorkGroupSize[2] = 64;
   props->subPixelPrecisionBits = 8;
   props->subTexelPrecisionBits = 8;
   props->mipmapPrecisionBits = 8;
   props->maxDrawIndexedIndexValue = UINT32_MAX;
   props->maxDrawIndirectCount = UINT32_MAX;
   props->maxSamplerLodBias = 4095.0f / 256.0f;
   props->maxSamplerAnisotropy = 16.0f;
   props->maxCustomBorderColorSamplers = TU_BORDER_COLOR_COUNT;
   props->maxTransformFeedbackStreams = 1;
   props->maxTransformFeedbackBuffers = 4;
   props->maxTransformFeedbackBufferSize = UINT32_MAX;
   props->maxTransformFeedbackStreamDataSize = 512;
   props->maxTransformFeedbackBufferDataSize = 512;
   props->maxTransformFeedbackBufferDataStride = 512;
   props->transformFeedbackQueries = true;
   props->transformFeedbackStreamsLinesTriangles = false;
   props->transformFeedbackRasterizationStreamSelect = false;
   props->transformFeedbackDraw = false;
   props->maxTessellationGenerationLevel = 64;
   props->maxTessellationPatchSize = 32;
   props->maxTessellationControlPerVertexInputComponents = 64;
   props->maxTessellationControlPerVertexOutputComponents = 64;
   props->maxTessellationControlPerPatchOutputComponents = 120;
   props->maxTessellationControlTotalOutputComponents = 4096;
   props->maxTessellationEvaluationInputComponents = 64;
   props->maxTessellationEvaluationOutputComponents = 64;
   props->maxGeometryShaderInvocations = 32;
   props->maxGeometryInputComponents = 64;
   props->maxGeometryOutputComponents = 64;
   props->maxGeometryOutputVertices = 256;
   props->maxGeometryTotalOutputComponents = 1024;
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
   props->lineWidthRange[1] = 127.5f;
   props->pointSizeGranularity = 0.0625f;
   props->lineWidthGranularity = 0.5f;
   props->strictLines = false;
   props->standardSampleLocations = true;
   props->optimalBufferCopyOffsetAlignment = 64;
   props->optimalBufferCopyRowPitchAlignment = 64;
   props->nonCoherentAtomSize = 64;

   /* Vulkan 1.1 */
   props->subgroupSize = 32;
   props->subgroupSupportedStages = VK_SHADER_STAGE_COMPUTE_BIT;
   props->subgroupSupportedOperations = VK_SUBGROUP_FEATURE_BASIC_BIT;
   props->maxMultiviewViewCount = 6;
   props->maxMultiviewInstanceIndex = INT32_MAX;

   /* Vulkan 1.2 */
   props->driverID = VK_DRIVER_ID_MESA_TURNIP;
   memset(props->driverName, 0, sizeof(props->driverName));
   snprintf(props->driverName, VK_MAX_DRIVER_NAME_SIZE, "turnip Mesa driver (a5xx)");
   memset(props->driverInfo, 0, sizeof(props->driverInfo));
   snprintf(props->driverInfo, VK_MAX_DRIVER_INFO_SIZE, "Mesa " PACKAGE_VERSION " (a5xx bring-up)");
   props->conformanceVersion = (VkConformanceVersion) {
      .major = 1,
      .minor = 4,
      .subminor = 6,
      .patch = 1,
   };
   props->denormBehaviorIndependence = VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_ALL;
   props->roundingModeIndependence = VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_ALL;
   props->supportedDepthResolveModes = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
   props->supportedStencilResolveModes = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
   props->maxTimelineSemaphoreValueDifference = UINT64_MAX;
   props->framebufferIntegerColorSampleCounts =
      VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;

   /* Vulkan 1.3 */
   props->minSubgroupSize = 32;
   props->maxSubgroupSize = 32;
   props->maxComputeWorkgroupSubgroups =
      props->maxComputeWorkGroupInvocations / props->minSubgroupSize;
   props->requiredSubgroupSizeStages = VK_SHADER_STAGE_COMPUTE_BIT;
   props->storageTexelBufferOffsetAlignmentBytes = 64;
   props->storageTexelBufferOffsetSingleTexelAlignment = true;
   props->uniformTexelBufferOffsetAlignmentBytes = 64;
   props->uniformTexelBufferOffsetSingleTexelAlignment = true;
   props->maxBufferSize = 1ull << 32;
   props->subgroupQuadOperationsInAllStages = false;
   props->maxMemoryAllocationSize = 1ull << 30; /* 1 GiB */
   props->maxPerSetDescriptors = 1024;
   props->maxBufferSize = 1ull << 30;
   props->maxInlineUniformBlockSize = 256;
   props->maxPerStageDescriptorInlineUniformBlocks = 4;
   props->maxPerStageDescriptorUpdateAfterBindInlineUniformBlocks = 4;
   props->maxDescriptorSetInlineUniformBlocks = 4;
   props->maxDescriptorSetUpdateAfterBindInlineUniformBlocks = 4;
   props->maxInlineUniformTotalSize = 1024;
   props->robustStorageBufferAccessSizeAlignment = 4;
   props->robustUniformBufferAccessSizeAlignment = 4;
}

/* -------------------------------------------------------------------------
 * Preamble & command buffer lifecycle
 * ------------------------------------------------------------------------- */

void
tu_a5xx_emit_preamble(struct tu_device *device, struct tu_cs *cs)
{
   uint32_t tmp[256];
   unsigned ndw = tu_a5xx_hw_emit_preamble(tmp, device->physical_device->dev_id.gpu_id,
                                           device->physical_device->info->highest_bank_bit);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

void
tu_a5xx_cmd_buffer_finish(struct tu_cmd_buffer *cmd)
{
   struct tu_a5xx_cmd_state *st = (struct tu_a5xx_cmd_state *)cmd->a5xx_state;
   if (!st)
      return;
   if (st->gmem_active) {
      tu_cs_finish(&st->gmem_rp_cs);
      st->gmem_active = false;
   }
   for (uint32_t i = 0; i < st->deferred_clear_count; i++) {
      free(st->deferred_clears[i].atts);
      free(st->deferred_clears[i].rects);
   }
   free(st->deferred_clears);
   if (st->dyn_rp) {
      free(st->dyn_rp->formats);
      free(st->dyn_rp->load_ops);
      free(st->dyn_rp->stencil_load_ops);
      free(st->dyn_rp->subpasses);
      free(st->dyn_rp);
   }
   free(st->dyn_fb);
   free(st->imageless_fb);
   free(st->mv_view_patch_pos);
   free(st->uab_patches);
   if (st->uab_cs_inited) {
      tu_cs_finish(&st->uab_cs);
      st->uab_cs_inited = false;
   }
   free(st);
   cmd->a5xx_state = NULL;
}

static void
tu_a5xx_clear_cmd_state(VkCommandBuffer commandBuffer)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   tu_a5xx_cmd_buffer_finish(cmd);
}

static PFN_vkBeginCommandBuffer tu_a5xx_orig_BeginCommandBuffer = NULL;

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_BeginCommandBuffer(VkCommandBuffer commandBuffer,
                           const VkCommandBufferBeginInfo *pBeginInfo)
{
   VkResult res = tu_a5xx_orig_BeginCommandBuffer(commandBuffer, pBeginInfo);
   if (res != VK_SUCCESS)
      return res;
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   tu_a5xx_clear_cmd_state(commandBuffer);
   if (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
       pBeginInfo &&
       (pBeginInfo->flags & VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT) &&
       pBeginInfo->pInheritanceInfo) {
      const VkCommandBufferInheritanceInfo *inh = pBeginInfo->pInheritanceInfo;
      struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
      if (inh->renderPass) {
         VK_FROM_HANDLE(tu_a5xx_render_pass, rp, inh->renderPass);
         st->rp = rp;
         st->cur_subpass = inh->subpass;
         if (rp && st->cur_subpass < rp->subpass_count) {
            const auto *sp = &rp->subpasses[st->cur_subpass];
            st->inherited_view_mask = sp->view_mask;
            st->mrt_count = sp->color_count;
            st->mrt_valid_mask = 0;
            for (uint32_t c = 0; c < sp->color_count && c < 8u; c++) {
               if (sp->color_att[c] >= 0)
                  st->mrt_valid_mask |= (1u << c);
            }
            if (sp->color_count > 0 && sp->color_att[0] >= 0 &&
                (uint32_t)sp->color_att[0] < rp->attachment_count) {
               VkFormat f0 = rp->formats[sp->color_att[0]];
               st->mrt0_no_logic_op =
                  tu_a5xx_vk_fmt_is_srgb(f0) || vk_format_is_float(f0);
            }
            if (sp->depth_att >= 0 && (uint32_t)sp->depth_att < rp->attachment_count) {
               VkFormat df = rp->formats[sp->depth_att];
               st->has_depth = (df != VK_FORMAT_S8_UINT);
               st->has_stencil = (df == VK_FORMAT_D24_UNORM_S8_UINT ||
                                  df == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                                  df == VK_FORMAT_S8_UINT);
            }
         }
      } else {
         const VkCommandBufferInheritanceRenderingInfo *ri =
            vk_find_struct_const(inh->pNext,
                                 COMMAND_BUFFER_INHERITANCE_RENDERING_INFO);
         if (ri) {
            st->inherited_view_mask = ri->viewMask;
            uint32_t cc = MIN2(ri->colorAttachmentCount, 8u);
            st->mrt_count = cc;
            st->mrt_valid_mask = 0;
            for (uint32_t c = 0; c < cc; c++) {
               if (ri->pColorAttachmentFormats &&
                   ri->pColorAttachmentFormats[c] != VK_FORMAT_UNDEFINED)
                  st->mrt_valid_mask |= (1u << c);
            }
            if (cc > 0 && ri->pColorAttachmentFormats &&
                ri->pColorAttachmentFormats[0] != VK_FORMAT_UNDEFINED) {
               VkFormat f0 = ri->pColorAttachmentFormats[0];
               st->mrt0_no_logic_op =
                  tu_a5xx_vk_fmt_is_srgb(f0) || vk_format_is_float(f0);
            }
            st->has_depth = (ri->depthAttachmentFormat != VK_FORMAT_UNDEFINED);
            st->has_stencil = (ri->stencilAttachmentFormat != VK_FORMAT_UNDEFINED);
         }
      }
      if (inh->framebuffer) {
         VK_FROM_HANDLE(tu_a5xx_framebuffer, fb, inh->framebuffer);
         st->fb = fb;
         if (!st->rp || st->cur_subpass >= st->rp->subpass_count) {
            uint32_t mc = 0;
            st->mrt_valid_mask = 0;
            for (uint32_t i = 0; i < fb->attachment_count; i++) {
               if (!fb->attachments[i] || !fb->attachments[i]->image)
                  continue;
               if (fb->attachments[i]->image->is_depth) {
                  struct tu_a5xx_image *di = fb->attachments[i]->image;
                  if (di->format != VK_FORMAT_S8_UINT)
                     st->has_depth = true;
                  if (di->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                      di->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                      di->format == VK_FORMAT_S8_UINT)
                     st->has_stencil = true;
               } else {
                  if (mc < 8u)
                     st->mrt_valid_mask |= (1u << mc);
                  mc++;
               }
            }
            st->mrt_count = mc;
         }
      }
   }
   return res;
}


static inline uint32_t
tu_a5xx_cs_cur_dw(const struct tu_cs *cs)
{
   uint32_t dw_pos = 0;
   for (uint32_t e = 0; e < cs->entry_count; e++)
      dw_pos += cs->entries[e].size / 4u;
   if (cs->cur && cs->start && cs->cur > cs->start)
      dw_pos += (uint32_t)(cs->cur - cs->start);
   return dw_pos;
}

static bool
tu_a5xx_cmd_has_uab(const struct tu_a5xx_cmd_state *st)
{
   if (!st || !st->layout)
      return false;
   for (uint32_t s = 0; s < st->layout->set_count && s < TU_A5XX_MAX_SETS; s++) {
      if (st->sets[s] && st->sets[s]->layout && st->sets[s]->layout->has_uab)
         return true;
   }
   return false;
}

static void
tu_a5xx_snap_layout(struct tu_a5xx_layout_snap *dst,
                    const struct tu_a5xx_pipeline_layout *src)
{
   memset(dst, 0, sizeof(*dst));
   if (!src)
      return;
   dst->set_count = src->set_count;
   memcpy(dst->set_ssbo_offset, src->set_ssbo_offset, sizeof(dst->set_ssbo_offset));
   memcpy(dst->set_ubo_offset, src->set_ubo_offset, sizeof(dst->set_ubo_offset));
   memcpy(dst->set_image_offset, src->set_image_offset, sizeof(dst->set_image_offset));
   memcpy(dst->set_tex_offset, src->set_tex_offset, sizeof(dst->set_tex_offset));
   memcpy(dst->set_samp_offset, src->set_samp_offset, sizeof(dst->set_samp_offset));
   dst->total_ssbos = src->total_ssbos;
   dst->total_ubos = src->total_ubos;
   dst->total_images = src->total_images;
   dst->total_tex = src->total_tex;
   dst->total_samp = src->total_samp;
}

static void
tu_a5xx_record_uab_patch(struct tu_cmd_buffer *cmd,
                         struct tu_a5xx_cmd_state *st,
                         bool is_compute,
                         struct tu_a5xx_pipeline *pipe,
                         const struct tu_a5xx_cmd_state *src_st,
                         const struct tu_a5xx_layout_snap *explicit_snap = NULL)
{
   if (st->uab_patch_count >= st->uab_patch_cap) {
      uint32_t ncap = st->uab_patch_cap ? st->uab_patch_cap * 2u : 8u;
      auto *arr = (struct tu_a5xx_cmd_state::tu_a5xx_uab_patch *)
         realloc(st->uab_patches, ncap * sizeof(*st->uab_patches));
      if (!arr)
         return;
      st->uab_patches = arr;
      st->uab_patch_cap = ncap;
   }
   auto *p = &st->uab_patches[st->uab_patch_count++];
   memset(p, 0, sizeof(*p));
   p->is_compute = is_compute;
   p->pipe = pipe;
   if (explicit_snap)
      p->layout_snap = *explicit_snap;
   else
      tu_a5xx_snap_layout(&p->layout_snap, src_st->layout);
   memcpy(p->sets, src_st->sets, sizeof(p->sets));
   memcpy(p->set_dyn_counts, src_st->set_dyn_counts, sizeof(p->set_dyn_counts));
   memcpy(p->set_dyn_offsets, src_st->set_dyn_offsets, sizeof(p->set_dyn_offsets));
   p->cur_view_index = src_st->cur_view_index;
   memcpy(p->push_constants, src_st->push_constants, sizeof(p->push_constants));
   if (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY) {
      p->sec_dw_pos = tu_a5xx_cs_cur_dw(&cmd->cs);
      p->cs_entry_idx = UINT32_MAX;
   } else {
      tu_cs_end(&cmd->cs);
      tu_cs_begin(&cmd->cs);
      uint32_t wfi[4];
      unsigned ndw = tu_a5xx_hw_emit_wfi(wfi);
      tu_a5xx_emit_dwords(&cmd->cs, wfi, ndw);
      tu_cs_end(&cmd->cs);
      p->cs_entry_idx = cmd->cs.entry_count - 1u;
      tu_cs_begin(&cmd->cs);
   }
}

static void
tu_a5xx_bind_subpass_mrts(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_cmd_state *st,
                          struct tu_a5xx_render_pass *rp,
                          struct tu_a5xx_framebuffer *fb,
                          uint32_t subpass,
                          uint32_t layer_off = 0u);

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdExecuteCommands(VkCommandBuffer commandBuffer,
                           uint32_t commandBufferCount,
                           const VkCommandBuffer *pCommandBuffers)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (st && st->gmem_active)
      tu_a5xx_gmem_flush_to_sysmem(cmd, st);
   for (uint32_t i = 0; i < commandBufferCount; i++) {
      VK_FROM_HANDLE(tu_cmd_buffer, sec, pCommandBuffers[i]);
      if (!sec)
         continue;
      struct tu_a5xx_cmd_state *sec_st =
         tu_a5xx_get_cmd_state(pCommandBuffers[i], false);
      uint32_t mv_mask = (st && st->rp && st->fb &&
                          st->cur_subpass < st->rp->subpass_count)
         ? st->rp->subpasses[st->cur_subpass].view_mask : 0u;
      bool replay_mv = (mv_mask != 0u && (!sec_st || !sec_st->fb));
      uint32_t iter_mask = replay_mv ? mv_mask : 1u;
      u_foreach_bit(view_idx, iter_mask) {
         if (replay_mv) {
            st->cur_view_index = view_idx;
            st->force_single_view = true;
            tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, view_idx);
         }
         uint32_t cur_dw = 0;
         uint32_t next_clr = 0;
         uint32_t next_patch = 0;
         uint32_t next_uab = 0;
         auto flush_clears = [&]() {
            bool did_clear = false;
            while (sec_st && next_clr < sec_st->deferred_clear_count &&
                   sec_st->deferred_clears[next_clr].cs_dw_pos <= cur_dw) {
               tu_a5xx_CmdClearAttachments(
                  commandBuffer,
                  sec_st->deferred_clears[next_clr].att_count,
                  sec_st->deferred_clears[next_clr].atts,
                  sec_st->deferred_clears[next_clr].rect_count,
                  sec_st->deferred_clears[next_clr].rects);
               next_clr++;
               did_clear = true;
            }
            if (did_clear && st && st->rp && st->fb)
               tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass,
                                         replay_mv ? view_idx : 0u);
            while (sec_st && st && next_uab < sec_st->uab_patch_count &&
                   sec_st->uab_patches[next_uab].sec_dw_pos <= cur_dw) {
               const auto &sp = sec_st->uab_patches[next_uab++];
               struct tu_a5xx_cmd_state tmp_s = {};
               memcpy(tmp_s.sets, sp.sets, sizeof(tmp_s.sets));
               memcpy(tmp_s.set_dyn_counts, sp.set_dyn_counts, sizeof(tmp_s.set_dyn_counts));
               memcpy(tmp_s.set_dyn_offsets, sp.set_dyn_offsets, sizeof(tmp_s.set_dyn_offsets));
               tmp_s.cur_view_index = replay_mv ? view_idx : sp.cur_view_index;
               memcpy(tmp_s.push_constants, sp.push_constants, sizeof(tmp_s.push_constants));
               tu_a5xx_record_uab_patch(cmd, st, sp.is_compute, sp.pipe, &tmp_s, &sp.layout_snap);
            }
         };
         for (uint32_t e = 0; e < sec->cs.entry_count; e++) {
            const struct tu_cs_entry *ent = &sec->cs.entries[e];
            const uint32_t *dw =
               (const uint32_t *)((const uint8_t *)ent->bo->map + ent->offset);
            uint32_t rem = ent->size / 4u;
            uint32_t off = 0;
            while (rem > 0) {
               flush_clears();
               if (replay_mv && sec_st && next_patch < sec_st->mv_view_patch_count &&
                   sec_st->mv_view_patch_pos[next_patch] == cur_dw) {
                  uint32_t v = view_idx;
                  tu_a5xx_emit_dwords(&cmd->cs, &v, 1u);
                  off++;
                  cur_dw++;
                  rem--;
                  next_patch++;
                  continue;
               }
               uint32_t chunk = rem;
               if (sec_st && next_clr < sec_st->deferred_clear_count &&
                   sec_st->deferred_clears[next_clr].cs_dw_pos > cur_dw &&
                   sec_st->deferred_clears[next_clr].cs_dw_pos - cur_dw < chunk) {
                  chunk = sec_st->deferred_clears[next_clr].cs_dw_pos - cur_dw;
               }
               if (sec_st && next_uab < sec_st->uab_patch_count &&
                   sec_st->uab_patches[next_uab].sec_dw_pos > cur_dw &&
                   sec_st->uab_patches[next_uab].sec_dw_pos - cur_dw < chunk) {
                  chunk = sec_st->uab_patches[next_uab].sec_dw_pos - cur_dw;
               }
               if (replay_mv && sec_st && next_patch < sec_st->mv_view_patch_count &&
                   sec_st->mv_view_patch_pos[next_patch] > cur_dw &&
                   sec_st->mv_view_patch_pos[next_patch] - cur_dw < chunk) {
                  chunk = sec_st->mv_view_patch_pos[next_patch] - cur_dw;
               }
               tu_a5xx_emit_dwords(&cmd->cs, dw + off, chunk);
               off += chunk;
               cur_dw += chunk;
               rem -= chunk;
            }
         }
         flush_clears();
      }
      if (replay_mv) {
         st->cur_view_index = 0;
         st->force_single_view = false;
      }
   }
   if (st) {
      st->gfx_dirty = true;
      st->cs_dirty = true;
      st->vtx_dirty = true;
   }
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_EndCommandBuffer(VkCommandBuffer commandBuffer)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   uint32_t tmp[32];
   if (st && st->rp && st->rp->has_self_dep) {
      unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(
         tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else {
      unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   tu_cs_end(&cmd->cs);
   tu_cs_end(&cmd->draw_cs);
   tu_cs_end(&cmd->draw_epilogue_cs);
   bool keep_st = (st && st->uab_patch_count > 0) ||
      (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
       st && (st->deferred_clear_count > 0 ||
              st->mv_view_patch_count > 0 ||
              st->inherited_view_mask != 0));
   if (!keep_st)
      tu_a5xx_clear_cmd_state(commandBuffer);
   return vk_command_buffer_end(&cmd->vk);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetEvent(VkCommandBuffer commandBuffer, VkEvent _event,
                    VkPipelineStageFlags stageMask)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_event, event, _event);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   (void)stageMask;
   if (!event)
      return;
   if (st && st->gmem_active)
      tu_a5xx_gmem_flush_to_sysmem(cmd, st);
   uint32_t tmp[32];
   unsigned ndw;
   if (st && st->rp) {
      ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   } else {
      ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
   }
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_mem_write(tmp, event->bo.iova, 1u, 1u);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResetEvent(VkCommandBuffer commandBuffer, VkEvent _event,
                      VkPipelineStageFlags stageMask)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_event, event, _event);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   (void)stageMask;
   if (!event)
      return;
   if (st && st->gmem_active)
      tu_a5xx_gmem_flush_to_sysmem(cmd, st);
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
      tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_mem_write(tmp, event->bo.iova, 0u, 1u);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdWaitEvents(VkCommandBuffer commandBuffer,
                      uint32_t eventCount, const VkEvent *pEvents,
                      VkPipelineStageFlags srcStageMask,
                      VkPipelineStageFlags dstStageMask,
                      uint32_t memoryBarrierCount,
                      const VkMemoryBarrier *pMemoryBarriers,
                      uint32_t bufferMemoryBarrierCount,
                      const VkBufferMemoryBarrier *pBufferMemoryBarriers,
                      uint32_t imageMemoryBarrierCount,
                      const VkImageMemoryBarrier *pImageMemoryBarriers)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   (void)srcStageMask; (void)dstStageMask;
   (void)memoryBarrierCount; (void)pMemoryBarriers;
   (void)bufferMemoryBarrierCount; (void)pBufferMemoryBarriers;
   (void)imageMemoryBarrierCount; (void)pImageMemoryBarriers;
   if (st && st->gmem_active)
      tu_a5xx_gmem_flush_to_sysmem(cmd, st);
   uint32_t tmp[32];
   for (uint32_t i = 0; i < eventCount; i++) {
      VK_FROM_HANDLE(tu_event, event, pEvents[i]);
      if (!event)
         continue;
      unsigned ndw = tu_a5xx_hw_emit_wait_mem_eq(tmp, event->bo.iova, 1u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   if (st && st->rp) {
      unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(
         tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else {
      unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetEvent2(VkCommandBuffer commandBuffer, VkEvent _event,
                     const VkDependencyInfo *pDependencyInfo)
{
   (void)pDependencyInfo;
   tu_a5xx_CmdSetEvent(commandBuffer, _event, 0);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResetEvent2(VkCommandBuffer commandBuffer, VkEvent _event,
                       VkPipelineStageFlags2 stageMask)
{
   (void)stageMask;
   tu_a5xx_CmdResetEvent(commandBuffer, _event, 0);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdWaitEvents2(VkCommandBuffer commandBuffer,
                       uint32_t eventCount, const VkEvent *pEvents,
                       const VkDependencyInfo *pDependencyInfos)
{
   (void)pDependencyInfos;
   tu_a5xx_CmdWaitEvents(commandBuffer, eventCount, pEvents,
                         0, 0, 0, NULL, 0, NULL, 0, NULL);
}

static inline uint64_t
tu_a5xx_query_avail_iova(struct tu_query_pool *pool, uint32_t query)
{
   return pool->bo->iova + (uint64_t)query * pool->query_stride;
}

static inline uint64_t
tu_a5xx_query_result_iova(struct tu_query_pool *pool, uint32_t query)
{
   return pool->bo->iova + (uint64_t)query * pool->query_stride +
          (pool->vk.query_type == VK_QUERY_TYPE_OCCLUSION ? 24u : 8u);
}

static inline uint64_t
tu_a5xx_query_occ_begin_iova(struct tu_query_pool *pool, uint32_t query)
{
   return pool->bo->iova + (uint64_t)query * pool->query_stride + 16u;
}

static inline uint64_t
tu_a5xx_query_occ_end_iova(struct tu_query_pool *pool, uint32_t query)
{
   return pool->bo->iova + (uint64_t)query * pool->query_stride + 32u;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBeginQuery(VkCommandBuffer commandBuffer,
                      VkQueryPool queryPool, uint32_t query,
                      VkQueryControlFlags flags)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   (void)flags;
   if (!pool || !pool->bo || pool->vk.query_type != VK_QUERY_TYPE_OCCLUSION)
      return;
   uint32_t tmp[16];
   unsigned ndw = tu_a5xx_hw_emit_occlusion_begin(
      tmp, tu_a5xx_query_occ_begin_iova(pool, query));
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static void
tu_a5xx_handle_multiview_queries(struct tu_cmd_buffer *cmd,
                                 struct tu_a5xx_cmd_state *st,
                                 struct tu_query_pool *pool,
                                 uint32_t query)
{
   if (!st || !pool || !pool->bo)
      return;
   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   if (!vmask)
      return;
   uint32_t views = util_bitcount(vmask);
   uint32_t tmp[8];
   for (uint32_t i = 1; i < views; i++) {
      uint64_t avail_iova = tu_a5xx_query_avail_iova(pool, query + i);
      unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, avail_iova, 1u, 1u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_mem_write(tmp, avail_iova + 4u, 0u, 1u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndQuery(VkCommandBuffer commandBuffer,
                    VkQueryPool queryPool, uint32_t query)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   if (!pool || !pool->bo || pool->vk.query_type != VK_QUERY_TYPE_OCCLUSION)
      return;
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_occlusion_end(
      tmp, tu_a5xx_query_occ_begin_iova(pool, query),
      tu_a5xx_query_occ_end_iova(pool, query),
      tu_a5xx_query_result_iova(pool, query),
      tu_a5xx_query_avail_iova(pool, query));
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   tu_a5xx_handle_multiview_queries(cmd, st, pool, query);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_GetQueryPoolResults(VkDevice _device, VkQueryPool queryPool,
                            uint32_t firstQuery, uint32_t queryCount,
                            size_t dataSize, void *pData,
                            VkDeviceSize stride, VkQueryResultFlags flags)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   if (!pool || !pool->bo || !pool->bo->map || !pData)
      return VK_SUCCESS;
   (void)dataSize;
   VkResult res = VK_SUCCESS;
   uint8_t *dst = (uint8_t *)pData;
   bool is64 = (flags & VK_QUERY_RESULT_64_BIT) != 0;
   bool with_avail = (flags & VK_QUERY_RESULT_WITH_AVAILABILITY_BIT) != 0;
   if (pool->vk.query_type == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) {
      uint32_t elem_sz = is64 ? 8u : 4u;
      for (uint32_t i = 0; i < queryCount; i++) {
         uint32_t q = firstQuery + i;
         uint8_t *slot = (uint8_t *)pool->bo->map + (uint64_t)q * pool->query_stride;
         uint64_t avail = *(volatile uint64_t *)slot;
         uint64_t written = *(volatile uint64_t *)(slot + 8u);
         uint64_t generated = *(volatile uint64_t *)(slot + 16u);
         uint8_t *out = dst + (uint64_t)i * stride;
         if (avail || (flags & VK_QUERY_RESULT_PARTIAL_BIT)) {
            if (is64) {
               *(uint64_t *)(out + 0u) = written;
               *(uint64_t *)(out + 8u) = generated;
            } else {
               *(uint32_t *)(out + 0u) = (uint32_t)written;
               *(uint32_t *)(out + 4u) = (uint32_t)generated;
            }
         } else {
            res = VK_NOT_READY;
         }
         if (with_avail) {
            if (is64)
               *(uint64_t *)(out + 2u * elem_sz) = avail ? 1u : 0u;
            else
               *(uint32_t *)(out + 2u * elem_sz) = avail ? 1u : 0u;
         }
      }
      return res;
   }
   bool wait = (flags & VK_QUERY_RESULT_WAIT_BIT) != 0;
   bool partial = (flags & VK_QUERY_RESULT_PARTIAL_BIT) != 0;
   uint32_t res_off = pool->vk.query_type == VK_QUERY_TYPE_OCCLUSION ? 24u : 8u;

   for (uint32_t i = 0; i < queryCount; i++) {
      uint32_t q = firstQuery + i;
      uint8_t *slot = (uint8_t *)pool->bo->map + (uint64_t)q * pool->query_stride;
      volatile uint64_t *avail_p = (volatile uint64_t *)slot;
      volatile uint64_t *val_p = (volatile uint64_t *)(slot + res_off);
      uint64_t avail = *avail_p;
      if (wait && !avail) {
         uint64_t deadline = os_time_get_absolute_timeout(5000000000ull);
         while (!avail && os_time_get_nano() < deadline)
            avail = *avail_p;
         if (!avail)
            return vk_error(device, VK_TIMEOUT);
      }
      uint8_t *out = dst + (uint64_t)i * stride;
      if (avail || partial) {
         uint64_t v = avail ? *val_p : 0u;
         if (is64)
            *(uint64_t *)out = v;
         else
            *(uint32_t *)out = (uint32_t)v;
      } else {
         res = VK_NOT_READY;
      }
      if (with_avail) {
         if (is64)
            *(uint64_t *)(out + 8u) = avail ? 1u : 0u;
         else
            *(uint32_t *)(out + 4u) = avail ? 1u : 0u;
      }
   }
   return res;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResetQueryPool(VkCommandBuffer commandBuffer, VkQueryPool queryPool,
                          uint32_t firstQuery, uint32_t queryCount)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   if (!pool || !pool->bo || queryCount == 0)
      return;
   uint32_t tmp[2 + 65];
   uint64_t dst = pool->bo->iova + (uint64_t)firstQuery * pool->query_stride;
   uint32_t total_dw = (queryCount * pool->query_stride) / 4u;
   while (total_dw > 0) {
      uint32_t chunk = MIN2(total_dw, 64u);
      unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, dst, 0u, chunk);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      dst += (uint64_t)chunk * 4u;
      total_dw -= chunk;
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBeginQueryIndexedEXT(VkCommandBuffer commandBuffer,
                                VkQueryPool queryPool, uint32_t query,
                                VkQueryControlFlags flags, uint32_t index)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   if (pool && pool->bo &&
       pool->vk.query_type == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) {
      uint64_t begin_iova = pool->bo->iova + (uint64_t)query * pool->query_stride + 32u;
      uint32_t tmp[16];
      unsigned ndw = tu_a5xx_hw_emit_xfb_query_begin(tmp, begin_iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      return;
   }
   (void)index;
   tu_a5xx_CmdBeginQuery(commandBuffer, queryPool, query, flags);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndQueryIndexedEXT(VkCommandBuffer commandBuffer,
                              VkQueryPool queryPool, uint32_t query,
                              uint32_t index)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   if (pool && pool->bo &&
       pool->vk.query_type == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) {
      uint32_t stream = MIN2(index, 3u);
      uint64_t base = pool->bo->iova + (uint64_t)query * pool->query_stride;
      uint64_t end_iova = base + 96u;
      uint64_t bw = base + 32u + stream * 16u;
      uint64_t bg = bw + 8u;
      uint64_t ew = base + 96u + stream * 16u;
      uint64_t eg = ew + 8u;
      uint64_t rw = base + 8u;
      uint64_t rg = base + 16u;
      uint32_t tmp[64];
      unsigned ndw = tu_a5xx_hw_emit_xfb_query_end(tmp, end_iova, bw, bg, ew, eg, rw, rg, base);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      return;
   }
   (void)index;
   tu_a5xx_CmdEndQuery(commandBuffer, queryPool, query);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyQueryPoolResults(VkCommandBuffer commandBuffer,
                                VkQueryPool queryPool, uint32_t firstQuery,
                                uint32_t queryCount, VkBuffer dstBuffer,
                                VkDeviceSize dstOffset, VkDeviceSize stride,
                                VkQueryResultFlags flags)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   VK_FROM_HANDLE(tu_buffer, buf, dstBuffer);
   if (!pool || !pool->bo || !buf || queryCount == 0)
      return;
   bool is64 = (flags & VK_QUERY_RESULT_64_BIT) != 0;
   bool with_avail = (flags & VK_QUERY_RESULT_WITH_AVAILABILITY_BIT) != 0;
   uint32_t tmp[16];
   for (uint32_t i = 0; i < queryCount; i++) {
      uint32_t q = firstQuery + i;
      uint64_t src_val = tu_a5xx_query_result_iova(pool, q);
      uint64_t src_avail = tu_a5xx_query_avail_iova(pool, q);
      uint64_t dst_addr = buf->vk.device_address + dstOffset + (uint64_t)i * stride;
      if (pool->vk.query_type == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) {
         uint32_t elem_sz = is64 ? 8u : 4u;
         for (uint32_t k = 0; k < 2u; k++) {
            uint64_t sv = src_val + k * 8u;
            uint64_t dv = dst_addr + k * elem_sz;
            unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, dv, sv);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            if (is64) {
               ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, dv + 4u, sv + 4u);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }
         }
         if (with_avail) {
            uint64_t adst = dst_addr + 2u * elem_sz;
            unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, adst, src_avail);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            if (is64) {
               ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, adst + 4u, src_avail + 4u);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }
         }
         continue;
      }
      unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, dst_addr, src_val);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (is64) {
         ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, dst_addr + 4u, src_val + 4u);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      if (with_avail) {
         uint64_t adst = dst_addr + (is64 ? 8u : 4u);
         ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, adst, src_avail);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         if (is64) {
            ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, adst + 4u, src_avail + 4u);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_ResetQueryPool(VkDevice device, VkQueryPool queryPool,
                       uint32_t firstQuery, uint32_t queryCount)
{
   (void)device;
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   if (!pool || !pool->bo || !pool->bo->map || queryCount == 0)
      return;
   memset((uint8_t *)pool->bo->map + (uint64_t)firstQuery * pool->query_stride,
          0, (size_t)queryCount * pool->query_stride);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdWriteTimestamp(VkCommandBuffer commandBuffer,
                          VkPipelineStageFlagBits pipelineStage,
                          VkQueryPool queryPool, uint32_t query)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_query_pool, pool, queryPool);
   (void)pipelineStage;
   if (!pool || !pool->bo)
      return;
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_write_timestamp(
      tmp, tu_a5xx_query_result_iova(pool, query),
      tu_a5xx_query_avail_iova(pool, query),
      cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   tu_a5xx_handle_multiview_queries(cmd, st, pool, query);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdWriteTimestamp2(VkCommandBuffer commandBuffer,
                           VkPipelineStageFlags2 stage,
                           VkQueryPool queryPool, uint32_t query)
{
   (void)stage;
   tu_a5xx_CmdWriteTimestamp(commandBuffer, (VkPipelineStageFlagBits)0,
                             queryPool, query);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdPipelineBarrier2(VkCommandBuffer commandBuffer,
                            const VkDependencyInfo *pDependencyInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   (void)pDependencyInfo;
   uint32_t tmp[32];
   if (st && st->gmem_active) {
      unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else if (st && st->rp) {
      unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(
         tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else {
      unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdPipelineBarrier(VkCommandBuffer commandBuffer,
                           VkPipelineStageFlags srcStageMask,
                           VkPipelineStageFlags dstStageMask,
                           VkDependencyFlags dependencyFlags,
                           uint32_t memoryBarrierCount,
                           const VkMemoryBarrier *pMemoryBarriers,
                           uint32_t bufferMemoryBarrierCount,
                           const VkBufferMemoryBarrier *pBufferMemoryBarriers,
                           uint32_t imageMemoryBarrierCount,
                           const VkImageMemoryBarrier *pImageMemoryBarriers)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   uint32_t tmp[32];
   if (st && st->gmem_active) {
      unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else if (st && st->rp) {
      unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(
         tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else {
      unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
         tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

/* -------------------------------------------------------------------------
 * Transfer ops
 * ------------------------------------------------------------------------- */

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

   const uint32_t max_words_per_pkt = 64;
   uint64_t remaining_words = fillSize / 4;
   uint32_t tmp[2 + 65];
   while (remaining_words > 0) {
      uint32_t chunk = (uint32_t)MIN2(remaining_words, max_words_per_pkt);
      unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, addr, data, chunk);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      addr += (uint64_t)chunk * 4;
      remaining_words -= chunk;
   }

   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdUpdateBuffer(VkCommandBuffer commandBuffer,
                        VkBuffer dstBuffer,
                        VkDeviceSize dstOffset,
                        VkDeviceSize dataSize,
                        const void *pData)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, dst, dstBuffer);
   struct tu_cs *cs = &cmd->cs;
   const uint32_t *words = (const uint32_t *)pData;
   uint64_t addr = dst->vk.device_address + dstOffset;
   uint64_t nwords = dataSize / 4;
   uint32_t tmp[4];

   for (uint64_t i = 0; i < nwords; i++) {
      unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, addr + i * 4, words[i], 1);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
   }
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}


bool
tu_a5xx_compile_internal_cs(struct tu_device *device,
                            nir_shader *nir,
                            uint32_t push_consts_vec4,
                            const uint32_t local_size[3],
                            uint32_t imm_align_dw,
                            struct tu_a5xx_cs_cache_entry *out)
{
   NIR_PASS(_, nir, nir_lower_system_values);
   NIR_PASS(_, nir, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   if (push_consts_vec4 > 0) {
      opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
      opts.push_consts_dwords = push_consts_vec4 * 4u;
      ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS,
                      push_consts_vec4, 4);
   }
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, nir, &opts);
   if (!sh)
      return false;

   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }

   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&out->bo, &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&out->bo), v->bin, bin_bytes);

   memset(&out->prog, 0, sizeof(out->prog));
   out->prog.shader_iova = out->bo.iova;
   out->prog.instrlen = v->instrlen;
   out->prog.constlen = ALIGN_POT(v->constlen, 4);
   out->prog.max_reg = v->info.max_reg;
   out->prog.max_half_reg = v->info.max_half_reg;
   out->prog.branchstack = ir3_shader_branchstack_hw(v);
   out->prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   out->prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   out->prog.local_size[0] = local_size[0];
   out->prog.local_size[1] = local_size[1];
   out->prog.local_size[2] = local_size[2];
   out->prog.double_threadsize = v->info.double_threadsize;
   out->prog.has_ssbo = true;

   const struct ir3_const_state *const_state = ir3_const_state(v);
   out->pc_reg = push_consts_vec4 > 0
      ? const_state->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4
      : 0;
   out->imm_base_reg = 0;
   out->imm_sz_dw = 0;
   memset(out->imm_values, 0, sizeof(out->imm_values));
   {
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         out->imm_base_reg = base * 4;
         out->imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, imm_align_dw);
         memcpy(out->imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }

   ir3_shader_destroy(sh);
   out->ready = true;
   return true;
}

bool
tu_a5xx_ensure_memcpy_cs(struct tu_device *device)
{
   if (tu_a5xx_dev_state(device)->memcpy_cs.ready)
      return true;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE, ir3_get_compiler_options(device->compiler),
      "a5xx_memcpy_u32");
   b.shader->info.workgroup_size[0] = 64;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   nir_def *pc = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *count = nir_channel(&b, pc, 0);
   nir_def *spitch_dw = nir_channel(&b, pc, 1);
   nir_def *dpitch_dw = nir_channel(&b, pc, 2);
   nir_def *wgid_v = nir_load_workgroup_id(&b);
   nir_def *wgid = nir_channel(&b, wgid_v, 0);
   nir_def *y = nir_channel(&b, wgid_v, 1);
   nir_def *lid = nir_channel(&b, nir_load_local_invocation_id(&b), 0);
   nir_def *gid = nir_iadd(&b, nir_imul_imm(&b, wgid, 64), lid);
   nir_push_if(&b, nir_ult(&b, gid, count));
   nir_def *soff = nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, y, spitch_dw), gid), 2);
   nir_def *doff = nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, y, dpitch_dw), gid), 2);
   nir_def *val = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), soff, .align_mul = 4);
   nir_store_ssbo(&b, val, nir_imm_int(&b, 1), doff, .write_mask = 1, .align_mul = 4);
   nir_pop_if(&b, NULL);

   const uint32_t local_size[3] = { 64, 1, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 1, local_size, 4,
                                      &tu_a5xx_dev_state(device)->memcpy_cs);
}

bool
tu_a5xx_emit_memcpy_2d_cs(struct tu_cmd_buffer *cmd,
                          uint64_t src_iova, uint32_t src_pitch,
                          uint64_t dst_iova, uint32_t dst_pitch,
                          uint32_t row_bytes, uint32_t y_cnt)
{
   if (row_bytes == 0u || y_cnt == 0u || y_cnt > 65535u ||
       (uint64_t)row_bytes * y_cnt < 256u ||
       (src_iova & 3u) != 0u || (dst_iova & 3u) != 0u ||
       (src_pitch & 3u) != 0u || (dst_pitch & 3u) != 0u ||
       (row_bytes & 3u) != 0u)
      return false;
   uint64_t s_total = (uint64_t)(y_cnt - 1u) * src_pitch + row_bytes;
   uint64_t d_total = (uint64_t)(y_cnt - 1u) * dst_pitch + row_bytes;
   if (s_total > 0x7fffffffULL || d_total > 0x7fffffffULL)
      return false;
   uint32_t row_dw = row_bytes / 4u;
   uint32_t groups_x = DIV_ROUND_UP(row_dw, 64u);
   if (groups_x == 0u || groups_x > 65535u)
      return false;
   if (!tu_a5xx_ensure_memcpy_cs(cmd->device))
      return false;

   struct tu_a5xx_cs_cache_entry *e = &tu_a5xx_dev_state(cmd->device)->memcpy_cs;
   uint32_t ctmp[64];
   unsigned cndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
   tu_a5xx_mark_pipelines_dirty(cmd);
   cndw = tu_a5xx_hw_emit_cs_program(ctmp, &e->prog);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
   if (e->imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned indw = tu_a5xx_hw_emit_cs_consts(
         const_buf, e->imm_base_reg, e->imm_sz_dw, e->imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, indw);
   }
   uint32_t pc[4] = { row_dw, src_pitch / 4u, dst_pitch / 4u, 0u };
   cndw = tu_a5xx_hw_emit_cs_consts(ctmp, e->pc_reg, 4, pc);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
   uint64_t saddrs[2] = { src_iova, dst_iova };
   uint32_t ssizes[2] = { (uint32_t)s_total, (uint32_t)d_total };
   cndw = tu_a5xx_hw_emit_cs_ssbos(ctmp, 2, saddrs, ssizes);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
   cndw = tu_a5xx_hw_emit_cs_dispatch(ctmp, e->prog.local_size, groups_x, y_cnt, 1u);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
   cndw = tu_a5xx_hw_emit_cache_flush_ts(ctmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
   return true;
}


static bool
tu_a5xx_ensure_fill_pat_cs(struct tu_device *device)
{
   if (tu_a5xx_dev_state(device)->fill_pat_cs.ready)
      return true;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE, ir3_get_compiler_options(device->compiler),
      "a5xx_fill_pat_2d");
   b.shader->info.workgroup_size[0] = 8;
   b.shader->info.workgroup_size[1] = 8;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 1;

   /* pc0 = (w, h, pitch_dw, ndw_px), pc1 = pat[0..3] */
   nir_def *pc0 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *pc1 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 4);
   nir_def *w = nir_channel(&b, pc0, 0);
   nir_def *h = nir_channel(&b, pc0, 1);
   nir_def *pitch_dw = nir_channel(&b, pc0, 2);
   nir_def *ndw_px = nir_channel(&b, pc0, 3);
   nir_def *wgid = nir_load_workgroup_id(&b);
   nir_def *lid = nir_load_local_invocation_id(&b);
   nir_def *gx = nir_iadd(&b, nir_imul_imm(&b, nir_channel(&b, wgid, 0), 8),
                          nir_channel(&b, lid, 0));
   nir_def *gy = nir_iadd(&b, nir_imul_imm(&b, nir_channel(&b, wgid, 1), 8),
                          nir_channel(&b, lid, 1));
   nir_push_if(&b, nir_iand(&b, nir_ult(&b, gx, w), nir_ult(&b, gy, h)));
   nir_def *base_dw = nir_iadd(&b, nir_imul(&b, gy, pitch_dw),
                               nir_imul(&b, gx, ndw_px));
   nir_def *off = nir_ishl_imm(&b, base_dw, 2);
   nir_push_if(&b, nir_ieq_imm(&b, ndw_px, 4));
   nir_store_ssbo(&b, pc1, nir_imm_int(&b, 0), off, .write_mask = 0xf, .align_mul = 4);
   nir_push_else(&b, NULL);
   nir_push_if(&b, nir_ieq_imm(&b, ndw_px, 2));
   nir_def *v2 = nir_vec2(&b, nir_channel(&b, pc1, 0), nir_channel(&b, pc1, 1));
   nir_store_ssbo(&b, v2, nir_imm_int(&b, 0), off, .write_mask = 0x3, .align_mul = 4);
   nir_push_else(&b, NULL);
   nir_store_ssbo(&b, nir_channel(&b, pc1, 0), nir_imm_int(&b, 0), off,
                  .write_mask = 0x1, .align_mul = 4);
   nir_pop_if(&b, NULL);
   nir_pop_if(&b, NULL);
   nir_pop_if(&b, NULL);

   const uint32_t local_size[3] = { 8, 8, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 2, local_size, 4,
                                      &tu_a5xx_dev_state(device)->fill_pat_cs);
}


VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBuffer(VkCommandBuffer commandBuffer,
                      VkBuffer srcBuffer,
                      VkBuffer dstBuffer,
                      uint32_t regionCount,
                      const VkBufferCopy *pRegions)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, src, srcBuffer);
   VK_FROM_HANDLE(tu_buffer, dst, dstBuffer);
   struct tu_cs *cs = &cmd->cs;
   uint32_t tmp[64];

   for (uint32_t r = 0; r < regionCount; r++) {
      uint64_t sa = src->vk.device_address + pRegions[r].srcOffset;
      uint64_t da = dst->vk.device_address + pRegions[r].dstOffset;
      uint64_t raw_sz = pRegions[r].size;
      if (raw_sz == 0u)
         continue;
      if ((sa & 3u) != 0u || (da & 3u) != 0u) {
         tu_a5xx_emit_byte_copy_row(cmd, sa, da, (uint32_t)raw_sz);
         continue;
      }
      uint64_t sz = raw_sz & ~3ull;
      uint32_t tail = (uint32_t)(raw_sz & 3ull);
      if (sz >= 256u && tu_a5xx_ensure_memcpy_cs(cmd->device)) {
         tu_a5xx_mark_pipelines_dirty(cmd);
         unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(cmd->device)->memcpy_cs.prog);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
         if (tu_a5xx_dev_state(cmd->device)->memcpy_cs.imm_sz_dw > 0) {
            uint32_t const_buf[3 + 64];
            unsigned cndw = tu_a5xx_hw_emit_cs_consts(
               const_buf, tu_a5xx_dev_state(cmd->device)->memcpy_cs.imm_base_reg,
               tu_a5xx_dev_state(cmd->device)->memcpy_cs.imm_sz_dw, tu_a5xx_dev_state(cmd->device)->memcpy_cs.imm_values);
            tu_a5xx_emit_dwords(cs, const_buf, cndw);
         }
         uint64_t rem = sz / 4u;
         uint64_t off = 0;
         while (rem > 0) {
            uint32_t chunk = (uint32_t)MIN2(rem, 65535ull * 64ull);
            uint32_t pc[4] = { chunk, 0, 0, 0 };
            ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_dev_state(cmd->device)->memcpy_cs.pc_reg, 4, pc);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            uint64_t saddrs[2] = { sa + off, da + off };
            uint32_t ssizes[2] = { chunk * 4u, chunk * 4u };
            ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            uint32_t groups = DIV_ROUND_UP(chunk, 64u);
            ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cmd->device)->memcpy_cs.prog.local_size, groups, 1, 1);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            off += (uint64_t)chunk * 4u;
            rem -= chunk;
         }
         ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
      } else {
         for (uint64_t off = 0; off < sz; off += 4) {
            unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + off, sa + off);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
         }
      }
      if (tail > 0u) {
         tu_a5xx_emit_byte_copy_row(cmd, sa + sz, da + sz, tail);
      }
   }

   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

/* -------------------------------------------------------------------------
 * Minimal descriptor sets / layouts (bindful SSBOs for compute bring-up)
 * ------------------------------------------------------------------------- */

static void
tu_a5xx_pack_sampler_desc(const struct tu_a5xx_sampler *sp,
                          struct tu_a5xx_sampler_desc *out)
{
   memset(out, 0, sizeof(*out));
   if (!sp)
      return;
   out->valid = true;
   out->mag_filter = sp->mag_filter;
   out->min_filter = sp->min_filter;
   out->mipmap_mode = sp->mipmap_mode;
   out->addr_u = sp->addr_u;
   out->addr_v = sp->addr_v;
   out->addr_w = sp->addr_w;
   out->mip_lod_bias = sp->mip_lod_bias;
   out->min_lod = sp->min_lod;
   out->max_lod = sp->max_lod;
   out->compare_enable = sp->compare_enable;
   out->compare_op = sp->compare_op;
   out->unnorm_coords = sp->unnorm_coords;
   out->aniso_enable = sp->aniso_enable;
   out->max_aniso = sp->max_aniso;
   out->border_color = sp->border_color;
   out->custom_border_color = sp->custom_border_color;
   out->custom_bc_formatless = sp->custom_bc_formatless;
   out->custom_bc_is_int = sp->custom_bc_is_int;
   out->raw_border_color = sp->raw_border_color;
}

static void
tu_a5xx_pack_tex_desc(const struct tu_a5xx_image_view *iv,
                      struct tu_a5xx_tex_desc *out)
{
   memset(out, 0, sizeof(*out));
   if (!iv || !iv->image)
      return;
   const struct tu_a5xx_image *img = iv->image;
   uint32_t lvl = iv->base_mip_level < img->mip_levels ? iv->base_mip_level : 0;
   uint32_t w = img->width >> lvl;
   uint32_t h = img->height ? MAX2(1u, img->height >> lvl) : 0u;
   if (!w) w = 1;
   uint32_t cnt = iv->level_count ? iv->level_count : img->mip_levels;
   if (lvl + cnt > img->mip_levels)
      cnt = img->mip_levels - lvl;
   uint32_t base_layer = iv->base_array_layer;
   uint32_t layer_cnt = iv->layer_count ? iv->layer_count : img->array_layers;
   uint32_t tex_type = 1; /* A5XX_TEX_2D */
   uint32_t tex_depth = (img->height == 0u && img->depth == 0u) ? 0u : layer_cnt;
   uint32_t arr_pitch = img->layer_size ? img->layer_size : img->size;
   uint32_t min_layersz = 0;
   uint32_t layer_stride = img->layer_size;
   uint64_t iova = img->iova + img->mip_offset[lvl];
   switch (iv->view_type) {
   case VK_IMAGE_VIEW_TYPE_1D:
   case VK_IMAGE_VIEW_TYPE_1D_ARRAY:
      tex_type = 0;
      iova += (uint64_t)base_layer * img->layer_size;
      break;
   case VK_IMAGE_VIEW_TYPE_CUBE:
   case VK_IMAGE_VIEW_TYPE_CUBE_ARRAY:
      tex_type = 2;
      tex_depth = layer_cnt / 6u;
      if (!tex_depth) tex_depth = 1u;
      iova += (uint64_t)base_layer * img->layer_size;
      break;
   case VK_IMAGE_VIEW_TYPE_3D:
      tex_type = 3;
      tex_depth = img->depth >> lvl;
      if (!tex_depth) tex_depth = 1u;
      arr_pitch = img->mip_slice_size[lvl];
      min_layersz = MIN2(arr_pitch, img->mip_slice_size[img->mip_levels - 1u]);
      layer_stride = 0;
      break;
   default:
      tex_type = 1;
      iova += (uint64_t)base_layer * img->layer_size;
      break;
   }
   uint32_t sfmt = (uint32_t)iv->format;
   uint32_t spitch = img->mip_pitch[lvl];
   uint32_t spa = img->pitch_align;
   bool sis_depth = img->is_depth && !img->depth_linear;
   uint32_t cr = (uint32_t)iv->components.r;
   uint32_t cg = (uint32_t)iv->components.g;
   uint32_t cb = (uint32_t)iv->components.b;
   uint32_t ca = (uint32_t)iv->components.a;
   if ((img->block_w > 1u || img->block_h > 1u) &&
       vk_format_get_blockwidth(iv->format) == 1u &&
       vk_format_get_blockheight(iv->format) == 1u) {
      w = DIV_ROUND_UP(w, img->block_w);
      h = DIV_ROUND_UP(h, img->block_h);
   }
   if (iv->aspect_mask == VK_IMAGE_ASPECT_STENCIL_BIT) {
      if (img->format == VK_FORMAT_S8_UINT) {
         sfmt = (uint32_t)VK_FORMAT_R8_UINT;
         sis_depth = !img->depth_linear;
      } else if (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
         sfmt = (uint32_t)VK_FORMAT_R8_UINT;
         iova = img->stencil_iova + img->stencil_mip_offset[lvl] +
                (uint64_t)base_layer * img->stencil_layer_size;
         layer_stride = img->stencil_layer_size;
         spitch = img->stencil_mip_pitch[lvl];
         arr_pitch = img->stencil_layer_size;
         spa = img->stencil_pitch_align;
         sis_depth = !img->depth_linear;
      } else if (img->format == VK_FORMAT_D24_UNORM_S8_UINT) {
         sfmt = (uint32_t)VK_FORMAT_R8G8B8A8_UINT;
         auto remap_d24s8 = [](uint32_t c, uint32_t ident) -> uint32_t {
            if (c == VK_COMPONENT_SWIZZLE_IDENTITY)
               c = ident;
            switch (c) {
            case VK_COMPONENT_SWIZZLE_R: return VK_COMPONENT_SWIZZLE_A;
            case VK_COMPONENT_SWIZZLE_G:
            case VK_COMPONENT_SWIZZLE_B: return VK_COMPONENT_SWIZZLE_ZERO;
            case VK_COMPONENT_SWIZZLE_A: return VK_COMPONENT_SWIZZLE_ONE;
            default: return c;
            }
         };
         cr = remap_d24s8(cr, VK_COMPONENT_SWIZZLE_R);
         cg = remap_d24s8(cg, VK_COMPONENT_SWIZZLE_G);
         cb = remap_d24s8(cb, VK_COMPONENT_SWIZZLE_B);
         ca = remap_d24s8(ca, VK_COMPONENT_SWIZZLE_A);
      }
   }
   out->valid = true;
   out->is_depth = img->is_depth;
   out->iova = iova;
   out->layer_stride = layer_stride;
   out->format = iv->format;
   out->img_format = img->format;
   out->aspect_mask = iv->aspect_mask;
   out->sfmt = sfmt;
   out->tex_type = tex_type;
   out->w = w;
   out->h = h;
   out->tex_depth = tex_depth;
   out->spitch = spitch;
   out->arr_pitch = arr_pitch;
   out->min_layersz = min_layersz;
   out->cnt = cnt;
   out->spa = spa;
   out->samples = img->samples;
   out->cr = cr;
   out->cg = cg;
   out->cb = cb;
   out->ca = ca;
   out->sis_depth = sis_depth;
}

static void
tu_a5xx_pack_storage_img_desc(const struct tu_a5xx_image_view *iv,
                              struct tu_a5xx_storage_img_desc *out)
{
   memset(out, 0, sizeof(*out));
   if (!iv || !iv->image)
      return;
   const struct tu_a5xx_image *img = iv->image;
   uint32_t st_w = MAX2(1u, img->width >> iv->base_mip_level);
   uint32_t st_h = img->height ? MAX2(1u, img->height >> iv->base_mip_level) : 0u;
   if ((img->block_w > 1u || img->block_h > 1u) &&
       vk_format_get_blockwidth(iv->format) == 1u &&
       vk_format_get_blockheight(iv->format) == 1u) {
      st_w = DIV_ROUND_UP(st_w, img->block_w);
      st_h = DIV_ROUND_UP(st_h, img->block_h);
   }
   uint32_t st_depth = img->is_3d ? MAX2(1u, img->depth >> iv->base_mip_level)
                                  : (img->height ? MAX2(1u, iv->layer_count) : 0u);
   uint32_t st_arr_pitch = img->is_3d ? img->mip_slice_size[iv->base_mip_level]
                                      : (img->layer_size ? img->layer_size : img->size);
   uint32_t st_pitch = img->mip_pitch[iv->base_mip_level]
                          ? img->mip_pitch[iv->base_mip_level] : img->pitch;
   if (iv->view_type == VK_IMAGE_VIEW_TYPE_1D_ARRAY) {
      st_h = MAX2(1u, iv->layer_count);
      st_depth = 1u;
      st_pitch = st_arr_pitch;
   }
   uint64_t st_iova = img->iova + img->mip_offset[iv->base_mip_level] +
                      (img->is_3d ? 0ULL : (uint64_t)iv->base_array_layer * img->layer_size);
   out->valid = true;
   out->format = (uint32_t)iv->format;
   out->w = st_w;
   out->h = st_h;
   out->depth = st_depth;
   out->pitch = st_pitch;
   out->arr_pitch = st_arr_pitch;
   out->cpp = img->cpp;
   out->iova = st_iova;
   out->is_3d = img->is_3d;
}

static void
tu_a5xx_dsl_unref(struct tu_device *device,
                  struct tu_a5xx_descriptor_set_layout *layout)
{
   if (!layout)
      return;
   if (--layout->refcnt == 0) {
      VkAllocationCallbacks alloc = layout->alloc;
      bool has_alloc = layout->has_alloc;
      vk_object_base_finish(&layout->base);
      vk_free2(&device->vk.alloc, has_alloc ? &alloc : NULL, layout);
   }
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateDescriptorSetLayout(VkDevice _device,
                                  const VkDescriptorSetLayoutCreateInfo *pCreateInfo,
                                  const VkAllocationCallbacks *pAllocator,
                                  VkDescriptorSetLayout *pSetLayout)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_descriptor_set_layout *layout =
      (struct tu_a5xx_descriptor_set_layout *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*layout), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!layout)
      return VK_ERROR_OUT_OF_HOST_MEMORY;

   vk_object_base_init(&device->vk, &layout->base,
                       VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT);
   layout->refcnt = 1;
   if (pAllocator) {
      layout->has_alloc = true;
      layout->alloc = *pAllocator;
   }

   if (pCreateInfo->flags & VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT)
      layout->has_uab = true;
   const VkDescriptorSetLayoutBindingFlagsCreateInfo *bf_info =
      vk_find_struct_const(pCreateInfo->pNext,
                           DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO);
   if (bf_info && bf_info->pBindingFlags) {
      for (uint32_t i = 0; i < bf_info->bindingCount; i++) {
         if (bf_info->pBindingFlags[i] & VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT)
            layout->has_uab = true;
      }
   }

   uint32_t ssbo_off = 0, ubo_off = 0, inline_off = 0, img_off = 0, tex_off = 0, samp_off = 0;
   uint32_t max_bindings = ARRAY_SIZE(layout->bindings);
   uint32_t nbind = MIN2(pCreateInfo->bindingCount, max_bindings);
   uint32_t order[ARRAY_SIZE(layout->bindings)];
   for (uint32_t i = 0; i < nbind; i++)
      order[i] = i;
   for (uint32_t i = 1; i < nbind; i++) {
      uint32_t key = order[i];
      uint32_t key_b = pCreateInfo->pBindings[key].binding;
      int32_t j = (int32_t)i - 1;
      while (j >= 0 && pCreateInfo->pBindings[order[j]].binding > key_b) {
         order[j + 1] = order[j];
         j--;
      }
      order[j + 1] = key;
   }
   for (uint32_t i = 0; i < nbind; i++) {
      const VkDescriptorSetLayoutBinding *b = &pCreateInfo->pBindings[order[i]];
      layout->bindings[i].binding = b->binding;
      layout->bindings[i].type = b->descriptorType;
      layout->bindings[i].count = b->descriptorCount;
      layout->bindings[i].ssbo_offset = ssbo_off;
      layout->bindings[i].ubo_offset = ubo_off;
      layout->bindings[i].inline_offset = inline_off;
      layout->bindings[i].image_offset = img_off;
      layout->bindings[i].tex_offset = tex_off;
      layout->bindings[i].samp_offset = samp_off;
      if (b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
          b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC) {
         ssbo_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) {
         ubo_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) {
         ubo_off += 1u;
         inline_off += ALIGN_POT(MAX2(b->descriptorCount, 64u), 64u);
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) {
         img_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) {
         if (b->pImmutableSamplers) {
            for (uint32_t k = 0; k < b->descriptorCount && (samp_off + k) < TU_A5XX_MAX_TEXTURES; k++) {
               VK_FROM_HANDLE(tu_a5xx_sampler, sp, b->pImmutableSamplers[k]);
               tu_a5xx_pack_sampler_desc(sp, &layout->immutable_samplers[samp_off + k]);
            }
            layout->has_immutable_samplers = true;
         }
         tex_off += b->descriptorCount;
         samp_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT) {
         if (b->descriptorType == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT) {
            for (uint32_t k = 0; k < b->descriptorCount && (tex_off + k) < 32u; k++)
               layout->input_att_tex_mask |= (1u << (tex_off + k));
         }
         tex_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER) {
         if (b->pImmutableSamplers) {
            for (uint32_t k = 0; k < b->descriptorCount && (samp_off + k) < TU_A5XX_MAX_TEXTURES; k++) {
               VK_FROM_HANDLE(tu_a5xx_sampler, sp, b->pImmutableSamplers[k]);
               tu_a5xx_pack_sampler_desc(sp, &layout->immutable_samplers[samp_off + k]);
            }
            layout->has_immutable_samplers = true;
         }
         samp_off += b->descriptorCount;
      }
      layout->binding_count++;
   }
   layout->total_ssbos = ssbo_off;
   layout->total_ubos = ubo_off;
   layout->total_inline_bytes = inline_off;
   layout->total_images = img_off;
   layout->total_tex = tex_off;
   layout->total_samp = samp_off;
   *pSetLayout = tu_a5xx_descriptor_set_layout_to_handle(layout);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyDescriptorSetLayout(VkDevice _device,
                                   VkDescriptorSetLayout _layout,
                                   const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_descriptor_set_layout, layout, _layout);
   (void)pAllocator;
   tu_a5xx_dsl_unref(device, layout);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreatePipelineLayout(VkDevice _device,
                             const VkPipelineLayoutCreateInfo *pCreateInfo,
                             const VkAllocationCallbacks *pAllocator,
                             VkPipelineLayout *pPipelineLayout)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_pipeline_layout *layout =
      (struct tu_a5xx_pipeline_layout *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*layout), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!layout)
      return VK_ERROR_OUT_OF_HOST_MEMORY;

   vk_object_base_init(&device->vk, &layout->base,
                       VK_OBJECT_TYPE_PIPELINE_LAYOUT);

   uint32_t ssbo_off = 0, ubo_off = 0, img_off = 0, tex_off = 0, samp_off = 0;
   layout->set_count = MIN2(pCreateInfo->setLayoutCount, TU_A5XX_MAX_SETS);
   for (uint32_t s = 0; s < layout->set_count; s++) {
      VK_FROM_HANDLE(tu_a5xx_descriptor_set_layout, dsl, pCreateInfo->pSetLayouts[s]);
      layout->set_ssbo_offset[s] = ssbo_off;
      layout->set_ubo_offset[s] = ubo_off;
      layout->set_image_offset[s] = img_off;
      layout->set_tex_offset[s] = tex_off;
      layout->set_samp_offset[s] = samp_off;
      if (dsl) {
         for (uint32_t b = 0; b < dsl->binding_count; b++) {
            if (layout->map_count >= ARRAY_SIZE(layout->map))
               break;
            VkDescriptorType dt = dsl->bindings[b].type;
            bool is_ubo = (dt == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                           dt == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ||
                           dt == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK);
            bool is_image = (dt == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
                             dt == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER);
            bool is_tex = (dt == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
                           dt == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                           dt == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
                           dt == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT);
            bool is_samp = (dt == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
                            dt == VK_DESCRIPTOR_TYPE_SAMPLER);
            layout->map[layout->map_count].set = s;
            layout->map[layout->map_count].binding = dsl->bindings[b].binding;
            layout->map[layout->map_count].is_ubo = is_ubo;
            layout->map[layout->map_count].is_image = is_image;
            layout->map[layout->map_count].is_tex = is_tex;
            layout->map[layout->map_count].is_samp = is_samp;
            layout->map[layout->map_count].slot = is_tex
               ? tex_off + dsl->bindings[b].tex_offset
               : (is_image ? img_off + dsl->bindings[b].image_offset
                           : (is_ubo ? ubo_off + dsl->bindings[b].ubo_offset
                                     : ssbo_off + dsl->bindings[b].ssbo_offset));
            layout->map[layout->map_count].samp_slot = samp_off + dsl->bindings[b].samp_offset;
            layout->map[layout->map_count].count =
               (dt == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) ? 1u : dsl->bindings[b].count;
            layout->map_count++;
         }
         ssbo_off += dsl->total_ssbos;
         ubo_off += dsl->total_ubos;
         img_off += dsl->total_images;
         tex_off += dsl->total_tex;
         samp_off += dsl->total_samp;
      }
   }
   layout->total_ssbos = ssbo_off;
   layout->total_ubos = ubo_off;
   layout->total_images = img_off;
   layout->total_tex = tex_off;
   layout->total_samp = samp_off;
   for (uint32_t p = 0; p < pCreateInfo->pushConstantRangeCount; p++) {
      uint32_t end = pCreateInfo->pPushConstantRanges[p].offset +
                     pCreateInfo->pPushConstantRanges[p].size;
      if (end > layout->push_const_size)
         layout->push_const_size = end;
   }
   layout->push_const_size = MIN2(layout->push_const_size, (uint32_t)MAX_PUSH_CONSTANTS_SIZE);
   *pPipelineLayout = tu_a5xx_pipeline_layout_to_handle(layout);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyPipelineLayout(VkDevice _device,
                              VkPipelineLayout _layout,
                              const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_pipeline_layout, layout, _layout);
   if (!layout)
      return;
   vk_object_base_finish(&layout->base);
   vk_free2(&device->vk.alloc, pAllocator, layout);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateDescriptorPool(VkDevice _device,
                             const VkDescriptorPoolCreateInfo *pCreateInfo,
                             const VkAllocationCallbacks *pAllocator,
                             VkDescriptorPool *pDescriptorPool)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_descriptor_pool *pool =
      (struct tu_a5xx_descriptor_pool *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*pool), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!pool)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &pool->base,
                       VK_OBJECT_TYPE_DESCRIPTOR_POOL);
   pool->max_sets = pCreateInfo->maxSets;
   pool->used_sets = 0;
   list_inithead(&pool->sets);
   *pDescriptorPool = tu_a5xx_descriptor_pool_to_handle(pool);
   return VK_SUCCESS;
}

static void
tu_a5xx_pool_free_all_sets(struct tu_device *device,
                           struct tu_a5xx_descriptor_pool *pool)
{
   list_for_each_entry_safe(struct tu_a5xx_descriptor_set, set, &pool->sets, link) {
      list_del(&set->link);
      if (set->has_inline_bo) {
         mtx_lock(&device->pipeline_mutex);
         tu_suballoc_bo_free(&device->pipeline_suballoc, &set->inline_bo);
         mtx_unlock(&device->pipeline_mutex);
      }
      tu_a5xx_dsl_unref(device, set->layout);
      vk_object_base_finish(&set->base);
      vk_free(&device->vk.alloc, set);
   }
   pool->used_sets = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyDescriptorPool(VkDevice _device,
                              VkDescriptorPool _pool,
                              const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_descriptor_pool, pool, _pool);
   if (!pool)
      return;
   tu_a5xx_pool_free_all_sets(device, pool);
   vk_object_base_finish(&pool->base);
   vk_free2(&device->vk.alloc, pAllocator, pool);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_ResetDescriptorPool(VkDevice _device,
                            VkDescriptorPool _pool,
                            VkDescriptorPoolResetFlags flags)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_descriptor_pool, pool, _pool);
   if (pool)
      tu_a5xx_pool_free_all_sets(device, pool);
   return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_AllocateDescriptorSets(VkDevice _device,
                               const VkDescriptorSetAllocateInfo *pAllocateInfo,
                               VkDescriptorSet *pDescriptorSets)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_descriptor_pool, pool, pAllocateInfo->descriptorPool);
   if (pool && pAllocateInfo->descriptorSetCount > pool->max_sets - pool->used_sets)
      return vk_error(device, VK_ERROR_OUT_OF_POOL_MEMORY);
   for (uint32_t i = 0; i < pAllocateInfo->descriptorSetCount; i++) {
      VK_FROM_HANDLE(tu_a5xx_descriptor_set_layout, dsl, pAllocateInfo->pSetLayouts[i]);
      struct tu_a5xx_descriptor_set *set =
         (struct tu_a5xx_descriptor_set *)vk_zalloc(
            &device->vk.alloc, sizeof(*set), 8,
            VK_SYSTEM_ALLOCATION_SCOPE_DEVICE);
      if (!set)
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      vk_object_base_init(&device->vk, &set->base,
                          VK_OBJECT_TYPE_DESCRIPTOR_SET);
      set->layout = dsl;
      if (dsl)
         dsl->refcnt++;
      set->ssbo_count = dsl ? MIN2(dsl->total_ssbos, TU_A5XX_MAX_SSBOS) : 0;
      set->ubo_count = dsl ? MIN2(dsl->total_ubos, TU_A5XX_MAX_UBOS) : 0;
      set->image_count = dsl ? MIN2(dsl->total_images, TU_A5XX_MAX_IMAGES) : 0;
      set->tex_count = dsl ? MIN2(dsl->total_tex, TU_A5XX_MAX_TEXTURES) : 0;
      set->samp_count = dsl ? MIN2(dsl->total_samp, TU_A5XX_MAX_TEXTURES) : 0;
      if (dsl && dsl->has_immutable_samplers)
         memcpy(set->samp_descs, dsl->immutable_samplers, sizeof(set->samp_descs));
      if (dsl && dsl->total_inline_bytes > 0) {
         mtx_lock(&device->pipeline_mutex);
         VkResult ires = tu_suballoc_bo_alloc(
            &set->inline_bo, &device->pipeline_suballoc, dsl->total_inline_bytes, 64);
         mtx_unlock(&device->pipeline_mutex);
         if (ires != VK_SUCCESS) {
            tu_a5xx_dsl_unref(device, set->layout);
            vk_object_base_finish(&set->base);
            vk_free(&device->vk.alloc, set);
            return ires;
         }
         set->has_inline_bo = true;
         memset(tu_suballoc_bo_map(&set->inline_bo), 0, dsl->total_inline_bytes);
         for (uint32_t b = 0; b < dsl->binding_count; b++) {
            if (dsl->bindings[b].type == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK &&
                dsl->bindings[b].ubo_offset < TU_A5XX_MAX_UBOS) {
               set->ubo_addrs[dsl->bindings[b].ubo_offset] =
                  set->inline_bo.iova + dsl->bindings[b].inline_offset;
               set->ubo_sizes[dsl->bindings[b].ubo_offset] = dsl->bindings[b].count;
            }
         }
      }
      if (pool)
         list_addtail(&set->link, &pool->sets);
      else
         list_inithead(&set->link);
      pDescriptorSets[i] = tu_a5xx_descriptor_set_to_handle(set);
   }
   if (pool)
      pool->used_sets += pAllocateInfo->descriptorSetCount;
   return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_FreeDescriptorSets(VkDevice _device,
                           VkDescriptorPool descriptorPool,
                           uint32_t descriptorSetCount,
                           const VkDescriptorSet *pDescriptorSets)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_descriptor_pool, pool, descriptorPool);
   for (uint32_t i = 0; i < descriptorSetCount; i++) {
      VK_FROM_HANDLE(tu_a5xx_descriptor_set, set, pDescriptorSets[i]);
      if (!set)
         continue;
      if (pool) {
         list_del(&set->link);
         if (pool->used_sets > 0)
            pool->used_sets--;
      }
      if (set->has_inline_bo) {
         mtx_lock(&device->pipeline_mutex);
         tu_suballoc_bo_free(&device->pipeline_suballoc, &set->inline_bo);
         mtx_unlock(&device->pipeline_mutex);
      }
      tu_a5xx_dsl_unref(device, set->layout);
      vk_object_base_finish(&set->base);
      vk_free(&device->vk.alloc, set);
   }
   return VK_SUCCESS;
}

static void
tu_a5xx_swizzle_border_color(VkFormat fmt, uint32_t aspect_mask,
                             VkClearColorValue *color, bool is_int)
{
   /* A5xx TPL1 applies texture SWAP/SWIZ and packed-format channel order to
    * custom border colors read from bcolor[]. Pre-permute using the inverse.
    */
   uint32_t orig[4];
   memcpy(orig, color, sizeof(orig));
   switch (fmt) {
   case VK_FORMAT_D24_UNORM_S8_UINT:
      /* Stencil aspect is sampled as R8G8B8A8_UINT with R remapped to A. */
      if (is_int && (aspect_mask == 0 || (aspect_mask & VK_IMAGE_ASPECT_STENCIL_BIT)))
         color->uint32[3] = orig[0];
      break;
   case VK_FORMAT_B8G8R8A8_UNORM:
   case VK_FORMAT_B8G8R8A8_SNORM:
   case VK_FORMAT_B8G8R8A8_SRGB:
   case VK_FORMAT_B8G8R8A8_UINT:
   case VK_FORMAT_B8G8R8A8_SINT:
   case VK_FORMAT_R5G6B5_UNORM_PACK16:
   case VK_FORMAT_R5G5B5A1_UNORM_PACK16:
   case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
   case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
   case VK_FORMAT_A2R10G10B10_UINT_PACK32:
   case VK_FORMAT_A4R4G4B4_UNORM_PACK16:
      color->uint32[0] = orig[2];
      color->uint32[2] = orig[0];
      break;
   case VK_FORMAT_R4G4B4A4_UNORM_PACK16:
      color->uint32[0] = orig[3];
      color->uint32[1] = orig[2];
      color->uint32[2] = orig[1];
      color->uint32[3] = orig[0];
      break;
   case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
      /* HW outputs (G, B, A, R); inverse is (A, R, G, B). */
      color->uint32[0] = orig[3];
      color->uint32[1] = orig[0];
      color->uint32[2] = orig[1];
      color->uint32[3] = orig[2];
      break;
   default:
      break;
   }
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateSampler(VkDevice _device,
                      const VkSamplerCreateInfo *pCreateInfo,
                      const VkAllocationCallbacks *pAllocator,
                      VkSampler *pSampler)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_sampler *s =
      (struct tu_a5xx_sampler *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*s), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!s)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &s->base, VK_OBJECT_TYPE_SAMPLER);
   s->mag_filter = (uint32_t)pCreateInfo->magFilter;
   s->min_filter = (uint32_t)pCreateInfo->minFilter;
   s->mipmap_mode = (uint32_t)pCreateInfo->mipmapMode;
   s->addr_u = (uint32_t)pCreateInfo->addressModeU;
   s->addr_v = (uint32_t)pCreateInfo->addressModeV;
   s->addr_w = (uint32_t)pCreateInfo->addressModeW;
   s->mip_lod_bias = pCreateInfo->mipLodBias;
   s->min_lod = pCreateInfo->minLod;
   s->max_lod = pCreateInfo->maxLod;
   s->compare_enable = pCreateInfo->compareEnable;
   s->compare_op = (uint32_t)pCreateInfo->compareOp;
   s->unnorm_coords = pCreateInfo->unnormalizedCoordinates;
   s->aniso_enable = pCreateInfo->anisotropyEnable;
   s->max_aniso = pCreateInfo->maxAnisotropy;
   s->border_color = (uint32_t)pCreateInfo->borderColor;
   if (pCreateInfo->borderColor == VK_BORDER_COLOR_FLOAT_CUSTOM_EXT ||
       pCreateInfo->borderColor == VK_BORDER_COLOR_INT_CUSTOM_EXT) {
      const VkSamplerCustomBorderColorCreateInfoEXT *custom_bc =
         vk_find_struct_const(pCreateInfo->pNext,
                              SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT);
      if (custom_bc) {
         mtx_lock(&device->mutex);
         uint32_t border_color_index = BITSET_FFS(device->custom_border_color) - 1;
         if (border_color_index >= TU_BORDER_COLOR_COUNT) {
            mtx_unlock(&device->mutex);
            vk_object_base_finish(&s->base);
            vk_free2(&device->vk.alloc, pAllocator, s);
            return vk_error(device, VK_ERROR_OUT_OF_DEVICE_MEMORY);
         }
         BITSET_CLEAR(device->custom_border_color, border_color_index);
         mtx_unlock(&device->mutex);

         bool is_int = (pCreateInfo->borderColor == VK_BORDER_COLOR_INT_CUSTOM_EXT);
         VkClearColorValue color = custom_bc->customBorderColor;
         if (custom_bc->format != VK_FORMAT_UNDEFINED) {
            tu_a5xx_swizzle_border_color(custom_bc->format, 0, &color, is_int);
         } else {
            s->custom_bc_formatless = true;
            s->custom_bc_is_int = is_int;
            s->raw_border_color = custom_bc->customBorderColor;
         }
         tu6_pack_border_color(
            &device->global_bo_map->bcolor[border_color_index],
            &color, is_int);
         s->custom_border_color = true;
         s->border_color_index = border_color_index;
         s->border_color = border_color_index + TU_BORDER_COLOR_BUILTIN;
      }
   }
   *pSampler = tu_a5xx_sampler_to_handle(s);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroySampler(VkDevice _device, VkSampler _sampler,
                       const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_sampler, s, _sampler);
   if (!s)
      return;
   if (s->custom_border_color) {
      mtx_lock(&device->mutex);
      BITSET_SET(device->custom_border_color, s->border_color_index);
      mtx_unlock(&device->mutex);
   }
   vk_object_base_finish(&s->base);
   vk_free2(&device->vk.alloc, pAllocator, s);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_UpdateDescriptorSets(VkDevice _device,
                             uint32_t descriptorWriteCount,
                             const VkWriteDescriptorSet *pDescriptorWrites,
                             uint32_t descriptorCopyCount,
                             const VkCopyDescriptorSet *pDescriptorCopies)
{
   for (uint32_t w = 0; w < descriptorWriteCount; w++) {
      const VkWriteDescriptorSet *wr = &pDescriptorWrites[w];
      VK_FROM_HANDLE(tu_a5xx_descriptor_set, set, wr->dstSet);
      if (!set || !set->layout)
         continue;
      if (wr->descriptorType == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) {
         const VkWriteDescriptorSetInlineUniformBlock *iub =
            vk_find_struct_const(wr->pNext, WRITE_DESCRIPTOR_SET_INLINE_UNIFORM_BLOCK);
         if (iub && iub->pData && iub->dataSize > 0 && set->has_inline_bo) {
            for (uint32_t b = 0; b < set->layout->binding_count; b++) {
               if (set->layout->bindings[b].binding == wr->dstBinding &&
                   set->layout->bindings[b].type == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) {
                  uint32_t off = wr->dstArrayElement;
                  uint32_t max_sz = set->layout->bindings[b].count;
                  if (off < max_sz) {
                     uint32_t cpy = MIN2(iub->dataSize, max_sz - off);
                     uint8_t *dst_ptr = (uint8_t *)tu_suballoc_bo_map(&set->inline_bo) +
                                        set->layout->bindings[b].inline_offset + off;
                     memcpy(dst_ptr, iub->pData, cpy);
                  }
                  break;
               }
            }
         }
         continue;
      }
      bool is_ssbo = (wr->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
                      wr->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC);
      bool is_ubo = (wr->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                     wr->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);
      bool is_img = (wr->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
                     wr->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER);
      bool is_comb = (wr->descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
      bool is_tex = is_comb ||
                    (wr->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) ||
                    (wr->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER) ||
                    (wr->descriptorType == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT);
      bool is_texel_buf = (wr->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER ||
                           wr->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER);
      bool is_samp = is_comb || (wr->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER);
      if (!is_ssbo && !is_ubo && !is_img && !is_tex && !is_samp)
         continue;

      uint32_t base_slot = 0, base_samp_slot = 0;
      bool found = false;
      for (uint32_t b = 0; b < set->layout->binding_count; b++) {
         if (set->layout->bindings[b].binding == wr->dstBinding) {
            base_samp_slot = set->layout->bindings[b].samp_offset;
            base_slot = is_tex ? set->layout->bindings[b].tex_offset
                               : (is_img ? set->layout->bindings[b].image_offset
                                         : (is_ubo ? set->layout->bindings[b].ubo_offset
                                                   : set->layout->bindings[b].ssbo_offset));
            found = true;
            break;
         }
      }
      if (!found)
         continue;

      if (is_tex || is_samp) {
         for (uint32_t i = 0; i < wr->descriptorCount; i++) {
            if (is_tex) {
               uint32_t slot = base_slot + wr->dstArrayElement + i;
               if (slot < TU_A5XX_MAX_TEXTURES) {
                  struct tu_a5xx_image_view *iv = NULL;
                  if (is_texel_buf) {
                     struct tu_a5xx_buffer_view *bv =
                        (struct tu_a5xx_buffer_view *)tu_buffer_view_from_handle(wr->pTexelBufferView[i]);
                     iv = bv ? &bv->fake_view : NULL;
                  } else {
                     VK_FROM_HANDLE(tu_a5xx_image_view, ivh, wr->pImageInfo[i].imageView);
                     iv = ivh;
                  }
                  set->tex_views[slot] = iv;
                  tu_a5xx_pack_tex_desc(iv, &set->tex_descs[slot]);
               }
            }
            if (is_samp) {
               uint32_t sslot = base_samp_slot + wr->dstArrayElement + i;
               if (sslot < TU_A5XX_MAX_TEXTURES && !set->layout->immutable_samplers[sslot].valid) {
                  VK_FROM_HANDLE(tu_a5xx_sampler, sp, wr->pImageInfo[i].sampler);
                  tu_a5xx_pack_sampler_desc(sp, &set->samp_descs[sslot]);
               }
            }
         }
         continue;
      }

      if (is_img) {
         for (uint32_t i = 0; i < wr->descriptorCount; i++) {
            uint32_t slot = base_slot + wr->dstArrayElement + i;
            if (slot >= TU_A5XX_MAX_IMAGES)
               break;
            struct tu_a5xx_image_view *iv = NULL;
            if (is_texel_buf) {
               struct tu_a5xx_buffer_view *bv =
                  (struct tu_a5xx_buffer_view *)tu_buffer_view_from_handle(wr->pTexelBufferView[i]);
               iv = bv ? &bv->fake_view : NULL;
            } else {
               VK_FROM_HANDLE(tu_a5xx_image_view, ivh, wr->pImageInfo[i].imageView);
               iv = ivh;
            }
            tu_a5xx_pack_storage_img_desc(iv, &set->image_descs[slot]);
         }
         continue;
      }

      uint32_t max_slots = is_ubo ? TU_A5XX_MAX_UBOS : TU_A5XX_MAX_SSBOS;
      for (uint32_t i = 0; i < wr->descriptorCount; i++) {
         uint32_t slot = base_slot + wr->dstArrayElement + i;
         if (slot >= max_slots)
            break;
         const VkDescriptorBufferInfo *bi = &wr->pBufferInfo[i];
         VK_FROM_HANDLE(tu_buffer, buf, bi->buffer);
         if (!buf) {
            if (is_ubo) {
               set->ubo_addrs[slot] = 0;
               set->ubo_sizes[slot] = 0;
            } else {
               set->ssbo_addrs[slot] = 0;
               set->ssbo_sizes[slot] = 0;
            }
            continue;
         }
         VkDeviceSize range = bi->range == VK_WHOLE_SIZE
            ? buf->vk.size - bi->offset : bi->range;
         if (is_ubo) {
            set->ubo_addrs[slot] = buf->vk.device_address + bi->offset;
            set->ubo_sizes[slot] = (uint32_t)range;
         } else {
            set->ssbo_addrs[slot] = buf->vk.device_address + bi->offset;
            set->ssbo_sizes[slot] = (uint32_t)range;
         }
      }
   }

   for (uint32_t c = 0; c < descriptorCopyCount; c++) {
      const VkCopyDescriptorSet *cp = &pDescriptorCopies[c];
      VK_FROM_HANDLE(tu_a5xx_descriptor_set, src, cp->srcSet);
      VK_FROM_HANDLE(tu_a5xx_descriptor_set, dst, cp->dstSet);
      if (!src || !src->layout || !dst || !dst->layout)
         continue;
      decltype(&src->layout->bindings[0]) sb = NULL;
      decltype(&dst->layout->bindings[0]) db = NULL;
      for (uint32_t b = 0; b < src->layout->binding_count; b++) {
         if (src->layout->bindings[b].binding == cp->srcBinding) {
            sb = &src->layout->bindings[b];
            break;
         }
      }
      for (uint32_t b = 0; b < dst->layout->binding_count; b++) {
         if (dst->layout->bindings[b].binding == cp->dstBinding) {
            db = &dst->layout->bindings[b];
            break;
         }
      }
      if (!sb || !db)
         continue;
      VkDescriptorType dt = db->type;
      if (dt == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) {
         if (src->has_inline_bo && dst->has_inline_bo && cp->descriptorCount > 0) {
            uint32_t soff = cp->srcArrayElement;
            uint32_t doff = cp->dstArrayElement;
            if (soff < sb->count && doff < db->count) {
               uint32_t cpy = MIN2(cp->descriptorCount, MIN2(sb->count - soff, db->count - doff));
               const uint8_t *sptr = (const uint8_t *)tu_suballoc_bo_map(&src->inline_bo) +
                                     sb->inline_offset + soff;
               uint8_t *dptr = (uint8_t *)tu_suballoc_bo_map(&dst->inline_bo) +
                               db->inline_offset + doff;
               memcpy(dptr, sptr, cpy);
            }
         }
         continue;
      }
      bool is_ssbo = (dt == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
                      dt == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC);
      bool is_ubo = (dt == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                     dt == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);
      bool is_img = (dt == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
                     dt == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER);
      bool is_comb = (dt == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
      bool is_tex = is_comb ||
                    dt == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                    dt == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
                    dt == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
      bool is_samp = is_comb || dt == VK_DESCRIPTOR_TYPE_SAMPLER;
      for (uint32_t i = 0; i < cp->descriptorCount; i++) {
         if (is_ssbo) {
            uint32_t si = sb->ssbo_offset + cp->srcArrayElement + i;
            uint32_t di = db->ssbo_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_SSBOS && di < TU_A5XX_MAX_SSBOS) {
               dst->ssbo_addrs[di] = src->ssbo_addrs[si];
               dst->ssbo_sizes[di] = src->ssbo_sizes[si];
            }
         } else if (is_ubo) {
            uint32_t si = sb->ubo_offset + cp->srcArrayElement + i;
            uint32_t di = db->ubo_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_UBOS && di < TU_A5XX_MAX_UBOS) {
               dst->ubo_addrs[di] = src->ubo_addrs[si];
               dst->ubo_sizes[di] = src->ubo_sizes[si];
            }
         } else if (is_img) {
            uint32_t si = sb->image_offset + cp->srcArrayElement + i;
            uint32_t di = db->image_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_IMAGES && di < TU_A5XX_MAX_IMAGES)
               dst->image_descs[di] = src->image_descs[si];
         }
         if (is_tex) {
            uint32_t si = sb->tex_offset + cp->srcArrayElement + i;
            uint32_t di = db->tex_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_TEXTURES && di < TU_A5XX_MAX_TEXTURES) {
               dst->tex_views[di] = src->tex_views[si];
               dst->tex_descs[di] = src->tex_descs[si];
            }
         }
         if (is_samp) {
            uint32_t si = sb->samp_offset + cp->srcArrayElement + i;
            uint32_t di = db->samp_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_TEXTURES && di < TU_A5XX_MAX_TEXTURES &&
                !dst->layout->immutable_samplers[di].valid)
               dst->samp_descs[di] = src->samp_descs[si];
         }
      }
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_UpdateDescriptorSetWithTemplate(
   VkDevice _device,
   VkDescriptorSet descriptorSet,
   VkDescriptorUpdateTemplate descriptorUpdateTemplate,
   const void *pData)
{
   VK_FROM_HANDLE(vk_descriptor_update_template, templ, descriptorUpdateTemplate);
   if (!templ)
      return;
   const uint8_t *base = (const uint8_t *)pData;
   for (uint32_t i = 0; i < templ->entry_count; i++) {
      const struct vk_descriptor_template_entry *e = &templ->entries[i];
      if (e->type == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) {
         VkWriteDescriptorSetInlineUniformBlock iub = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_INLINE_UNIFORM_BLOCK,
            .dataSize = e->array_count,
            .pData = base + e->offset,
         };
         VkWriteDescriptorSet wr = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .pNext = &iub,
            .dstSet = descriptorSet,
            .dstBinding = e->binding,
            .dstArrayElement = e->array_element,
            .descriptorCount = e->array_count,
            .descriptorType = VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK,
         };
         tu_a5xx_UpdateDescriptorSets(_device, 1, &wr, 0, NULL);
         continue;
      }
      for (uint32_t j = 0; j < e->array_count; j++) {
         const void *ptr = base + e->offset + (size_t)j * e->stride;
         VkWriteDescriptorSet wr = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = descriptorSet,
            .dstBinding = e->binding,
            .dstArrayElement = e->array_element + j,
            .descriptorCount = 1,
            .descriptorType = e->type,
         };
         switch (e->type) {
         case VK_DESCRIPTOR_TYPE_SAMPLER:
         case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
         case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
         case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
         case VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT:
            wr.pImageInfo = (const VkDescriptorImageInfo *)ptr;
            break;
         case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
         case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            wr.pTexelBufferView = (const VkBufferView *)ptr;
            break;
         case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
         case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
         case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
         case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
            wr.pBufferInfo = (const VkDescriptorBufferInfo *)ptr;
            break;
         default:
            continue;
         }
         tu_a5xx_UpdateDescriptorSets(_device, 1, &wr, 0, NULL);
      }
   }
}

/* -------------------------------------------------------------------------
 * Compute pipeline (SPIR-V -> NIR -> bindful SSBO ir3 -> a5xx binary)
 * ------------------------------------------------------------------------- */

static bool
tu_a5xx_lower_vk_resource_index(nir_builder *b, nir_intrinsic_instr *intr,
                                void *data)
{
   const struct tu_a5xx_pipeline_layout *layout =
      (const struct tu_a5xx_pipeline_layout *)data;

   if (intr->intrinsic == nir_intrinsic_vulkan_resource_index) {
      unsigned set = nir_intrinsic_desc_set(intr);
      unsigned binding = nir_intrinsic_binding(intr);
      nir_descriptor_type dtype = nir_intrinsic_desc_type(intr);
      bool is_ubo = (dtype == nir_descriptor_type_uniform_buffer);
      unsigned slot = binding;
      if (layout) {
         for (uint32_t m = 0; m < layout->map_count; m++) {
            if (layout->map[m].set == set &&
                layout->map[m].binding == binding &&
                !layout->map[m].is_image &&
                !layout->map[m].is_tex &&
                !layout->map[m].is_samp &&
                layout->map[m].is_ubo == is_ubo) {
               slot = layout->map[m].slot;
               break;
            }
         }
      }
      b->cursor = nir_before_instr(&intr->instr);
      nir_def *idx = nir_iadd_imm(b, intr->src[0].ssa, slot);
      nir_def_rewrite_uses(&intr->def, idx);
      nir_instr_remove(&intr->instr);
      return true;
   }

   if (intr->intrinsic == nir_intrinsic_load_vulkan_descriptor) {
      b->cursor = nir_before_instr(&intr->instr);
      nir_def *src = intr->src[0].ssa;
      nir_def *res = nir_vec2(b, src, nir_imm_int(b, 0));
      nir_def_rewrite_uses(&intr->def, res);
      nir_instr_remove(&intr->instr);
      return true;
   }

   if (intr->intrinsic == nir_intrinsic_load_push_constant) {
      b->cursor = nir_before_instr(&intr->instr);
      uint32_t base = nir_intrinsic_base(intr) / 4;
      nir_def *load =
         nir_load_const_ir3(b, intr->num_components, intr->def.bit_size,
                            nir_ushr_imm(b, intr->src[0].ssa, 2), .base = base);
      nir_def_replace(&intr->def, load);
      return true;
   }

   if (intr->intrinsic == nir_intrinsic_load_base_global_invocation_id) {
      b->cursor = nir_before_instr(&intr->instr);
      nir_def *zero = nir_imm_zero(b, intr->def.num_components, intr->def.bit_size);
      nir_def_rewrite_uses(&intr->def, zero);
      nir_instr_remove(&intr->instr);
      return true;
   }

   return false;
}

static void
tu_a5xx_shared_type_info(const struct glsl_type *type,
                         unsigned *size, unsigned *align)
{
   unsigned comp_size =
      glsl_type_is_boolean(type) ? 4 : glsl_get_bit_size(type) / 8;
   unsigned length = glsl_get_vector_elements(type);
   *size = comp_size * length;
   *align = comp_size * (length == 3 ? 4 : length);
}

static nir_def *
tu_a5xx_emit_image_slot_tree(nir_builder *b, nir_intrinsic_instr *orig,
                             nir_def *arr_idx, unsigned base_slot,
                             unsigned lo, unsigned hi, bool has_dest)
{
   if (lo == hi) {
      nir_def *idx = nir_imm_int(b, lo);
      nir_intrinsic_instr *clone =
         nir_instr_as_intrinsic(nir_instr_clone(b->shader, &orig->instr));
      nir_builder_instr_insert(b, &clone->instr);
      nir_rewrite_image_intrinsic(clone, idx, nir_image_intrinsic_type_default);
      return has_dest ? &clone->def : NULL;
   }
   unsigned mid = (lo + hi) / 2;
   nir_if *nif = nir_push_if(b, nir_ule_imm(b, arr_idx, mid - base_slot));
   nir_def *lhs = tu_a5xx_emit_image_slot_tree(b, orig, arr_idx, base_slot,
                                               lo, mid, has_dest);
   nir_push_else(b, nif);
   nir_def *rhs = tu_a5xx_emit_image_slot_tree(b, orig, arr_idx, base_slot,
                                               mid + 1, hi, has_dest);
   nir_pop_if(b, nif);
   return has_dest ? nir_if_phi(b, lhs, rhs) : NULL;
}

static bool
tu_a5xx_lower_image_derefs(nir_builder *b, nir_intrinsic_instr *intr,
                           const struct tu_a5xx_pipeline_layout *layout)
{
   switch (intr->intrinsic) {
   case nir_intrinsic_image_deref_load:
   case nir_intrinsic_image_deref_store:
   case nir_intrinsic_image_deref_size:
   case nir_intrinsic_image_deref_samples:
   case nir_intrinsic_image_deref_atomic:
   case nir_intrinsic_image_deref_atomic_swap:
      break;
   default:
      return false;
   }

   nir_deref_instr *deref = nir_src_as_deref(intr->src[0]);
   if (!deref)
      return false;
   nir_variable *var = nir_deref_instr_get_variable(deref);
   if (!var)
      return false;

   unsigned set = var->data.descriptor_set;
   unsigned binding = var->data.binding;
   unsigned slot = binding;
   unsigned count = 0;
   if (layout) {
      for (uint32_t m = 0; m < layout->map_count; m++) {
         if (layout->map[m].set == set &&
             layout->map[m].binding == binding &&
             layout->map[m].is_image) {
            slot = layout->map[m].slot;
            count = layout->map[m].count;
            break;
         }
      }
   }
   if (count == 0)
      count = MAX2(glsl_get_aoa_size(var->type), 1u);

   b->cursor = nir_before_instr(&intr->instr);

   /* Resolve array deref index (supporting both constant and dynamic indexing;
    * A5xx non-bindless ldib/stib require compile-time constant image slots). */
   bool is_dynamic = false;
   unsigned const_offset = 0;
   nir_def *arr_idx = NULL;
   unsigned stride = 1;
   for (nir_deref_instr *d = deref; d && d->deref_type != nir_deref_type_var;
        d = nir_deref_instr_parent(d)) {
      if (d->deref_type == nir_deref_type_array) {
         if (!is_dynamic && nir_src_is_const(d->arr.index)) {
            const_offset += nir_src_as_uint(d->arr.index) * stride;
         } else {
            if (!arr_idx && const_offset > 0)
               arr_idx = nir_imm_int(b, const_offset);
            nir_def *term = (stride == 1)
               ? d->arr.index.ssa
               : nir_imul_imm(b, d->arr.index.ssa, stride);
            arr_idx = arr_idx ? nir_iadd(b, arr_idx, term) : term;
            is_dynamic = true;
         }
         nir_deref_instr *parent = nir_deref_instr_parent(d);
         stride *= MAX2(parent ? glsl_get_length(parent->type) : 1u, 1u);
      }
   }
   if (!is_dynamic) {
      slot += const_offset;
      count = 1;
   } else {
      unsigned max_count = (slot < TU_A5XX_MAX_IMAGES)
                              ? (TU_A5XX_MAX_IMAGES - slot)
                              : 1u;
      count = CLAMP(count, 1u, max_count);
   }

   enum pipe_format orig_fmt = nir_intrinsic_format(intr);
   if (intr->intrinsic == nir_intrinsic_image_deref_store) {
      nir_def *val = intr->src[3].ssa;
      nir_def *r = nir_channel(b, val, 0);
      nir_def *g = val->num_components > 1 ? nir_channel(b, val, 1) : nir_imm_int(b, 0);
      nir_def *new_val = NULL;
      enum pipe_format new_fmt = orig_fmt;
      switch (orig_fmt) {
      case PIPE_FORMAT_R8G8B8A8_SNORM: {
         nir_def *packed = nir_pack_snorm_4x8(b, val);
         new_val = nir_vec4(b, packed, packed, packed, packed);
         new_fmt = PIPE_FORMAT_R32_UINT;
         break;
      }
      case PIPE_FORMAT_R8G8_UINT:
      case PIPE_FORMAT_R8G8_SINT: {
         nir_def *p = nir_ior(b, nir_iand_imm(b, r, 0xff),
                              nir_ishl_imm(b, nir_iand_imm(b, g, 0xff), 8));
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R16_UINT;
         break;
      }
      case PIPE_FORMAT_R8G8_UNORM: {
         nir_def *rg00 = nir_vec4(b, r, g, nir_imm_float(b, 0.0f), nir_imm_float(b, 0.0f));
         nir_def *p = nir_iand_imm(b, nir_pack_unorm_4x8(b, rg00), 0xffff);
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R16_UINT;
         break;
      }
      case PIPE_FORMAT_R8G8_SNORM: {
         nir_def *rg00 = nir_vec4(b, r, g, nir_imm_float(b, 0.0f), nir_imm_float(b, 0.0f));
         nir_def *p = nir_iand_imm(b, nir_pack_snorm_4x8(b, rg00), 0xffff);
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R16_UINT;
         break;
      }
      case PIPE_FORMAT_R16G16_UINT:
      case PIPE_FORMAT_R16G16_SINT: {
         nir_def *p = nir_ior(b, nir_iand_imm(b, r, 0xffff),
                              nir_ishl_imm(b, g, 16));
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R32_UINT;
         break;
      }
      case PIPE_FORMAT_R16G16_FLOAT: {
         nir_def *p = nir_pack_half_2x16(b, nir_vec2(b, r, g));
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R32_UINT;
         break;
      }
      case PIPE_FORMAT_R16G16_UNORM: {
         nir_def *p = nir_pack_unorm_2x16(b, nir_vec2(b, r, g));
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R32_UINT;
         break;
      }
      case PIPE_FORMAT_R16G16_SNORM: {
         nir_def *p = nir_pack_snorm_2x16(b, nir_vec2(b, r, g));
         new_val = nir_vec4(b, p, p, p, p);
         new_fmt = PIPE_FORMAT_R32_UINT;
         break;
      }
      case PIPE_FORMAT_R32G32_UINT:
      case PIPE_FORMAT_R32G32_SINT:
      case PIPE_FORMAT_R32G32_FLOAT: {
         new_val = nir_vec4(b,
                            nir_iand_imm(b, r, 0xffff),
                            nir_ushr_imm(b, r, 16),
                            nir_iand_imm(b, g, 0xffff),
                            nir_ushr_imm(b, g, 16));
         new_fmt = PIPE_FORMAT_R16G16B16A16_UINT;
         break;
      }
      default:
         break;
      }
      if (new_val) {
         nir_src_rewrite(&intr->src[3], new_val);
         nir_intrinsic_set_format(intr, new_fmt);
         nir_intrinsic_set_src_type(intr, nir_type_uint32);
      }
   }

   enum pipe_format load_new_fmt = PIPE_FORMAT_NONE;
   unsigned load_orig_nc = 0;
   if (intr->intrinsic == nir_intrinsic_image_deref_load) {
      switch (orig_fmt) {
      case PIPE_FORMAT_R8G8_UINT:
      case PIPE_FORMAT_R8G8_SINT:
      case PIPE_FORMAT_R8G8_UNORM:
      case PIPE_FORMAT_R8G8_SNORM:
         load_new_fmt = PIPE_FORMAT_R16_UINT;
         break;
      case PIPE_FORMAT_R8G8B8A8_SNORM:
      case PIPE_FORMAT_R16G16_UINT:
      case PIPE_FORMAT_R16G16_SINT:
      case PIPE_FORMAT_R16G16_FLOAT:
      case PIPE_FORMAT_R16G16_UNORM:
      case PIPE_FORMAT_R16G16_SNORM:
         load_new_fmt = PIPE_FORMAT_R32_UINT;
         break;
      case PIPE_FORMAT_R32G32_UINT:
      case PIPE_FORMAT_R32G32_SINT:
      case PIPE_FORMAT_R32G32_FLOAT:
         load_new_fmt = PIPE_FORMAT_R16G16B16A16_UINT;
         break;
      default:
         break;
      }
      if (load_new_fmt != PIPE_FORMAT_NONE) {
         load_orig_nc = intr->def.num_components;
         if (load_new_fmt == PIPE_FORMAT_R16G16B16A16_UINT) {
            intr->num_components = 4;
            intr->def.num_components = 4;
         }
         nir_intrinsic_set_format(intr, load_new_fmt);
         nir_intrinsic_set_dest_type(intr, nir_type_uint32);
      }
   }

   bool has_dest = nir_intrinsic_infos[intr->intrinsic].has_dest;
   nir_def *result = NULL;
   if (is_dynamic && count > 1) {
      result = tu_a5xx_emit_image_slot_tree(b, intr, arr_idx, slot,
                                            slot, slot + count - 1, has_dest);
   } else {
      nir_def *idx = nir_imm_int(b, slot);
      nir_rewrite_image_intrinsic(intr, idx, nir_image_intrinsic_type_default);
      b->cursor = nir_after_instr(&intr->instr);
      result = has_dest ? &intr->def : NULL;
   }

   if (load_new_fmt != PIPE_FORMAT_NONE) {
      nir_def *raw = nir_channel(b, result, 0);
      nir_def *unpacked = NULL;
      nir_def *zero_i = nir_imm_int(b, 0);
      nir_def *one_i = nir_imm_int(b, 1);
      nir_def *zero_f = nir_imm_float(b, 0.0f);
      nir_def *one_f = nir_imm_float(b, 1.0f);
      switch (orig_fmt) {
      case PIPE_FORMAT_R8G8B8A8_SNORM:
         unpacked = nir_unpack_snorm_4x8(b, raw);
         break;
      case PIPE_FORMAT_R8G8_UINT:
         unpacked = nir_vec4(b, nir_iand_imm(b, raw, 0xff),
                             nir_iand_imm(b, nir_ushr_imm(b, raw, 8), 0xff),
                             zero_i, one_i);
         break;
      case PIPE_FORMAT_R8G8_SINT:
         unpacked = nir_vec4(b,
                             nir_ishr_imm(b, nir_ishl_imm(b, raw, 24), 24),
                             nir_ishr_imm(b, nir_ishl_imm(b, raw, 16), 24),
                             zero_i, one_i);
         break;
      case PIPE_FORMAT_R8G8_UNORM: {
         nir_def *u = nir_unpack_unorm_4x8(b, raw);
         unpacked = nir_vec4(b, nir_channel(b, u, 0), nir_channel(b, u, 1),
                             zero_f, one_f);
         break;
      }
      case PIPE_FORMAT_R8G8_SNORM: {
         nir_def *u = nir_unpack_snorm_4x8(b, raw);
         unpacked = nir_vec4(b, nir_channel(b, u, 0), nir_channel(b, u, 1),
                             zero_f, one_f);
         break;
      }
      case PIPE_FORMAT_R16G16_UINT:
         unpacked = nir_vec4(b, nir_iand_imm(b, raw, 0xffff),
                             nir_ushr_imm(b, raw, 16),
                             zero_i, one_i);
         break;
      case PIPE_FORMAT_R16G16_SINT:
         unpacked = nir_vec4(b,
                             nir_ishr_imm(b, nir_ishl_imm(b, raw, 16), 16),
                             nir_ishr_imm(b, raw, 16),
                             zero_i, one_i);
         break;
      case PIPE_FORMAT_R16G16_FLOAT: {
         nir_def *u = nir_unpack_half_2x16(b, raw);
         unpacked = nir_vec4(b, nir_channel(b, u, 0), nir_channel(b, u, 1),
                             zero_f, one_f);
         break;
      }
      case PIPE_FORMAT_R16G16_UNORM: {
         nir_def *u = nir_unpack_unorm_2x16(b, raw);
         unpacked = nir_vec4(b, nir_channel(b, u, 0), nir_channel(b, u, 1),
                             zero_f, one_f);
         break;
      }
      case PIPE_FORMAT_R16G16_SNORM: {
         nir_def *u = nir_unpack_snorm_2x16(b, raw);
         unpacked = nir_vec4(b, nir_channel(b, u, 0), nir_channel(b, u, 1),
                             zero_f, one_f);
         break;
      }
      case PIPE_FORMAT_R32G32_UINT:
      case PIPE_FORMAT_R32G32_SINT:
      case PIPE_FORMAT_R32G32_FLOAT: {
         nir_def *c0 = nir_channel(b, result, 0);
         nir_def *c1 = nir_channel(b, result, 1);
         nir_def *c2 = nir_channel(b, result, 2);
         nir_def *c3 = nir_channel(b, result, 3);
         nir_def *r32 = nir_ior(b, c0, nir_ishl_imm(b, c1, 16));
         nir_def *g32 = nir_ior(b, c2, nir_ishl_imm(b, c3, 16));
         bool is_f = (orig_fmt == PIPE_FORMAT_R32G32_FLOAT);
         unpacked = nir_vec4(b, r32, g32, is_f ? zero_f : zero_i,
                             is_f ? one_f : one_i);
         break;
      }
      default:
         break;
      }
      unpacked = nir_trim_vector(b, unpacked, load_orig_nc);
      if (is_dynamic && count > 1) {
         nir_def_rewrite_uses(&intr->def, unpacked);
         nir_instr_remove(&intr->instr);
      } else {
         nir_def_rewrite_uses_after(&intr->def, unpacked);
      }
      return true;
   }

   if (is_dynamic && count > 1) {
      if (has_dest)
         nir_def_rewrite_uses(&intr->def, result);
      nir_instr_remove(&intr->instr);
   }
   return true;
}

static bool
tu_a5xx_lower_image_derefs_shader(nir_shader *nir,
                                  const struct tu_a5xx_pipeline_layout *layout)
{
   bool progress = false;
   nir_foreach_function_impl(impl, nir) {
      bool impl_progress = false;
      nir_builder b = nir_builder_create(impl);
      nir_foreach_block_reverse_safe(block, impl) {
         nir_foreach_instr_reverse_safe(instr, block) {
            if (instr->type == nir_instr_type_intrinsic) {
               impl_progress |= tu_a5xx_lower_image_derefs(
                  &b, nir_instr_as_intrinsic(instr), layout);
            }
         }
      }
      progress |= nir_progress(impl_progress, impl, nir_metadata_none);
   }
   return progress;
}

static bool
tu_a5xx_lower_layer_id_cb(nir_builder *b, nir_intrinsic_instr *intr, void *data)
{
   if (intr->intrinsic != nir_intrinsic_load_layer_id)
      return false;
   b->cursor = nir_before_instr(&intr->instr);
   nir_def_rewrite_uses(&intr->def, nir_imm_int(b, 0));
   nir_instr_remove(&intr->instr);
   return true;
}

static bool
tu_a5xx_lower_tex_derefs_cb(nir_builder *b, nir_instr *instr, void *data)
{
   if (instr->type != nir_instr_type_tex)
      return false;
   nir_tex_instr *tex = nir_instr_as_tex(instr);
   const struct tu_a5xx_pipeline_layout *layout =
      (const struct tu_a5xx_pipeline_layout *)data;
   bool progress = false;

   for (unsigned i = 0; i < tex->num_srcs; i++) {
      if (tex->src[i].src_type == nir_tex_src_texture_deref) {
         nir_deref_instr *deref = nir_src_as_deref(tex->src[i].src);
         nir_variable *var = deref ? nir_deref_instr_get_variable(deref) : NULL;
         unsigned slot = var ? var->data.binding : 0;
         if (var && layout) {
            for (uint32_t m = 0; m < layout->map_count; m++) {
               if (layout->map[m].set == var->data.descriptor_set &&
                   layout->map[m].binding == var->data.binding &&
                   layout->map[m].is_tex) {
                  slot = layout->map[m].slot;
                  break;
               }
            }
         }
         if (deref && deref->deref_type == nir_deref_type_array) {
            if (nir_tex_instr_src_index(tex, nir_tex_src_texture_offset) >= 0) {
               /* nir_lower_input_attachments already emitted texture_offset */
               tex->texture_index = slot;
               nir_tex_instr_remove_src(tex, i);
               i--;
            } else if (nir_src_is_const(deref->arr.index)) {
               tex->texture_index = slot + nir_src_as_uint(deref->arr.index);
               nir_tex_instr_remove_src(tex, i);
               i--;
            } else {
               b->cursor = nir_before_instr(&tex->instr);
               nir_def *idx = nir_iadd_imm(b, deref->arr.index.ssa, slot);
               tex->texture_index = slot;
               tex->src[i].src_type = nir_tex_src_texture_offset;
               nir_src_rewrite(&tex->src[i].src, idx);
            }
         } else {
            tex->texture_index = slot;
            nir_tex_instr_remove_src(tex, i);
            i--;
         }
         progress = true;
      } else if (tex->src[i].src_type == nir_tex_src_sampler_deref) {
         nir_deref_instr *deref = nir_src_as_deref(tex->src[i].src);
         nir_variable *var = deref ? nir_deref_instr_get_variable(deref) : NULL;
         unsigned slot = var ? var->data.binding : 0;
         if (var && layout) {
            for (uint32_t m = 0; m < layout->map_count; m++) {
               if (layout->map[m].set == var->data.descriptor_set &&
                   layout->map[m].binding == var->data.binding &&
                   layout->map[m].is_samp) {
                  slot = layout->map[m].samp_slot;
                  break;
               }
            }
         }
         if (deref && deref->deref_type == nir_deref_type_array) {
            if (nir_src_is_const(deref->arr.index)) {
               tex->sampler_index = slot + nir_src_as_uint(deref->arr.index);
               nir_tex_instr_remove_src(tex, i);
               i--;
            } else {
               b->cursor = nir_before_instr(&tex->instr);
               nir_def *idx = nir_iadd_imm(b, deref->arr.index.ssa, slot);
               tex->sampler_index = slot;
               tex->src[i].src_type = nir_tex_src_sampler_offset;
               nir_src_rewrite(&tex->src[i].src, idx);
            }
         } else {
            tex->sampler_index = slot;
            nir_tex_instr_remove_src(tex, i);
            i--;
         }
         progress = true;
      }
   }
   return progress;
}

static bool
tu_a5xx_lower_tex_derefs(nir_shader *nir,
                         const struct tu_a5xx_pipeline_layout *layout)
{
   return nir_shader_instructions_pass(nir, tu_a5xx_lower_tex_derefs_cb,
                                       nir_metadata_control_flow,
                                       (void *)layout);
}

static void
tu_a5xx_emit_sampled_textures(struct tu_cs *cs,
                              struct tu_a5xx_cmd_state *st,
                              uint32_t stage,
                              struct tu_device *device,
                              uint64_t bcolor_base,
                              uint64_t tex_const_base,
                              uint64_t tex_samp_base)
{
   if (!st->layout || (st->layout->total_tex == 0 && st->layout->total_samp == 0))
      return;
   bool use_indirect = (st->layout->total_tex > 16u || st->layout->total_samp > 16u) &&
                       tex_const_base && tex_samp_base && stage < 6u;
   uint32_t bcolor_extra_base = TU_BORDER_COLOR_BUILTIN +
      (device->vk.enabled_features.customBorderColors ? TU_BORDER_COLOR_COUNT : 0);
   uint32_t tmp[32];
   uint32_t mw_tmp[64];
   for (uint32_t s = 0; s < st->layout->set_count; s++) {
      struct tu_a5xx_descriptor_set *ds = st->sets[s];
      if (!ds)
         continue;
      uint32_t tbase = st->layout->set_tex_offset[s];
      uint32_t sbase = st->layout->set_samp_offset[s];
      for (uint32_t b = 0; b < ds->tex_count; b++) {
         struct tu_a5xx_tex_desc td = ds->tex_descs[b];
         if (!td.valid) {
            /* Emit an all-zero null texture descriptor: textureSize()/
             * textureQueryLevels() return 0 and samples return (0,0,0,0).
             */
            unsigned ndw = tu_a5xx_hw_emit_null_sampled_image(tmp, stage, tbase + b);
            if (use_indirect) {
               if ((tbase + b) < TU_A5XX_MAX_TEXTURES) {
                  unsigned mndw = tu_a5xx_hw_emit_mem_write_pattern(
                     mw_tmp, tex_const_base + (uint64_t)(tbase + b) * 64u,
                     tmp + 4, 12u, 1u);
                  tu_a5xx_emit_dwords(cs, mw_tmp, mndw);
               }
            } else if ((tbase + b) < 16u) {
               tu_a5xx_emit_dwords(cs, tmp, ndw);
            }
            continue;
         }
         if (td.is_depth && !(ds->layout && ds->layout->has_uab) &&
             ds->tex_views[b] && ds->tex_views[b]->image) {
            tu_a5xx_pack_tex_desc(ds->tex_views[b], &td);
         }
         uint64_t iova = td.iova;
         if (st->cur_view_index && b < 32u && ds->layout &&
             (ds->layout->input_att_tex_mask & (1u << b))) {
            iova += (uint64_t)st->cur_view_index * td.layer_stride;
         }
         unsigned ndw = tu_a5xx_hw_emit_sampled_image(
            tmp, stage, tbase + b, td.sfmt,
            td.tex_type,
            td.w, td.h, td.tex_depth, td.spitch, td.arr_pitch, td.min_layersz,
            td.cnt, td.spa, td.samples,
            td.cr, td.cg, td.cb, td.ca,
            iova, td.sis_depth);
         if (use_indirect) {
            if ((tbase + b) < TU_A5XX_MAX_TEXTURES) {
               unsigned mndw = tu_a5xx_hw_emit_mem_write_pattern(
                  mw_tmp, tex_const_base + (uint64_t)(tbase + b) * 64u,
                  tmp + 4, 12u, 1u);
               tu_a5xx_emit_dwords(cs, mw_tmp, mndw);
            }
         } else if ((tbase + b) < 16u) {
            tu_a5xx_emit_dwords(cs, tmp, ndw);
         }
      }
      for (uint32_t b = 0; b < ds->samp_count; b++) {
         const struct tu_a5xx_sampler_desc *sp = &ds->samp_descs[b];
         if (!sp->valid)
            continue;
         uint32_t bcolor_off = sp->border_color;
         const struct tu_a5xx_tex_desc *td = (b < ds->tex_count && ds->tex_descs[b].valid)
            ? &ds->tex_descs[b] : NULL;
         if (!td) {
            for (uint32_t t = 0; t < ds->tex_count; t++) {
               if (ds->tex_descs[t].valid) {
                  td = &ds->tex_descs[t];
                  break;
               }
            }
         }
         if (!td) {
            for (uint32_t s2 = 0; s2 < st->layout->set_count && !td; s2++) {
               struct tu_a5xx_descriptor_set *ds2 = st->sets[s2];
               if (!ds2)
                  continue;
               for (uint32_t t = 0; t < ds2->tex_count; t++) {
                  if (ds2->tex_descs[t].valid) {
                     td = &ds2->tex_descs[t];
                     break;
                  }
               }
            }
         }
         if (td) {
            if (sp->custom_bc_formatless && bcolor_base) {
               VkClearColorValue color = sp->raw_border_color;
               tu_a5xx_swizzle_border_color(td->format, td->aspect_mask,
                                            &color, sp->custom_bc_is_int);
               struct bcolor_entry entry = {};
               tu6_pack_border_color(&entry, &color, sp->custom_bc_is_int);
               uint64_t dst = bcolor_base +
                  (uint64_t)sp->border_color * sizeof(struct bcolor_entry);
               unsigned bdw = tu_a5xx_hw_emit_mem_write_pattern(
                  mw_tmp, dst, (const uint32_t *)&entry,
                  sizeof(struct bcolor_entry) / 4u, 1u);
               tu_a5xx_emit_dwords(cs, mw_tmp, bdw);
            } else if (!sp->custom_border_color) {
               if (td->aspect_mask == VK_IMAGE_ASPECT_STENCIL_BIT &&
                   td->img_format == VK_FORMAT_D24_UNORM_S8_UINT &&
                   sp->border_color == VK_BORDER_COLOR_INT_OPAQUE_BLACK) {
                  bcolor_off = VK_BORDER_COLOR_INT_TRANSPARENT_BLACK;
               } else if (sp->border_color == VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK) {
                  if (td->format == VK_FORMAT_R4G4B4A4_UNORM_PACK16 ||
                      td->format == VK_FORMAT_B4G4R4A4_UNORM_PACK16)
                     bcolor_off = bcolor_extra_base;
               }
            }
         }
         unsigned ndw = tu_a5xx_hw_emit_sampler(
            tmp, stage, sbase + b,
            sp->mag_filter, sp->min_filter, sp->mipmap_mode,
            sp->addr_u, sp->addr_v, sp->addr_w,
            sp->mip_lod_bias, sp->min_lod, sp->max_lod,
            sp->compare_enable, sp->compare_op, sp->unnorm_coords,
            sp->aniso_enable, sp->max_aniso, bcolor_off);
         if (use_indirect) {
            if ((sbase + b) < TU_A5XX_MAX_TEXTURES) {
               unsigned mndw = tu_a5xx_hw_emit_mem_write_pattern(
                  mw_tmp, tex_samp_base + (uint64_t)(sbase + b) * 16u,
                  tmp + 4, 4u, 1u);
               tu_a5xx_emit_dwords(cs, mw_tmp, mndw);
            }
         } else if ((sbase + b) < 16u) {
            tu_a5xx_emit_dwords(cs, tmp, ndw);
         }
      }
   }
   if (use_indirect) {
      unsigned indw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(cs, tmp, indw);
      unsigned pndw = tu_a5xx_hw_emit_tex_table_ptrs(
         tmp, stage, tex_const_base, tex_samp_base);
      tu_a5xx_emit_dwords(cs, tmp, pndw);
   }
   if (st->layout->total_tex > 0 && bcolor_base) {
      unsigned bndw = tu_a5xx_hw_emit_border_color_base(
         tmp, stage == 2, bcolor_base);
      tu_a5xx_emit_dwords(cs, tmp, bndw);
   }
   unsigned cndw = tu_a5xx_hw_emit_tex_count(tmp, stage, MIN2(st->layout->total_tex, 128u));
   tu_a5xx_emit_dwords(cs, tmp, cndw);
}

static void
tu_a5xx_emit_storage_images(struct tu_cs *cs,
                            struct tu_a5xx_cmd_state *st,
                            const struct ir3_shader_variant *v,
                            uint32_t stage)
{
   if (!st->layout || !v || st->layout->total_images == 0)
      return;
   const struct ir3_ibo_mapping *m = &v->image_mapping;
   uint32_t tmp[40];
   for (uint32_t s = 0; s < st->layout->set_count; s++) {
      struct tu_a5xx_descriptor_set *ds = st->sets[s];
      if (!ds)
         continue;
      uint32_t base = st->layout->set_image_offset[s];
      for (uint32_t b = 0; b < ds->image_count; b++) {
         uint32_t idx = base + b;
         if (idx >= TU_A5XX_MAX_IMAGES)
            break;
         const struct tu_a5xx_storage_img_desc *sd = &ds->image_descs[b];
         uint32_t tex_slot = 0xffu;
         if (m->image_to_tex[idx] != UAV_INVALID)
            tex_slot = m->image_to_tex[idx] + m->tex_base;
         uint32_t ssbo_slot = v->num_ssbos + idx;
         unsigned ndw;
         if (!sd->valid) {
            ndw = tu_a5xx_hw_emit_null_storage_image(tmp, ssbo_slot, tex_slot, stage);
         } else {
            ndw = tu_a5xx_hw_emit_storage_image(
               tmp, ssbo_slot, tex_slot, stage, sd->format,
               sd->w, sd->h,
               sd->depth, sd->pitch, sd->arr_pitch,
               sd->cpp, sd->iova, sd->is_3d);
         }
         tu_a5xx_emit_dwords(cs, tmp, ndw);
      }
   }
}


static VkResult
tu_a5xx_CreateComputePipelines_locked(VkDevice _device,
                               VkPipelineCache pipelineCache,
                               uint32_t count,
                               const VkComputePipelineCreateInfo *pCreateInfos,
                               const VkAllocationCallbacks *pAllocator,
                               VkPipeline *pPipelines)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   const nir_shader_compiler_options *nir_options =
      ir3_get_compiler_options(device->compiler);
   struct spirv_to_nir_options spirv_opts = {};
   spirv_opts.environment = NIR_SPIRV_VULKAN;
   spirv_opts.ubo_addr_format = nir_address_format_32bit_index_offset;
   spirv_opts.ssbo_addr_format = nir_address_format_32bit_index_offset;
   spirv_opts.phys_ssbo_addr_format = nir_address_format_64bit_global;
   spirv_opts.global_addr_format = nir_address_format_64bit_global;
   spirv_opts.shared_addr_format = nir_address_format_32bit_offset;

   VkResult final_res = VK_SUCCESS;
   for (uint32_t i = 0; i < count; i++)
      pPipelines[i] = VK_NULL_HANDLE;
   for (uint32_t i = 0; i < count; i++) {
      const VkComputePipelineCreateInfo *ci = &pCreateInfos[i];
      if (ci->flags & VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT) {
         final_res = VK_PIPELINE_COMPILE_REQUIRED;
         if (ci->flags & VK_PIPELINE_CREATE_EARLY_RETURN_ON_FAILURE_BIT)
            break;
         continue;
      }
      VK_FROM_HANDLE(tu_a5xx_pipeline_layout, layout, ci->layout);
      nir_shader *nir = NULL;

      VkResult res = vk_pipeline_shader_stage_to_nir(
         &device->vk, ci->flags, &ci->stage, &spirv_opts,
         nir_options, NULL, &nir);
      if (res != VK_SUCCESS || !nir)
         return res != VK_SUCCESS ? res : VK_ERROR_INVALID_SHADER_NV;

      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_ssbo | nir_var_mem_ubo,
               nir_address_format_32bit_index_offset);
      NIR_PASS(_, nir, nir_convert_address_format, nir_var_mem_global,
               nir_address_format_64bit_global,
               nir_address_format_64bit_global_32bit_offset);
      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_global,
               nir_address_format_64bit_global_32bit_offset);
      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_push_const,
               nir_address_format_32bit_offset);
      NIR_PASS(_, nir, nir_lower_vars_to_explicit_types,
               nir_var_mem_shared, tu_a5xx_shared_type_info);
      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_shared,
               nir_address_format_32bit_offset);
      if (nir->info.zero_initialize_shared_memory && nir->info.shared_size > 0) {
         const unsigned chunk_size = 16;
         const unsigned shared_size = align(nir->info.shared_size, chunk_size);
         NIR_PASS(_, nir, nir_zero_initialize_shared_memory, shared_size,
                  chunk_size);
         nir->info.uses_control_barrier = true;
      }
      NIR_PASS(_, nir, nir_lower_global_vars_to_local);
      NIR_PASS(_, nir, nir_lower_vars_to_ssa);
      NIR_PASS(_, nir, nir_lower_frexp);
      NIR_PASS(_, nir, nir_lower_system_values);
      const nir_lower_compute_system_values_options compute_sysval_opts = {
         .has_base_workgroup_id = true,
      };
      NIR_PASS(_, nir, nir_lower_compute_system_values, &compute_sysval_opts);
      const nir_lower_non_uniform_access_options non_unif_opts = {
         .types = (enum nir_lower_non_uniform_access_type)(
            nir_lower_non_uniform_ubo_access |
            nir_lower_non_uniform_ssbo_access |
            nir_lower_non_uniform_get_ssbo_size |
            nir_lower_non_uniform_texture_access |
            nir_lower_non_uniform_texture_query |
            nir_lower_non_uniform_image_access |
            nir_lower_non_uniform_image_query),
      };
      if (nir_has_non_uniform_access(nir, non_unif_opts.types)) {
         /* Optimize and hoist loop-invariant non-uniform descriptor accesses
          * before lowering them into per-lane waterfall loops.
          */
         NIR_PASS(_, nir, nir_opt_copy_prop);
         NIR_PASS(_, nir, nir_opt_dce);
         NIR_PASS(_, nir, nir_opt_non_uniform_access);
         NIR_PASS(_, nir, nir_opt_gcm, true);
         NIR_PASS(_, nir, nir_lower_non_uniform_access, &non_unif_opts);
      }
      {
         nir_lower_mem_access_bit_sizes_options mem_opts = {
            .callback = ir3_mem_access_size_align,
            .modes = nir_var_mem_push_const | nir_var_mem_ubo,
         };
         NIR_PASS(_, nir, nir_lower_mem_access_bit_sizes, &mem_opts);
      }
      NIR_PASS(_, nir, nir_shader_intrinsics_pass,
               tu_a5xx_lower_vk_resource_index, nir_metadata_none, layout);
      NIR_PASS(_, nir, tu_a5xx_lower_image_derefs_shader, layout);
      tu_a5xx_lower_tex_derefs(nir, layout);
      const nir_lower_tex_options tex_opts = {
         .lower_txp = ~0u,
         .lower_tg4_offsets = true,
         .lower_invalid_implicit_lod = true,
      };
      NIR_PASS(_, nir, nir_lower_tex, &tex_opts);

      nir->info.num_ssbos = layout ? layout->total_ssbos : 0;
      nir->info.num_ubos = layout ? layout->total_ubos : 0;
      nir->info.num_images = layout ? layout->total_images : 0;

      struct ir3_shader_options shader_opts = {};
      if (layout && layout->push_const_size > 0) {
         uint32_t pc_vec4 = ALIGN_POT(DIV_ROUND_UP(layout->push_const_size, 16u), 4u);
         shader_opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
         shader_opts.push_consts_dwords = pc_vec4 * 4u;
         ir3_const_alloc(&shader_opts.const_allocs,
                         IR3_CONST_ALLOC_PUSH_CONSTS, pc_vec4, 4);
      }
      struct ir3_shader *shader =
         ir3_shader_from_nir(device->compiler, nir, &shader_opts);
      if (!shader)
         return VK_ERROR_OUT_OF_HOST_MEMORY;

      struct ir3_shader_key key = {};
      struct ir3_shader_variant *v =
         ir3_shader_create_variant(shader, &key, false);
      if (!v) {
         ir3_shader_destroy(shader);
         return VK_ERROR_UNKNOWN;
      }

      struct tu_a5xx_pipeline *pipe =
         (struct tu_a5xx_pipeline *)vk_zalloc2(
            &device->vk.alloc, pAllocator, sizeof(*pipe), 8,
            VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      if (!pipe) {
         ir3_shader_destroy(shader);
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      }

      vk_object_base_init(&device->vk, &pipe->base, VK_OBJECT_TYPE_PIPELINE);
      pipe->is_compute = true;
      pipe->device = device;
      pipe->cs_shader = shader;
      pipe->cs_variant = v;

      uint32_t bin_bytes = v->info.sizedwords * 4;
      uint32_t alloc_bytes = MAX2(bin_bytes, v->info.size);
      res = tu_suballoc_bo_alloc(&pipe->cs_binary_bo, &device->pipeline_suballoc,
                                 alloc_bytes, 128);
      if (res != VK_SUCCESS) {
         ir3_shader_destroy(shader);
         vk_object_base_finish(&pipe->base);
         vk_free2(&device->vk.alloc, pAllocator, pipe);
         return res;
      }

      uint8_t *map = (uint8_t *)tu_suballoc_bo_map(&pipe->cs_binary_bo);
      memcpy(map, v->bin, bin_bytes);
      if (v->constant_data_size > 0 && v->constant_data) {
         memcpy(map + v->info.constant_data_offset, v->constant_data,
                v->constant_data_size);
      }
      ralloc_free(shader->nir);
      shader->nir = NULL;
      ralloc_free(v->bin);
      v->bin = NULL;

      pipe->cs_hw_prog.shader_iova = pipe->cs_binary_bo.iova;
      pipe->cs_hw_prog.instrlen = v->instrlen;
      pipe->cs_hw_prog.constlen = ALIGN_POT(v->constlen, 4);
      pipe->cs_hw_prog.max_reg = v->info.max_reg;
      pipe->cs_hw_prog.max_half_reg = v->info.max_half_reg;
      pipe->cs_hw_prog.branchstack = ir3_shader_branchstack_hw(v);
      pipe->cs_hw_prog.wgid_regid =
         ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
      pipe->cs_hw_prog.localid_regid =
         ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
      pipe->cs_hw_prog.local_size[0] = v->local_size[0] ? v->local_size[0] : 1;
      pipe->cs_hw_prog.local_size[1] = v->local_size[1] ? v->local_size[1] : 1;
      pipe->cs_hw_prog.local_size[2] = v->local_size[2] ? v->local_size[2] : 1;
      pipe->cs_hw_prog.double_threadsize = v->info.double_threadsize;
      pipe->cs_hw_prog.has_ssbo = v->has_ssbo;
      if (v->pvtmem_size > 0) {
         const struct fd_dev_info *dinfo = device->physical_device->info;
         uint32_t per_fiber = util_next_power_of_two(ALIGN_POT(v->pvtmem_size, 512u));
         uint32_t per_sp = ALIGN_POT(per_fiber * dinfo->fibers_per_sp, 4096u);
         uint32_t total = per_sp * dinfo->num_sp_cores;
         if (tu_bo_init_new(device, NULL, &pipe->cs_pvtmem_bo, total,
                            (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                            "a5xx_cs_pvtmem") == VK_SUCCESS) {
            pipe->cs_hw_prog.pvtmem_iova = pipe->cs_pvtmem_bo->iova;
            pipe->cs_hw_prog.pvtmem_per_fiber = per_fiber;
            pipe->cs_hw_prog.pvtmem_per_sp = per_sp;
         }
      }

      pPipelines[i] = tu_a5xx_pipeline_to_handle(pipe);
   }

   return final_res;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyPipeline(VkDevice _device,
                        VkPipeline _pipeline,
                        const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_pipeline, pipe, _pipeline);
   if (!pipe)
      return;
   if (pipe->is_compute) {
      if (pipe->cs_pvtmem_bo)
         tu_bo_finish(device, pipe->cs_pvtmem_bo);
      tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->cs_binary_bo);
      ir3_shader_destroy(pipe->cs_shader);
   } else {
      for (unsigned p = 0; p < 5; p++) {
         if (pipe->gfx_pvtmem_bo[p])
            tu_bo_finish(device, pipe->gfx_pvtmem_bo[p]);
      }
      if (pipe->vs_shader) {
         tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->vs_binary_bo);
         ir3_shader_destroy(pipe->vs_shader);
      }
      if (pipe->hs_shader) {
         tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->hs_binary_bo);
         ir3_shader_destroy(pipe->hs_shader);
      }
      if (pipe->ds_shader) {
         tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->ds_binary_bo);
         ir3_shader_destroy(pipe->ds_shader);
      }
      if (pipe->gs_shader) {
         tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->gs_binary_bo);
         ir3_shader_destroy(pipe->gs_shader);
      }
      if (pipe->fs_shader) {
         tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->fs_binary_bo);
         ir3_shader_destroy(pipe->fs_shader);
      }
   }
   vk_object_base_finish(&pipe->base);
   vk_free2(&device->vk.alloc, pAllocator, pipe);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBindPipeline(VkCommandBuffer commandBuffer,
                        VkPipelineBindPoint pipelineBindPoint,
                        VkPipeline pipeline)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   VK_FROM_HANDLE(tu_a5xx_pipeline, pipe, pipeline);
   if (pipelineBindPoint == VK_PIPELINE_BIND_POINT_COMPUTE) {
      st->compute_pipeline = pipe;
      st->cs_dirty = true;
   } else if (pipelineBindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS) {
      st->gfx_pipeline = pipe;
      st->gfx_dirty = true;
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdPushConstants(VkCommandBuffer commandBuffer,
                         VkPipelineLayout layout,
                         VkShaderStageFlags stageFlags,
                         uint32_t offset,
                         uint32_t size,
                         const void *pValues)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (offset >= MAX_PUSH_CONSTANTS_SIZE)
      return;
   uint32_t copy_sz = MIN2(size, (uint32_t)MAX_PUSH_CONSTANTS_SIZE - offset);
   memcpy(st->push_constants + offset, pValues, copy_sz);
}

static void
tu_a5xx_emit_push_consts(struct tu_cs *cs,
                         const struct tu_a5xx_cmd_state *st,
                         const struct ir3_shader_variant *v,
                         int stage)
{
   if (!v)
      return;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   const struct ir3_const_allocation *a =
      &const_state->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS];
   if (a->size_vec4 == 0)
      return;
   uint32_t sz_dw = MIN2(a->size_vec4 * 4u, (uint32_t)MAX_PUSH_CONSTANTS_SIZE / 4u);
   uint32_t tmp[3 + MAX_PUSH_CONSTANTS_SIZE / 4];
   unsigned ndw;
   if (stage == 2) {
      ndw = tu_a5xx_hw_emit_cs_consts(tmp, a->offset_vec4 * 4, sz_dw,
                                      (const uint32_t *)st->push_constants);
   } else {
      ndw = tu_a5xx_hw_emit_xs_consts(tmp, stage, a->offset_vec4 * 4, sz_dw,
                                      (const uint32_t *)st->push_constants);
   }
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBindDescriptorSets(VkCommandBuffer commandBuffer,
                              VkPipelineBindPoint pipelineBindPoint,
                              VkPipelineLayout layout,
                              uint32_t firstSet,
                              uint32_t descriptorSetCount,
                              const VkDescriptorSet *pDescriptorSets,
                              uint32_t dynamicOffsetCount,
                              const uint32_t *pDynamicOffsets)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   VK_FROM_HANDLE(tu_a5xx_pipeline_layout, pl, layout);
   bool is_cs = (pipelineBindPoint == VK_PIPELINE_BIND_POINT_COMPUTE);
   struct tu_a5xx_descriptor_set **sets = is_cs ? st->cs_sets : st->sets;
   uint32_t *dyn_counts = is_cs ? st->cs_set_dyn_counts : st->set_dyn_counts;
   auto &dyn_offsets = is_cs ? st->cs_set_dyn_offsets : st->set_dyn_offsets;
   if (is_cs)
      st->cs_layout = pl;
   else
      st->layout = pl;
   uint32_t dyn_idx = 0;
   for (uint32_t i = 0; i < descriptorSetCount; i++) {
      uint32_t s = firstSet + i;
      if (s >= TU_A5XX_MAX_SETS)
         break;
      VK_FROM_HANDLE(tu_a5xx_descriptor_set, ds, pDescriptorSets[i]);
      sets[s] = ds;
      dyn_counts[s] = 0;
      if (ds && ds->layout) {
         for (uint32_t b = 0; b < ds->layout->binding_count; b++) {
            VkDescriptorType t = ds->layout->bindings[b].type;
            if (t == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ||
                t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC) {
               for (uint32_t c = 0; c < ds->layout->bindings[b].count; c++) {
                  if (dyn_idx < dynamicOffsetCount &&
                      dyn_counts[s] < ARRAY_SIZE(dyn_offsets[s])) {
                     dyn_offsets[s][dyn_counts[s]++] =
                        pDynamicOffsets[dyn_idx++];
                  }
               }
            }
         }
      }
   }
}

static void
tu_a5xx_emit_ubo_ranges(struct tu_cs *cs,
                        const struct ir3_shader_variant *v,
                        uint64_t shader_bo_iova,
                        int stage,
                        const uint64_t *ubo_addrs,
                        const uint32_t *ubo_sizes,
                        unsigned ubo_count);

static uint32_t
tu_a5xx_get_dyn_offset(const struct tu_a5xx_cmd_state *st,
                       uint32_t set_idx,
                       const struct tu_a5xx_descriptor_set_layout *dsl,
                       VkDescriptorType target_type,
                       uint32_t slot)
{
   if (!dsl || set_idx >= TU_A5XX_MAX_SETS)
      return 0;
   uint32_t dyn_i = 0;
   for (uint32_t bi = 0; bi < dsl->binding_count; bi++) {
      const auto *bd = &dsl->bindings[bi];
      bool is_dyn = (bd->type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ||
                     bd->type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC);
      if (bd->type == target_type) {
         uint32_t off = (target_type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
                           ? bd->ubo_offset : bd->ssbo_offset;
         if (off <= slot && slot < off + bd->count) {
            uint32_t idx = dyn_i + (slot - off);
            return (idx < st->set_dyn_counts[set_idx])
                      ? st->set_dyn_offsets[set_idx][idx] : 0;
         }
      }
      if (is_dyn)
         dyn_i += bd->count;
   }
   return 0;
}

static void
tu_a5xx_emit_cs_descriptors(struct tu_cs *cs,
                            struct tu_device *device,
                            struct tu_a5xx_cmd_state *st,
                            struct tu_a5xx_pipeline *pipe)
{
   uint32_t tmp[128];
   uint64_t addrs[TU_A5XX_MAX_SSBOS] = {};
   uint32_t sizes[TU_A5XX_MAX_SSBOS] = {};
   unsigned count = 0;
   if (st->layout) {
      for (uint32_t s = 0; s < st->layout->set_count; s++) {
         struct tu_a5xx_descriptor_set *ds = st->sets[s];
         if (!ds)
            continue;
         uint32_t base = st->layout->set_ssbo_offset[s];
         for (uint32_t b = 0; b < ds->ssbo_count; b++) {
            if (base + b < TU_A5XX_MAX_SSBOS) {
               uint32_t dyn_off = tu_a5xx_get_dyn_offset(
                  st, s, ds->layout, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, b);
               addrs[base + b] = ds->ssbo_addrs[b] + dyn_off;
               sizes[base + b] = ds->ssbo_sizes[b];
               if (base + b + 1 > count)
                  count = base + b + 1;
            }
         }
      }
   }

   if (count > 0) {
      unsigned ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, count, addrs, sizes);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
   }

   tu_a5xx_emit_storage_images(cs, st, pipe->cs_variant, 2);
   tu_a5xx_emit_sampled_textures(
      cs, st, 2, device,
      device->global_bo->iova + gb_offset(bcolor_builtin),
      device->global_bo->iova + gb_offset(a5xx_tex_const[2]),
      device->global_bo->iova + gb_offset(a5xx_tex_samp[2]));

   /* Collect and emit CS UBOs */
   {
      uint64_t ubo_addrs[TU_A5XX_MAX_UBOS] = {};
      uint32_t ubo_sizes[TU_A5XX_MAX_UBOS] = {};
      unsigned ubo_count = 0;
      if (st->layout) {
         for (uint32_t s = 0; s < st->layout->set_count; s++) {
            struct tu_a5xx_descriptor_set *ds = st->sets[s];
            if (!ds)
               continue;
            uint32_t base = st->layout->set_ubo_offset[s];
            for (uint32_t b = 0; b < ds->ubo_count; b++) {
               if (base + b < TU_A5XX_MAX_UBOS) {
                  uint32_t dyn_off = tu_a5xx_get_dyn_offset(
                     st, s, ds->layout, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, b);
                  ubo_addrs[base + b] = ds->ubo_addrs[b] + dyn_off;
                  ubo_sizes[base + b] = ds->ubo_sizes[b];
                  if (base + b + 1 > ubo_count)
                     ubo_count = base + b + 1;
               }
            }
         }
      }
      if (ubo_count > 0) {
         unsigned undw = tu_a5xx_hw_emit_ubos(tmp, 2, ubo_count, ubo_addrs, ubo_sizes);
         tu_a5xx_emit_dwords(cs, tmp, undw);
      }
      tu_a5xx_emit_ubo_ranges(cs, pipe->cs_variant,
                              pipe->cs_binary_bo.iova, 2,
                              ubo_addrs, ubo_sizes, ubo_count);
   }
}

static void
tu_a5xx_emit_cs_common(struct tu_cmd_buffer *cmd,
                       struct tu_a5xx_cmd_state *st,
                       struct tu_a5xx_pipeline *pipe,
                       uint32_t baseGroupX, uint32_t baseGroupY,
                       uint32_t baseGroupZ,
                       uint32_t groupCountX, uint32_t groupCountY,
                       uint32_t groupCountZ, bool is_indirect,
                       uint64_t indirect_iova)
{
   uint32_t tmp[128];

   if (st->cs_dirty) {
      unsigned ndw = tu_a5xx_hw_emit_cs_program(tmp, &pipe->cs_hw_prog);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      st->cs_dirty = false;
      st->gfx_dirty = true;
   }

   struct tu_a5xx_pipeline_layout *saved_layout = st->layout;
   struct tu_a5xx_descriptor_set *saved_sets[TU_A5XX_MAX_SETS];
   uint32_t saved_dyn_counts[TU_A5XX_MAX_SETS];
   uint32_t saved_dyn_offsets[TU_A5XX_MAX_SETS][TU_A5XX_MAX_SSBOS + TU_A5XX_MAX_UBOS];
   memcpy(saved_sets, st->sets, sizeof(saved_sets));
   memcpy(saved_dyn_counts, st->set_dyn_counts, sizeof(saved_dyn_counts));
   memcpy(saved_dyn_offsets, st->set_dyn_offsets, sizeof(saved_dyn_offsets));
   st->layout = st->cs_layout;
   memcpy(st->sets, st->cs_sets, sizeof(st->sets));
   memcpy(st->set_dyn_counts, st->cs_set_dyn_counts, sizeof(st->set_dyn_counts));
   memcpy(st->set_dyn_offsets, st->cs_set_dyn_offsets, sizeof(st->set_dyn_offsets));

   if (tu_a5xx_cmd_has_uab(st)) {
      tu_a5xx_record_uab_patch(cmd, st, true, pipe, st);
   } else {
      tu_a5xx_emit_cs_descriptors(&cmd->cs, cmd->device, st, pipe);
   }

   st->layout = saved_layout;
   memcpy(st->sets, saved_sets, sizeof(st->sets));
   memcpy(st->set_dyn_counts, saved_dyn_counts, sizeof(st->set_dyn_counts));
   memcpy(st->set_dyn_offsets, saved_dyn_offsets, sizeof(st->set_dyn_offsets));

   /* Upload push constants if allocated */
   tu_a5xx_emit_push_consts(&cmd->cs, st, pipe->cs_variant, 2);

   /* Upload CS driver params (num_work_groups, local_group_size, etc.) */
   {
      const struct ir3_shader_variant *v = pipe->cs_variant;
      const struct ir3_const_state *const_state = ir3_const_state(v);
      if (const_state->num_driver_params > 0) {
         uint32_t dp_off =
            const_state->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
         if (is_indirect) {
            /* Copy 3 dwords into a fresh 16B-aligned scratch slot so SS4_INDIRECT
             * works even when indirect_iova is only 4B-aligned and across
             * back-to-back indirect dispatches in the same command buffer.
             */
            uint64_t scratch = cmd->device->global_bo->iova + 128 +
                               (uint64_t)(st->indirect_seq++ & 15u) * 128u;
            uint32_t cp_buf[8];
            for (unsigned w = 0; w < 3; w++) {
               unsigned cndw = tu_a5xx_hw_emit_mem_to_mem(
                  cp_buf, scratch + w * 4, indirect_iova + w * 4);
               tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            }
            unsigned cndw = tu_a5xx_hw_emit_cache_flush_ts(
               cp_buf, cmd->device->global_bo->iova, 0);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            uint32_t dp_buf[8];
            unsigned dndw = tu_a5xx_hw_emit_const_bo(
               dp_buf, 2, dp_off / 4, 1, scratch);
            tu_a5xx_emit_dwords(&cmd->cs, dp_buf, dndw);
            uint32_t dp_dwords = ALIGN_POT(const_state->num_driver_params, 4u);
            if (dp_dwords > 4u) {
               struct ir3_driver_params_cs dp = {};
               dp.subgroup_size = pipe->cs_variant->info.subgroup_size;
               dp.local_group_size_x = pipe->cs_hw_prog.local_size[0];
               dp.local_group_size_y = pipe->cs_hw_prog.local_size[1];
               dp.local_group_size_z = pipe->cs_hw_prog.local_size[2];
               dp.subgroup_id_shift = util_logbase2(dp.subgroup_size);
               uint32_t dp_vals[16] = {};
               memcpy(dp_vals, &dp, sizeof(dp));
               uint32_t rem_buf[3 + 12];
               unsigned rndw = tu_a5xx_hw_emit_cs_consts(
                  rem_buf, dp_off + 4u, dp_dwords - 4u, dp_vals + 4);
               tu_a5xx_emit_dwords(&cmd->cs, rem_buf, rndw);
            }
         } else {
            struct ir3_driver_params_cs dp = {};
            dp.num_work_groups_x = groupCountX;
            dp.num_work_groups_y = groupCountY;
            dp.num_work_groups_z = groupCountZ;
            dp.work_dim = 3;
            dp.base_group_x = baseGroupX;
            dp.base_group_y = baseGroupY;
            dp.base_group_z = baseGroupZ;
            dp.subgroup_size = pipe->cs_variant->info.subgroup_size;
            dp.local_group_size_x = pipe->cs_hw_prog.local_size[0];
            dp.local_group_size_y = pipe->cs_hw_prog.local_size[1];
            dp.local_group_size_z = pipe->cs_hw_prog.local_size[2];
            dp.subgroup_id_shift = util_logbase2(dp.subgroup_size);
            uint32_t dp_dwords = ALIGN_POT(const_state->num_driver_params, 4u);
            uint32_t dp_buf[3 + 16];
            uint32_t dp_vals[16] = {};
            memcpy(dp_vals, &dp, MIN2(sizeof(dp), (size_t)dp_dwords * 4u));
            unsigned dndw = tu_a5xx_hw_emit_cs_consts(
               dp_buf, dp_off, dp_dwords, dp_vals);
            tu_a5xx_emit_dwords(&cmd->cs, dp_buf, dndw);
         }
      }
   }

   /* Upload immediate constants (c0..) via CP_LOAD_STATE4 (full 16-dword bank) */
   {
      const struct ir3_shader_variant *v = pipe->cs_variant;
      const struct ir3_const_state *const_state = ir3_const_state(v);
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         uint32_t base_reg = base * 4;
         uint32_t sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 16);
         for (uint32_t off = 0; off < sz_dw; off += 64u) {
            uint32_t chunk = MIN2(sz_dw - off, 64u);
            uint32_t padded[64] = {};
            if (off < v->imm_state.count) {
               uint32_t copy_dw = MIN2(v->imm_state.count - off, chunk);
               memcpy(padded, v->imm_state.values + off, copy_dw * sizeof(uint32_t));
            }
            uint32_t const_buf[3 + 64];
            unsigned cndw = tu_a5xx_hw_emit_cs_consts(
               const_buf, base_reg + off, chunk, padded);
            tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
         }
      }
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDispatchBase(VkCommandBuffer commandBuffer,
                        uint32_t baseGroupX,
                        uint32_t baseGroupY,
                        uint32_t baseGroupZ,
                        uint32_t groupCountX,
                        uint32_t groupCountY,
                        uint32_t groupCountZ)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->compute_pipeline)
      return;
   if (groupCountX == 0 || groupCountY == 0 || groupCountZ == 0)
      return;

   struct tu_a5xx_pipeline *pipe = st->compute_pipeline;
   uint32_t tmp[64];
   tu_a5xx_emit_cs_common(cmd, st, pipe, baseGroupX, baseGroupY, baseGroupZ,
                          groupCountX, groupCountY, groupCountZ, false, 0);

   unsigned ndw = tu_a5xx_hw_emit_cs_dispatch(
      tmp, pipe->cs_hw_prog.local_size, groupCountX, groupCountY, groupCountZ);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDispatch(VkCommandBuffer commandBuffer,
                    uint32_t groupCountX,
                    uint32_t groupCountY,
                    uint32_t groupCountZ)
{
   tu_a5xx_CmdDispatchBase(commandBuffer, 0, 0, 0,
                           groupCountX, groupCountY, groupCountZ);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDispatchIndirect(VkCommandBuffer commandBuffer,
                            VkBuffer buffer,
                            VkDeviceSize offset)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, buf, buffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->compute_pipeline || !buf)
      return;

   struct tu_a5xx_pipeline *pipe = st->compute_pipeline;
   uint64_t indirect_iova = buf->vk.device_address + offset;
   uint32_t tmp[64];
   tu_a5xx_emit_cs_common(cmd, st, pipe, 0, 0, 0, 0, 0, 0, true, indirect_iova);

   unsigned ndw = tu_a5xx_hw_emit_cs_dispatch_indirect(
      tmp, pipe->cs_hw_prog.local_size, indirect_iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

/* -------------------------------------------------------------------------
 * Minimal linear images, views, renderpasses, framebuffers & graphics draw
 * ------------------------------------------------------------------------- */

static uint32_t
tu_a5xx_vk_format_cpp(VkFormat fmt)
{
   enum pipe_format pf = vk_format_to_pipe_format(fmt);
   if (pf != PIPE_FORMAT_NONE) {
      uint32_t bs = util_format_get_blocksize(pf);
      if (bs)
         return bs;
   }
   switch (fmt) {
   case VK_FORMAT_R8_UNORM:
   case VK_FORMAT_R8_SNORM:
   case VK_FORMAT_R8_UINT:
   case VK_FORMAT_R8_SINT:
   case VK_FORMAT_R8_SRGB:
   case VK_FORMAT_S8_UINT:
      return 1;
   case VK_FORMAT_R4G4B4A4_UNORM_PACK16:
   case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
   case VK_FORMAT_R5G6B5_UNORM_PACK16:
   case VK_FORMAT_B5G6R5_UNORM_PACK16:
   case VK_FORMAT_R5G5B5A1_UNORM_PACK16:
   case VK_FORMAT_B5G5R5A1_UNORM_PACK16:
   case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
   case VK_FORMAT_A4R4G4B4_UNORM_PACK16:
   case VK_FORMAT_A4B4G4R4_UNORM_PACK16:
   case VK_FORMAT_R8G8_UNORM:
   case VK_FORMAT_R8G8_SNORM:
   case VK_FORMAT_R8G8_UINT:
   case VK_FORMAT_R8G8_SINT:
   case VK_FORMAT_R8G8_SRGB:
   case VK_FORMAT_R16_UNORM:
   case VK_FORMAT_R16_SNORM:
   case VK_FORMAT_R16_UINT:
   case VK_FORMAT_R16_SINT:
   case VK_FORMAT_R16_SFLOAT:
   case VK_FORMAT_D16_UNORM:
      return 2;
   case VK_FORMAT_R16G16B16A16_UNORM:
   case VK_FORMAT_R16G16B16A16_SNORM:
   case VK_FORMAT_R16G16B16A16_UINT:
   case VK_FORMAT_R16G16B16A16_SINT:
   case VK_FORMAT_R16G16B16A16_SFLOAT:
   case VK_FORMAT_R32G32_UINT:
   case VK_FORMAT_R32G32_SINT:
   case VK_FORMAT_R32G32_SFLOAT:
      return 8;
   case VK_FORMAT_R32G32B32A32_UINT:
   case VK_FORMAT_R32G32B32A32_SINT:
   case VK_FORMAT_R32G32B32A32_SFLOAT:
      return 16;
   default:
      return 4;
   }
}

static void
tu_a5xx_image_init_layout(struct tu_a5xx_image *img,
                          const VkImageCreateInfo *pCreateInfo)
{
   img->format = pCreateInfo->format;
   const VkExternalMemoryImageCreateInfo *ext_mem =
      vk_find_struct_const(pCreateInfo->pNext, EXTERNAL_MEMORY_IMAGE_CREATE_INFO);
   img->external_handle_types = ext_mem ? ext_mem->handleTypes : 0;
   img->width = pCreateInfo->extent.width;
   img->height = pCreateInfo->extent.height;
   img->depth = pCreateInfo->extent.depth ? pCreateInfo->extent.depth : 1u;
   img->array_layers = pCreateInfo->arrayLayers ? pCreateInfo->arrayLayers : 1u;
   img->samples = pCreateInfo->samples ? (uint32_t)pCreateInfo->samples : 1u;
   img->is_3d = (pCreateInfo->imageType == VK_IMAGE_TYPE_3D);
   enum pipe_format pf = vk_format_to_pipe_format(img->format);
   if (pf != PIPE_FORMAT_NONE) {
      img->block_w = util_format_get_blockwidth(pf);
      img->block_h = util_format_get_blockheight(pf);
      img->cpp = util_format_get_blocksize(pf);
   } else {
      img->block_w = 1u;
      img->block_h = 1u;
      img->cpp = tu_a5xx_vk_format_cpp(img->format);
   }
   if (!img->block_w) img->block_w = 1u;
   if (!img->block_h) img->block_h = 1u;
   if (!img->cpp) img->cpp = tu_a5xx_vk_format_cpp(img->format);
   if (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT)
      img->cpp = 4u;
   bool is_compressed = (img->block_w > 1u || img->block_h > 1u);
   uint32_t eff_cpp = img->cpp * (img->samples > 1u ? img->samples : 1u);
   img->is_depth = (tu_a5xx_hw_vk_to_depth_fmt((uint32_t)img->format) != 0) ||
                   (img->format == VK_FORMAT_S8_UINT);
   img->has_separate_stencil = (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                                img->format == VK_FORMAT_S8_UINT);
   img->mip_levels = pCreateInfo->mipLevels ? pCreateInfo->mipLevels : 1u;
   if (img->mip_levels > 16u)
      img->mip_levels = 16u;
   if ((img->mip_levels > 1u || img->array_layers > 1u || img->is_3d || is_compressed) &&
       (!img->is_depth || img->mip_levels > 1u || img->array_layers > 1u)) {
      uint32_t cpp_shift = eff_cpp ? (uint32_t)(ffs(eff_cpp) - 1) : 0u;
      uint32_t pa_bytes = 64u << cpp_shift;
      if (img->is_depth)
         pa_bytes = (eff_cpp == 1u) ? 128u : MAX2(pa_bytes, 256u);
      img->pitch_align = (uint32_t)(ffs(pa_bytes) - 7);
      uint32_t nbx0 = DIV_ROUND_UP(img->width, img->block_w);
      uint32_t pitch0 = ALIGN_POT(nbx0 * eff_cpp, pa_bytes);
      uint64_t running = 0;
      for (uint32_t l = 0; l < img->mip_levels; l++) {
         uint32_t lw = MAX2(1u, img->width >> l);
         uint32_t nbx = DIV_ROUND_UP(lw, img->block_w);
         uint32_t lp = is_compressed ? ALIGN_POT(nbx * eff_cpp, pa_bytes)
                                     : ALIGN_POT(MAX2(1u, pitch0 >> l), pa_bytes);
         uint32_t lh = MAX2(1u, img->height >> l);
         uint32_t nby = DIV_ROUND_UP(lh, img->block_h);
         uint32_t ld = img->is_3d ? MAX2(1u, img->depth >> l) : 1u;
         if (l == img->mip_levels - 1u)
            nby = ALIGN_POT(nby, 32u);
         else if (img->is_depth)
            nby = ALIGN_POT(nby, eff_cpp == 1u ? 32u : 16u);
         img->mip_offset[l] = running;
         img->mip_pitch[l] = lp;
         uint64_t slice_sz;
         if (img->is_3d) {
            if (l <= 1u || img->mip_slice_size[l - 1u] > 0xf000u)
               slice_sz = ALIGN_POT((uint64_t)nby * lp, 4096ULL);
            else
               slice_sz = img->mip_slice_size[l - 1u];
         } else {
            slice_sz = (uint64_t)nby * lp;
         }
         img->mip_slice_size[l] = (uint32_t)slice_sz;
         running += slice_sz * ld;
      }
      img->pitch = img->mip_pitch[0];
      if (img->is_3d) {
         img->layer_size = running;
         img->size = running;
      } else {
         img->layer_size = ALIGN_POT(running, 4096ULL);
         img->size = img->layer_size * img->array_layers;
      }
   } else {
      uint32_t cpp_shift = eff_cpp ? (uint32_t)(ffs(eff_cpp) - 1) : 0u;
      uint32_t pitch_align = 64u;
      if (img->is_depth) {
         pitch_align = (eff_cpp < 4u) ? (128u << cpp_shift) : (64u << cpp_shift);
      }
      img->pitch_align = (pitch_align >= 128u) ? (uint32_t)(ffs(pitch_align) - 7) : 0u;
      img->pitch = ALIGN_POT(img->width * eff_cpp, pitch_align);
      uint32_t h_align = ALIGN_POT(img->height, 32u);
      img->size = (uint64_t)img->pitch * h_align;
      img->layer_size = ALIGN_POT(img->size, 4096u);
      img->mip_offset[0] = 0;
      img->mip_pitch[0] = img->pitch;
      img->mip_slice_size[0] = img->size;
   }
   img->is_bgra = (img->format == VK_FORMAT_B8G8R8A8_UNORM ||
                   img->format == VK_FORMAT_B8G8R8A8_SRGB ||
                   img->format == VK_FORMAT_B8G8R8A8_SNORM);
   img->is_snorm = vk_format_is_snorm(img->format);
   if (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
      img->stencil_offset = ALIGN_POT(img->size, 4096u);
      uint32_t s_samp = img->samples > 1u ? img->samples : 1u;
      if (img->mip_levels > 1u || img->array_layers > 1u) {
         uint32_t pa_bytes = (s_samp == 1u) ? 128u : 256u;
         uint32_t pitch0 = ALIGN_POT(img->width * s_samp, pa_bytes);
         uint64_t running = 0;
         img->stencil_pitch_align = 0;
         for (uint32_t l = 0; l < img->mip_levels; l++) {
            uint32_t lp = ALIGN_POT(MAX2(1u, pitch0 >> l), pa_bytes);
            uint32_t lh = ALIGN_POT(MAX2(1u, img->height >> l), (s_samp == 1u) ? 32u : 16u);
            if (l == img->mip_levels - 1u)
               lh = ALIGN_POT(lh, 32u);
            img->stencil_mip_offset[l] = running;
            img->stencil_mip_pitch[l] = lp;
            running += lh * lp;
         }
         img->stencil_pitch = img->stencil_mip_pitch[0];
         img->stencil_layer_size = ALIGN_POT(running, 4096u);
         img->stencil_size = img->stencil_layer_size * img->array_layers;
      } else {
         img->stencil_pitch_align = 0;
         img->stencil_pitch = ALIGN_POT(img->width * s_samp, (s_samp == 1u) ? 128u : 256u);
         img->stencil_size = img->stencil_pitch * ALIGN_POT(img->height, 32u);
         img->stencil_layer_size = ALIGN_POT(img->stencil_size, 4096u);
         img->stencil_mip_offset[0] = 0;
         img->stencil_mip_pitch[0] = img->stencil_pitch;
      }
      img->size = img->stencil_offset + img->stencil_size;
   } else if (img->format == VK_FORMAT_S8_UINT) {
      img->stencil_offset = 0;
      img->stencil_pitch = img->pitch;
      img->stencil_size = img->layer_size;
      img->stencil_layer_size = img->layer_size;
      img->stencil_pitch_align = img->pitch_align;
      for (uint32_t l = 0; l < img->mip_levels; l++) {
         img->stencil_mip_offset[l] = img->mip_offset[l];
         img->stencil_mip_pitch[l] = img->mip_pitch[l];
      }
   }
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateImage(VkDevice _device,
                    const VkImageCreateInfo *pCreateInfo,
                    const VkAllocationCallbacks *pAllocator,
                    VkImage *pImage)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_image *img =
      (struct tu_a5xx_image *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*img), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!img)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &img->base, VK_OBJECT_TYPE_IMAGE);
   tu_a5xx_image_init_layout(img, pCreateInfo);
   *pImage = tu_a5xx_image_to_handle(img);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyImage(VkDevice _device, VkImage _image,
                     const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
   if (!img)
      return;
   vk_object_base_finish(&img->base);
   vk_free2(&device->vk.alloc, pAllocator, img);
}

static void
tu_a5xx_fill_image_memory_requirements(const struct tu_a5xx_image *img,
                                       VkMemoryRequirements *pMemoryRequirements)
{
   pMemoryRequirements->size = ALIGN_POT(img->size, 4096ULL);
   pMemoryRequirements->alignment = 4096u;
   pMemoryRequirements->memoryTypeBits = 1;
}

static void
tu_a5xx_fill_image_memory_requirements2(const struct tu_a5xx_image *img,
                                        VkMemoryRequirements2 *pMemoryRequirements)
{
   tu_a5xx_fill_image_memory_requirements(img, &pMemoryRequirements->memoryRequirements);
   vk_foreach_struct(sType, ext, pMemoryRequirements->pNext) {
      if (sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS) {
         VkMemoryDedicatedRequirements *req =
            static_cast<VkMemoryDedicatedRequirements *>(ext);
         req->requiresDedicatedAllocation = img->external_handle_types != 0;
         req->prefersDedicatedAllocation = req->requiresDedicatedAllocation;
      }
   }
}

static void
tu_a5xx_fill_image_subresource_layout(const struct tu_a5xx_image *img,
                                      const VkImageSubresource *pSubresource,
                                      VkSubresourceLayout *pLayout)
{
   memset(pLayout, 0, sizeof(*pLayout));
   uint32_t lvl = pSubresource ? MIN2(pSubresource->mipLevel, img->mip_levels - 1u) : 0u;
   uint32_t layer = pSubresource ? pSubresource->arrayLayer : 0u;
   if (pSubresource && (pSubresource->aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) &&
       img->has_separate_stencil) {
      pLayout->offset = (uint64_t)img->stencil_offset + img->stencil_mip_offset[lvl] +
                        (uint64_t)layer * img->stencil_layer_size;
      pLayout->size = img->stencil_layer_size ? img->stencil_layer_size : img->stencil_size;
      pLayout->rowPitch = img->stencil_pitch;
      pLayout->arrayPitch = img->stencil_layer_size;
      pLayout->depthPitch = img->stencil_layer_size;
      return;
   }
   uint32_t pitch = img->mip_pitch[lvl] ? img->mip_pitch[lvl] : img->pitch;
   uint64_t slice_sz = img->mip_slice_size[lvl] ? img->mip_slice_size[lvl] : img->size;
   uint64_t layer_sz = img->layer_size ? img->layer_size : img->size;
   pLayout->offset = (uint64_t)img->mip_offset[lvl] + (uint64_t)layer * layer_sz;
   pLayout->rowPitch = pitch;
   pLayout->arrayPitch = layer_sz;
   pLayout->depthPitch = img->is_3d ? slice_sz : layer_sz;
   if (img->is_3d) {
      uint32_t md = MAX2(1u, img->depth >> lvl);
      pLayout->size = slice_sz * md;
   } else if (img->mip_levels > 1u) {
      pLayout->size = slice_sz;
   } else {
      pLayout->size = layer_sz;
   }
   if (pLayout->offset + pLayout->size > img->size)
      pLayout->size = (pLayout->offset < img->size) ? (img->size - pLayout->offset) : 0u;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageMemoryRequirements(VkDevice _device, VkImage _image,
                                   VkMemoryRequirements *pMemoryRequirements)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
   tu_a5xx_fill_image_memory_requirements(img, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageSubresourceLayout(VkDevice _device,
                                  VkImage _image,
                                  const VkImageSubresource *pSubresource,
                                  VkSubresourceLayout *pLayout)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
   tu_a5xx_fill_image_subresource_layout(img, pSubresource, pLayout);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageSubresourceLayout2(VkDevice _device,
                                   VkImage _image,
                                   const VkImageSubresource2 *pSubresource,
                                   VkSubresourceLayout2 *pLayout)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
   tu_a5xx_fill_image_subresource_layout(img, &pSubresource->imageSubresource,
                                         &pLayout->subresourceLayout);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetDeviceImageSubresourceLayout(VkDevice _device,
                                        const VkDeviceImageSubresourceInfo *pInfo,
                                        VkSubresourceLayout2 *pLayout)
{
   struct tu_a5xx_image img = {};
   tu_a5xx_image_init_layout(&img, pInfo->pCreateInfo);
   tu_a5xx_fill_image_subresource_layout(&img, &pInfo->pSubresource->imageSubresource,
                                         &pLayout->subresourceLayout);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_BindImageMemory(VkDevice _device, VkImage _image,
                        VkDeviceMemory _memory, VkDeviceSize memoryOffset)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
   VK_FROM_HANDLE(tu_device_memory, mem, _memory);
   img->iova = mem->bo->iova + memoryOffset;
   if (img->has_separate_stencil)
      img->stencil_iova = img->iova + img->stencil_offset;
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageMemoryRequirements2(VkDevice _device,
                                    const VkImageMemoryRequirementsInfo2 *pInfo,
                                    VkMemoryRequirements2 *pMemoryRequirements)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, pInfo->image);
   tu_a5xx_fill_image_memory_requirements2(img, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetDeviceImageMemoryRequirements(VkDevice _device,
                                         const VkDeviceImageMemoryRequirements *pInfo,
                                         VkMemoryRequirements2 *pMemoryRequirements)
{
   struct tu_a5xx_image img = {};
   tu_a5xx_image_init_layout(&img, pInfo->pCreateInfo);
   tu_a5xx_fill_image_memory_requirements2(&img, pMemoryRequirements);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageSparseMemoryRequirements(VkDevice _device, VkImage _image,
                                         uint32_t *pSparseMemoryRequirementCount,
                                         VkSparseImageMemoryRequirements *pSparseMemoryRequirements)
{
   *pSparseMemoryRequirementCount = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageSparseMemoryRequirements2(VkDevice _device,
                                          const VkImageSparseMemoryRequirementsInfo2 *pInfo,
                                          uint32_t *pSparseMemoryRequirementCount,
                                          VkSparseImageMemoryRequirements2 *pSparseMemoryRequirements)
{
   *pSparseMemoryRequirementCount = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetDeviceImageSparseMemoryRequirements(VkDevice _device,
                                               const VkDeviceImageMemoryRequirements *pInfo,
                                               uint32_t *pSparseMemoryRequirementCount,
                                               VkSparseImageMemoryRequirements2 *pSparseMemoryRequirements)
{
   *pSparseMemoryRequirementCount = 0;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_BindImageMemory2(VkDevice _device,
                         uint32_t bindInfoCount,
                         const VkBindImageMemoryInfo *pBindInfos)
{
   for (uint32_t i = 0; i < bindInfoCount; i++) {
      tu_a5xx_BindImageMemory(_device, pBindInfos[i].image,
                              pBindInfos[i].memory, pBindInfos[i].memoryOffset);
   }
   return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateBufferView(VkDevice _device,
                         const VkBufferViewCreateInfo *pCreateInfo,
                         const VkAllocationCallbacks *pAllocator,
                         VkBufferView *pView)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_buffer, buf, pCreateInfo->buffer);
   struct tu_a5xx_buffer_view *bv = static_cast<struct tu_a5xx_buffer_view *>(
      vk_buffer_view_create(&device->vk, pCreateInfo, pAllocator, sizeof(*bv)));
   if (!bv)
      return vk_error(device, VK_ERROR_OUT_OF_HOST_MEMORY);
   uint32_t cpp = tu_a5xx_vk_format_cpp(pCreateInfo->format);
   if (!cpp) cpp = 4u;
   uint64_t range = pCreateInfo->range == VK_WHOLE_SIZE
      ? (buf->vk.size - pCreateInfo->offset) : pCreateInfo->range;
   uint32_t width = (uint32_t)(range / cpp);
   bv->fake_img.format = pCreateInfo->format;
   bv->fake_img.width = width;
   bv->fake_img.height = 0u;
   bv->fake_img.depth = 0u;
   bv->fake_img.array_layers = 1u;
   bv->fake_img.mip_levels = 1u;
   bv->fake_img.samples = 1u;
   bv->fake_img.cpp = cpp;
   bv->fake_img.block_w = 1u;
   bv->fake_img.block_h = 1u;
   bv->fake_img.pitch = ALIGN_POT(width * cpp, 64u);
   bv->fake_img.mip_pitch[0] = bv->fake_img.pitch;
   bv->fake_img.size = (uint32_t)ALIGN_POT(range, 64u);
   bv->fake_img.layer_size = bv->fake_img.size;
   bv->fake_img.mip_slice_size[0] = bv->fake_img.size;
   bv->fake_img.iova = buf->vk.device_address + pCreateInfo->offset;
   bv->fake_view.image = &bv->fake_img;
   bv->fake_view.format = pCreateInfo->format;
   bv->fake_view.view_type = VK_IMAGE_VIEW_TYPE_1D;
   bv->fake_view.components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                                VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY };
   bv->fake_view.aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT;
   bv->fake_view.base_mip_level = 0u;
   bv->fake_view.level_count = 1u;
   bv->fake_view.base_array_layer = 0u;
   bv->fake_view.layer_count = 1u;
   *pView = tu_buffer_view_to_handle((struct tu_buffer_view *)bv);
   return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateImageView(VkDevice _device,
                        const VkImageViewCreateInfo *pCreateInfo,
                        const VkAllocationCallbacks *pAllocator,
                        VkImageView *pView)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_image, img, pCreateInfo->image);
   struct tu_a5xx_image_view *view =
      (struct tu_a5xx_image_view *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*view), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!view)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &view->base, VK_OBJECT_TYPE_IMAGE_VIEW);
   view->image = img;
   view->format = pCreateInfo->format ? pCreateInfo->format : img->format;
   view->view_type = pCreateInfo->viewType;
   view->components = pCreateInfo->components;
   view->aspect_mask = pCreateInfo->subresourceRange.aspectMask;
   uint32_t base = pCreateInfo->subresourceRange.baseMipLevel;
   if (base >= img->mip_levels)
      base = 0;
   uint32_t cnt = pCreateInfo->subresourceRange.levelCount;
   if (cnt == VK_REMAINING_MIP_LEVELS || base + cnt > img->mip_levels)
      cnt = img->mip_levels - base;
   view->base_mip_level = base;
   view->level_count = cnt ? cnt : 1u;
   uint32_t max_layers = img->is_3d ? MAX2(1u, img->depth >> base) : img->array_layers;
   uint32_t bl = pCreateInfo->subresourceRange.baseArrayLayer;
   if (bl >= max_layers)
      bl = 0;
   uint32_t lc = pCreateInfo->subresourceRange.layerCount;
   if (lc == VK_REMAINING_ARRAY_LAYERS || bl + lc > max_layers)
      lc = max_layers - bl;
   view->base_array_layer = bl;
   view->layer_count = lc ? lc : 1u;
   *pView = tu_a5xx_image_view_to_handle(view);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyImageView(VkDevice _device, VkImageView _view,
                         const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_image_view, view, _view);
   if (!view)
      return;
   vk_object_base_finish(&view->base);
   vk_free2(&device->vk.alloc, pAllocator, view);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateRenderPass(VkDevice _device,
                         const VkRenderPassCreateInfo *pCreateInfo,
                         const VkAllocationCallbacks *pAllocator,
                         VkRenderPass *pRenderPass)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_render_pass *rp =
      (struct tu_a5xx_render_pass *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*rp), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!rp)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &rp->base, VK_OBJECT_TYPE_RENDER_PASS);
   rp->attachment_count = pCreateInfo->attachmentCount;
   rp->subpass_count = pCreateInfo->subpassCount;
   if (rp->attachment_count) {
      rp->formats = (VkFormat *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(VkFormat), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      rp->load_ops = (VkAttachmentLoadOp *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(VkAttachmentLoadOp), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      rp->stencil_load_ops = (VkAttachmentLoadOp *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(VkAttachmentLoadOp), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      rp->att_view_masks = (uint32_t *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(uint32_t), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      if (!rp->formats || !rp->load_ops || !rp->stencil_load_ops || !rp->att_view_masks) {
         vk_free2(&device->vk.alloc, pAllocator, rp->formats);
         vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->att_view_masks);
         vk_object_base_finish(&rp->base);
         vk_free2(&device->vk.alloc, pAllocator, rp);
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      }
   }
   if (rp->subpass_count) {
      rp->subpasses = (decltype(rp->subpasses))vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->subpass_count * sizeof(*rp->subpasses), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      if (!rp->subpasses) {
         vk_free2(&device->vk.alloc, pAllocator, rp->formats);
         vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->att_view_masks);
         vk_object_base_finish(&rp->base);
         vk_free2(&device->vk.alloc, pAllocator, rp);
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      }
   }
   for (uint32_t i = 0; i < rp->attachment_count; i++) {
      rp->formats[i] = pCreateInfo->pAttachments[i].format;
      rp->load_ops[i] = pCreateInfo->pAttachments[i].loadOp;
      rp->stencil_load_ops[i] = pCreateInfo->pAttachments[i].stencilLoadOp;
   }
   bool used_stack[64] = {};
   bool *used = used_stack;
   if (rp->attachment_count > 64u) {
      used = (bool *)vk_zalloc2(&device->vk.alloc, pAllocator,
                                rp->attachment_count * sizeof(bool), 8,
                                VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   }
   const VkRenderPassMultiviewCreateInfo *mv_info =
      vk_find_struct_const(pCreateInfo->pNext, RENDER_PASS_MULTIVIEW_CREATE_INFO);
   for (uint32_t s = 0; s < rp->subpass_count; s++) {
      const VkSubpassDescription *sp = &pCreateInfo->pSubpasses[s];
      uint32_t vmask = (mv_info && s < mv_info->subpassCount && mv_info->pViewMasks)
         ? mv_info->pViewMasks[s] : 0u;
      rp->subpasses[s].view_mask = vmask;
      rp->all_view_mask |= vmask;
      uint32_t cc = MIN2(sp->colorAttachmentCount, 8u);
      rp->subpasses[s].color_count = cc;
      for (uint32_t c = 0; c < cc; c++) {
         uint32_t a = sp->pColorAttachments[c].attachment;
         rp->subpasses[s].color_att[c] =
            (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count) ? (int32_t)a : -1;
         if (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count) {
            if (used) used[a] = true;
            rp->att_view_masks[a] |= vmask;
         }
         uint32_t ra = sp->pResolveAttachments ? sp->pResolveAttachments[c].attachment : VK_ATTACHMENT_UNUSED;
         rp->subpasses[s].resolve_att[c] =
            (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count) ? (int32_t)ra : -1;
         if (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count) {
            if (used) used[ra] = true;
            rp->att_view_masks[ra] |= vmask;
         }
      }
      if (sp->inputAttachmentCount > 0) {
         rp->has_input_att = true;
         for (uint32_t k = 0; k < sp->inputAttachmentCount; k++) {
            uint32_t ia = sp->pInputAttachments[k].attachment;
            if (ia != VK_ATTACHMENT_UNUSED && ia < rp->attachment_count) {
               if (used) used[ia] = true;
               rp->att_view_masks[ia] |= vmask;
            }
         }
      }
      for (uint32_t k = 0; k < sp->preserveAttachmentCount; k++) {
         uint32_t pa = sp->pPreserveAttachments[k];
         if (pa != VK_ATTACHMENT_UNUSED && pa < rp->attachment_count) {
            if (used) used[pa] = true;
            rp->att_view_masks[pa] |= vmask;
         }
      }
      if (sp->pDepthStencilAttachment &&
          sp->pDepthStencilAttachment->attachment != VK_ATTACHMENT_UNUSED &&
          sp->pDepthStencilAttachment->attachment < rp->attachment_count) {
         uint32_t da = sp->pDepthStencilAttachment->attachment;
         rp->subpasses[s].depth_att = (int32_t)da;
         if (used) used[da] = true;
         rp->att_view_masks[da] |= vmask;
      } else {
         rp->subpasses[s].depth_att = -1;
      }
      rp->subpasses[s].depth_resolve_att = -1;
   }
   if (used) {
      for (uint32_t i = 0; i < rp->attachment_count; i++) {
         if (!used[i]) {
            rp->load_ops[i] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            rp->stencil_load_ops[i] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
         }
      }
      if (used != used_stack)
         vk_free2(&device->vk.alloc, pAllocator, used);
   }
   for (uint32_t d = 0; d < pCreateInfo->dependencyCount; d++) {
      if (pCreateInfo->pDependencies[d].srcSubpass == pCreateInfo->pDependencies[d].dstSubpass)
         rp->has_self_dep = true;
   }
   *pRenderPass = tu_a5xx_render_pass_to_handle(rp);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyRenderPass(VkDevice _device, VkRenderPass _rp,
                          const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_render_pass, rp, _rp);
   if (!rp)
      return;
   vk_free2(&device->vk.alloc, pAllocator, rp->formats);
   vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
   vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
   vk_free2(&device->vk.alloc, pAllocator, rp->att_view_masks);
   vk_free2(&device->vk.alloc, pAllocator, rp->subpasses);
   vk_object_base_finish(&rp->base);
   vk_free2(&device->vk.alloc, pAllocator, rp);
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateFramebuffer(VkDevice _device,
                          const VkFramebufferCreateInfo *pCreateInfo,
                          const VkAllocationCallbacks *pAllocator,
                          VkFramebuffer *pFramebuffer)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   size_t fb_sz = sizeof(struct tu_a5xx_framebuffer) +
                  pCreateInfo->attachmentCount * sizeof(struct tu_a5xx_image_view *);
   struct tu_a5xx_framebuffer *fb =
      (struct tu_a5xx_framebuffer *)vk_zalloc2(
         &device->vk.alloc, pAllocator, fb_sz, 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!fb)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &fb->base, VK_OBJECT_TYPE_FRAMEBUFFER);
   fb->width = pCreateInfo->width;
   fb->height = pCreateInfo->height;
   fb->layers = pCreateInfo->layers ? pCreateInfo->layers : 1u;
   fb->attachment_count = pCreateInfo->attachmentCount;
   if (!(pCreateInfo->flags & VK_FRAMEBUFFER_CREATE_IMAGELESS_BIT) &&
       pCreateInfo->pAttachments) {
      for (uint32_t i = 0; i < fb->attachment_count; i++) {
         VK_FROM_HANDLE(tu_a5xx_image_view, iv, pCreateInfo->pAttachments[i]);
         fb->attachments[i] = iv;
      }
   }
   *pFramebuffer = tu_a5xx_framebuffer_to_handle(fb);
   return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_DestroyFramebuffer(VkDevice _device, VkFramebuffer _fb,
                           const VkAllocationCallbacks *pAllocator)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   VK_FROM_HANDLE(tu_a5xx_framebuffer, fb, _fb);
   if (!fb)
      return;
   vk_object_base_finish(&fb->base);
   vk_free2(&device->vk.alloc, pAllocator, fb);
}

static VkResult
tu_a5xx_CreateGraphicsPipelines_locked(VkDevice _device,
                                VkPipelineCache pipelineCache,
                                uint32_t count,
                                const VkGraphicsPipelineCreateInfo *pCreateInfos,
                                const VkAllocationCallbacks *pAllocator,
                                VkPipeline *pPipelines)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   const nir_shader_compiler_options *nir_options =
      ir3_get_compiler_options(device->compiler);
   struct spirv_to_nir_options spirv_opts = {};
   spirv_opts.environment = NIR_SPIRV_VULKAN;
   spirv_opts.ubo_addr_format = nir_address_format_32bit_index_offset;
   spirv_opts.ssbo_addr_format = nir_address_format_32bit_index_offset;
   spirv_opts.phys_ssbo_addr_format = nir_address_format_64bit_global;
   spirv_opts.global_addr_format = nir_address_format_64bit_global;
   spirv_opts.shared_addr_format = nir_address_format_32bit_offset;

   VkResult final_res = VK_SUCCESS;
   for (uint32_t i = 0; i < count; i++)
      pPipelines[i] = VK_NULL_HANDLE;
   for (uint32_t i = 0; i < count; i++) {
      const VkGraphicsPipelineCreateInfo *ci = &pCreateInfos[i];
      if (ci->flags & VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT) {
         final_res = VK_PIPELINE_COMPILE_REQUIRED;
         if (ci->flags & VK_PIPELINE_CREATE_EARLY_RETURN_ON_FAILURE_BIT)
            break;
         continue;
      }
      VK_FROM_HANDLE(tu_a5xx_pipeline_layout, layout, ci->layout);
      struct tu_a5xx_pipeline *pipe =
         (struct tu_a5xx_pipeline *)vk_zalloc2(
            &device->vk.alloc, pAllocator, sizeof(*pipe), 8,
            VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      if (!pipe)
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      vk_object_base_init(&device->vk, &pipe->base, VK_OBJECT_TYPE_PIPELINE);
      pipe->is_compute = false;
      pipe->device = device;
      pipe->topology = ci->pInputAssemblyState
         ? (uint32_t)ci->pInputAssemblyState->topology
         : (uint32_t)VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
      pipe->gfx_hw_prog.primitive_restart = ci->pInputAssemblyState
         ? ci->pInputAssemblyState->primitiveRestartEnable
         : false;
      pipe->cull_mode = ci->pRasterizationState
         ? (uint32_t)ci->pRasterizationState->cullMode : 0u;
      pipe->depth_clamp_enable = ci->pRasterizationState
         ? ci->pRasterizationState->depthClampEnable : false;
      {
         const VkPipelineRasterizationDepthClipStateCreateInfoEXT *dc =
            ci->pRasterizationState
               ? vk_find_struct_const(ci->pRasterizationState->pNext,
                                      PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT)
               : NULL;
         pipe->has_explicit_depth_clip = (dc != NULL);
         pipe->depth_clip_enable = dc ? dc->depthClipEnable : !pipe->depth_clamp_enable;
      }
      pipe->rast_discard = ci->pRasterizationState &&
                           ci->pRasterizationState->rasterizerDiscardEnable;
      pipe->polygon_mode = ci->pRasterizationState
         ? (uint32_t)ci->pRasterizationState->polygonMode : 0u;
      pipe->front_cw = ci->pRasterizationState
         ? (ci->pRasterizationState->frontFace == VK_FRONT_FACE_CLOCKWISE) : false;
      pipe->line_width = ci->pRasterizationState
         ? ci->pRasterizationState->lineWidth : 1.0f;
      if (ci->pRasterizationState) {
         pipe->depth_bias_enable = ci->pRasterizationState->depthBiasEnable;
         pipe->depth_bias_constant = ci->pRasterizationState->depthBiasConstantFactor;
         pipe->depth_bias_clamp = ci->pRasterizationState->depthBiasClamp;
         pipe->depth_bias_slope = ci->pRasterizationState->depthBiasSlopeFactor;
      }
      if (ci->pDynamicState) {
         for (uint32_t d = 0; d < ci->pDynamicState->dynamicStateCount; d++) {
            switch (ci->pDynamicState->pDynamicStates[d]) {
            case VK_DYNAMIC_STATE_VIEWPORT:
            case VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT:
               pipe->dyn_mask |= TU_A5XX_DYN_VIEWPORT; break;
            case VK_DYNAMIC_STATE_SCISSOR:
            case VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT:
               pipe->dyn_mask |= TU_A5XX_DYN_SCISSOR; break;
            case VK_DYNAMIC_STATE_LINE_WIDTH:
               pipe->dyn_mask |= TU_A5XX_DYN_LINE_WIDTH; break;
            case VK_DYNAMIC_STATE_DEPTH_BIAS:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_BIAS; break;
            case VK_DYNAMIC_STATE_BLEND_CONSTANTS:
               pipe->dyn_mask |= TU_A5XX_DYN_BLEND_CONSTANTS; break;
            case VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK:
               pipe->dyn_mask |= TU_A5XX_DYN_STENCIL_COMPARE_MASK; break;
            case VK_DYNAMIC_STATE_STENCIL_WRITE_MASK:
               pipe->dyn_mask |= TU_A5XX_DYN_STENCIL_WRITE_MASK; break;
            case VK_DYNAMIC_STATE_STENCIL_REFERENCE:
               pipe->dyn_mask |= TU_A5XX_DYN_STENCIL_REFERENCE; break;
            case VK_DYNAMIC_STATE_CULL_MODE:
               pipe->dyn_mask |= TU_A5XX_DYN_CULL_MODE; break;
            case VK_DYNAMIC_STATE_FRONT_FACE:
               pipe->dyn_mask |= TU_A5XX_DYN_FRONT_FACE; break;
            case VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY:
               pipe->dyn_mask |= TU_A5XX_DYN_PRIMITIVE_TOPOLOGY; break;
            case VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE:
               pipe->dyn_mask |= TU_A5XX_DYN_VTX_STRIDE; break;
            case VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_TEST_ENABLE; break;
            case VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_WRITE_ENABLE; break;
            case VK_DYNAMIC_STATE_DEPTH_COMPARE_OP:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_COMPARE_OP; break;
            case VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE:
               pipe->dyn_mask |= TU_A5XX_DYN_STENCIL_TEST_ENABLE; break;
            case VK_DYNAMIC_STATE_STENCIL_OP:
               pipe->dyn_mask |= TU_A5XX_DYN_STENCIL_OP; break;
            case VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE:
               pipe->dyn_mask |= TU_A5XX_DYN_RAST_DISCARD; break;
            case VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_BIAS_ENABLE; break;
            case VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE:
               pipe->dyn_mask |= TU_A5XX_DYN_PRIMITIVE_RESTART; break;
            case VK_DYNAMIC_STATE_LOGIC_OP_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_LOGIC_OP; break;
            case VK_DYNAMIC_STATE_LOGIC_OP_ENABLE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_LOGIC_OP_ENABLE; break;
            case VK_DYNAMIC_STATE_DEPTH_CLAMP_ENABLE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_CLAMP_ENABLE; break;
            case VK_DYNAMIC_STATE_DEPTH_CLIP_ENABLE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_DEPTH_CLIP_ENABLE; break;
            case VK_DYNAMIC_STATE_POLYGON_MODE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_POLYGON_MODE; break;
            case VK_DYNAMIC_STATE_SAMPLE_MASK_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_SAMPLE_MASK; break;
            case VK_DYNAMIC_STATE_ALPHA_TO_COVERAGE_ENABLE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_ALPHA_TO_COVERAGE; break;
            case VK_DYNAMIC_STATE_ALPHA_TO_ONE_ENABLE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_ALPHA_TO_ONE; break;
            case VK_DYNAMIC_STATE_COLOR_BLEND_ENABLE_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_COLOR_BLEND_ENABLE; break;
            case VK_DYNAMIC_STATE_COLOR_BLEND_EQUATION_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_COLOR_BLEND_EQUATION; break;
            case VK_DYNAMIC_STATE_COLOR_WRITE_MASK_EXT:
               pipe->dyn_mask |= TU_A5XX_DYN_COLOR_WRITE_MASK; break;
            default:
               break;
            }
         }
      }
      bool rast_discard = !(pipe->dyn_mask & TU_A5XX_DYN_RAST_DISCARD) &&
                          ci->pRasterizationState &&
                          ci->pRasterizationState->rasterizerDiscardEnable;
      VK_FROM_HANDLE(tu_a5xx_render_pass, rp, ci->renderPass);
      bool has_color_att = false, has_depth_att = false;
      if (!rast_discard && rp && ci->subpass < rp->subpass_count) {
         const auto *sp = &rp->subpasses[ci->subpass];
         for (uint32_t c = 0; c < sp->color_count; c++)
            if (sp->color_att[c] >= 0) has_color_att = true;
         has_depth_att = (sp->depth_att >= 0);
      } else if (!rast_discard) {
         const VkPipelineRenderingCreateInfo *pri =
            vk_find_struct_const(ci->pNext, PIPELINE_RENDERING_CREATE_INFO);
         if (pri) {
            for (uint32_t c = 0; c < pri->colorAttachmentCount; c++) {
               if (pri->pColorAttachmentFormats &&
                   pri->pColorAttachmentFormats[c] != VK_FORMAT_UNDEFINED)
                  has_color_att = true;
            }
            has_depth_att = (pri->depthAttachmentFormat != VK_FORMAT_UNDEFINED ||
                             pri->stencilAttachmentFormat != VK_FORMAT_UNDEFINED);
         } else {
            has_color_att = true;
            has_depth_att = true;
         }
      }
      pipe->sample_mask = 0xffffu;
      pipe->samples = 1u;
      if (!rast_discard && ci->pMultisampleState) {
         pipe->alpha_to_coverage = ci->pMultisampleState->alphaToCoverageEnable;
         pipe->alpha_to_one = ci->pMultisampleState->alphaToOneEnable;
         pipe->samples = ci->pMultisampleState->rasterizationSamples
                            ? (uint32_t)ci->pMultisampleState->rasterizationSamples : 1u;
         if (ci->pMultisampleState->pSampleMask)
            pipe->sample_mask = ci->pMultisampleState->pSampleMask[0] & 0xffffu;
      }
      pipe->color_write_mask = 0xf;
      pipe->mrt_write_masks = 0xffffffffu;
      if (has_color_att && ci->pColorBlendState) {
         pipe->logic_op_enable = ci->pColorBlendState->logicOpEnable;
         pipe->logic_op = (uint32_t)ci->pColorBlendState->logicOp;
         memcpy(pipe->blend_constants, ci->pColorBlendState->blendConstants,
                sizeof(pipe->blend_constants));
         bool all_blend_att_dyn =
            (pipe->dyn_mask & TU_A5XX_DYN_COLOR_BLEND_ENABLE) &&
            (pipe->dyn_mask & TU_A5XX_DYN_COLOR_BLEND_EQUATION) &&
            (pipe->dyn_mask & TU_A5XX_DYN_COLOR_WRITE_MASK);
         if (!all_blend_att_dyn &&
             ci->pColorBlendState->attachmentCount > 0 &&
             ci->pColorBlendState->pAttachments) {
            const VkPipelineColorBlendAttachmentState *att =
               &ci->pColorBlendState->pAttachments[0];
            pipe->blend_enable = att->blendEnable;
            pipe->blend_src_c = (uint32_t)att->srcColorBlendFactor;
            pipe->blend_dst_c = (uint32_t)att->dstColorBlendFactor;
            pipe->blend_op_c = (uint32_t)att->colorBlendOp;
            pipe->blend_src_a = (uint32_t)att->srcAlphaBlendFactor;
            pipe->blend_dst_a = (uint32_t)att->dstAlphaBlendFactor;
            pipe->blend_op_a = (uint32_t)att->alphaBlendOp;
            pipe->color_write_mask = (uint32_t)att->colorWriteMask;
            pipe->mrt_write_masks = 0;
            pipe->mrt_blend_count = MIN2(ci->pColorBlendState->attachmentCount, 8u);
            for (uint32_t a = 0; a < pipe->mrt_blend_count; a++) {
               const VkPipelineColorBlendAttachmentState *ba =
                  &ci->pColorBlendState->pAttachments[a];
               pipe->mrt_write_masks |= ((uint32_t)ba->colorWriteMask & 0xfu) << (a * 4u);
               pipe->mrt_blends[a].enable = ba->blendEnable;
               pipe->mrt_blends[a].src_c = (uint32_t)ba->srcColorBlendFactor;
               pipe->mrt_blends[a].dst_c = (uint32_t)ba->dstColorBlendFactor;
               pipe->mrt_blends[a].op_c = (uint32_t)ba->colorBlendOp;
               pipe->mrt_blends[a].src_a = (uint32_t)ba->srcAlphaBlendFactor;
               pipe->mrt_blends[a].dst_a = (uint32_t)ba->dstAlphaBlendFactor;
               pipe->mrt_blends[a].op_a = (uint32_t)ba->alphaBlendOp;
            }
         }
      }
      if (has_depth_att && ci->pDepthStencilState) {
         pipe->depth_test_enable = ci->pDepthStencilState->depthTestEnable;
         pipe->depth_write_enable = ci->pDepthStencilState->depthWriteEnable;
         pipe->depth_compare_op = (uint32_t)ci->pDepthStencilState->depthCompareOp;
         pipe->stencil_test_enable = ci->pDepthStencilState->stencilTestEnable;
         const VkStencilOpState *sf = &ci->pDepthStencilState->front;
         pipe->stencil_front.fail_op = (uint32_t)sf->failOp;
         pipe->stencil_front.pass_op = (uint32_t)sf->passOp;
         pipe->stencil_front.depth_fail_op = (uint32_t)sf->depthFailOp;
         pipe->stencil_front.compare_op = (uint32_t)sf->compareOp;
         pipe->stencil_front.compare_mask = sf->compareMask;
         pipe->stencil_front.write_mask = sf->writeMask;
         pipe->stencil_front.reference = sf->reference;
         const VkStencilOpState *sb = &ci->pDepthStencilState->back;
         pipe->stencil_back.fail_op = (uint32_t)sb->failOp;
         pipe->stencil_back.pass_op = (uint32_t)sb->passOp;
         pipe->stencil_back.depth_fail_op = (uint32_t)sb->depthFailOp;
         pipe->stencil_back.compare_op = (uint32_t)sb->compareOp;
         pipe->stencil_back.compare_mask = sb->compareMask;
         pipe->stencil_back.write_mask = sb->writeMask;
         pipe->stencil_back.reference = sb->reference;
      }
      if (!rast_discard && ci->pViewportState) {
         if (!(pipe->dyn_mask & TU_A5XX_DYN_VIEWPORT) &&
             ci->pViewportState->viewportCount > 0 &&
             ci->pViewportState->pViewports) {
            pipe->has_static_vp = true;
            pipe->static_vp = ci->pViewportState->pViewports[0];
         }
         if (!(pipe->dyn_mask & TU_A5XX_DYN_SCISSOR) &&
             ci->pViewportState->scissorCount > 0 &&
             ci->pViewportState->pScissors) {
            pipe->has_static_sc = true;
            pipe->static_sc = ci->pViewportState->pScissors[0];
         }
      }
      if (ci->pVertexInputState) {
         pipe->vtx_binding_count =
            MIN2(ci->pVertexInputState->vertexBindingDescriptionCount,
                 TU_A5XX_MAX_VTX_BINDINGS);
         for (uint32_t b = 0; b < pipe->vtx_binding_count; b++) {
            const VkVertexInputBindingDescription *bd =
               &ci->pVertexInputState->pVertexBindingDescriptions[b];
            pipe->vtx_bindings[b].binding = bd->binding;
            pipe->vtx_bindings[b].stride = bd->stride;
            pipe->vtx_bindings[b].instanced =
               (bd->inputRate == VK_VERTEX_INPUT_RATE_INSTANCE);
         }
         pipe->vtx_attr_count =
            MIN2(ci->pVertexInputState->vertexAttributeDescriptionCount,
                 TU_A5XX_MAX_VTX_ATTRS);
         for (uint32_t a = 0; a < pipe->vtx_attr_count; a++) {
            const VkVertexInputAttributeDescription *ad =
               &ci->pVertexInputState->pVertexAttributeDescriptions[a];
            pipe->vtx_attrs[a].location = ad->location;
            pipe->vtx_attrs[a].binding = ad->binding;
            pipe->vtx_attrs[a].format = ad->format;
            pipe->vtx_attrs[a].offset = ad->offset;
            pipe->vtx_attrs[a].regid = (63u << 2);
            pipe->vtx_attrs[a].compmask = 0;
         }
      }

      bool has_gs = false;
      bool has_tcs = false;
      bool has_tes = false;
      for (uint32_t s = 0; s < ci->stageCount; s++) {
         if (ci->pStages[s].stage == VK_SHADER_STAGE_GEOMETRY_BIT)
            has_gs = true;
         if (ci->pStages[s].stage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT)
            has_tcs = true;
         if (ci->pStages[s].stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT)
            has_tes = true;
      }
      bool has_tess = has_tcs && has_tes;
      unsigned tess_mode = IR3_TESS_NONE;
      bool tess_lower_left = false;
      uint32_t tess_cp = (has_tess && ci->pTessellationState)
         ? ci->pTessellationState->patchControlPoints : 0u;
      if (has_tess && ci->pTessellationState) {
         const VkPipelineTessellationDomainOriginStateCreateInfo *do_info =
            vk_find_struct_const(ci->pTessellationState->pNext,
                                 PIPELINE_TESSELLATION_DOMAIN_ORIGIN_STATE_CREATE_INFO);
         if (do_info && do_info->domainOrigin == VK_TESSELLATION_DOMAIN_ORIGIN_LOWER_LEFT)
            tess_lower_left = true;
      }
      pipe->tess_patch_control_points = tess_cp;

      /* First pass: convert all stages to NIR so TES determines key.tessellation. */
      nir_shader *stage_nir[16] = {};
      for (uint32_t s = 0; s < ci->stageCount && s < 16u; s++) {
         const VkPipelineShaderStageCreateInfo *st = &ci->pStages[s];
         nir_shader *nir = NULL;
         VkResult res = vk_pipeline_shader_stage_to_nir(
            &device->vk, ci->flags, st, &spirv_opts, nir_options, NULL, &nir);
         if (res != VK_SUCCESS || !nir) {
            for (uint32_t k = 0; k < s; k++)
               if (stage_nir[k]) ralloc_free(stage_nir[k]);
            tu_a5xx_DestroyPipeline(_device, tu_a5xx_pipeline_to_handle(pipe), pAllocator);
            return res != VK_SUCCESS ? res : VK_ERROR_INVALID_SHADER_NV;
         }
         stage_nir[s] = nir;
         if ((nir->info.stage == MESA_SHADER_TESS_EVAL ||
              nir->info.stage == MESA_SHADER_TESS_CTRL) &&
             nir->info.tess._primitive_mode != TESS_PRIMITIVE_UNSPECIFIED)
            tess_mode = ir3_tess_mode(nir->info.tess._primitive_mode);
      }
      if (has_tess && tess_mode == IR3_TESS_NONE)
         tess_mode = IR3_TESS_TRIANGLES;

      for (uint32_t s = 0; s < ci->stageCount && s < 16u; s++) {
         const VkPipelineShaderStageCreateInfo *st = &ci->pStages[s];
         nir_shader *nir = stage_nir[s];

         NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_ssbo | nir_var_mem_ubo,
                  nir_address_format_32bit_index_offset);
         NIR_PASS(_, nir, nir_convert_address_format, nir_var_mem_global,
                  nir_address_format_64bit_global,
                  nir_address_format_64bit_global_32bit_offset);
         NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_global,
                  nir_address_format_64bit_global_32bit_offset);
         NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_push_const,
                  nir_address_format_32bit_offset);
         NIR_PASS(_, nir, nir_lower_global_vars_to_local);
         NIR_PASS(_, nir, nir_lower_vars_to_ssa);
         NIR_PASS(_, nir, nir_lower_frexp);
         if (nir->info.stage == MESA_SHADER_FRAGMENT) {
            bool term_progress = false;
            NIR_PASS(term_progress, nir, nir_lower_terminate_to_demote);
            if (term_progress) {
               NIR_PASS(_, nir, nir_lower_halt_to_return);
               NIR_PASS(_, nir, nir_lower_returns);
            }
            const nir_lower_sysvals_to_varyings_options sysval_options = {
               .point_coord = true,
               .primitive_id = true,
            };
            NIR_PASS(_, nir, nir_lower_sysvals_to_varyings, &sysval_options);
         }
         NIR_PASS(_, nir, nir_lower_system_values);
         if (nir->info.stage == MESA_SHADER_FRAGMENT)
            NIR_PASS(_, nir, nir_lower_is_helper_invocation);
         const nir_lower_non_uniform_access_options non_unif_opts = {
            .types = (enum nir_lower_non_uniform_access_type)(
               nir_lower_non_uniform_ubo_access |
               nir_lower_non_uniform_ssbo_access |
               nir_lower_non_uniform_get_ssbo_size |
               nir_lower_non_uniform_texture_access |
               nir_lower_non_uniform_texture_query |
               nir_lower_non_uniform_image_access |
               nir_lower_non_uniform_image_query),
         };
         if (nir_has_non_uniform_access(nir, non_unif_opts.types)) {
            /* Optimize and hoist loop-invariant non-uniform descriptor accesses
             * before lowering them into per-lane waterfall loops.
             */
            NIR_PASS(_, nir, nir_opt_copy_prop);
            NIR_PASS(_, nir, nir_opt_dce);
            NIR_PASS(_, nir, nir_opt_non_uniform_access);
            NIR_PASS(_, nir, nir_opt_gcm, true);
            NIR_PASS(_, nir, nir_lower_non_uniform_access, &non_unif_opts);
         }
         {
            nir_lower_mem_access_bit_sizes_options mem_opts = {
               .callback = ir3_mem_access_size_align,
               .modes = nir_var_mem_push_const | nir_var_mem_ubo,
            };
            NIR_PASS(_, nir, nir_lower_mem_access_bit_sizes, &mem_opts);
         }
         NIR_PASS(_, nir, nir_shader_intrinsics_pass,
                  tu_a5xx_lower_vk_resource_index, nir_metadata_none, layout);
         if (nir->info.stage == MESA_SHADER_FRAGMENT) {
            const nir_input_attachment_options att_options = {};
            NIR_PASS(_, nir, nir_lower_input_attachments, &att_options);
         }
         NIR_PASS(_, nir, nir_shader_intrinsics_pass,
                  tu_a5xx_lower_layer_id_cb, nir_metadata_control_flow, NULL);
         NIR_PASS(_, nir, tu_a5xx_lower_image_derefs_shader, layout);
         tu_a5xx_lower_tex_derefs(nir, layout);
         const nir_lower_tex_options tex_opts = {
            .lower_txp = ~0u,
            .lower_tg4_offsets = true,
            .lower_invalid_implicit_lod = true,
         };
         NIR_PASS(_, nir, nir_lower_tex, &tex_opts);
         NIR_PASS(_, nir, nir_lower_var_copies);
         {
            struct ir3_optimize_options optimize_options = {};
            ir3_optimize_loop(device->compiler, &optimize_options, nir);
         }
         ir3_nir_lower_io_vars_to_temporaries(nir);
         nir_assign_io_var_locations(nir, nir_var_shader_in);
         nir_assign_io_var_locations(nir, nir_var_shader_out);
         if (nir->info.stage == MESA_SHADER_VERTEX ||
             nir->info.stage == MESA_SHADER_TESS_EVAL ||
             nir->info.stage == MESA_SHADER_GEOMETRY)
            nir_shader_gather_xfb_info(nir);
         if (nir->info.stage == MESA_SHADER_GEOMETRY)
            NIR_PASS(_, nir, ir3_nir_lower_gs);
         ir3_nir_lower_io(nir);
         nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));
         if (nir->info.stage == MESA_SHADER_FRAGMENT && !rast_discard &&
             ci->pMultisampleState && ci->pMultisampleState->sampleShadingEnable &&
             ci->pMultisampleState->minSampleShading > 0.0f) {
            nir->info.fs.uses_sample_shading = true;
         }
         nir->info.num_ssbos = layout ? layout->total_ssbos : 0;
         nir->info.num_ubos = layout ? layout->total_ubos : 0;
         nir->info.num_images = layout ? layout->total_images : 0;

         struct ir3_shader_options shader_opts = {};
         if (layout && layout->push_const_size > 0) {
            uint32_t pc_vec4 = ALIGN_POT(DIV_ROUND_UP(layout->push_const_size, 16u), 4u);
            shader_opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
            shader_opts.push_consts_dwords = pc_vec4 * 4u;
            ir3_const_alloc(&shader_opts.const_allocs,
                            IR3_CONST_ALLOC_PUSH_CONSTS, pc_vec4, 4);
         }
         struct ir3_shader *sh =
            ir3_shader_from_nir(device->compiler, nir, &shader_opts);
         struct ir3_shader_key key = {};
         key.sw_multiview = 1;
         if (st->stage == VK_SHADER_STAGE_FRAGMENT_BIT && !rast_discard &&
             ci->pMultisampleState &&
             ci->pMultisampleState->rasterizationSamples > VK_SAMPLE_COUNT_1_BIT) {
            key.msaa = true;
         }
         if (has_gs && (st->stage == VK_SHADER_STAGE_VERTEX_BIT ||
                        st->stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT ||
                        st->stage == VK_SHADER_STAGE_GEOMETRY_BIT)) {
            key.has_gs = true;
         }
         if (has_tess && (st->stage == VK_SHADER_STAGE_VERTEX_BIT ||
                          st->stage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT ||
                          st->stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT ||
                          st->stage == VK_SHADER_STAGE_GEOMETRY_BIT)) {
            key.tessellation = tess_mode;
         }
         struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
         if (!v) {
            ir3_shader_destroy(sh);
            tu_a5xx_DestroyPipeline(_device, tu_a5xx_pipeline_to_handle(pipe), pAllocator);
            return VK_ERROR_UNKNOWN;
         }

         uint32_t bin_bytes = v->info.sizedwords * 4;
         uint32_t alloc_bytes = MAX2(bin_bytes, v->info.size);
         struct tu_suballoc_bo *bo =
            (st->stage == VK_SHADER_STAGE_VERTEX_BIT) ? &pipe->vs_binary_bo :
            (st->stage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) ? &pipe->hs_binary_bo :
            (st->stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) ? &pipe->ds_binary_bo :
            (st->stage == VK_SHADER_STAGE_GEOMETRY_BIT) ? &pipe->gs_binary_bo :
            &pipe->fs_binary_bo;
         VkResult res = tu_suballoc_bo_alloc(bo, &device->pipeline_suballoc, alloc_bytes, 128);
         if (res != VK_SUCCESS) {
            ir3_shader_destroy(sh);
            tu_a5xx_DestroyPipeline(_device, tu_a5xx_pipeline_to_handle(pipe), pAllocator);
            return res;
         }
         uint8_t *map = (uint8_t *)tu_suballoc_bo_map(bo);
         memcpy(map, v->bin, bin_bytes);
         if (v->constant_data_size > 0 && v->constant_data) {
            memcpy(map + v->info.constant_data_offset, v->constant_data,
                   v->constant_data_size);
         }
         ralloc_free(sh->nir);
         sh->nir = NULL;
         ralloc_free(v->bin);
         v->bin = NULL;

         struct tu_a5xx_gfx_stage *gs =
            (st->stage == VK_SHADER_STAGE_VERTEX_BIT) ? &pipe->gfx_hw_prog.vs :
            (st->stage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) ? &pipe->gfx_hw_prog.hs :
            (st->stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) ? &pipe->gfx_hw_prog.ds :
            (st->stage == VK_SHADER_STAGE_GEOMETRY_BIT) ? &pipe->gfx_hw_prog.gs :
            &pipe->gfx_hw_prog.fs;
         gs->shader_iova = bo->iova;
         gs->instrlen = v->instrlen;
         gs->constlen = ALIGN_POT(v->constlen, 4);
         gs->max_reg = v->info.max_reg;
         gs->max_half_reg = v->info.max_half_reg;
         gs->branchstack = ir3_shader_branchstack_hw(v);
         gs->double_threadsize = v->info.double_threadsize;
         gs->has_ssbo = v->has_ssbo;
         if (v->pvtmem_size > 0) {
            unsigned pvt_idx =
               (st->stage == VK_SHADER_STAGE_VERTEX_BIT) ? 0u :
               (st->stage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) ? 1u :
               (st->stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) ? 2u :
               (st->stage == VK_SHADER_STAGE_GEOMETRY_BIT) ? 3u : 4u;
            const struct fd_dev_info *dinfo = device->physical_device->info;
            uint32_t per_fiber = util_next_power_of_two(ALIGN_POT(v->pvtmem_size, 512u));
            uint32_t per_sp = ALIGN_POT(per_fiber * dinfo->fibers_per_sp, 4096u);
            uint32_t total = per_sp * dinfo->num_sp_cores;
            if (tu_bo_init_new(device, NULL, &pipe->gfx_pvtmem_bo[pvt_idx], total,
                               (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                               "a5xx_gfx_pvtmem") == VK_SUCCESS) {
               gs->pvtmem_iova = pipe->gfx_pvtmem_bo[pvt_idx]->iova;
               gs->pvtmem_per_fiber = per_fiber;
               gs->pvtmem_per_sp = per_sp;
            }
         }

         if (st->stage == VK_SHADER_STAGE_VERTEX_BIT) {
            pipe->vs_shader = sh;
            pipe->vs_variant = v;
         } else if (st->stage == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) {
            pipe->hs_shader = sh;
            pipe->hs_variant = v;
            pipe->gfx_hw_prog.has_tess = true;
         } else if (st->stage == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) {
            pipe->ds_shader = sh;
            pipe->ds_variant = v;
            pipe->gfx_hw_prog.has_tess = true;
         } else if (st->stage == VK_SHADER_STAGE_GEOMETRY_BIT) {
            pipe->gs_shader = sh;
            pipe->gs_variant = v;
            pipe->gfx_hw_prog.has_gs = true;
         } else {
            pipe->fs_shader = sh;
            pipe->fs_variant = v;
            pipe->force_late_z = !v->fs.early_fragment_tests &&
                                 (v->no_earlyz || v->has_kill || v->writes_pos || v->writes_smask);
            pipe->fs_writes_pos = v->writes_pos;
            pipe->fs_posz_regid = v->writes_pos
               ? ir3_find_output_regid(v, FRAG_RESULT_DEPTH) : (63u << 2);
            pipe->fs_writes_smask = v->writes_smask;
            pipe->fs_smask_regid = v->writes_smask
               ? ir3_find_output_regid(v, FRAG_RESULT_SAMPLE_MASK) : (63u << 2);
         }
      }

      /* Link VS -> FS varyings */
      struct tu_a5xx_gfx_prog *gp = &pipe->gfx_hw_prog;
      if (!pipe->fs_variant) {
         struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
         if (!ds->dummy_fs_ready) {
            if (tu_suballoc_bo_alloc(&ds->dummy_fs_bo,
                                     &device->pipeline_suballoc,
                                     128, 128) == VK_SUCCESS) {
               uint32_t *map = (uint32_t *)tu_suballoc_bo_map(&ds->dummy_fs_bo);
               memset(map, 0, 128);
               map[0] = 0x00000000u;
               map[1] = 0x03000000u; /* end */
               ds->dummy_fs_ready = true;
            }
         }
         if (ds->dummy_fs_ready) {
            gp->fs.shader_iova = ds->dummy_fs_bo.iova;
            gp->fs.instrlen = 1;
            gp->fs.constlen = 0;
            gp->fs.max_reg = 0;
            gp->fs.max_half_reg = 0;
            gp->fs.branchstack = 0;
            gp->fs.double_threadsize = false;
            gp->fs.has_ssbo = false;
         }
      }
      struct ir3_shader_variant *vs = pipe->vs_variant;
      struct ir3_shader_variant *hsv = pipe->hs_variant;
      struct ir3_shader_variant *dsv = pipe->ds_variant;
      struct ir3_shader_variant *gsv = pipe->gs_variant;
      struct ir3_shader_variant *fs = pipe->fs_variant;
      struct ir3_shader_variant *last_geom = gsv ? gsv : (dsv ? dsv : vs);
      gp->vertex_regid = vs ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_VERTEX_ID_ZERO_BASE) : (63u << 2);
      gp->instance_regid = vs ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_INSTANCE_ID) : (63u << 2);
      bool gs_reads_primid = gsv &&
         ir3_find_sysval_regid(gsv, SYSTEM_VALUE_PRIMITIVE_ID) != (63u << 2);
      gp->primid_regid = (gs_reads_primid && vs)
         ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_PRIMITIVE_ID) : (63u << 2);
      gp->gs_reads_primid = gs_reads_primid;
      gp->fs_primid_loc = 0xffu;
      if (!gsv && fs) {
         int pi = ir3_find_input(fs, VARYING_SLOT_PRIMITIVE_ID);
         if (pi >= 0 && fs->inputs[pi].inloc < fs->total_in)
            gp->fs_primid_loc = fs->inputs[pi].inloc;
      }
      gp->pos_regid = vs ? ir3_find_output_regid(vs, VARYING_SLOT_POS) : (63u << 2);
      gp->face_regid = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_FRONT_FACE) : (63u << 2);
      gp->samp_id_regid = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_SAMPLE_ID) : (63u << 2);
      gp->samp_mask_regid = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_SAMPLE_MASK_IN) : (63u << 2);
      gp->coord_regid = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_FRAG_COORD) : (63u << 2);
      gp->zwcoord_regid = (gp->coord_regid == (63u << 2)) ? (63u << 2) : (gp->coord_regid + 2);
      gp->fs_total_in = fs ? fs->total_in : 0;
      gp->fragcoord_compmask = fs ? fs->fragcoord_compmask : 0;
      gp->fs_need_pixlod = fs ? fs->need_pixlod : false;
      gp->fs_need_full_quad = fs ? fs->need_full_quad : false;
      gp->fs_sample_shading =
         (fs && fs->sample_shading) ||
         (!rast_discard && ci->pMultisampleState &&
          ci->pMultisampleState->sampleShadingEnable &&
          ci->pMultisampleState->minSampleShading > 0.0f);
      gp->ij_regid[0] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_PIXEL) : (63u << 2);
      gp->ij_regid[1] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_LINEAR_PIXEL) : (63u << 2);
      gp->ij_regid[2] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_CENTROID) : (63u << 2);
      gp->ij_regid[3] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_LINEAR_CENTROID) : (63u << 2);
      gp->ij_regid[4] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_SAMPLE) : (63u << 2);
      gp->ij_regid[5] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_LINEAR_SAMPLE) : (63u << 2);
      gp->center_rhw_regid = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_CENTER_RHW) : (63u << 2);

      for (unsigned k = 0; k < 8; k++) {
         uint32_t reg = fs ? ir3_find_output_regid(fs, FRAG_RESULT_DATA0 + k) : (63u << 2);
         if (fs && k == 0 && reg == (63u << 2))
            reg = ir3_find_output_regid(fs, FRAG_RESULT_COLOR);
         gp->color_regid[k] = reg;
      }

      struct ir3_shader_linkage l = {};
      if (last_geom && fs) {
         ir3_link_shaders(&l, last_geom, fs, true);
         memcpy(gp->varmask, l.varmask, sizeof(gp->varmask));
         memset(gp->vinterp, 0, sizeof(gp->vinterp));
         memset(gp->vpsrepl, 0, sizeof(gp->vpsrepl));
         for (int j = -1; (j = ir3_next_varying(fs, j)) < (int)fs->inputs_count;) {
            uint32_t loc = fs->inputs[j].inloc;
            unsigned compmask = fs->inputs[j].compmask;
            if (fs->inputs[j].slot == VARYING_SLOT_PNTC) {
               if (compmask & 0x1) {
                  if (loc / 16u < 8u)
                     gp->vpsrepl[loc / 16u] |= 1u /* S */ << ((loc % 16u) * 2u);
                  loc++;
               }
               if (compmask & 0x2) {
                  if (loc / 16u < 8u)
                     gp->vpsrepl[loc / 16u] |= 2u /* T */ << ((loc % 16u) * 2u);
                  loc++;
               }
               if (compmask & 0x4) {
                  if (loc / 16u < 8u) {
                     gp->vinterp[loc / 16u] &= ~(0x3u << ((loc % 16u) * 2u));
                     gp->vinterp[loc / 16u] |= 2u /* INTERP_ZERO */ << ((loc % 16u) * 2u);
                  }
                  loc++;
               }
               if (compmask & 0x8) {
                  if (loc / 16u < 8u) {
                     gp->vinterp[loc / 16u] &= ~(0x3u << ((loc % 16u) * 2u));
                     gp->vinterp[loc / 16u] |= 3u /* INTERP_ONE */ << ((loc % 16u) * 2u);
                  }
                  loc++;
               }
            } else if (fs->inputs[j].flat) {
               for (unsigned c = 0; c < 4; c++) {
                  if (compmask & (1u << c)) {
                     unsigned word = loc / 16u;
                     unsigned shift = (loc % 16u) * 2u;
                     if (word < 8u) {
                        gp->vinterp[word] &= ~(0x3u << shift);
                        gp->vinterp[word] |= (1u /* INTERP_FLAT */ << shift);
                     }
                     loc++;
                  }
               }
            }
         }
      }
      /* Add any VS transform feedback outputs not already linked by FS
       * BEFORE POS/PSIZ so VPC_PACK.NUMNONPOSVAR covers them. Union the
       * component mask across all streamout entries targeting each slot. */
      if (vs && vs->stream_output.num_outputs > 0) {
         const struct ir3_stream_output_info *strmout = &vs->stream_output;
         for (unsigned k = 0; k < strmout->num_outputs; k++) {
            const struct ir3_stream_output *out = &strmout->output[k];
            gl_varying_slot slot = (gl_varying_slot)out->location;
            if (slot == VARYING_SLOT_POS || slot == VARYING_SLOT_PSIZ)
               continue;
            unsigned idx;
            for (idx = 0; idx < l.cnt; idx++) {
               if (l.var[idx].slot == slot)
                  break;
            }
            if (idx == l.cnt) {
               uint32_t regid = ir3_find_output_regid(vs, slot);
               if (regid != (63u << 2)) {
                  unsigned mask = 0;
                  for (unsigned m = k; m < strmout->num_outputs; m++) {
                     const struct ir3_stream_output *om = &strmout->output[m];
                     if ((gl_varying_slot)om->location == slot)
                        mask |= ((1u << om->num_components) - 1u) << om->start_component;
                  }
                  ir3_link_add(&l, slot, regid, mask, l.max_loc);
               }
            }
         }
      }
      gp->pos_loc = 0xffu;
      if (gp->pos_regid != (63u << 2)) {
         gp->pos_loc = l.max_loc;
         ir3_link_add(&l, VARYING_SLOT_POS, gp->pos_regid, 0xf, l.max_loc);
      }
      uint32_t psize_regid = vs ? ir3_find_output_regid(vs, VARYING_SLOT_PSIZ) : (63u << 2);
      gp->psize_loc = 0xffu;
      gp->writes_psize = vs ? vs->writes_psize : false;
      if (psize_regid != (63u << 2)) {
         gp->psize_loc = l.max_loc;
         ir3_link_add(&l, VARYING_SLOT_PSIZ, psize_regid, 0x1, l.max_loc);
      }
      gp->clip_mask = vs ? vs->clip_mask : 0;
      gp->cull_mask = vs ? vs->cull_mask : 0;
      gp->clip0_loc = 0xffu;
      gp->clip1_loc = 0xffu;
      for (unsigned k = 0; k < l.cnt; k++) {
         if (l.var[k].slot == VARYING_SLOT_CLIP_DIST0)
            gp->clip0_loc = l.var[k].loc;
         if (l.var[k].slot == VARYING_SLOT_CLIP_DIST1)
            gp->clip1_loc = l.var[k].loc;
      }
      uint8_t clip_cull_mask = gp->clip_mask | gp->cull_mask;
      uint32_t clip0_regid = vs ? ir3_find_output_regid(vs, VARYING_SLOT_CLIP_DIST0) : (63u << 2);
      uint32_t clip1_regid = vs ? ir3_find_output_regid(vs, VARYING_SLOT_CLIP_DIST1) : (63u << 2);
      if (gp->clip0_loc == 0xffu && clip0_regid != (63u << 2) && (clip_cull_mask & 0xfu) != 0) {
         gp->clip0_loc = l.max_loc;
         ir3_link_add(&l, VARYING_SLOT_CLIP_DIST0, clip0_regid,
                      clip_cull_mask & 0xfu, l.max_loc);
      }
      if (gp->clip1_loc == 0xffu && clip1_regid != (63u << 2) && (clip_cull_mask >> 4) != 0) {
         gp->clip1_loc = l.max_loc;
         ir3_link_add(&l, VARYING_SLOT_CLIP_DIST1, clip1_regid,
                      clip_cull_mask >> 4, l.max_loc);
      }

      /* Build VPC_SO_PROG from final linkage map. */
      if (vs && vs->stream_output.num_outputs > 0) {
         const struct ir3_stream_output_info *strmout = &vs->stream_output;
         unsigned prog_cnt = DIV_ROUND_UP(l.max_loc, 2u);
         if (prog_cnt > 32u)
            prog_cnt = 32u;
         memset(gp->so_prog, 0, sizeof(gp->so_prog));
         for (unsigned k = 0; k < strmout->num_outputs; k++) {
            const struct ir3_stream_output *out = &strmout->output[k];
            gl_varying_slot slot = (gl_varying_slot)out->location;
            unsigned idx;
            for (idx = 0; idx < l.cnt; idx++) {
               if (l.var[idx].slot == slot)
                  break;
            }
            if (idx == l.cnt)
               continue;
            for (unsigned j = 0; j < out->num_components; j++) {
               unsigned c = j + out->start_component;
               if (!(l.var[idx].compmask & (1u << c)))
                  continue;
               unsigned loc = l.var[idx].loc +
                  util_bitcount(l.var[idx].compmask & ((1u << c) - 1u));
               unsigned off = j + out->dst_offset; /* in dwords */
               if (loc / 2u >= 32u)
                  continue;
               if (loc & 1u) {
                  gp->so_prog[loc / 2u] |= (1u << 23) /* B_EN */ |
                                           ((out->output_buffer & 3u) << 12) /* B_BUF */ |
                                           ((off & 0x1ffu) << 14) /* B_OFF (shr=2) */;
               } else {
                  gp->so_prog[loc / 2u] |= (1u << 11) /* A_EN */ |
                                           ((out->output_buffer & 3u) << 0) /* A_BUF */ |
                                           ((off & 0x1ffu) << 2) /* A_OFF (shr=2) */;
               }
            }
         }
         gp->so_enable = true;
         gp->so_prog_cnt = prog_cnt;
         gp->so_buf_cntl = (1u << 15) /* STREAM_ENABLE(0x1) */ |
                           (strmout->stride[0] > 0 ? (1u << 0) : 0u) |
                           (strmout->stride[1] > 0 ? (1u << 3) : 0u) |
                           (strmout->stride[2] > 0 ? (1u << 6) : 0u) |
                           (strmout->stride[3] > 0 ? (1u << 9) : 0u);
         for (unsigned k = 0; k < 4; k++)
            gp->so_stride[k] = strmout->stride[k];
      }
      /* A5xx hangs if the last geometry stage emits 0 VPC outputs
       * (SP_PRIMITIVE_CNTL.VSOUT == 0 / STRIDE_IN_VPC == 0). Add a dummy
       * 1-component output, matching A5xHwVertexShader::ProcessVsOutputSymbols. */
      if (!hsv && !gsv && l.cnt == 0) {
         ir3_link_add(&l, 0, 0, 0x1, l.max_loc);
         if ((int32_t)gp->vs.max_reg < 0)
            gp->vs.max_reg = 0;
      }
      gp->vs_out_cnt = MIN2(l.cnt, 32u);
      gp->max_loc = l.max_loc;
      for (unsigned k = 0; k < gp->vs_out_cnt; k++) {
         gp->vs_out_regid[k] = l.var[k].regid;
         gp->vs_out_compmask[k] = l.var[k].compmask;
         gp->vs_out_loc[k] = l.var[k].loc;
      }

      if (hsv && dsv && tu_a5xx_ensure_tess_bos(device)) {
         struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
         gp->tess_factor_iova = ds->tess_factor_bo->iova;
         gp->tess_patch_control_points = MAX2(1u, pipe->tess_patch_control_points);
         gp->tess_vertices_out = MAX2(1u, (uint32_t)hsv->tess.tcs_vertices_out);
         gp->tess_mode = tess_mode;
         switch (dsv->tess.spacing) {
         case TESS_SPACING_FRACTIONAL_ODD:
            gp->tess_spacing = ODD_SPACING;
            break;
         case TESS_SPACING_FRACTIONAL_EVEN:
            gp->tess_spacing = EVEN_SPACING;
            break;
         default:
            gp->tess_spacing = EQUAL_SPACING;
            break;
         }
         bool ccw = dsv->tess.ccw || hsv->tess.ccw;
         gp->tess_cw = tess_lower_left ? ccw : !ccw;
         gp->tess_connected = !dsv->tess.point_mode;
         gp->vs_tcs_header_regid = vs ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_TCS_HEADER_IR3) : (63u << 2);
         gp->vs_rel_patch_id_regid = vs ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_REL_PATCH_ID_IR3) : (63u << 2);
         gp->hs_tcs_header_regid = ir3_find_sysval_regid(hsv, SYSTEM_VALUE_TCS_HEADER_IR3);
         gp->hs_rel_patch_id_regid = ir3_find_sysval_regid(hsv, SYSTEM_VALUE_REL_PATCH_ID_IR3);
         {
            uint32_t max_verts = MAX2(gp->tess_patch_control_points, gp->tess_vertices_out);
            uint32_t prims_per_wave = max_verts ? MAX2(1u, 32u / max_verts) : 1u;
            uint32_t vs_out_bytes = vs ? MAX2(1u, (uint32_t)vs->output_size * 4u) : 16u;
            uint32_t hs_out_bytes = (uint32_t)hsv->output_size * 4u;
            uint32_t total_bytes = prims_per_wave * (gp->tess_patch_control_points * vs_out_bytes + hs_out_bytes);
            gp->hs_local_size = (total_bytes > 0x3fffu) ? 64u : MAX2(1u, (total_bytes + 0xffu) >> 8);
         }
         if (vs) {
            uint32_t vs_primid = ir3_find_sysval_regid(vs, SYSTEM_VALUE_PRIMITIVE_ID);
            if (vs_primid != (63u << 2))
               gp->primid_regid = vs_primid;
         }
         gp->ds_primid_regid = ir3_find_sysval_regid(dsv, SYSTEM_VALUE_PRIMITIVE_ID);
         gp->ds_patchid_regid = ir3_find_sysval_regid(dsv, SYSTEM_VALUE_REL_PATCH_ID_IR3);
         uint32_t tcoord = ir3_find_sysval_regid(dsv, SYSTEM_VALUE_TESS_COORD);
         gp->ds_tessx_regid = (tcoord != (63u << 2)) ? tcoord : (63u << 2);
         gp->ds_tessy_regid = (tcoord != (63u << 2)) ? (tcoord + 1u) : (63u << 2);
         if (!gsv && dsv->stream_output.num_outputs > 0) {
            const struct ir3_stream_output_info *strmout = &dsv->stream_output;
            for (unsigned k = 0; k < strmout->num_outputs; k++) {
               const struct ir3_stream_output *out = &strmout->output[k];
               gl_varying_slot slot = (gl_varying_slot)out->location;
               if (slot == VARYING_SLOT_POS || slot == VARYING_SLOT_PSIZ)
                  continue;
               unsigned idx;
               for (idx = 0; idx < l.cnt; idx++) {
                  if (l.var[idx].slot == slot)
                     break;
               }
               if (idx == l.cnt) {
                  uint32_t regid = ir3_find_output_regid(dsv, slot);
                  if (regid != (63u << 2)) {
                     unsigned mask = 0;
                     for (unsigned m = k; m < strmout->num_outputs; m++) {
                        const struct ir3_stream_output *om = &strmout->output[m];
                        if ((gl_varying_slot)om->location == slot)
                           mask |= ((1u << om->num_components) - 1u) << om->start_component;
                     }
                     ir3_link_add(&l, slot, regid, mask, l.max_loc);
                  }
               }
            }
         }
         uint32_t ds_pos_regid = ir3_find_output_regid(dsv, VARYING_SLOT_POS);
         gp->ds_pos_loc = 0xffu;
         if (ds_pos_regid != (63u << 2)) {
            gp->ds_pos_loc = l.max_loc;
            ir3_link_add(&l, VARYING_SLOT_POS, ds_pos_regid, 0xf, l.max_loc);
         }
         uint32_t ds_psize_regid = ir3_find_output_regid(dsv, VARYING_SLOT_PSIZ);
         gp->ds_psize_loc = 0xffu;
         gp->ds_writes_psize = dsv->writes_psize;
         if (ds_psize_regid != (63u << 2)) {
            gp->ds_psize_loc = l.max_loc;
            ir3_link_add(&l, VARYING_SLOT_PSIZ, ds_psize_regid, 0x1, l.max_loc);
         }
         gp->ds_clip_mask = dsv->clip_mask;
         gp->ds_cull_mask = dsv->cull_mask;
         gp->ds_clip0_loc = 0xffu;
         gp->ds_clip1_loc = 0xffu;
         for (unsigned k = 0; k < l.cnt; k++) {
            if (l.var[k].slot == VARYING_SLOT_CLIP_DIST0)
               gp->ds_clip0_loc = l.var[k].loc;
            if (l.var[k].slot == VARYING_SLOT_CLIP_DIST1)
               gp->ds_clip1_loc = l.var[k].loc;
         }
         if (!gsv && dsv->stream_output.num_outputs > 0) {
            const struct ir3_stream_output_info *strmout = &dsv->stream_output;
            unsigned prog_cnt = DIV_ROUND_UP(l.max_loc, 2u);
            if (prog_cnt > 32u)
               prog_cnt = 32u;
            memset(gp->so_prog, 0, sizeof(gp->so_prog));
            for (unsigned k = 0; k < strmout->num_outputs; k++) {
               const struct ir3_stream_output *out = &strmout->output[k];
               gl_varying_slot slot = (gl_varying_slot)out->location;
               unsigned idx;
               for (idx = 0; idx < l.cnt; idx++) {
                  if (l.var[idx].slot == slot)
                     break;
               }
               if (idx == l.cnt)
                  continue;
               for (unsigned j = 0; j < out->num_components; j++) {
                  unsigned c = j + out->start_component;
                  unsigned loc = l.var[idx].loc + c;
                  unsigned off = j + out->dst_offset;
                  if (loc / 2u >= 32u)
                     continue;
                  if (loc & 1u) {
                     gp->so_prog[loc / 2u] |= (1u << 23) |
                                              ((out->output_buffer & 3u) << 12) |
                                              ((off & 0x1ffu) << 14);
                  } else {
                     gp->so_prog[loc / 2u] |= (1u << 11) |
                                              ((out->output_buffer & 3u) << 0) |
                                              ((off & 0x1ffu) << 2);
                  }
               }
            }
            gp->so_enable = true;
            gp->so_prog_cnt = prog_cnt;
            gp->so_buf_cntl = (1u << 15) |
                              (strmout->stride[0] > 0 ? (1u << 0) : 0u) |
                              (strmout->stride[1] > 0 ? (1u << 3) : 0u) |
                              (strmout->stride[2] > 0 ? (1u << 6) : 0u) |
                              (strmout->stride[3] > 0 ? (1u << 9) : 0u);
            for (unsigned k = 0; k < 4; k++)
               gp->so_stride[k] = strmout->stride[k];
         }
         if (!gsv && l.cnt == 0) {
            ir3_link_add(&l, 0, 0, 0x1, l.max_loc);
            if ((int32_t)gp->ds.max_reg < 0)
               gp->ds.max_reg = 0;
         }
         gp->ds_out_cnt = MIN2(l.cnt, 32u);
         gp->ds_max_loc = l.max_loc;
         for (unsigned k = 0; k < gp->ds_out_cnt; k++) {
            gp->ds_out_regid[k] = l.var[k].regid;
            gp->ds_out_compmask[k] = l.var[k].compmask;
            gp->ds_out_loc[k] = l.var[k].loc;
         }
      }

      if (gsv) {
         /* When GS is active, VS writes to local memory via stlw + chsh, not VPC. */
         gp->vs_out_cnt = 0;
         gp->max_loc = 0;
         gp->pos_loc = 0;
         gp->writes_psize = false;
         gp->psize_loc = 0xffu;

         uint32_t v_out = gsv->gs.vertices_out ? gsv->gs.vertices_out : 1u;
         uint32_t invoc = gsv->gs.invocations ? gsv->gs.invocations : 1u;
         gp->gs_max_vertices = v_out - 1u;
         gp->gs_invocations = invoc - 1u;
         switch (gsv->gs.output_primitive) {
         case MESA_PRIM_POINTS:
            gp->gs_primtype = PC_DRAW_POINTS;
            break;
         case MESA_PRIM_LINE_STRIP:
         case MESA_PRIM_LINES:
            gp->gs_primtype = PC_DRAW_LINES;
            break;
         default:
            gp->gs_primtype = PC_DRAW_TRIANGLES;
            break;
         }
         uint32_t v_in = MAX2(1u, (uint32_t)gsv->gs.vertices_in);
         uint32_t vs_out_bytes = vs ? MAX2(1u, (uint32_t)vs->output_size * 4u) : 16u;
         uint32_t per_prim_bytes = v_in * vs_out_bytes;
         uint32_t max_verts = MAX2(v_in, v_out);
         uint32_t prims_per_wave = MAX2(1u, 32u / max_verts);
         uint32_t total_bytes = prims_per_wave * per_prim_bytes;
         gp->gs_local_size = (total_bytes > 16383u) ? 64u : MAX2(1u, (total_bytes + 255u) >> 8);
         gp->gs_flags_regid = ir3_find_output_regid(gsv, VARYING_SLOT_GS_VERTEX_FLAGS_IR3);
         assert(gp->gs_flags_regid != (63u << 2));
         gp->gs_header_regid = ir3_find_sysval_regid(gsv, SYSTEM_VALUE_GS_HEADER_IR3);
         if (gsv->stream_output.num_outputs > 0) {
            const struct ir3_stream_output_info *strmout = &gsv->stream_output;
            for (unsigned k = 0; k < strmout->num_outputs; k++) {
               const struct ir3_stream_output *out = &strmout->output[k];
               gl_varying_slot slot = (gl_varying_slot)out->location;
               if (slot == VARYING_SLOT_POS || slot == VARYING_SLOT_PSIZ)
                  continue;
               unsigned idx;
               for (idx = 0; idx < l.cnt; idx++) {
                  if (l.var[idx].slot == slot)
                     break;
               }
               if (idx == l.cnt) {
                  uint32_t regid = ir3_find_output_regid(gsv, slot);
                  if (regid != (63u << 2)) {
                     unsigned mask = 0;
                     for (unsigned m = k; m < strmout->num_outputs; m++) {
                        const struct ir3_stream_output *om = &strmout->output[m];
                        if ((gl_varying_slot)om->location == slot)
                           mask |= ((1u << om->num_components) - 1u) << om->start_component;
                     }
                     ir3_link_add(&l, slot, regid, mask, l.max_loc);
                  }
               }
            }
         }
         uint32_t gs_pos_regid = ir3_find_output_regid(gsv, VARYING_SLOT_POS);
         gp->gs_pos_loc = 0xffu;
         if (gs_pos_regid != (63u << 2)) {
            gp->gs_pos_loc = l.max_loc;
            ir3_link_add(&l, VARYING_SLOT_POS, gs_pos_regid, 0xf, l.max_loc);
         }
         uint32_t gs_psize_regid = ir3_find_output_regid(gsv, VARYING_SLOT_PSIZ);
         gp->gs_psize_loc = 0xffu;
         gp->gs_writes_psize = gsv->writes_psize;
         if (gs_psize_regid != (63u << 2)) {
            gp->gs_psize_loc = l.max_loc;
            ir3_link_add(&l, VARYING_SLOT_PSIZ, gs_psize_regid, 0x1, l.max_loc);
         }
         uint32_t gs_layer_regid = ir3_find_output_regid(gsv, VARYING_SLOT_LAYER);
         gp->gs_writes_layer = (gs_layer_regid != (63u << 2));
         gp->gs_layer_loc = 0xffu;
         if (gp->gs_writes_layer) {
            bool found = false;
            for (unsigned k = 0; k < l.cnt; k++) {
               if (l.var[k].slot == VARYING_SLOT_LAYER) {
                  gp->gs_layer_loc = l.var[k].loc;
                  found = true;
                  break;
               }
            }
            if (!found) {
               gp->gs_layer_loc = l.max_loc;
               ir3_link_add(&l, VARYING_SLOT_LAYER, gs_layer_regid, 0x1, l.max_loc);
            }
         }
         gp->gs_clip_mask = gsv->clip_mask;
         gp->gs_cull_mask = gsv->cull_mask;
         gp->gs_clip0_loc = 0xffu;
         gp->gs_clip1_loc = 0xffu;
         for (unsigned k = 0; k < l.cnt; k++) {
            if (l.var[k].slot == VARYING_SLOT_CLIP_DIST0)
               gp->gs_clip0_loc = l.var[k].loc;
            if (l.var[k].slot == VARYING_SLOT_CLIP_DIST1)
               gp->gs_clip1_loc = l.var[k].loc;
         }
         if (gsv->stream_output.num_outputs > 0) {
            const struct ir3_stream_output_info *strmout = &gsv->stream_output;
            unsigned prog_cnt = DIV_ROUND_UP(l.max_loc, 2u);
            if (prog_cnt > 32u)
               prog_cnt = 32u;
            memset(gp->so_prog, 0, sizeof(gp->so_prog));
            for (unsigned k = 0; k < strmout->num_outputs; k++) {
               const struct ir3_stream_output *out = &strmout->output[k];
               gl_varying_slot slot = (gl_varying_slot)out->location;
               unsigned idx;
               for (idx = 0; idx < l.cnt; idx++) {
                  if (l.var[idx].slot == slot)
                     break;
               }
               if (idx == l.cnt)
                  continue;
               for (unsigned j = 0; j < out->num_components; j++) {
                  unsigned c = j + out->start_component;
                  unsigned loc = l.var[idx].loc + c;
                  unsigned off = j + out->dst_offset;
                  if (loc / 2u >= 32u)
                     continue;
                  if (loc & 1u) {
                     gp->so_prog[loc / 2u] |= (1u << 23) |
                                              ((out->output_buffer & 3u) << 12) |
                                              ((off & 0x1ffu) << 14);
                  } else {
                     gp->so_prog[loc / 2u] |= (1u << 11) |
                                              ((out->output_buffer & 3u) << 0) |
                                              ((off & 0x1ffu) << 2);
                  }
               }
            }
            gp->so_enable = true;
            gp->so_prog_cnt = prog_cnt;
            gp->so_buf_cntl = (1u << 15) |
                              (strmout->stride[0] > 0 ? (1u << 0) : 0u) |
                              (strmout->stride[1] > 0 ? (1u << 3) : 0u) |
                              (strmout->stride[2] > 0 ? (1u << 6) : 0u) |
                              (strmout->stride[3] > 0 ? (1u << 9) : 0u);
            for (unsigned k = 0; k < 4; k++)
               gp->so_stride[k] = strmout->stride[k];
         }
         if (l.cnt == 0) {
            ir3_link_add(&l, 0, 0, 0x1, l.max_loc);
            if ((int32_t)gp->gs.max_reg < 0)
               gp->gs.max_reg = 0;
         }
         gp->gs_out_cnt = MIN2(l.cnt, 32u);
         gp->gs_max_loc = l.max_loc;
         for (unsigned k = 0; k < gp->gs_out_cnt; k++) {
            gp->gs_out_regid[k] = l.var[k].regid;
            gp->gs_out_compmask[k] = l.var[k].compmask;
            gp->gs_out_loc[k] = l.var[k].loc;
         }
      }

      /* Resolve VS input regid / compmask for vertex attributes */
      for (uint32_t a = 0; a < pipe->vtx_attr_count; a++) {
         unsigned slot = VERT_ATTRIB_GENERIC0 + pipe->vtx_attrs[a].location;
         for (unsigned k = 0; k < vs->inputs_count; k++) {
            if (!vs->inputs[k].sysval && vs->inputs[k].slot == slot) {
               pipe->vtx_attrs[a].regid = vs->inputs[k].regid;
               pipe->vtx_attrs[a].compmask = vs->inputs[k].compmask;
               break;
            }
         }
      }

      pPipelines[i] = tu_a5xx_pipeline_to_handle(pipe);
   }

   return final_res;
}

static uint32_t
tu_a5xx_pack_unorm8(float v)
{
   if (v <= 0.0f) return 0u;
   if (v >= 1.0f) return 255u;
   return (uint32_t)(v * 255.0f + 0.5f);
}

static uint32_t
tu_a5xx_pack_unorm8_srgb(float v)
{
   v = CLAMP(v, 0.0f, 1.0f);
   float s = (v <= 0.0031308f) ? (v * 12.92f)
                               : (1.055f * powf(v, 1.0f / 2.4f) - 0.055f);
   return tu_a5xx_pack_unorm8(s);
}

uint32_t
tu_a5xx_pack_clear_rgba(const VkClearColorValue *c)
{
   uint32_t r = tu_a5xx_pack_unorm8(c->float32[0]);
   uint32_t g = tu_a5xx_pack_unorm8(c->float32[1]);
   uint32_t b = tu_a5xx_pack_unorm8(c->float32[2]);
   uint32_t a = tu_a5xx_pack_unorm8(c->float32[3]);
   return r | (g << 8) | (b << 16) | (a << 24);
}

uint32_t
tu_a5xx_pack_clear_rgba_srgb(const VkClearColorValue *c)
{
   uint32_t r = tu_a5xx_pack_unorm8_srgb(c->float32[0]);
   uint32_t g = tu_a5xx_pack_unorm8_srgb(c->float32[1]);
   uint32_t b = tu_a5xx_pack_unorm8_srgb(c->float32[2]);
   uint32_t a = tu_a5xx_pack_unorm8(c->float32[3]);
   return r | (g << 8) | (b << 16) | (a << 24);
}

static uint32_t
tu_a5xx_pack_snorm8(float v)
{
   if (v <= -1.0f) return 0x81u;
   if (v >= 1.0f) return 0x7fu;
   int8_t s = (int8_t)(v >= 0.0f ? v * 127.0f + 0.5f : v * 127.0f - 0.5f);
   return (uint32_t)(uint8_t)s;
}

static uint32_t
tu_a5xx_pack_clear_snorm(const VkClearColorValue *c)
{
   return tu_a5xx_pack_snorm8(c->float32[0]) |
          (tu_a5xx_pack_snorm8(c->float32[1]) << 8) |
          (tu_a5xx_pack_snorm8(c->float32[2]) << 16) |
          (tu_a5xx_pack_snorm8(c->float32[3]) << 24);
}

uint32_t
tu_a5xx_pack_clear_depth_dword(VkFormat fmt, float depth, uint32_t stencil)
{
   if (depth < 0.0f) depth = 0.0f;
   if (depth > 1.0f) depth = 1.0f;
   if (fmt == VK_FORMAT_D16_UNORM) {
      uint32_t d16 = (uint32_t)(depth * 65535.0f + 0.5f);
      return d16 | (d16 << 16);
   }
   if (fmt == VK_FORMAT_D32_SFLOAT || fmt == VK_FORMAT_D32_SFLOAT_S8_UINT) {
      uint32_t bits;
      memcpy(&bits, &depth, sizeof(bits));
      return bits;
   }
   /* D24_UNORM_S8_UINT / X8_D24_UNORM_PACK32 */
   uint32_t d24 = (uint32_t)((double)depth * 16777215.0 + 0.5);
   if (d24 > 0xffffffu)
      d24 = 0xffffffu;
   return d24 | ((stencil & 0xffu) << 24);
}

void
tu_a5xx_clear_image_rect_cpu_dw(struct tu_cs *cs, struct tu_a5xx_image *img,
                                int32_t x, int32_t y, int32_t w, int32_t h,
                                uint32_t dword_val);

static uint32_t
tu_a5xx_f32_to_uf11(float f)
{
   if (f <= 0.0f) return 0u;
   uint32_t x;
   memcpy(&x, &f, 4);
   int32_t exp = (int32_t)((x >> 23) & 0xffu) - 127 + 15;
   uint32_t mant = x & 0x7fffffu;
   if (exp <= 0) return 0u;
   if (exp >= 31) return 0x7ffu;
   return ((uint32_t)exp << 6) | (mant >> 17);
}

static uint32_t
tu_a5xx_f32_to_uf10(float f)
{
   if (f <= 0.0f) return 0u;
   uint32_t x;
   memcpy(&x, &f, 4);
   int32_t exp = (int32_t)((x >> 23) & 0xffu) - 127 + 15;
   uint32_t mant = x & 0x7fffffu;
   if (exp <= 0) return 0u;
   if (exp >= 31) return 0x3ffu;
   return ((uint32_t)exp << 5) | (mant >> 18);
}

static uint16_t
tu_a5xx_f32_to_f16(float f)
{
   uint32_t x;
   memcpy(&x, &f, 4);
   uint32_t sign = (x >> 16) & 0x8000u;
   int32_t exp = (int32_t)((x >> 23) & 0xffu) - 127 + 15;
   uint32_t mant = x & 0x7fffffu;
   if (exp <= 0)
      return (uint16_t)sign;
   if (exp >= 31)
      return (uint16_t)(sign | 0x7c00u | (mant ? 0x200u : 0u));
   return (uint16_t)(sign | ((uint32_t)exp << 10) | (mant >> 13));
}

static uint32_t
tu_a5xx_pack_unorm16(float v)
{
   if (v <= 0.0f) return 0u;
   if (v >= 1.0f) return 65535u;
   return (uint32_t)(v * 65535.0f + 0.5f);
}

static uint32_t
tu_a5xx_pack_snorm16(float v)
{
   if (v <= -1.0f) return 0x8001u;
   if (v >= 1.0f) return 0x7fffu;
   int16_t s = (int16_t)(v >= 0.0f ? v * 32767.0f + 0.5f : v * 32767.0f - 0.5f);
   return (uint32_t)(uint16_t)s;
}

void
tu_a5xx_clear_image_rect_cpu_dw_cmd(struct tu_cmd_buffer *cmd,
                                    struct tu_cs *cs, struct tu_a5xx_image *img,
                                    int32_t x, int32_t y, int32_t w, int32_t h,
                                    uint32_t dword_val);


static void
tu_a5xx_fill_pat_cs_setup(struct tu_device *device, struct tu_cs *cs,
                          uint32_t w, uint32_t h, uint32_t pitch,
                          uint32_t ndw_px, const uint32_t dw[4])
{
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, device->global_bo->iova);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(device)->fill_pat_cs.prog);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   if (tu_a5xx_dev_state(device)->fill_pat_cs.imm_sz_dw > 0) {
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         tmp, tu_a5xx_dev_state(device)->fill_pat_cs.imm_base_reg, tu_a5xx_dev_state(device)->fill_pat_cs.imm_sz_dw,
         tu_a5xx_dev_state(device)->fill_pat_cs.imm_values);
      tu_a5xx_emit_dwords(cs, tmp, cndw);
   }
   uint32_t pc[8] = { w, h, pitch / 4u, ndw_px, dw[0], dw[1], dw[2], dw[3] };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_dev_state(device)->fill_pat_cs.pc_reg, 8, pc);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

static void
tu_a5xx_fill_pat_cs_slice(struct tu_cs *cs, uint64_t dst, uint64_t sz,
                          uint32_t w, uint32_t h)
{
   uint32_t tmp[64];
   uint64_t saddrs[1] = { dst };
   uint32_t ssizes[1] = { (uint32_t)MIN2(sz, (uint64_t)UINT32_MAX) };
   unsigned ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 1, saddrs, ssizes);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cs->device)->fill_pat_cs.prog.local_size,
                                     DIV_ROUND_UP(w, 8u), DIV_ROUND_UP(h, 8u), 1u);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

bool
tu_a5xx_clear_image_fmt_rect_cs(struct tu_cmd_buffer *cmd, struct tu_cs *cs,
                                struct tu_a5xx_image *img,
                                uint32_t w, uint32_t h, uint32_t slices,
                                uint64_t base_iova, uint64_t slice_stride,
                                uint32_t pitch, const VkClearColorValue *c)
{
   if (!cmd || img->samples > 1u || (uint64_t)w * h < 64u || (pitch & 3u) != 0u)
      return false;
   if (img->format != VK_FORMAT_R16G16B16A16_SFLOAT &&
       img->format != VK_FORMAT_R16G16B16A16_UNORM &&
       img->format != VK_FORMAT_R16G16B16A16_SNORM &&
       img->format != VK_FORMAT_R16G16B16A16_UINT &&
       img->format != VK_FORMAT_R16G16B16A16_SINT)
      return false;
   if (!tu_a5xx_ensure_fill_pat_cs(cmd->device))
      return false;
   float r = c->float32[0], g = c->float32[1], b = c->float32[2], a = c->float32[3];
   uint32_t dw[4] = {};
   switch (img->format) {
   case VK_FORMAT_R16G16B16A16_UINT:
   case VK_FORMAT_R16G16B16A16_SINT:
      dw[0] = (c->uint32[0] & 0xffffu) | ((c->uint32[1] & 0xffffu) << 16);
      dw[1] = (c->uint32[2] & 0xffffu) | ((c->uint32[3] & 0xffffu) << 16);
      break;
   case VK_FORMAT_R16G16B16A16_UNORM:
      dw[0] = tu_a5xx_pack_unorm16(r) | (tu_a5xx_pack_unorm16(g) << 16);
      dw[1] = tu_a5xx_pack_unorm16(b) | (tu_a5xx_pack_unorm16(a) << 16);
      break;
   case VK_FORMAT_R16G16B16A16_SNORM:
      dw[0] = tu_a5xx_pack_snorm16(r) | (tu_a5xx_pack_snorm16(g) << 16);
      dw[1] = tu_a5xx_pack_snorm16(b) | (tu_a5xx_pack_snorm16(a) << 16);
      break;
   case VK_FORMAT_R16G16B16A16_SFLOAT:
      dw[0] = (uint32_t)_mesa_float_to_half(r) | ((uint32_t)_mesa_float_to_half(g) << 16);
      dw[1] = (uint32_t)_mesa_float_to_half(b) | ((uint32_t)_mesa_float_to_half(a) << 16);
      break;
   default:
      return false;
   }
   tu_a5xx_mark_pipelines_dirty(cmd);
   tu_a5xx_fill_pat_cs_setup(cmd->device, cs, w, h, pitch, 2u, dw);
   uint64_t sz = (uint64_t)h * pitch;
   for (uint32_t s = 0; s < slices; s++) {
      tu_a5xx_fill_pat_cs_slice(cs, base_iova + (uint64_t)s * slice_stride, sz, w, h);
   }
   uint32_t tmp[16];
   unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   return true;
}

void
tu_a5xx_clear_image_fmt_rect(struct tu_cmd_buffer *cmd, struct tu_cs *cs,
                             struct tu_a5xx_image *img,
                             uint32_t rx, uint32_t ry,
                             uint32_t w, uint32_t h, const VkClearColorValue *c)
{
   float r = c->float32[0], g = c->float32[1], b = c->float32[2], a = c->float32[3];
   uint32_t dw[4] = {};
   uint32_t ndw_px = 1;
   switch (img->format) {
   case VK_FORMAT_R32G32B32A32_SFLOAT:
   case VK_FORMAT_R32G32B32A32_UINT:
   case VK_FORMAT_R32G32B32A32_SINT:
      memcpy(dw, c->uint32, 16);
      ndw_px = 4;
      break;
   case VK_FORMAT_R32G32_SFLOAT:
   case VK_FORMAT_R32G32_UINT:
   case VK_FORMAT_R32G32_SINT:
      memcpy(dw, c->uint32, 8);
      ndw_px = 2;
      break;
   case VK_FORMAT_R32_SFLOAT:
   case VK_FORMAT_R32_UINT:
   case VK_FORMAT_R32_SINT:
      dw[0] = c->uint32[0];
      break;
   case VK_FORMAT_R16G16B16A16_UINT:
   case VK_FORMAT_R16G16B16A16_SINT:
      dw[0] = (c->uint32[0] & 0xffffu) | ((c->uint32[1] & 0xffffu) << 16);
      dw[1] = (c->uint32[2] & 0xffffu) | ((c->uint32[3] & 0xffffu) << 16);
      ndw_px = 2;
      break;
   case VK_FORMAT_R16G16_UINT:
   case VK_FORMAT_R16G16_SINT:
      dw[0] = (c->uint32[0] & 0xffffu) | ((c->uint32[1] & 0xffffu) << 16);
      break;
   case VK_FORMAT_R16_UINT:
   case VK_FORMAT_R16_SINT: {
      uint32_t u0 = c->uint32[0] & 0xffffu;
      dw[0] = u0 | (u0 << 16);
      break;
   }
   case VK_FORMAT_R8G8B8A8_UINT:
   case VK_FORMAT_R8G8B8A8_SINT:
   case VK_FORMAT_A8B8G8R8_UINT_PACK32:
   case VK_FORMAT_A8B8G8R8_SINT_PACK32:
      dw[0] = (c->uint32[0] & 0xffu) | ((c->uint32[1] & 0xffu) << 8) |
              ((c->uint32[2] & 0xffu) << 16) | ((c->uint32[3] & 0xffu) << 24);
      break;
   case VK_FORMAT_B8G8R8A8_UINT:
   case VK_FORMAT_B8G8R8A8_SINT:
      dw[0] = (c->uint32[2] & 0xffu) | ((c->uint32[1] & 0xffu) << 8) |
              ((c->uint32[0] & 0xffu) << 16) | ((c->uint32[3] & 0xffu) << 24);
      break;
   case VK_FORMAT_R8G8_UINT:
   case VK_FORMAT_R8G8_SINT: {
      uint32_t u0 = (c->uint32[0] & 0xffu) | ((c->uint32[1] & 0xffu) << 8);
      dw[0] = u0 | (u0 << 16);
      break;
   }
   case VK_FORMAT_R8_UINT:
   case VK_FORMAT_R8_SINT: {
      uint32_t u0 = c->uint32[0] & 0xffu;
      dw[0] = u0 * 0x01010101u;
      break;
   }
   case VK_FORMAT_A2B10G10R10_UINT_PACK32:
      dw[0] = (c->uint32[0] & 0x3ffu) | ((c->uint32[1] & 0x3ffu) << 10) |
              ((c->uint32[2] & 0x3ffu) << 20) | ((c->uint32[3] & 0x3u) << 30);
      break;
   case VK_FORMAT_A2R10G10B10_UINT_PACK32:
      dw[0] = (c->uint32[2] & 0x3ffu) | ((c->uint32[1] & 0x3ffu) << 10) |
              ((c->uint32[0] & 0x3ffu) << 20) | ((c->uint32[3] & 0x3u) << 30);
      break;
   case VK_FORMAT_R16G16B16A16_SFLOAT:
      dw[0] = (uint32_t)tu_a5xx_f32_to_f16(r) | ((uint32_t)tu_a5xx_f32_to_f16(g) << 16);
      dw[1] = (uint32_t)tu_a5xx_f32_to_f16(b) | ((uint32_t)tu_a5xx_f32_to_f16(a) << 16);
      ndw_px = 2;
      break;
   case VK_FORMAT_R16G16B16A16_UNORM:
      dw[0] = tu_a5xx_pack_unorm16(r) | (tu_a5xx_pack_unorm16(g) << 16);
      dw[1] = tu_a5xx_pack_unorm16(b) | (tu_a5xx_pack_unorm16(a) << 16);
      ndw_px = 2;
      break;
   case VK_FORMAT_R16G16B16A16_SNORM:
      dw[0] = tu_a5xx_pack_snorm16(r) | (tu_a5xx_pack_snorm16(g) << 16);
      dw[1] = tu_a5xx_pack_snorm16(b) | (tu_a5xx_pack_snorm16(a) << 16);
      ndw_px = 2;
      break;
   case VK_FORMAT_R16G16_SFLOAT:
      dw[0] = (uint32_t)tu_a5xx_f32_to_f16(r) | ((uint32_t)tu_a5xx_f32_to_f16(g) << 16);
      break;
   case VK_FORMAT_R16G16_UNORM:
      dw[0] = tu_a5xx_pack_unorm16(r) | (tu_a5xx_pack_unorm16(g) << 16);
      break;
   case VK_FORMAT_R16G16_SNORM:
      dw[0] = tu_a5xx_pack_snorm16(r) | (tu_a5xx_pack_snorm16(g) << 16);
      break;
   case VK_FORMAT_R16_SFLOAT: {
      uint32_t h0 = tu_a5xx_f32_to_f16(r);
      dw[0] = h0 | (h0 << 16);
      break;
   }
   case VK_FORMAT_R16_UNORM: {
      uint32_t u0 = tu_a5xx_pack_unorm16(r);
      dw[0] = u0 | (u0 << 16);
      break;
   }
   case VK_FORMAT_R16_SNORM: {
      uint32_t s0 = tu_a5xx_pack_snorm16(r);
      dw[0] = s0 | (s0 << 16);
      break;
   }
   case VK_FORMAT_R8_UNORM: {
      uint32_t u0 = tu_a5xx_pack_unorm8(r);
      dw[0] = u0 * 0x01010101u;
      break;
   }
   case VK_FORMAT_R8_SRGB: {
      uint32_t u0 = tu_a5xx_pack_unorm8_srgb(r);
      dw[0] = u0 * 0x01010101u;
      break;
   }
   case VK_FORMAT_R8_SNORM: {
      uint32_t s0 = tu_a5xx_pack_snorm8(r);
      dw[0] = s0 * 0x01010101u;
      break;
   }
   case VK_FORMAT_R8G8_UNORM: {
      uint32_t u0 = tu_a5xx_pack_unorm8(r) | (tu_a5xx_pack_unorm8(g) << 8);
      dw[0] = u0 | (u0 << 16);
      break;
   }
   case VK_FORMAT_R8G8_SRGB: {
      uint32_t u0 = tu_a5xx_pack_unorm8_srgb(r) | (tu_a5xx_pack_unorm8_srgb(g) << 8);
      dw[0] = u0 | (u0 << 16);
      break;
   }
   case VK_FORMAT_R8G8_SNORM: {
      uint32_t s0 = tu_a5xx_pack_snorm8(r) | (tu_a5xx_pack_snorm8(g) << 8);
      dw[0] = s0 | (s0 << 16);
      break;
   }
   case VK_FORMAT_R5G6B5_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(b, 0.f, 1.f) * 31.f + 0.5f) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 63.f + 0.5f) << 5) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 31.f + 0.5f) << 11);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
      dw[0] = (uint32_t)(CLAMP(r, 0.f, 1.f) * 1023.f + 0.5f) |
              ((uint32_t)(CLAMP(g, 0.f, 1.f) * 1023.f + 0.5f) << 10) |
              ((uint32_t)(CLAMP(b, 0.f, 1.f) * 1023.f + 0.5f) << 20) |
              ((uint32_t)(CLAMP(a, 0.f, 1.f) * 3.f + 0.5f) << 30);
      break;
   case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
      dw[0] = (uint32_t)(CLAMP(b, 0.f, 1.f) * 1023.f + 0.5f) |
              ((uint32_t)(CLAMP(g, 0.f, 1.f) * 1023.f + 0.5f) << 10) |
              ((uint32_t)(CLAMP(r, 0.f, 1.f) * 1023.f + 0.5f) << 20) |
              ((uint32_t)(CLAMP(a, 0.f, 1.f) * 3.f + 0.5f) << 30);
      break;
   case VK_FORMAT_B5G6R5_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(r, 0.f, 1.f) * 31.f + 0.5f) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 63.f + 0.5f) << 5) |
                   ((uint32_t)(CLAMP(b, 0.f, 1.f) * 31.f + 0.5f) << 11);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32: {
      float rgb[3] = { r, g, b };
      dw[0] = float3_to_rgb9e5(rgb);
      break;
   }
   case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
      dw[0] = tu_a5xx_f32_to_uf11(r) |
              (tu_a5xx_f32_to_uf11(g) << 11) |
              (tu_a5xx_f32_to_uf10(b) << 22);
      break;
   case VK_FORMAT_R4G4B4A4_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(a, 0.f, 1.f) * 15.f + 0.5f) |
                   ((uint32_t)(CLAMP(b, 0.f, 1.f) * 15.f + 0.5f) << 4) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 15.f + 0.5f) << 8) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 15.f + 0.5f) << 12);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_B4G4R4A4_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(a, 0.f, 1.f) * 15.f + 0.5f) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 15.f + 0.5f) << 4) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 15.f + 0.5f) << 8) |
                   ((uint32_t)(CLAMP(b, 0.f, 1.f) * 15.f + 0.5f) << 12);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_R5G5B5A1_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(a, 0.f, 1.f) * 1.f + 0.5f) |
                   ((uint32_t)(CLAMP(b, 0.f, 1.f) * 31.f + 0.5f) << 1) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 31.f + 0.5f) << 6) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 31.f + 0.5f) << 11);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_B5G5R5A1_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(a, 0.f, 1.f) * 1.f + 0.5f) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 31.f + 0.5f) << 1) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 31.f + 0.5f) << 6) |
                   ((uint32_t)(CLAMP(b, 0.f, 1.f) * 31.f + 0.5f) << 11);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_A1R5G5B5_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(b, 0.f, 1.f) * 31.f + 0.5f) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 31.f + 0.5f) << 5) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 31.f + 0.5f) << 10) |
                   ((uint32_t)(CLAMP(a, 0.f, 1.f) * 1.f + 0.5f) << 15);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_A4R4G4B4_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(b, 0.f, 1.f) * 15.f + 0.5f) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 15.f + 0.5f) << 4) |
                   ((uint32_t)(CLAMP(r, 0.f, 1.f) * 15.f + 0.5f) << 8) |
                   ((uint32_t)(CLAMP(a, 0.f, 1.f) * 15.f + 0.5f) << 12);
      dw[0] = p | (p << 16);
      break;
   }
   case VK_FORMAT_A4B4G4R4_UNORM_PACK16: {
      uint32_t p = (uint32_t)(CLAMP(r, 0.f, 1.f) * 15.f + 0.5f) |
                   ((uint32_t)(CLAMP(g, 0.f, 1.f) * 15.f + 0.5f) << 4) |
                   ((uint32_t)(CLAMP(b, 0.f, 1.f) * 15.f + 0.5f) << 8) |
                   ((uint32_t)(CLAMP(a, 0.f, 1.f) * 15.f + 0.5f) << 12);
      dw[0] = p | (p << 16);
      break;
   }
   default:
      if (img->is_snorm) {
         dw[0] = tu_a5xx_pack_clear_snorm(c);
      } else {
         dw[0] = tu_a5xx_vk_fmt_is_srgb(img->format)
            ? tu_a5xx_pack_clear_rgba_srgb(c)
            : tu_a5xx_pack_clear_rgba(c);
      }
      if (img->is_bgra) {
         uint32_t r8 = dw[0] & 0xffu;
         uint32_t b8 = (dw[0] >> 16) & 0xffu;
         dw[0] = (dw[0] & 0xff00ff00u) | b8 | (r8 << 16);
      }
      break;
   }

   if (ndw_px == 1) {
      tu_a5xx_clear_image_rect_cpu_dw_cmd(cmd, cs, img, (int32_t)rx, (int32_t)ry,
                                          (int32_t)w, (int32_t)h, dw[0]);
      return;
   }
   uint32_t nsamp = img->samples > 1u ? img->samples : 1u;
   if (cmd && nsamp == 1u && (uint64_t)w * h >= 64u && (img->pitch & 3u) == 0u &&
       tu_a5xx_ensure_fill_pat_cs(cmd->device)) {
      uint32_t tmp[64];
      uint64_t dst = img->iova + (uint64_t)ry * img->pitch + (uint64_t)rx * (ndw_px * 4u);
      uint64_t sz = (uint64_t)h * img->pitch;
      tu_a5xx_mark_pipelines_dirty(cmd);
      unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(cmd->device)->fill_pat_cs.prog);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      if (tu_a5xx_dev_state(cmd->device)->fill_pat_cs.imm_sz_dw > 0) {
         unsigned cndw = tu_a5xx_hw_emit_cs_consts(
            tmp, tu_a5xx_dev_state(cmd->device)->fill_pat_cs.imm_base_reg, tu_a5xx_dev_state(cmd->device)->fill_pat_cs.imm_sz_dw,
            tu_a5xx_dev_state(cmd->device)->fill_pat_cs.imm_values);
         tu_a5xx_emit_dwords(cs, tmp, cndw);
      }
      uint32_t pc[8] = { w, h, img->pitch / 4u, ndw_px, dw[0], dw[1], dw[2], dw[3] };
      ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_dev_state(cmd->device)->fill_pat_cs.pc_reg, 8, pc);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      uint64_t saddrs[1] = { dst };
      uint32_t ssizes[1] = { (uint32_t)MIN2(sz, (uint64_t)UINT32_MAX) };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 1, saddrs, ssizes);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cmd->device)->fill_pat_cs.prog.local_size,
                                        DIV_ROUND_UP(w, 8u), DIV_ROUND_UP(h, 8u), 1u);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      return;
   }
   uint32_t tmp[3 + 64];
   uint32_t max_px_pkt = 64u / ndw_px;
   for (uint32_t y = ry; y < ry + h; y++) {
      uint64_t row = img->iova + (uint64_t)y * img->pitch;
      uint32_t rem = w * nsamp;
      uint64_t px = row + (uint64_t)(rx * nsamp) * (ndw_px * 4u);
      while (rem > 0) {
         uint32_t cnt = MIN2(rem, max_px_pkt);
         unsigned ndw = tu_a5xx_hw_emit_mem_write_pattern(tmp, px, dw, ndw_px, cnt);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
         px += (uint64_t)cnt * (ndw_px * 4u);
         rem -= cnt;
      }
   }
}

static void
tu_a5xx_clear_image_fmt(struct tu_cs *cs, struct tu_a5xx_image *img,
                        uint32_t w, uint32_t h, const VkClearColorValue *c)
{
   tu_a5xx_clear_image_fmt_rect(NULL, cs, img, 0, 0, w, h, c);
}


void
tu_a5xx_clear_image_rect_cpu_dw_cmd(struct tu_cmd_buffer *cmd,
                                    struct tu_cs *cs, struct tu_a5xx_image *img,
                                    int32_t x, int32_t y, int32_t w, int32_t h,
                                    uint32_t dword_val)
{
   uint32_t tmp[2 + 65];
   if (x < 0) { w += x; x = 0; }
   if (y < 0) { h += y; y = 0; }
   if (x + w > (int32_t)img->width) w = (int32_t)img->width - x;
   if (y + h > (int32_t)img->height) h = (int32_t)img->height - y;
   if (w <= 0 || h <= 0)
      return;
   if (img->is_depth && x == 0 && y == 0 &&
       w == (int32_t)img->width && h == (int32_t)img->height) {
      uint32_t sz = (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT)
                       ? img->stencil_offset : img->size;
      uint32_t dwords = sz / 4u;
      uint64_t dst = img->iova;
      while (dwords > 0) {
         uint32_t chunk = MIN2(dwords, 64u);
         unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, dst, dword_val, chunk);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
         dst += (uint64_t)chunk * 4u;
         dwords -= chunk;
      }
      return;
   }
   uint32_t eff_cpp = img->cpp * (img->samples > 1u ? img->samples : 1u);
   uint32_t byte_off = (uint32_t)x * eff_cpp;
   uint32_t byte_len = (uint32_t)w * eff_cpp;
   bool unaligned = ((byte_off & 3u) != 0 || (byte_len & 3u) != 0);
   uint64_t fill_iova = 0;
   if (unaligned && cmd) {
      fill_iova = tu_a5xx_get_staging_iova(cmd->device, 4u);
      unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, fill_iova, dword_val, 1u);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      unsigned fndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(cs, tmp, fndw);
   }
   for (int32_t row = y; row < y + h; row++) {
      uint64_t row_base = img->iova + (uint64_t)row * img->pitch;
      if (unaligned && cmd) {
         uint32_t head = (4u - (byte_off & 3u)) & 3u;
         if (head > byte_len) head = byte_len;
         if (head > 0) {
            tu_a5xx_emit_byte_copy_row(cmd, fill_iova + (byte_off & 3u),
                                       row_base + byte_off, head);
         }
         uint32_t mid_off = byte_off + head;
         uint32_t mid_len = byte_len - head;
         uint32_t dwords = mid_len / 4u;
         uint64_t dst = row_base + mid_off;
         while (dwords > 0) {
            uint32_t chunk = MIN2(dwords, 64u);
            unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, dst, dword_val, chunk);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            dst += (uint64_t)chunk * 4u;
            dwords -= chunk;
         }
         uint32_t tail = mid_len & 3u;
         if (tail > 0) {
            tu_a5xx_emit_byte_copy_row(cmd, fill_iova,
                                       row_base + mid_off + (mid_len & ~3u), tail);
         }
      } else {
         /* Align start/len to 4 bytes */
         uint32_t dwords = (byte_len + 3u) / 4u;
         uint64_t dst = row_base + (byte_off & ~3u);
         while (dwords > 0) {
            uint32_t chunk = MIN2(dwords, 64u);
            unsigned ndw = tu_a5xx_hw_emit_mem_write(tmp, dst, dword_val, chunk);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            dst += (uint64_t)chunk * 4u;
            dwords -= chunk;
         }
      }
   }
}


bool
tu_a5xx_clear_zs_rect_blit2d(struct tu_cmd_buffer *cmd,
                             struct tu_a5xx_image *dimg,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t dword_val, uint32_t zs_mask)
{
   if (dimg->samples > 1u)
      return false;
   if (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT && zs_mask != 0x3u)
      return tu_a5xx_clear_d24s8_rect_masked(cmd, dimg, x, y, w, h, dword_val, zs_mask);
   uint32_t cpp = dimg->cpp;
   if ((cpp != 2u && cpp != 4u) || w == 0 || h == 0)
      return false;
   if (cpp == 2u) {
      uint32_t v16 = dword_val & 0xffffu;
      dword_val = v16 | (v16 << 16);
   }
   uint32_t fill_pitch = ALIGN_POT(w * cpp, 64u);
   uint32_t fill_size = fill_pitch * h;
   uint64_t fill_iova = tu_a5xx_get_staging_iova(cmd->device, fill_size);
   if (!fill_iova)
      return false;
   uint32_t dwords = fill_size / 4u;
   uint64_t fdst = fill_iova;
   uint32_t ctmp[2 + 64];
   while (dwords > 0) {
      uint32_t chunk = MIN2(dwords, 64u);
      unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, fdst, dword_val, chunk);
      tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
      fdst += (uint64_t)chunk * 4u;
      dwords -= chunk;
   }
   unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, fndw);
   unsigned cindw = tu_a5xx_hw_emit_ccu_invalidate(ctmp);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, cindw);
   uint32_t dsize = dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                       ? dimg->stencil_offset : dimg->size;
   uint32_t btmp[128];
   unsigned bndw = tu_a5xx_hw_emit_blit_2d(
      btmp,
      cmd->device->physical_device->info->highest_bank_bit,
      cmd->device->physical_device->info->num_sp_cores,
      cpp, 0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
      fill_iova, fill_pitch, fill_size, w, h,
      0u, 0u,
      dimg->iova, dimg->pitch, dsize,
      x, y, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
   fndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, ctmp, fndw);
   return true;
}

void
tu_a5xx_clear_image_rect_cpu_dw(struct tu_cs *cs, struct tu_a5xx_image *img,
                                int32_t x, int32_t y, int32_t w, int32_t h,
                                uint32_t dword_val)
{
   tu_a5xx_clear_image_rect_cpu_dw_cmd(NULL, cs, img, x, y, w, h, dword_val);
}

bool
tu_a5xx_vk_fmt_is_srgb(VkFormat fmt)
{
   switch (fmt) {
   case VK_FORMAT_R8_SRGB:
   case VK_FORMAT_R8G8_SRGB:
   case VK_FORMAT_R8G8B8_SRGB:
   case VK_FORMAT_B8G8R8_SRGB:
   case VK_FORMAT_R8G8B8A8_SRGB:
   case VK_FORMAT_B8G8R8A8_SRGB:
   case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
      return true;
   default:
      return false;
   }
}


uint64_t
tu_a5xx_iv_iova(const struct tu_a5xx_image_view *iv)
{
   if (!iv || !iv->image)
      return 0;
   const struct tu_a5xx_image *img = iv->image;
   uint32_t lvl = iv->base_mip_level < img->mip_levels ? iv->base_mip_level : 0u;
   uint32_t stride = img->is_3d ? img->mip_slice_size[lvl] : img->layer_size;
   return img->iova + img->mip_offset[lvl] +
          (uint64_t)iv->base_array_layer * stride;
}

static inline uint32_t
tu_a5xx_iv_pitch(const struct tu_a5xx_image_view *iv)
{
   if (!iv || !iv->image)
      return 0;
   const struct tu_a5xx_image *img = iv->image;
   uint32_t lvl = iv->base_mip_level < img->mip_levels ? iv->base_mip_level : 0u;
   return img->mip_pitch[lvl] ? img->mip_pitch[lvl] : img->pitch;
}

static inline uint32_t
tu_a5xx_iv_array_pitch(const struct tu_a5xx_image_view *iv)
{
   if (!iv || !iv->image)
      return 0;
   const struct tu_a5xx_image *img = iv->image;
   uint32_t lvl = iv->base_mip_level < img->mip_levels ? iv->base_mip_level : 0u;
   if (img->is_3d)
      return img->mip_slice_size[lvl] ? img->mip_slice_size[lvl] : img->size;
   return img->layer_size ? (uint32_t)img->layer_size : img->size;
}

static inline bool
tu_a5xx_vk_fmt_is_bgra(VkFormat fmt)
{
   return fmt == VK_FORMAT_B8G8R8A8_UNORM ||
          fmt == VK_FORMAT_B8G8R8A8_SRGB ||
          fmt == VK_FORMAT_B8G8R8A8_SNORM;
}

static void
tu_a5xx_bind_subpass_mrts(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_cmd_state *st,
                          struct tu_a5xx_render_pass *rp,
                          struct tu_a5xx_framebuffer *fb,
                          uint32_t subpass,
                          uint32_t layer_off)
{
   uint32_t tmp[64];
   unsigned ndw;
   struct tu_a5xx_image_view *mrt_ivs[8] = {};
   struct tu_a5xx_image *mrts[8] = {};
   uint32_t mrt_count = 0;

   uint32_t valid_mask = 0;
   if (rp && subpass < rp->subpass_count) {
      uint32_t cc = MIN2(rp->subpasses[subpass].color_count, 8u);
      for (uint32_t c = 0; c < cc; c++) {
         int32_t att = rp->subpasses[subpass].color_att[c];
         if (att >= 0 && (uint32_t)att < fb->attachment_count &&
             fb->attachments[att] && fb->attachments[att]->image &&
             !fb->attachments[att]->image->is_depth) {
            mrt_ivs[c] = fb->attachments[att];
            mrts[c] = fb->attachments[att]->image;
            valid_mask |= (1u << c);
         }
      }
      mrt_count = cc;
   } else {
      for (uint32_t i = 0; i < fb->attachment_count && mrt_count < 8u; i++) {
         if (fb->attachments[i] && fb->attachments[i]->image &&
             !fb->attachments[i]->image->is_depth) {
            mrt_ivs[mrt_count] = fb->attachments[i];
            mrts[mrt_count] = fb->attachments[i]->image;
            valid_mask |= (1u << mrt_count);
            mrt_count++;
         }
      }
   }
   st->mrt_valid_mask = valid_mask;

   if (mrt_count > 0) {
      if (mrts[0]) {
         uint32_t rb_fmt = 0, swap = 0;
         VkFormat m0_fmt = mrt_ivs[0]->format;
         tu_a5xx_hw_vk_to_rb_fmt((uint32_t)m0_fmt, &rb_fmt, &swap);
         uint32_t m0_ap = tu_a5xx_iv_array_pitch(mrt_ivs[0]);
         ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt, swap,
                                         tu_a5xx_vk_fmt_is_srgb(m0_fmt),
                                         tu_a5xx_iv_iova(mrt_ivs[0]) + (uint64_t)layer_off * m0_ap,
                                         tu_a5xx_iv_pitch(mrt_ivs[0]),
                                         m0_ap);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      } else {
         ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      for (uint32_t m = 1; m < mrt_count; m++) {
         if (mrts[m]) {
            uint32_t mfmt = 0, mswap = 0;
            VkFormat mm_fmt = mrt_ivs[m]->format;
            tu_a5xx_hw_vk_to_rb_fmt((uint32_t)mm_fmt, &mfmt, &mswap);
            uint32_t mm_ap = tu_a5xx_iv_array_pitch(mrt_ivs[m]);
            ndw = tu_a5xx_hw_emit_mrt_slot(tmp, m, mfmt, mswap,
                                           tu_a5xx_vk_fmt_is_srgb(mm_fmt),
                                           tu_a5xx_iv_iova(mrt_ivs[m]) + (uint64_t)layer_off * mm_ap,
                                           tu_a5xx_iv_pitch(mrt_ivs[m]),
                                           mm_ap);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         } else {
            ndw = tu_a5xx_hw_emit_mrt_slot(tmp, m, 0xff, 0, false, 0, 0, 0);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
   } else {
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_mrt_count(tmp, mrt_count);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   struct tu_a5xx_image_view *div = NULL;
   struct tu_a5xx_image *dimg = NULL;
   if (rp && subpass < rp->subpass_count) {
      int32_t datt = rp->subpasses[subpass].depth_att;
      if (datt >= 0 && (uint32_t)datt < fb->attachment_count &&
          fb->attachments[datt] && fb->attachments[datt]->image) {
         div = fb->attachments[datt];
         dimg = div->image;
      }
   }
   uint32_t msaa_samples = 1u;
   for (uint32_t m = 0; m < mrt_count; m++) {
      if (mrts[m]) {
         msaa_samples = mrts[m]->samples;
         break;
      }
   }
   if (msaa_samples <= 1u && dimg)
      msaa_samples = dimg->samples;
   ndw = tu_a5xx_hw_emit_msaa(tmp, msaa_samples);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (dimg) {
      uint32_t dlvl = (div && div->base_mip_level < dimg->mip_levels) ? div->base_mip_level : 0u;
      uint32_t dlayer = (div ? div->base_array_layer : 0u) + layer_off;
      uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
      uint32_t dsize = dimg->is_3d
         ? (dimg->mip_slice_size[dlvl] ? dimg->mip_slice_size[dlvl] : dimg->size)
         : (dimg->layer_size ? (uint32_t)dimg->layer_size
                             : (dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                                ? dimg->stencil_offset : dimg->size));
      uint64_t diova = dimg->iova + dimg->mip_offset[dlvl] +
                       (uint64_t)dlayer * dimg->layer_size;
      uint32_t dpitch = dimg->mip_pitch[dlvl] ? dimg->mip_pitch[dlvl] : dimg->pitch;
      if (dimg->format == VK_FORMAT_S8_UINT) {
         dfmt = 4; /* DEPTH5_32 */
         uint32_t dsamp = dimg->samples > 1u ? dimg->samples : 1u;
         dpitch = ALIGN_POT(fb->width * 4u * dsamp, 128u);
         dsize = dpitch * ALIGN_POT(fb->height, 32u);
         diova = tu_a5xx_get_staging_iova(cmd->device, dsize);
      }
      ndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, diova, dpitch, dsize);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (dimg->has_separate_stencil) {
         uint64_t siova = dimg->stencil_iova + dimg->stencil_mip_offset[dlvl] +
                          (uint64_t)dlayer * dimg->stencil_layer_size;
         uint32_t spitch = dimg->stencil_mip_pitch[dlvl] ? dimg->stencil_mip_pitch[dlvl] : dimg->stencil_pitch;
         uint32_t ssize = dimg->stencil_layer_size ? dimg->stencil_layer_size : dimg->stencil_size;
         ndw = tu_a5xx_hw_emit_stencil_buf(tmp, siova, spitch, ssize);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      st->has_depth = (dimg->format != VK_FORMAT_S8_UINT) && !(rp && rp->dyn_no_depth);
      st->has_stencil = (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                         dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                         dimg->format == VK_FORMAT_S8_UINT) && !(rp && rp->dyn_no_stencil);
   } else {
      ndw = tu_a5xx_hw_emit_depth_buf(tmp, 0, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      st->has_depth = false;
      st->has_stencil = false;
   }

   ndw = tu_a5xx_hw_emit_msaa(tmp, msaa_samples);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   st->mrt_count = mrt_count;
   st->mrt0_no_logic_op = (mrt_count > 0 && mrt_ivs[0] &&
                           (tu_a5xx_vk_fmt_is_srgb(mrt_ivs[0]->format) ||
                            vk_format_is_float(mrt_ivs[0]->format)));
   st->gfx_dirty = true;
}

static void
tu_a5xx_depth_ensure_tiled(struct tu_cmd_buffer *cmd,
                           struct tu_a5xx_image *img,
                           bool preserve_contents)
{
   if (!img || !img->is_depth || !img->depth_linear)
      return;

   uint64_t old_mip_offset[16];
   uint32_t old_mip_pitch[16];
   uint32_t old_mip_slice_size[16];
   uint64_t old_layer_size = img->layer_size;
   memcpy(old_mip_offset, img->mip_offset, sizeof(old_mip_offset));
   memcpy(old_mip_pitch, img->mip_pitch, sizeof(old_mip_pitch));
   memcpy(old_mip_slice_size, img->mip_slice_size, sizeof(old_mip_slice_size));

   uint64_t old_st_mip_offset[16];
   uint32_t old_st_mip_pitch[16];
   uint64_t old_st_layer_size = img->stencil_layer_size;
   memcpy(old_st_mip_offset, img->stencil_mip_offset, sizeof(old_st_mip_offset));
   memcpy(old_st_mip_pitch, img->stencil_mip_pitch, sizeof(old_st_mip_pitch));

   /* Restore hardware TILE5_3 layout matching tu_a5xx_CreateImage */
   img->depth_linear = false;
   if (img->mip_levels > 1u && img->samples <= 1u) {
      uint32_t eff_cpp = img->cpp;
      uint32_t cpp_shift = eff_cpp ? (uint32_t)(ffs(eff_cpp) - 1) : 0u;
      uint32_t pa_bytes = (eff_cpp == 1u) ? 128u : MAX2(64u << cpp_shift, 256u);
      img->pitch_align = (uint32_t)(ffs(pa_bytes) - 7);
      uint32_t pitch0 = ALIGN_POT(img->width * eff_cpp, pa_bytes);
      uint64_t running = 0;
      for (uint32_t l = 0; l < img->mip_levels; l++) {
         uint32_t lp = ALIGN_POT(MAX2(1u, pitch0 >> l), pa_bytes);
         uint32_t lh = MAX2(1u, img->height >> l);
         lh = ALIGN_POT(lh, (l == img->mip_levels - 1u || eff_cpp == 1u) ? 32u : 16u);
         img->mip_offset[l] = running;
         img->mip_pitch[l] = lp;
         img->mip_slice_size[l] = lh * lp;
         running += img->mip_slice_size[l];
      }
      img->pitch = img->mip_pitch[0];
      img->layer_size = ALIGN_POT(running, 4096ULL);
      if (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
         uint32_t sp_bytes = 128u;
         uint32_t spitch0 = ALIGN_POT(img->width, sp_bytes);
         uint32_t srun = 0;
         img->stencil_pitch_align = 0;
         for (uint32_t l = 0; l < img->mip_levels; l++) {
            uint32_t lp = ALIGN_POT(MAX2(1u, spitch0 >> l), sp_bytes);
            uint32_t lh = ALIGN_POT(MAX2(1u, img->height >> l), 32u);
            img->stencil_mip_offset[l] = srun;
            img->stencil_mip_pitch[l] = lp;
            srun += lh * lp;
         }
         img->stencil_pitch = img->stencil_mip_pitch[0];
         img->stencil_layer_size = ALIGN_POT(srun, 4096u);
      } else if (img->format == VK_FORMAT_S8_UINT) {
         img->stencil_pitch_align = img->pitch_align;
         img->stencil_pitch = img->pitch;
         img->stencil_layer_size = img->layer_size;
         for (uint32_t l = 0; l < img->mip_levels; l++) {
            img->stencil_mip_offset[l] = img->mip_offset[l];
            img->stencil_mip_pitch[l] = img->mip_pitch[l];
         }
      }
   }

   if (!preserve_contents || img->samples > 1u ||
       (img->cpp != 1u && img->cpp != 2u && img->cpp != 4u))
      return;

   uint32_t hbb = cmd->device->physical_device->info->highest_bank_bit;
   uint32_t nsp = cmd->device->physical_device->info->num_sp_cores;
   uint32_t tmp[128];

   uint64_t total_linear = old_layer_size * img->array_layers;
   uint64_t stg = tu_a5xx_get_staging_iova(cmd->device, total_linear);
   if (stg) {
      unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
      for (uint32_t al = 0; al < img->array_layers; al++) {
         for (uint32_t l = 0; l < img->mip_levels; l++) {
            uint32_t lw = MAX2(1u, img->width >> l);
            uint32_t lh = MAX2(1u, img->height >> l);
            uint64_t soff = old_mip_offset[l] + (uint64_t)al * old_layer_size;
            unsigned bndw = tu_a5xx_hw_emit_blit_2d(
               tmp, hbb, nsp, img->cpp, 0u /* LINEAR */, 0u /* LINEAR */,
               img->iova + soff, old_mip_pitch[l], old_mip_slice_size[l], lw, lh,
               0, 0,
               stg + soff, old_mip_pitch[l], old_mip_slice_size[l],
               0, 0, lw, lh);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, bndw);
            fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
         }
      }
      for (uint32_t al = 0; al < img->array_layers; al++) {
         for (uint32_t l = 0; l < img->mip_levels; l++) {
            uint32_t lw = MAX2(1u, img->width >> l);
            uint32_t lh = MAX2(1u, img->height >> l);
            uint64_t soff = old_mip_offset[l] + (uint64_t)al * old_layer_size;
            uint64_t doff = img->mip_offset[l] + (uint64_t)al * img->layer_size;
            unsigned bndw = tu_a5xx_hw_emit_blit_2d(
               tmp, hbb, nsp, img->cpp, 0u /* LINEAR */, 3u /* TILE5_3 */,
               stg + soff, old_mip_pitch[l], old_mip_slice_size[l], lw, lh,
               0, 0,
               img->iova + doff, img->mip_pitch[l], img->mip_slice_size[l],
               0, 0, lw, lh);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, bndw);
            fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
         }
      }
   }

   if (img->format == VK_FORMAT_D32_SFLOAT_S8_UINT && img->has_separate_stencil) {
      uint64_t st_total = old_st_layer_size * img->array_layers;
      uint64_t sstg = tu_a5xx_get_staging_iova(cmd->device, st_total);
      if (sstg) {
         for (uint32_t al = 0; al < img->array_layers; al++) {
            for (uint32_t l = 0; l < img->mip_levels; l++) {
               uint32_t lw = MAX2(1u, img->width >> l);
               uint32_t lh = MAX2(1u, img->height >> l);
               uint32_t ssz = ALIGN_POT(lh, 32u) * old_st_mip_pitch[l];
               uint64_t soff = old_st_mip_offset[l] + (uint64_t)al * old_st_layer_size;
               unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                  tmp, hbb, nsp, 1u, 0u, 0u,
                  img->stencil_iova + soff, old_st_mip_pitch[l], ssz, lw, lh,
                  0, 0,
                  sstg + soff, old_st_mip_pitch[l], ssz,
                  0, 0, lw, lh);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, bndw);
               unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
            }
         }
         for (uint32_t al = 0; al < img->array_layers; al++) {
            for (uint32_t l = 0; l < img->mip_levels; l++) {
               uint32_t lw = MAX2(1u, img->width >> l);
               uint32_t lh = MAX2(1u, img->height >> l);
               uint32_t ssz = ALIGN_POT(lh, 32u) * old_st_mip_pitch[l];
               uint32_t dsz = ALIGN_POT(lh, 32u) * img->stencil_mip_pitch[l];
               uint64_t soff = old_st_mip_offset[l] + (uint64_t)al * old_st_layer_size;
               uint64_t doff = img->stencil_mip_offset[l] + (uint64_t)al * img->stencil_layer_size;
               unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                  tmp, hbb, nsp, 1u, 0u, 3u,
                  sstg + soff, old_st_mip_pitch[l], ssz, lw, lh,
                  0, 0,
                  img->stencil_iova + doff, img->stencil_mip_pitch[l], dsz,
                  0, 0, lw, lh);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, bndw);
               unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
            }
         }
      }
   }

   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBeginRenderPass(VkCommandBuffer commandBuffer,
                           const VkRenderPassBeginInfo *pRenderPassBegin,
                           VkSubpassContents contents)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_framebuffer, fb, pRenderPassBegin->framebuffer);
   VK_FROM_HANDLE(tu_a5xx_render_pass, rp, pRenderPassBegin->renderPass);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (st->imageless_fb) {
      free(st->imageless_fb);
      st->imageless_fb = NULL;
   }
   const VkRenderPassAttachmentBeginInfo *abi =
      vk_find_struct_const(pRenderPassBegin->pNext, RENDER_PASS_ATTACHMENT_BEGIN_INFO);
   if (fb && abi && abi->attachmentCount > 0 && abi->pAttachments) {
      struct tu_a5xx_framebuffer *ifb = (struct tu_a5xx_framebuffer *)calloc(
         1, sizeof(*ifb) + abi->attachmentCount * sizeof(ifb->attachments[0]));
      if (ifb) {
         ifb->width = fb->width;
         ifb->height = fb->height;
         ifb->layers = fb->layers;
         ifb->attachment_count = abi->attachmentCount;
         for (uint32_t a = 0; a < abi->attachmentCount; a++) {
            VK_FROM_HANDLE(tu_a5xx_image_view, iv, abi->pAttachments[a]);
            ifb->attachments[a] = iv;
         }
         st->imageless_fb = ifb;
         fb = ifb;
      }
   }
   st->fb = fb;
   st->rp = rp;
   st->rp_area = pRenderPassBegin->renderArea;
   st->cur_subpass = 0;
   st->gfx_dirty = true;
   st->vtx_dirty = true;

   if (!fb)
      return;

   /* Hardware depth/stencil attachments always render in TILE5_3; transition
    * any depth attachment that was previously uploaded linearly by
    * CmdCopyBufferToImage back to TILE5_3 before clearing or rendering.
    */
   for (uint32_t a = 0; a < fb->attachment_count; a++) {
      if (!fb->attachments[a] || !fb->attachments[a]->image)
         continue;
      struct tu_a5xx_image *adimg = fb->attachments[a]->image;
      if (adimg->is_depth && adimg->depth_linear) {
         bool preserve = !rp || a >= rp->attachment_count ||
            rp->load_ops[a] == VK_ATTACHMENT_LOAD_OP_LOAD ||
            rp->stencil_load_ops[a] == VK_ATTACHMENT_LOAD_OP_LOAD;
         tu_a5xx_depth_ensure_tiled(cmd, adimg, preserve);
      }
   }

   int color_idx = -1, depth_idx = -1;
   uint32_t color_count = 0;
   int color_idxs[8];
   if (rp && rp->subpass_count > 0) {
      const auto *sp = &rp->subpasses[0];
      uint32_t cc = MIN2(sp->color_count, 8u);
      for (uint32_t c = 0; c < cc; c++) {
         int32_t ca = sp->color_att[c];
         if (ca < 0 || (uint32_t)ca >= fb->attachment_count ||
             !fb->attachments[ca] || !fb->attachments[ca]->image) {
            color_idxs[c] = -1;
            continue;
         }
         color_idxs[c] = ca;
         if (color_idx < 0) color_idx = ca;
      }
      color_count = cc;
      if (sp->depth_att >= 0 && (uint32_t)sp->depth_att < fb->attachment_count &&
          fb->attachments[sp->depth_att] && fb->attachments[sp->depth_att]->image) {
         depth_idx = sp->depth_att;
      }
   }
   if (!rp && color_count == 0 && depth_idx < 0) {
      for (uint32_t i = 0; i < fb->attachment_count; i++) {
         if (!fb->attachments[i] || !fb->attachments[i]->image)
            continue;
         if (fb->attachments[i]->image->is_depth) {
            if (depth_idx < 0) depth_idx = (int)i;
         } else {
            if (color_idx < 0) color_idx = (int)i;
            if (color_count < 8u)
               color_idxs[color_count++] = (int)i;
         }
      }
   }

   struct tu_a5xx_image *cimg = color_idx >= 0 ? fb->attachments[color_idx]->image : NULL;
   struct tu_a5xx_image *dimg = depth_idx >= 0 ? fb->attachments[depth_idx]->image : NULL;

   uint32_t tmp[256];
   /* Prep with color image if present, else depth image dimensions */
   struct tu_a5xx_image *ref = cimg ? cimg : dimg;
   if (!ref) {
      st->mrt_count = 0;
      st->mrt_valid_mask = 0;
      st->has_depth = false;
      st->has_stencil = false;
      uint32_t w = fb->width ? fb->width : 1u;
      uint32_t h = fb->height ? fb->height : 1u;
      unsigned ndw = tu_a5xx_hw_emit_sysmem_prep(
         tmp, cmd->device->physical_device->info->num_sp_cores,
         w, h, 0, 0, 0, false);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_buf(tmp, 0, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (!st->has_vp) {
         st->vp_x = 0.0f; st->vp_y = 0.0f;
         st->vp_w = (float)w; st->vp_h = (float)h;
         st->vp_min_z = 0.0f; st->vp_max_z = 1.0f;
         st->sc_x = 0; st->sc_y = 0;
         st->sc_w = w; st->sc_h = h;
      }
      ndw = tu_a5xx_hw_emit_viewport_scissor(
         tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
         st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      return;
   }

   /* GMEM tile-based rendering fast path for large single-color (+ optional depth) passes */
   const struct tu_a5xx_image_view *civ = color_idx >= 0 ? fb->attachments[color_idx] : NULL;
   VkFormat cfmt = civ ? civ->format : (cimg ? cimg->format : VK_FORMAT_UNDEFINED);
   const char *gmem_env = getenv("TU_A5XX_GMEM");
   bool allow_gmem = (!gmem_env || gmem_env[0] != '0');
   bool gmem_full_ra = (pRenderPassBegin->renderArea.offset.x == 0 &&
                        pRenderPassBegin->renderArea.offset.y == 0 &&
                        pRenderPassBegin->renderArea.extent.width == fb->width &&
                        pRenderPassBegin->renderArea.extent.height == fb->height);
   bool gmem_ok = allow_gmem && gmem_full_ra && fb->layers <= 1u &&
      (!rp || (rp->subpass_count <= 1u && !rp->has_input_att && !rp->has_self_dep && !rp->all_view_mask)) &&
      fb->width >= 256u && fb->height >= 256u &&
      color_count == 1u && cimg && cimg->cpp == 4u && cimg->samples == 1u &&
      (cfmt == VK_FORMAT_R8G8B8A8_UNORM ||
       cfmt == VK_FORMAT_B8G8R8A8_UNORM ||
       cfmt == VK_FORMAT_A8B8G8R8_UNORM_PACK32) &&
      fb->attachments[color_idx]->base_array_layer == 0u &&
      fb->attachments[color_idx]->base_mip_level == 0u &&
      (!dimg || (dimg->samples == 1u &&
                 fb->attachments[depth_idx]->base_array_layer == 0u &&
                 fb->attachments[depth_idx]->base_mip_level == 0u)) &&
      (!dimg || (!dimg->has_separate_stencil &&
                 (dimg->format == VK_FORMAT_D16_UNORM ||
                  dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                  dimg->format == VK_FORMAT_X8_D24_UNORM_PACK32 ||
                  dimg->format == VK_FORMAT_D32_SFLOAT))) &&
      (!rp || (uint32_t)color_idx >= rp->attachment_count ||
       rp->load_ops[color_idx] == VK_ATTACHMENT_LOAD_OP_CLEAR) &&
      (!dimg || !rp || (uint32_t)depth_idx >= rp->attachment_count ||
       (rp->load_ops[depth_idx] != VK_ATTACHMENT_LOAD_OP_LOAD &&
        (dimg->format != VK_FORMAT_D24_UNORM_S8_UINT ||
         rp->stencil_load_ops[depth_idx] != VK_ATTACHMENT_LOAD_OP_LOAD)));

   if (gmem_ok) {
      if (dimg && dimg->depth_linear)
         tu_a5xx_depth_ensure_tiled(cmd, dimg, false);
      uint32_t rb_fmt = 0, swap = 0;
      tu_a5xx_hw_vk_to_rb_fmt((uint32_t)cfmt, &rb_fmt, &swap);
      uint32_t dfmt = dimg ? tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format) : 0;
      st->gmem_active = true;
      st->gmem_cimg = cimg;
      st->gmem_dimg = dimg;
      st->gmem_width = fb->width;
      st->gmem_height = fb->height;
      st->gmem_bin_w = 128u;
      st->gmem_bin_h = dimg ? 128u : 256u;
      st->gmem_rb_fmt = rb_fmt;
      st->gmem_swap = swap;
      st->gmem_srgb = tu_a5xx_vk_fmt_is_srgb(cfmt);
      st->gmem_depth_fmt = dfmt;
      st->gmem_depth_cpp = dimg ? dimg->cpp : 0;
      st->gmem_clear_color = false;
      st->gmem_clear_rgba = 0;
      st->gmem_has_gs = false;
      st->gmem_has_xfb = false;
      if (rp && (uint32_t)color_idx < rp->attachment_count &&
          rp->load_ops[color_idx] == VK_ATTACHMENT_LOAD_OP_CLEAR &&
          (uint32_t)color_idx < pRenderPassBegin->clearValueCount &&
          pRenderPassBegin->pClearValues) {
         st->gmem_clear_color = true;
         st->gmem_clear_rgba =
            tu_a5xx_pack_clear_rgba(&pRenderPassBegin->pClearValues[color_idx].color);
      }
      st->gmem_clear_depth = false;
      st->gmem_clear_zs = 0;
      st->gmem_clear_zs_mask = 0;
      if (dimg && rp && (uint32_t)depth_idx < rp->attachment_count &&
          (uint32_t)depth_idx < pRenderPassBegin->clearValueCount &&
          pRenderPassBegin->pClearValues) {
         bool clear_d = (rp->load_ops[depth_idx] == VK_ATTACHMENT_LOAD_OP_CLEAR);
         bool clear_s = (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT &&
                         rp->stencil_load_ops[depth_idx] == VK_ATTACHMENT_LOAD_OP_CLEAR);
         if (clear_d || clear_s) {
            const VkClearDepthStencilValue *ds =
               &pRenderPassBegin->pClearValues[depth_idx].depthStencil;
            st->gmem_clear_depth = true;
            st->gmem_clear_zs = tu_a5xx_pack_clear_depth_dword(
               dimg->format, ds->depth, ds->stencil);
            st->gmem_clear_zs_mask = (clear_d ? 0x1u : 0u) | (clear_s ? 0x2u : 0u);
         }
      }
      st->mrt_count = 1u;
      st->mrt_valid_mask = 1u;
      st->mrt0_no_logic_op = (cimg &&
                              (tu_a5xx_vk_fmt_is_srgb(cfmt) ||
                               vk_format_is_float(cfmt)));
      st->has_depth = dimg && (dimg->format != VK_FORMAT_S8_UINT) && !(rp && rp->dyn_no_depth);
      st->has_stencil = dimg && (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                                 dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                                 dimg->format == VK_FORMAT_S8_UINT) && !(rp && rp->dyn_no_stencil);
      st->gmem_saved_cs = cmd->cs;
      tu_cs_init(&st->gmem_rp_cs, cmd->device, TU_CS_MODE_GROW, 4096, "a5xx_gmem_rp");
      tu_cs_begin(&st->gmem_rp_cs);
      cmd->cs = st->gmem_rp_cs;
      if (!st->has_vp) {
         st->vp_x = 0.0f; st->vp_y = 0.0f;
         st->vp_w = (float)fb->width; st->vp_h = (float)fb->height;
         st->vp_min_z = 0.0f; st->vp_max_z = 1.0f;
         st->sc_x = 0; st->sc_y = 0;
         st->sc_w = fb->width; st->sc_h = fb->height;
      }
      unsigned ndw = tu_a5xx_hw_emit_viewport_scissor(
         tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
         st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      return;
   }

   uint64_t c_iova = tu_a5xx_iv_iova(civ);
   uint32_t c_pitch = tu_a5xx_iv_pitch(civ);
   unsigned ndw = tu_a5xx_hw_emit_sysmem_prep(
      tmp, cmd->device->physical_device->info->num_sp_cores,
      fb->width, fb->height,
      c_iova, c_pitch,
      tu_a5xx_iv_array_pitch(civ), cimg ? tu_a5xx_vk_fmt_is_bgra(cfmt) : false);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (color_count > 0 && color_idxs[0] >= 0 &&
       fb->attachments[color_idxs[0]] && fb->attachments[color_idxs[0]]->image) {
      const struct tu_a5xx_image_view *c0iv = fb->attachments[color_idxs[0]];
      VkFormat c0fmt = c0iv->format;
      uint32_t rb_fmt = 0, swap = 0;
      tu_a5xx_hw_vk_to_rb_fmt((uint32_t)c0fmt, &rb_fmt, &swap);
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt, swap,
                                      tu_a5xx_vk_fmt_is_srgb(c0fmt),
                                      tu_a5xx_iv_iova(c0iv),
                                      tu_a5xx_iv_pitch(c0iv),
                                      tu_a5xx_iv_array_pitch(c0iv));
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else {
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }

   if (color_count > 1u) {
      for (uint32_t m = 1; m < color_count; m++) {
         if (color_idxs[m] >= 0 && fb->attachments[color_idxs[m]] &&
             fb->attachments[color_idxs[m]]->image) {
            const struct tu_a5xx_image_view *miv = fb->attachments[color_idxs[m]];
            VkFormat m_vk_fmt = miv->format;
            uint32_t mfmt = 0, mswap = 0;
            tu_a5xx_hw_vk_to_rb_fmt((uint32_t)m_vk_fmt, &mfmt, &mswap);
            ndw = tu_a5xx_hw_emit_mrt_slot(tmp, m, mfmt, mswap,
                                           tu_a5xx_vk_fmt_is_srgb(m_vk_fmt),
                                           tu_a5xx_iv_iova(miv), tu_a5xx_iv_pitch(miv),
                                           tu_a5xx_iv_array_pitch(miv));
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         } else {
            ndw = tu_a5xx_hw_emit_mrt_slot(tmp, m, 0xff, 0, false, 0, 0, 0);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
      ndw = tu_a5xx_hw_emit_mrt_count(tmp, color_count);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   {
      uint32_t msaa_samples = cimg ? cimg->samples : (dimg ? dimg->samples : 1u);
      ndw = tu_a5xx_hw_emit_msaa(tmp, msaa_samples);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   st->mrt_count = color_count;
   st->mrt_valid_mask = 0;
   for (uint32_t mi = 0; mi < color_count && mi < 8u; mi++)
      if (color_idxs[mi] >= 0 && fb->attachments[color_idxs[mi]] &&
          fb->attachments[color_idxs[mi]]->image)
         st->mrt_valid_mask |= (1u << mi);
   st->mrt0_no_logic_op = (cimg &&
                           (tu_a5xx_vk_fmt_is_srgb(cfmt) ||
                            vk_format_is_float(cfmt)));
   st->has_depth = dimg && (dimg->format != VK_FORMAT_S8_UINT) && !(rp && rp->dyn_no_depth);
   st->has_stencil = dimg && (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                              dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                              dimg->format == VK_FORMAT_S8_UINT) && !(rp && rp->dyn_no_stencil);

   if (dimg) {
      const struct tu_a5xx_image_view *div = (depth_idx >= 0) ? fb->attachments[depth_idx] : NULL;
      uint32_t dlvl = (div && div->base_mip_level < dimg->mip_levels) ? div->base_mip_level : 0u;
      uint32_t dlayer = div ? div->base_array_layer : 0u;
      uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
      uint32_t dsize = dimg->is_3d
         ? (dimg->mip_slice_size[dlvl] ? dimg->mip_slice_size[dlvl] : dimg->size)
         : (dimg->layer_size ? (uint32_t)dimg->layer_size
                             : (dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                                ? dimg->stencil_offset : dimg->size));
      uint64_t diova = dimg->iova + dimg->mip_offset[dlvl] +
                       (uint64_t)dlayer * dimg->layer_size;
      uint32_t dpitch = dimg->mip_pitch[dlvl] ? dimg->mip_pitch[dlvl] : dimg->pitch;
      if (dimg->format == VK_FORMAT_S8_UINT) {
         /* A5xx requires a non-NONE depth format for separate S8 writes. */
         dfmt = 4; /* DEPTH5_32 */
         uint32_t dsamp = dimg->samples > 1u ? dimg->samples : 1u;
         dpitch = ALIGN_POT(fb->width * 4u * dsamp, 128u);
         dsize = dpitch * ALIGN_POT(fb->height, 32u);
         diova = tu_a5xx_get_staging_iova(cmd->device, dsize);
      }
      ndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, diova, dpitch, dsize);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (dimg->has_separate_stencil) {
         uint64_t siova = dimg->stencil_iova + dimg->stencil_mip_offset[dlvl] +
                          (uint64_t)dlayer * dimg->stencil_layer_size;
         uint32_t spitch = dimg->stencil_mip_pitch[dlvl] ? dimg->stencil_mip_pitch[dlvl] : dimg->stencil_pitch;
         uint32_t ssize = dimg->stencil_layer_size ? dimg->stencil_layer_size : dimg->stencil_size;
         ndw = tu_a5xx_hw_emit_stencil_buf(tmp, siova, spitch, ssize);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }

   uint32_t ra_x = MAX2(0, pRenderPassBegin->renderArea.offset.x);
   uint32_t ra_y = MAX2(0, pRenderPassBegin->renderArea.offset.y);
   uint32_t ra_w = pRenderPassBegin->renderArea.extent.width;
   uint32_t ra_h = pRenderPassBegin->renderArea.extent.height;
   if (ra_x < fb->width && ra_x + ra_w > fb->width) ra_w = fb->width - ra_x;
   if (ra_y < fb->height && ra_y + ra_h > fb->height) ra_h = fb->height - ra_y;
   bool full_ra = (ra_x == 0 && ra_y == 0 && ra_w == fb->width && ra_h == fb->height);

   if (rp && pRenderPassBegin->pClearValues) {
      bool rt0_dirty = false;
      for (uint32_t a = 0; a < rp->attachment_count &&
                           a < fb->attachment_count &&
                           a < pRenderPassBegin->clearValueCount; a++) {
         if (rp->load_ops[a] != VK_ATTACHMENT_LOAD_OP_CLEAR)
            continue;
         const struct tu_a5xx_image_view *aiv = fb->attachments[a];
         if (!aiv || !aiv->image || aiv->image->is_depth)
            continue;
         struct tu_a5xx_image *aimg = aiv->image;
         VkFormat afmt = aiv->format;
         bool a_snorm = vk_format_is_snorm(afmt);
         uint64_t a_iova = tu_a5xx_iv_iova(aiv);
         uint32_t a_pitch = tu_a5xx_iv_pitch(aiv);
         uint32_t a_lvl = aiv->base_mip_level < aimg->mip_levels ? aiv->base_mip_level : 0u;
         uint32_t a_stride = aimg->is_3d ? aimg->mip_slice_size[a_lvl] : aimg->layer_size;
         uint32_t clr_mask = (rp->att_view_masks && rp->att_view_masks[a])
            ? rp->att_view_masks[a] : rp->all_view_mask;
         if (!full_ra || a_snorm || aimg->cpp != 4u ||
             vk_format_is_int(afmt) ||
             afmt == VK_FORMAT_R32_SFLOAT ||
             afmt == VK_FORMAT_R16G16_SFLOAT ||
             afmt == VK_FORMAT_R16G16_UNORM ||
             afmt == VK_FORMAT_R16G16_SNORM ||
             afmt == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
             afmt == VK_FORMAT_A2R10G10B10_UNORM_PACK32 ||
             afmt == VK_FORMAT_B10G11R11_UFLOAT_PACK32) {
            uint64_t saved_iova = aimg->iova;
            uint32_t saved_pitch = aimg->pitch;
            uint32_t saved_w = aimg->width;
            uint32_t saved_h = aimg->height;
            VkFormat saved_fmt = aimg->format;
            bool saved_snorm = aimg->is_snorm;
            bool saved_bgra = aimg->is_bgra;
            aimg->pitch = a_pitch;
            aimg->width = fb->width;
            aimg->height = fb->height;
            aimg->format = afmt;
            aimg->is_snorm = a_snorm;
            aimg->is_bgra = tu_a5xx_vk_fmt_is_bgra(afmt);
            uint32_t fl_cnt = clr_mask ? 32u : fb->layers;
            for (uint32_t fl = 0; fl < fl_cnt; fl++) {
               if (clr_mask && !(clr_mask & (1u << fl)))
                  continue;
               aimg->iova = a_iova + (uint64_t)fl * a_stride;
               tu_a5xx_clear_image_fmt_rect(cmd, &cmd->cs, aimg, ra_x, ra_y, ra_w, ra_h,
                                            &pRenderPassBegin->pClearValues[a].color);
            }
            aimg->iova = saved_iova;
            aimg->pitch = saved_pitch;
            aimg->width = saved_w;
            aimg->height = saved_h;
            aimg->format = saved_fmt;
            aimg->is_snorm = saved_snorm;
            aimg->is_bgra = saved_bgra;
            ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         } else {
            uint32_t rgba = tu_a5xx_vk_fmt_is_srgb(afmt)
               ? tu_a5xx_pack_clear_rgba_srgb(&pRenderPassBegin->pClearValues[a].color)
               : tu_a5xx_pack_clear_rgba(&pRenderPassBegin->pClearValues[a].color);
            uint32_t rb_fmt_clr = 0, swap_clr = 0;
            tu_a5xx_hw_vk_to_rb_fmt((uint32_t)afmt, &rb_fmt_clr, &swap_clr);
            uint32_t fl_cnt = clr_mask ? 32u : fb->layers;
            for (uint32_t fl = 0; fl < fl_cnt; fl++) {
               if (clr_mask && !(clr_mask & (1u << fl)))
                  continue;
               uint64_t liova = a_iova + (uint64_t)fl * a_stride;
               if (color_count == 0 || (int)a != color_idxs[0] || fl > 0) {
                  ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt_clr, swap_clr,
                                                  tu_a5xx_vk_fmt_is_srgb(afmt),
                                                  liova, a_pitch, aimg->size);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                  ndw = tu_a5xx_hw_emit_msaa(tmp, aimg->samples);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                  rt0_dirty = true;
               }
               if (full_ra) {
                  ndw = tu_a5xx_hw_emit_clear_mrt0(tmp, fb->width, fb->height, rgba,
                                                   cmd->device->global_bo->iova);
               } else {
                  ndw = tu_a5xx_hw_emit_clear_mrt0_rect(tmp, ra_x, ra_y, ra_w, ra_h,
                                                        rgba, cmd->device->global_bo->iova);
               }
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }
         }
      }
      if (rt0_dirty) {
         if (color_count > 0 && color_idxs[0] >= 0 &&
             fb->attachments[color_idxs[0]] && fb->attachments[color_idxs[0]]->image) {
            const struct tu_a5xx_image_view *c0iv = fb->attachments[color_idxs[0]];
            VkFormat c0fmt = c0iv->format;
            uint32_t rb_fmt_clr = 0, swap_clr = 0;
            tu_a5xx_hw_vk_to_rb_fmt((uint32_t)c0fmt, &rb_fmt_clr, &swap_clr);
            ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt_clr, swap_clr,
                                            tu_a5xx_vk_fmt_is_srgb(c0fmt),
                                            tu_a5xx_iv_iova(c0iv),
                                            tu_a5xx_iv_pitch(c0iv),
                                            tu_a5xx_iv_array_pitch(c0iv));
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         } else {
            ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
         uint32_t msaa_samples = cimg ? cimg->samples : (dimg ? dimg->samples : 1u);
         ndw = tu_a5xx_hw_emit_msaa(tmp, msaa_samples);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }

   if (rp && pRenderPassBegin->pClearValues) {
      bool depth_dirty = false;
      bool any_cleared = false;
      for (uint32_t a = 0; a < fb->attachment_count && a < rp->attachment_count &&
           a < pRenderPassBegin->clearValueCount; a++) {
         if (!fb->attachments[a] || !fb->attachments[a]->image ||
             !fb->attachments[a]->image->is_depth)
            continue;
         const struct tu_a5xx_image_view *adiv = fb->attachments[a];
         struct tu_a5xx_image *adimg = adiv->image;
         bool clr_d = (rp->load_ops[a] == VK_ATTACHMENT_LOAD_OP_CLEAR);
         bool clr_s = (rp->stencil_load_ops[a] == VK_ATTACHMENT_LOAD_OP_CLEAR);
         if (!clr_d && !clr_s)
            continue;
         uint32_t d_lvl = adiv->base_mip_level < adimg->mip_levels ? adiv->base_mip_level : 0u;
         uint32_t d_w = MAX2(1u, adimg->width >> d_lvl);
         uint32_t d_h = MAX2(1u, adimg->height >> d_lvl);
         uint32_t d_pitch = adimg->mip_pitch[d_lvl] ? adimg->mip_pitch[d_lvl] : adimg->pitch;
         uint32_t d_size = adimg->mip_slice_size[d_lvl] ? adimg->mip_slice_size[d_lvl]
            : ((adimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT) ? adimg->stencil_offset : adimg->size);
         uint32_t d_base_layer = adiv->base_array_layer;
         uint32_t fb_layers = fb->layers ? fb->layers : 1u;
         uint32_t d_clr_mask = (rp->att_view_masks && rp->att_view_masks[a])
            ? rp->att_view_masks[a] : rp->all_view_mask;
         uint32_t d_fl_cnt = d_clr_mask ? 32u : fb_layers;
         const VkClearDepthStencilValue *ds = &pRenderPassBegin->pClearValues[a].depthStencil;
         if ((clr_d || (clr_s && adimg->format == VK_FORMAT_D24_UNORM_S8_UINT)) &&
             adimg->format != VK_FORMAT_S8_UINT) {
            uint32_t val = tu_a5xx_pack_clear_depth_dword(adimg->format, ds->depth, ds->stencil);
            uint32_t zs_mask = 0;
            if (clr_d) zs_mask |= 0x1u;
            if (clr_s && adimg->format == VK_FORMAT_D24_UNORM_S8_UINT) zs_mask |= 0x2u;
            uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)adimg->format);
            uint64_t saved_iova = adimg->iova;
            uint32_t saved_pitch = adimg->pitch;
            uint32_t saved_w = adimg->width;
            uint32_t saved_h = adimg->height;
            uint32_t saved_size = adimg->size;
            adimg->pitch = d_pitch;
            adimg->width = d_w;
            adimg->height = d_h;
            adimg->size = d_size;
            for (uint32_t fl = 0; fl < d_fl_cnt; fl++) {
               if (d_clr_mask && !(d_clr_mask & (1u << fl)))
                  continue;
               uint32_t al = d_base_layer + fl;
               if (al >= adimg->array_layers)
                  break;
               uint64_t liova = saved_iova + adimg->mip_offset[d_lvl] +
                                (uint64_t)al * adimg->layer_size;
               adimg->iova = liova;
               if (adimg->depth_linear) {
                  if (adimg->format == VK_FORMAT_D24_UNORM_S8_UINT && zs_mask != 0x3u) {
                     tu_a5xx_clear_d24s8_rect_masked(cmd, adimg, ra_x, ra_y, ra_w, ra_h, val, zs_mask);
                  } else {
                     tu_a5xx_clear_image_rect_cpu_dw_cmd(cmd, &cmd->cs, adimg, ra_x, ra_y, ra_w, ra_h, val);
                  }
               } else {
                  bool need_3d_zs = (ra_x & 15u) || (ra_y & 3u) || (ra_w & 15u) || (ra_h & 3u) ||
                                    (adimg->format == VK_FORMAT_D24_UNORM_S8_UINT &&
                                     adimg->samples > 1u && zs_mask != 0x3u);
                  if (need_3d_zs &&
                      tu_a5xx_clear_zs_rect_3d(
                         cmd, adimg->format, adimg->samples, liova, d_pitch, d_size,
                         ra_x, ra_y, ra_w, ra_h,
                         (zs_mask & 0x1u) != 0, (zs_mask & 0x2u) != 0,
                         ds->depth, ds->stencil)) {
                     depth_dirty = true;
                     st->vtx_dirty = true;
                  } else {
                     if ((int)a != depth_idx || al != 0 || d_lvl != 0) {
                        ndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, liova, d_pitch, d_size);
                        tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                        depth_dirty = true;
                     }
                     ndw = tu_a5xx_hw_emit_msaa(tmp, adimg->samples);
                     tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                     ndw = tu_a5xx_hw_emit_clear_zs_rect(tmp, ra_x, ra_y, ra_w, ra_h,
                                                         val, zs_mask, cmd->device->global_bo->iova);
                     tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                  }
               }
            }
            adimg->iova = saved_iova;
            adimg->pitch = saved_pitch;
            adimg->width = saved_w;
            adimg->height = saved_h;
            adimg->size = saved_size;
            any_cleared = true;
         }
         if (clr_s && adimg->has_separate_stencil) {
            uint32_t sb = ds->stencil & 0xffu;
            uint32_t sval = sb | (sb << 8) | (sb << 16) | (sb << 24);
            uint32_t spitch = adimg->stencil_mip_pitch[d_lvl] ? adimg->stencil_mip_pitch[d_lvl] : adimg->stencil_pitch;
            uint32_t ssize = (adimg->mip_levels > 1u)
               ? (spitch * ALIGN_POT(d_h, 32u))
               : (adimg->stencil_layer_size ? adimg->stencil_layer_size : adimg->stencil_size);
            bool full_st = (ra_x == 0 && ra_y == 0 &&
                            ra_w == d_w && ra_h == d_h);
            uint32_t st_tile = adimg->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
            uint32_t st_cpp = adimg->samples > 1u ? adimg->samples : 1u;
            uint32_t fill_pitch = 0, fill_size = 0;
            uint64_t fill_iova = 0;
            if (!full_st && st_tile != 0u) {
               fill_pitch = ALIGN_POT(ra_w * st_cpp, 64u);
               fill_size = fill_pitch * ra_h;
               fill_iova = tu_a5xx_get_staging_iova(cmd->device, fill_size);
               if (fill_iova) {
                  uint32_t dwords = fill_size / 4u;
                  uint64_t fdst = fill_iova;
                  uint32_t ctmp[2 + 64];
                  while (dwords > 0) {
                     uint32_t chunk = MIN2(dwords, 64u);
                     unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, fdst, sval, chunk);
                     tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                     fdst += (uint64_t)chunk * 4u;
                     dwords -= chunk;
                  }
                  unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, fndw);
                  unsigned cindw = tu_a5xx_hw_emit_ccu_invalidate(ctmp);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cindw);
               }
            }
            for (uint32_t fl = 0; fl < d_fl_cnt; fl++) {
               if (d_clr_mask && !(d_clr_mask & (1u << fl)))
                  continue;
               uint32_t al = d_base_layer + fl;
               if (al >= adimg->array_layers)
                  break;
               uint64_t sbase = adimg->stencil_iova + adimg->stencil_mip_offset[d_lvl] +
                                (uint64_t)al * adimg->stencil_layer_size;
               if (full_st) {
                  uint32_t dwords = ssize / 4u;
                  uint64_t dst = sbase;
                  uint32_t ctmp[2 + 64];
                  while (dwords > 0) {
                     uint32_t chunk = MIN2(dwords, 64u);
                     unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, dst, sval, chunk);
                     tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                     dst += (uint64_t)chunk * 4u;
                     dwords -= chunk;
                  }
               } else if (fill_iova) {
                  uint32_t btmp[128];
                  unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                     btmp,
                     cmd->device->physical_device->info->highest_bank_bit,
                     cmd->device->physical_device->info->num_sp_cores,
                     st_cpp, 0u /* TILE5_LINEAR */, st_tile,
                     fill_iova, fill_pitch, fill_size, ra_w, ra_h,
                     0u, 0u,
                     sbase, spitch, ssize,
                     ra_x, ra_y, ra_w, ra_h);
                  tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
                  unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
                  tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
               } else {
                  for (uint32_t y = ra_y; y < ra_y + ra_h; y++) {
                     uint64_t row_addr = sbase + (uint64_t)y * spitch + ra_x;
                     uint32_t rem = ra_w;
                     while (rem >= 4u && (row_addr & 3u) == 0) {
                        uint32_t chunk = MIN2(rem / 4u, 64u);
                        uint32_t ctmp[2 + 64];
                        unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, row_addr, sval, chunk);
                        tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                        row_addr += (uint64_t)chunk * 4u;
                        rem -= chunk * 4u;
                     }
                     while (rem > 0) {
                        uint64_t fi = tu_a5xx_get_staging_iova(cmd->device, 4u);
                        uint32_t ctmp[4];
                        unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, fi, sval, 1u);
                        tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                        tu_a5xx_emit_byte_copy_row(cmd, fi, row_addr, 1u);
                        row_addr++;
                        rem--;
                     }
                  }
               }
            }
            any_cleared = true;
         }
      }
      if (depth_dirty && dimg) {
         const struct tu_a5xx_image_view *div =
            (depth_idx >= 0) ? fb->attachments[depth_idx] : NULL;
         uint32_t dlvl = (div && div->base_mip_level < dimg->mip_levels)
            ? div->base_mip_level : 0u;
         uint32_t dlayer = div ? div->base_array_layer : 0u;
         uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
         uint32_t dsize = dimg->is_3d
            ? (dimg->mip_slice_size[dlvl] ? dimg->mip_slice_size[dlvl] : dimg->size)
            : (dimg->layer_size ? (uint32_t)dimg->layer_size
                                : (dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                                   ? dimg->stencil_offset : dimg->size));
         uint64_t diova = dimg->iova + dimg->mip_offset[dlvl] +
                          (uint64_t)dlayer * dimg->layer_size;
         uint32_t dpitch = dimg->mip_pitch[dlvl] ? dimg->mip_pitch[dlvl] : dimg->pitch;
         if (dimg->format == VK_FORMAT_S8_UINT) {
            dfmt = 4; /* DEPTH5_32 */
            uint32_t dsamp = dimg->samples > 1u ? dimg->samples : 1u;
            dpitch = ALIGN_POT(fb->width * 4u * dsamp, 128u);
            dsize = dpitch * ALIGN_POT(fb->height, 32u);
            diova = tu_a5xx_get_staging_iova(cmd->device, dsize);
         }
         ndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, diova, dpitch, dsize);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         if (dimg->has_separate_stencil) {
            uint64_t siova = dimg->stencil_iova + dimg->stencil_mip_offset[dlvl] +
                             (uint64_t)dlayer * dimg->stencil_layer_size;
            uint32_t spitch = dimg->stencil_mip_pitch[dlvl]
               ? dimg->stencil_mip_pitch[dlvl] : dimg->stencil_pitch;
            uint32_t ssize = dimg->stencil_layer_size
               ? dimg->stencil_layer_size : dimg->stencil_size;
            ndw = tu_a5xx_hw_emit_stencil_buf(tmp, siova, spitch, ssize);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
      if (any_cleared) {
         uint32_t msaa_samples = cimg ? cimg->samples : (dimg ? dimg->samples : 1u);
         ndw = tu_a5xx_hw_emit_msaa(tmp, msaa_samples);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         st->gfx_dirty = true;
      }
   }

   if (!st->has_vp) {
      st->vp_x = 0.0f; st->vp_y = 0.0f;
      st->vp_w = (float)fb->width; st->vp_h = (float)fb->height;
      st->vp_min_z = 0.0f; st->vp_max_z = 1.0f;
      st->sc_x = 0; st->sc_y = 0;
      st->sc_w = fb->width; st->sc_h = fb->height;
   }
   ndw = tu_a5xx_hw_emit_viewport_scissor(
      tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
      st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (rp && rp->subpass_count > 1u)
      tu_a5xx_bind_subpass_mrts(cmd, st, rp, fb, 0);
}


static void
tu_a5xx_resolve_subpass(struct tu_cmd_buffer *cmd,
                        struct tu_a5xx_cmd_state *st)
{
   if (!st || !st->rp || !st->fb || st->cur_subpass >= st->rp->subpass_count)
      return;
   const auto *sp = &st->rp->subpasses[st->cur_subpass];
   bool any = false;
   for (uint32_t c = 0; c < sp->color_count; c++) {
      int32_t ca = sp->color_att[c];
      int32_t ra = sp->resolve_att[c];
      if (ca < 0 || ra < 0 || (uint32_t)ca >= st->fb->attachment_count ||
          (uint32_t)ra >= st->fb->attachment_count)
         continue;
      if (!st->fb->attachments[ca] || !st->fb->attachments[ra])
         continue;
      struct tu_a5xx_image_view *src_iv = st->fb->attachments[ca];
      struct tu_a5xx_image_view *dst_iv = st->fb->attachments[ra];
      struct tu_a5xx_image *src = src_iv->image;
      struct tu_a5xx_image *dst = dst_iv->image;
      if (!src || !dst)
         continue;
      uint32_t layers = st->fb->layers ? st->fb->layers : 1u;
      VkImageResolve2 rg = {
         .sType = VK_STRUCTURE_TYPE_IMAGE_RESOLVE_2,
         .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT,
                             src_iv->base_mip_level, src_iv->base_array_layer, layers },
         .srcOffset = { st->rp_area.offset.x, st->rp_area.offset.y, 0 },
         .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT,
                             dst_iv->base_mip_level, dst_iv->base_array_layer, layers },
         .dstOffset = { st->rp_area.offset.x, st->rp_area.offset.y, 0 },
         .extent = { st->rp_area.extent.width, st->rp_area.extent.height, 1 },
      };
      VkFormat saved_src_fmt = src->format, saved_dst_fmt = dst->format;
      bool saved_src_bgra = src->is_bgra, saved_dst_bgra = dst->is_bgra;
      bool saved_src_snorm = src->is_snorm, saved_dst_snorm = dst->is_snorm;
      src->format = src_iv->format;
      dst->format = dst_iv->format;
      src->is_bgra = tu_a5xx_vk_fmt_is_bgra(src_iv->format);
      dst->is_bgra = tu_a5xx_vk_fmt_is_bgra(dst_iv->format);
      src->is_snorm = vk_format_is_snorm(src_iv->format);
      dst->is_snorm = vk_format_is_snorm(dst_iv->format);
      if (sp->view_mask) {
         u_foreach_bit(v, sp->view_mask) {
            rg.srcSubresource.baseArrayLayer = src_iv->base_array_layer + v;
            rg.srcSubresource.layerCount = 1u;
            rg.dstSubresource.baseArrayLayer = dst_iv->base_array_layer + v;
            rg.dstSubresource.layerCount = 1u;
            tu_a5xx_emit_msaa_resolve_region(cmd, src, dst, &rg);
         }
      } else {
         tu_a5xx_emit_msaa_resolve_region(cmd, src, dst, &rg);
      }
      src->format = saved_src_fmt;
      dst->format = saved_dst_fmt;
      src->is_bgra = saved_src_bgra;
      dst->is_bgra = saved_dst_bgra;
      src->is_snorm = saved_src_snorm;
      dst->is_snorm = saved_dst_snorm;
      any = true;
   }
   if (sp->depth_att >= 0 && sp->depth_resolve_att >= 0 &&
       (uint32_t)sp->depth_att < st->fb->attachment_count &&
       (uint32_t)sp->depth_resolve_att < st->fb->attachment_count &&
       (sp->depth_resolve_mode != VK_RESOLVE_MODE_NONE ||
        sp->stencil_resolve_mode != VK_RESOLVE_MODE_NONE)) {
      if (sp->view_mask) {
         const struct tu_a5xx_image_view *s0 = st->fb->attachments[sp->depth_att];
         const struct tu_a5xx_image_view *d0 = st->fb->attachments[sp->depth_resolve_att];
         if (s0 && d0) {
            u_foreach_bit(v, sp->view_mask) {
               struct tu_a5xx_image_view sv = *s0;
               struct tu_a5xx_image_view dv = *d0;
               sv.base_array_layer += v;
               dv.base_array_layer += v;
               if (tu_a5xx_emit_ds_resolve_region(
                      cmd, &sv, &dv, &st->rp_area, 1u,
                      sp->depth_resolve_mode, sp->stencil_resolve_mode))
                  any = true;
            }
         }
      } else {
         uint32_t layers = st->fb->layers ? st->fb->layers : 1u;
         if (tu_a5xx_emit_ds_resolve_region(
                cmd, st->fb->attachments[sp->depth_att],
                st->fb->attachments[sp->depth_resolve_att],
                &st->rp_area, layers,
                sp->depth_resolve_mode, sp->stencil_resolve_mode))
            any = true;
      }
   }
   if (any) {
      uint32_t tmp[16];
      unsigned ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      st->cs_dirty = true;
      st->gfx_dirty = true;
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdNextSubpass(VkCommandBuffer commandBuffer,
                       VkSubpassContents contents)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (st) {
      tu_a5xx_resolve_subpass(cmd, st);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      st->cur_subpass++;
      if (st->rp && st->fb)
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass);
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdNextSubpass2(VkCommandBuffer commandBuffer,
                        const VkSubpassBeginInfo *pSubpassBeginInfo,
                        const VkSubpassEndInfo *pSubpassEndInfo)
{
   tu_a5xx_CmdNextSubpass(commandBuffer, pSubpassBeginInfo ? pSubpassBeginInfo->contents : VK_SUBPASS_CONTENTS_INLINE);
}

#define TU_A5XX_VSC_PIPE_STRIDE 0x10000u /* 64 KB per pipe, 1 MB total */

static bool
tu_a5xx_ensure_tess_bos(struct tu_device *device)
{
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   if (ds->tess_factor_bo && ds->tess_param_bo)
      return true;
   const uint32_t sz = 4u * 1024u * 1024u;
   if (!ds->tess_factor_bo &&
       tu_bo_init_new(device, NULL, &ds->tess_factor_bo, sz,
                      (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                      "a5xx_tess_factor") != VK_SUCCESS)
      return false;
   if (!ds->tess_param_bo &&
       tu_bo_init_new(device, NULL, &ds->tess_param_bo, sz,
                      (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                      "a5xx_tess_param") != VK_SUCCESS) {
      tu_bo_finish(device, ds->tess_factor_bo);
      ds->tess_factor_bo = NULL;
      return false;
   }
   return true;
}

static bool
tu_a5xx_ensure_vsc_bos(struct tu_device *device)
{
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   if (ds->vsc_size_bo && ds->vsc_pipe_bo)
      return true;
   if (!ds->vsc_size_bo &&
       tu_bo_init_new(device, NULL, &ds->vsc_size_bo, 4096u,
                      (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                      "a5xx_vsc_size") != VK_SUCCESS)
      return false;
   if (!ds->vsc_pipe_bo &&
       tu_bo_init_new(device, NULL, &ds->vsc_pipe_bo,
                      16u * TU_A5XX_VSC_PIPE_STRIDE,
                      (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                      "a5xx_vsc_pipe") != VK_SUCCESS) {
      tu_bo_finish(device, ds->vsc_size_bo);
      ds->vsc_size_bo = NULL;
      return false;
   }
   return true;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateRenderPass2(VkDevice _device,
                          const VkRenderPassCreateInfo2 *pCreateInfo,
                          const VkAllocationCallbacks *pAllocator,
                          VkRenderPass *pRenderPass)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   struct tu_a5xx_render_pass *rp =
      (struct tu_a5xx_render_pass *)vk_zalloc2(
         &device->vk.alloc, pAllocator, sizeof(*rp), 8,
         VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
   if (!rp)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   vk_object_base_init(&device->vk, &rp->base, VK_OBJECT_TYPE_RENDER_PASS);
   rp->attachment_count = pCreateInfo->attachmentCount;
   rp->subpass_count = pCreateInfo->subpassCount;
   if (rp->attachment_count) {
      rp->formats = (VkFormat *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(VkFormat), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      rp->load_ops = (VkAttachmentLoadOp *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(VkAttachmentLoadOp), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      rp->stencil_load_ops = (VkAttachmentLoadOp *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(VkAttachmentLoadOp), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      rp->att_view_masks = (uint32_t *)vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->attachment_count * sizeof(uint32_t), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      if (!rp->formats || !rp->load_ops || !rp->stencil_load_ops || !rp->att_view_masks) {
         vk_free2(&device->vk.alloc, pAllocator, rp->formats);
         vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->att_view_masks);
         vk_object_base_finish(&rp->base);
         vk_free2(&device->vk.alloc, pAllocator, rp);
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      }
   }
   if (rp->subpass_count) {
      rp->subpasses = (decltype(rp->subpasses))vk_zalloc2(&device->vk.alloc, pAllocator,
         rp->subpass_count * sizeof(*rp->subpasses), 8, VK_SYSTEM_ALLOCATION_SCOPE_OBJECT);
      if (!rp->subpasses) {
         vk_free2(&device->vk.alloc, pAllocator, rp->formats);
         vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->att_view_masks);
         vk_object_base_finish(&rp->base);
         vk_free2(&device->vk.alloc, pAllocator, rp);
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      }
   }
   for (uint32_t i = 0; i < rp->attachment_count; i++) {
      rp->formats[i] = pCreateInfo->pAttachments[i].format;
      rp->load_ops[i] = pCreateInfo->pAttachments[i].loadOp;
      rp->stencil_load_ops[i] = pCreateInfo->pAttachments[i].stencilLoadOp;
   }
   bool used_stack[32] = {};
   bool *used = rp->attachment_count <= 32
      ? used_stack
      : (bool *)vk_zalloc2(&device->vk.alloc, pAllocator,
                           rp->attachment_count * sizeof(bool), 8,
                           VK_SYSTEM_ALLOCATION_SCOPE_COMMAND);
   for (uint32_t s = 0; s < rp->subpass_count; s++) {
      const VkSubpassDescription2 *sp = &pCreateInfo->pSubpasses[s];
      uint32_t vmask = sp->viewMask;
      rp->subpasses[s].view_mask = vmask;
      rp->all_view_mask |= vmask;
      uint32_t cc = MIN2(sp->colorAttachmentCount, 8u);
      rp->subpasses[s].color_count = cc;
      for (uint32_t c = 0; c < cc; c++) {
         uint32_t a = sp->pColorAttachments[c].attachment;
         rp->subpasses[s].color_att[c] =
            (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count) ? (int32_t)a : -1;
         if (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count) {
            if (used) used[a] = true;
            rp->att_view_masks[a] |= vmask;
         }
         uint32_t ra = sp->pResolveAttachments ? sp->pResolveAttachments[c].attachment : VK_ATTACHMENT_UNUSED;
         rp->subpasses[s].resolve_att[c] =
            (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count) ? (int32_t)ra : -1;
         if (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count) {
            if (used) used[ra] = true;
            rp->att_view_masks[ra] |= vmask;
         }
      }
      if (sp->inputAttachmentCount > 0) {
         rp->has_input_att = true;
         for (uint32_t k = 0; k < sp->inputAttachmentCount; k++) {
            uint32_t ia = sp->pInputAttachments[k].attachment;
            if (ia != VK_ATTACHMENT_UNUSED && ia < rp->attachment_count) {
               if (used) used[ia] = true;
               rp->att_view_masks[ia] |= vmask;
            }
         }
      }
      for (uint32_t k = 0; k < sp->preserveAttachmentCount; k++) {
         uint32_t pa = sp->pPreserveAttachments[k];
         if (pa != VK_ATTACHMENT_UNUSED && pa < rp->attachment_count) {
            if (used) used[pa] = true;
            rp->att_view_masks[pa] |= vmask;
         }
      }
      if (sp->pDepthStencilAttachment &&
          sp->pDepthStencilAttachment->attachment != VK_ATTACHMENT_UNUSED &&
          sp->pDepthStencilAttachment->attachment < rp->attachment_count) {
         uint32_t da = sp->pDepthStencilAttachment->attachment;
         rp->subpasses[s].depth_att = (int32_t)da;
         if (used) used[da] = true;
         rp->att_view_masks[da] |= vmask;
      } else {
         rp->subpasses[s].depth_att = -1;
      }
      rp->subpasses[s].depth_resolve_att = -1;
      rp->subpasses[s].depth_resolve_mode = VK_RESOLVE_MODE_NONE;
      rp->subpasses[s].stencil_resolve_mode = VK_RESOLVE_MODE_NONE;
      const VkSubpassDescriptionDepthStencilResolve *dsr =
         vk_find_struct_const(sp->pNext, SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE);
      if (dsr && dsr->pDepthStencilResolveAttachment &&
          dsr->pDepthStencilResolveAttachment->attachment != VK_ATTACHMENT_UNUSED &&
          dsr->pDepthStencilResolveAttachment->attachment < rp->attachment_count) {
         uint32_t dra = dsr->pDepthStencilResolveAttachment->attachment;
         rp->subpasses[s].depth_resolve_att = (int32_t)dra;
         rp->subpasses[s].depth_resolve_mode = dsr->depthResolveMode;
         rp->subpasses[s].stencil_resolve_mode = dsr->stencilResolveMode;
         if (used) used[dra] = true;
         rp->att_view_masks[dra] |= vmask;
      }
   }
   if (used) {
      for (uint32_t i = 0; i < rp->attachment_count; i++) {
         if (!used[i]) {
            rp->load_ops[i] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            rp->stencil_load_ops[i] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
         }
      }
      if (used != used_stack)
         vk_free2(&device->vk.alloc, pAllocator, used);
   }
   for (uint32_t d = 0; d < pCreateInfo->dependencyCount; d++) {
      if (pCreateInfo->pDependencies[d].srcSubpass == pCreateInfo->pDependencies[d].dstSubpass)
         rp->has_self_dep = true;
   }
   *pRenderPass = tu_a5xx_render_pass_to_handle(rp);
   return VK_SUCCESS;
}

static void
tu_a5xx_free_dyn_rendering(struct tu_a5xx_cmd_state *st)
{
   if (st->dyn_rp) {
      free(st->dyn_rp->formats);
      free(st->dyn_rp->load_ops);
      free(st->dyn_rp->stencil_load_ops);
      free(st->dyn_rp->att_view_masks);
      free(st->dyn_rp->subpasses);
      free(st->dyn_rp);
      st->dyn_rp = NULL;
   }
   if (st->dyn_fb) {
      free(st->dyn_fb);
      st->dyn_fb = NULL;
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBeginRendering(VkCommandBuffer commandBuffer,
                          const VkRenderingInfo *pRenderingInfo)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   tu_a5xx_free_dyn_rendering(st);

   uint32_t ccount = MIN2(pRenderingInfo->colorAttachmentCount, 8u);
   bool resuming = (pRenderingInfo->flags & VK_RENDERING_RESUMING_BIT) != 0;
   bool suspending = (pRenderingInfo->flags & VK_RENDERING_SUSPENDING_BIT) != 0;
   bool has_depth = (pRenderingInfo->pDepthAttachment &&
                     pRenderingInfo->pDepthAttachment->imageView != VK_NULL_HANDLE);
   bool has_stencil = (pRenderingInfo->pStencilAttachment &&
                       pRenderingInfo->pStencilAttachment->imageView != VK_NULL_HANDLE);
   bool has_ds = has_depth || has_stencil;

   /* Allocate attachments: [0..ccount-1] color, [ccount..2*ccount-1] resolve (if any), last ds + ds_resolve (if any) */
   uint32_t max_atts = ccount * 2u + (has_ds ? 2u : 0u);
   if (max_atts == 0) {
      VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
      st->rp = NULL;
      st->fb = NULL;
      st->inherited_view_mask = pRenderingInfo->viewMask;
      st->mrt_count = 0;
      st->mrt_valid_mask = 0;
      st->has_depth = false;
      st->has_stencil = false;
      uint32_t tmp[256];
      uint32_t w = pRenderingInfo->renderArea.extent.width ? pRenderingInfo->renderArea.extent.width : 1u;
      uint32_t h = pRenderingInfo->renderArea.extent.height ? pRenderingInfo->renderArea.extent.height : 1u;
      unsigned ndw = tu_a5xx_hw_emit_sysmem_prep(
         tmp, cmd->device->physical_device->info->num_sp_cores,
         w, h, 0, 0, 0, false);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (!st->has_vp) {
         st->vp_x = 0.0f; st->vp_y = 0.0f;
         st->vp_w = (float)w; st->vp_h = (float)h;
         st->vp_min_z = 0.0f; st->vp_max_z = 1.0f;
         st->sc_x = 0; st->sc_y = 0;
         st->sc_w = w; st->sc_h = h;
      }
      ndw = tu_a5xx_hw_emit_viewport_scissor(
         tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
         st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      return;
   }

   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_render_pass *rp = (struct tu_a5xx_render_pass *)calloc(1, sizeof(*rp));
   struct tu_a5xx_framebuffer *fb = (struct tu_a5xx_framebuffer *)calloc(
      1, sizeof(*fb) + max_atts * sizeof(fb->attachments[0]));
   if (!rp || !fb) {
      free(rp);
      free(fb);
      return;
   }
   vk_object_base_init(&cmd->device->vk, &rp->base, VK_OBJECT_TYPE_RENDER_PASS);
   vk_object_base_init(&cmd->device->vk, &fb->base, VK_OBJECT_TYPE_FRAMEBUFFER);

   rp->formats = (VkFormat *)calloc(max_atts, sizeof(VkFormat));
   rp->load_ops = (VkAttachmentLoadOp *)calloc(max_atts, sizeof(VkAttachmentLoadOp));
   rp->stencil_load_ops = (VkAttachmentLoadOp *)calloc(max_atts, sizeof(VkAttachmentLoadOp));
   rp->att_view_masks = (uint32_t *)calloc(max_atts, sizeof(uint32_t));
   rp->subpasses = (decltype(rp->subpasses))calloc(1, sizeof(*rp->subpasses));
   rp->subpass_count = 1;
   rp->dyn_no_depth = !has_depth;
   rp->dyn_no_stencil = !has_stencil;
   rp->all_view_mask = pRenderingInfo->viewMask;
   rp->subpasses[0].view_mask = pRenderingInfo->viewMask;
   if (rp->att_view_masks) {
      for (uint32_t i = 0; i < max_atts; i++)
         rp->att_view_masks[i] = pRenderingInfo->viewMask;
   }
   rp->subpasses[0].color_count = ccount;
   rp->subpasses[0].depth_att = -1;
   rp->subpasses[0].depth_resolve_att = -1;
   for (uint32_t i = 0; i < 8u; i++) {
      rp->subpasses[0].color_att[i] = -1;
      rp->subpasses[0].resolve_att[i] = -1;
   }

   VkClearValue clear_vals[18] = {};
   uint32_t idx = 0;
   for (uint32_t i = 0; i < ccount; i++) {
      const VkRenderingAttachmentInfo *ca = &pRenderingInfo->pColorAttachments[i];
      if (ca->imageView == VK_NULL_HANDLE)
         continue;
      VK_FROM_HANDLE(tu_a5xx_image_view, iv, ca->imageView);
      fb->attachments[idx] = iv;
      rp->formats[idx] = iv ? iv->format : VK_FORMAT_UNDEFINED;
      rp->load_ops[idx] = resuming ? VK_ATTACHMENT_LOAD_OP_LOAD : ca->loadOp;
      rp->stencil_load_ops[idx] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
      rp->subpasses[0].color_att[i] = (int32_t)idx;
      clear_vals[idx] = ca->clearValue;
      idx++;
      if (!suspending &&
          ca->resolveMode != VK_RESOLVE_MODE_NONE &&
          ca->resolveImageView != VK_NULL_HANDLE) {
         VK_FROM_HANDLE(tu_a5xx_image_view, riv, ca->resolveImageView);
         fb->attachments[idx] = riv;
         rp->formats[idx] = riv ? riv->format : VK_FORMAT_UNDEFINED;
         rp->load_ops[idx] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
         rp->stencil_load_ops[idx] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
         rp->subpasses[0].resolve_att[i] = (int32_t)idx;
         idx++;
      }
   }

   if (has_ds) {
      const VkRenderingAttachmentInfo *da = has_depth ? pRenderingInfo->pDepthAttachment : NULL;
      const VkRenderingAttachmentInfo *sa = has_stencil ? pRenderingInfo->pStencilAttachment : NULL;
      VkImageView ds_view = da ? da->imageView : sa->imageView;
      VK_FROM_HANDLE(tu_a5xx_image_view, div, ds_view);
      fb->attachments[idx] = div;
      rp->formats[idx] = div ? div->format : VK_FORMAT_UNDEFINED;
      rp->load_ops[idx] = resuming
         ? (da ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE)
         : (da ? da->loadOp : VK_ATTACHMENT_LOAD_OP_DONT_CARE);
      rp->stencil_load_ops[idx] = resuming
         ? (sa ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE)
         : (sa ? sa->loadOp : VK_ATTACHMENT_LOAD_OP_DONT_CARE);
      rp->subpasses[0].depth_att = (int32_t)idx;
      if (da)
         clear_vals[idx].depthStencil.depth = da->clearValue.depthStencil.depth;
      if (sa)
         clear_vals[idx].depthStencil.stencil = sa->clearValue.depthStencil.stencil;
      idx++;
      VkResolveModeFlagBits dmode = (!suspending && da && da->resolveImageView != VK_NULL_HANDLE)
                                       ? da->resolveMode : VK_RESOLVE_MODE_NONE;
      VkResolveModeFlagBits smode = (!suspending && sa && sa->resolveImageView != VK_NULL_HANDLE)
                                       ? sa->resolveMode : VK_RESOLVE_MODE_NONE;
      if (dmode != VK_RESOLVE_MODE_NONE || smode != VK_RESOLVE_MODE_NONE) {
         VkImageView ds_rview = (dmode != VK_RESOLVE_MODE_NONE) ? da->resolveImageView : sa->resolveImageView;
         VK_FROM_HANDLE(tu_a5xx_image_view, driv, ds_rview);
         fb->attachments[idx] = driv;
         rp->formats[idx] = driv ? driv->format : VK_FORMAT_UNDEFINED;
         rp->load_ops[idx] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
         rp->stencil_load_ops[idx] = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
         rp->subpasses[0].depth_resolve_att = (int32_t)idx;
         rp->subpasses[0].depth_resolve_mode = dmode;
         rp->subpasses[0].stencil_resolve_mode = smode;
         idx++;
      }
   }

   rp->attachment_count = idx;
   fb->attachment_count = idx;
   uint32_t fb_w = pRenderingInfo->renderArea.offset.x + pRenderingInfo->renderArea.extent.width;
   uint32_t fb_h = pRenderingInfo->renderArea.offset.y + pRenderingInfo->renderArea.extent.height;
   for (uint32_t a = 0; a < idx; a++) {
      struct tu_a5xx_image_view *aiv = fb->attachments[a];
      if (aiv && aiv->image) {
         uint32_t alvl = aiv->base_mip_level < aiv->image->mip_levels ? aiv->base_mip_level : 0u;
         fb_w = MAX2(fb_w, MAX2(1u, aiv->image->width >> alvl));
         fb_h = MAX2(fb_h, MAX2(1u, aiv->image->height >> alvl));
      }
   }
   fb->width = fb_w;
   fb->height = fb_h;
   fb->layers = MAX2(pRenderingInfo->layerCount, 1u);

   st->dyn_rp = rp;
   st->dyn_fb = fb;

   VkRenderPassBeginInfo bi = {
      .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
      .renderPass = tu_a5xx_render_pass_to_handle(rp),
      .framebuffer = tu_a5xx_framebuffer_to_handle(fb),
      .renderArea = pRenderingInfo->renderArea,
      .clearValueCount = idx,
      .pClearValues = clear_vals,
   };
   tu_a5xx_CmdBeginRenderPass(
      commandBuffer, &bi,
      (pRenderingInfo->flags & VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT)
         ? VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS
         : VK_SUBPASS_CONTENTS_INLINE);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndRenderPass(VkCommandBuffer commandBuffer);

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndRendering(VkCommandBuffer commandBuffer)
{
   tu_a5xx_CmdEndRenderPass(commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (st)
      tu_a5xx_free_dyn_rendering(st);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBeginRenderPass2(VkCommandBuffer commandBuffer,
                            const VkRenderPassBeginInfo *pRenderPassBegin,
                            const VkSubpassBeginInfo *pSubpassBeginInfo)
{
   tu_a5xx_CmdBeginRenderPass(commandBuffer, pRenderPassBegin,
                              pSubpassBeginInfo ? pSubpassBeginInfo->contents : VK_SUBPASS_CONTENTS_INLINE);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndRenderPass(VkCommandBuffer commandBuffer);

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndRenderPass2(VkCommandBuffer commandBuffer,
                          const VkSubpassEndInfo *pSubpassEndInfo)
{
   tu_a5xx_CmdEndRenderPass(commandBuffer);
}

void
tu_a5xx_gmem_flush_to_sysmem(struct tu_cmd_buffer *cmd,
                             struct tu_a5xx_cmd_state *st)
{
   if (!st || !st->gmem_active)
      return;
   st->gmem_rp_cs = cmd->cs;
   tu_cs_end(&st->gmem_rp_cs);
   cmd->cs = st->gmem_saved_cs;

   uint32_t tmp[256];
   uint64_t ts_addr = cmd->device->global_bo->iova;
   struct tu_a5xx_image *cimg = st->gmem_cimg;
   struct tu_a5xx_image *dimg = st->gmem_dimg;
   unsigned ndw = tu_a5xx_hw_emit_sysmem_prep(
      tmp, cmd->device->physical_device->info->num_sp_cores,
      st->gmem_width, st->gmem_height,
      cimg ? cimg->iova : 0, cimg ? cimg->pitch : 0,
      cimg ? cimg->size : 0, st->gmem_swap != 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (cimg) {
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, st->gmem_rb_fmt, st->gmem_swap,
                                      st->gmem_srgb, cimg->iova, cimg->pitch,
                                      cimg->size);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_mrt_count(tmp, 1u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (st->gmem_clear_color) {
         ndw = tu_a5xx_hw_emit_clear_mrt0(tmp, st->gmem_width, st->gmem_height,
                                          st->gmem_clear_rgba, ts_addr);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
   if (dimg) {
      uint32_t dsize = dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                          ? dimg->stencil_offset : dimg->size;
      ndw = tu_a5xx_hw_emit_depth_buf(tmp, st->gmem_depth_fmt, dimg->iova,
                                      dimg->pitch, dsize);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (st->gmem_clear_depth) {
         ndw = tu_a5xx_hw_emit_clear_zs_rect(tmp, 0, 0,
                                             st->gmem_width, st->gmem_height,
                                             st->gmem_clear_zs,
                                             st->gmem_clear_zs_mask, ts_addr);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
   ndw = tu_a5xx_hw_emit_msaa(tmp, 1u);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   for (uint32_t e = 0; e < st->gmem_rp_cs.entry_count; e++) {
      const struct tu_cs_entry *ent = &st->gmem_rp_cs.entries[e];
      if (!ent->bo || !ent->size)
         continue;
      const uint32_t *dw =
         (const uint32_t *)((const uint8_t *)ent->bo->map + ent->offset);
      tu_a5xx_emit_dwords(&cmd->cs, dw, ent->size / 4u);
   }
   tu_cs_finish(&st->gmem_rp_cs);
   st->gmem_active = false;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndRenderPass(VkCommandBuffer commandBuffer)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   uint32_t tmp[128];
   if (st && st->gmem_active) {
      st->gmem_rp_cs = cmd->cs;
      tu_cs_end(&st->gmem_rp_cs);
      cmd->cs = st->gmem_saved_cs;

      uint64_t ts_addr = cmd->device->global_bo->iova;
      uint32_t w = st->gmem_width, h = st->gmem_height;
      uint32_t bw = st->gmem_bin_w, bh = st->gmem_bin_h;
      uint32_t color_gmem_base = 0;
      uint32_t depth_gmem_base = bw * bh * 4u;

      const char *hwbin_env = getenv("TU_A5XX_HWBIN");
      bool allow_vsc = (!hwbin_env || hwbin_env[0] != '0') &&
                       !st->gmem_has_gs && !st->gmem_has_xfb;
      uint32_t nbins_x = DIV_ROUND_UP(w, bw);
      uint32_t nbins_y = DIV_ROUND_UP(h, bh);
      uint32_t pipe_w = DIV_ROUND_UP(nbins_x, 4u);
      uint32_t pipe_h = DIV_ROUND_UP(nbins_y, 4u);
      struct tu_a5xx_vsc_pipe pipes[16] = {};
      uint32_t num_pipes = 0;
      bool use_vsc = allow_vsc &&
                     pipe_w > 0 && pipe_w <= 15u &&
                     pipe_h > 0 && pipe_h <= 15u &&
                     (pipe_w * pipe_h) <= 32u &&
                     tu_a5xx_ensure_vsc_bos(cmd->device);
      if (use_vsc) {
         for (uint32_t py = 0; py < nbins_y; py += pipe_h) {
            for (uint32_t px = 0; px < nbins_x; px += pipe_w) {
               if (num_pipes >= 16u) {
                  use_vsc = false;
                  break;
               }
               pipes[num_pipes].x = px;
               pipes[num_pipes].y = py;
               pipes[num_pipes].w = MIN2(pipe_w, nbins_x - px);
               pipes[num_pipes].h = MIN2(pipe_h, nbins_y - py);
               num_pipes++;
            }
         }
      }

      unsigned ndw = tu_a5xx_hw_emit_gmem_init(
         tmp, cmd->device->physical_device->info->num_sp_cores, use_vsc);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

      if (use_vsc) {
         ndw = tu_a5xx_hw_emit_gmem_binning_init(
            tmp, w, h, bw, bh, tu_a5xx_dev_state(cmd->device)->vsc_size_bo->iova,
            pipes, tu_a5xx_dev_state(cmd->device)->vsc_pipe_bo->iova, TU_A5XX_VSC_PIPE_STRIDE);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

         /* Replay recorded commands with IGNORE_VISIBILITY for binning pass. */
         for (uint32_t e = 0; e < st->gmem_rp_cs.entry_count; e++) {
            const struct tu_cs_entry *ent = &st->gmem_rp_cs.entries[e];
            uint32_t *dw =
               (uint32_t *)((uint8_t *)ent->bo->map + ent->offset);
            tu_a5xx_emit_dwords(&cmd->cs, dw, ent->size / 4u);
         }

         ndw = tu_a5xx_hw_emit_gmem_binning_fini(tmp, ts_addr);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

         /* Patch draws to USE_VISIBILITY for per-tile GMEM replay. */
         for (uint32_t e = 0; e < st->gmem_rp_cs.entry_count; e++) {
            const struct tu_cs_entry *ent = &st->gmem_rp_cs.entries[e];
            uint32_t *dw =
               (uint32_t *)((uint8_t *)ent->bo->map + ent->offset);
            tu_a5xx_hw_gmem_patch_vis(dw, ent->size / 4u, true);
         }
      }

      /* Hoist invariant GMEM render target and resolve destination state out of tile loop. */
      ndw = tu_a5xx_hw_emit_gmem_tile_renderprep(
         tmp, bw, bh, st->gmem_rb_fmt, st->gmem_swap, st->gmem_srgb,
         st->gmem_depth_fmt, st->gmem_depth_cpp,
         color_gmem_base, depth_gmem_base);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

      if (!st->gmem_dimg) {
         ndw = tu_a5xx_hw_emit_gmem_resolve_dst(
            tmp, st->gmem_cimg->iova, st->gmem_cimg->pitch,
            st->gmem_cimg->size, false);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }

      for (uint32_t ty = 0; ty < h; ty += bh) {
         uint32_t y2 = MIN2(ty + bh, h) - 1u;
         uint32_t by = ty / bh;
         for (uint32_t tx = 0; tx < w; tx += bw) {
            uint32_t x2 = MIN2(tx + bw, w) - 1u;
            uint32_t bx = tx / bw;

            if (use_vsc) {
               uint32_t pidx = 0, tile_n = 0, psize = 0;
               for (uint32_t p = 0; p < num_pipes; p++) {
                  if (bx >= pipes[p].x && bx < pipes[p].x + pipes[p].w &&
                      by >= pipes[p].y && by < pipes[p].y + pipes[p].h) {
                     pidx = p;
                     psize = pipes[p].w * pipes[p].h;
                     tile_n = (by - pipes[p].y) * pipes[p].w + (bx - pipes[p].x);
                     break;
                  }
               }
               ndw = tu_a5xx_hw_emit_gmem_tile_prep_vsc(
                  tmp, tx, ty, x2, y2, pidx, psize, tile_n,
                  tu_a5xx_dev_state(cmd->device)->vsc_pipe_bo->iova + (uint64_t)pidx * TU_A5XX_VSC_PIPE_STRIDE,
                  tu_a5xx_dev_state(cmd->device)->vsc_size_bo->iova);
            } else {
               ndw = tu_a5xx_hw_emit_gmem_tile_prep(tmp, tx, ty, x2, y2);
            }
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            if (st->gmem_clear_color || st->gmem_clear_depth) {
               ndw = tu_a5xx_hw_emit_gmem_tile_clear(
                  tmp, st->gmem_clear_color, st->gmem_clear_rgba,
                  st->gmem_clear_depth, st->gmem_clear_zs,
                  st->gmem_clear_zs_mask, ts_addr);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }

            if (st->gmem_has_xfb) {
               ndw = tu_a5xx_hw_emit_so_override(tmp, (tx != 0 || ty != 0));
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }

            for (uint32_t e = 0; e < st->gmem_rp_cs.entry_count; e++) {
               const struct tu_cs_entry *ent = &st->gmem_rp_cs.entries[e];
               const uint32_t *dw =
                  (const uint32_t *)((const uint8_t *)ent->bo->map + ent->offset);
               tu_a5xx_emit_dwords(&cmd->cs, dw, ent->size / 4u);
            }

            if (st->gmem_dimg) {
               ndw = tu_a5xx_hw_emit_gmem_resolve_dst(
                  tmp, st->gmem_dimg->iova, st->gmem_dimg->pitch,
                  st->gmem_dimg->size, true);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
               ndw = tu_a5xx_hw_emit_gmem_tile_resolve(tmp, true, ts_addr);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
               ndw = tu_a5xx_hw_emit_gmem_resolve_dst(
                  tmp, st->gmem_cimg->iova, st->gmem_cimg->pitch,
                  st->gmem_cimg->size, false);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }
            ndw = tu_a5xx_hw_emit_gmem_tile_resolve(tmp, false, ts_addr);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }

      if (st->gmem_has_xfb) {
         ndw = tu_a5xx_hw_emit_so_override(tmp, false);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }

      ndw = tu_a5xx_hw_emit_gmem_fini(
         tmp, cmd->device->physical_device->info->num_sp_cores, ts_addr);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

      tu_cs_finish(&st->gmem_rp_cs);
      st->gmem_active = false;
      st->rp = NULL;
      st->fb = NULL;
      return;
   }
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   tu_a5xx_resolve_subpass(cmd, st);
   if (st) {
      st->rp = NULL;
      st->fb = NULL;
      st->inherited_view_mask = 0;
   }
}

static void
tu_a5xx_emit_pipe_stencil(struct tu_cs *cs,
                          struct tu_a5xx_cmd_state *st,
                          const struct tu_a5xx_pipeline *pipe)
{
   struct tu_a5xx_stencil_op_state sf = pipe->stencil_front;
   struct tu_a5xx_stencil_op_state sb = pipe->stencil_back;
   if (pipe->dyn_mask & TU_A5XX_DYN_STENCIL_COMPARE_MASK) {
      if (st->has_dyn_stencil_cmask[0]) sf.compare_mask = st->stencil_cmask[0];
      if (st->has_dyn_stencil_cmask[1]) sb.compare_mask = st->stencil_cmask[1];
   }
   if (pipe->dyn_mask & TU_A5XX_DYN_STENCIL_WRITE_MASK) {
      if (st->has_dyn_stencil_wmask[0]) sf.write_mask = st->stencil_wmask[0];
      if (st->has_dyn_stencil_wmask[1]) sb.write_mask = st->stencil_wmask[1];
   }
   if (pipe->dyn_mask & TU_A5XX_DYN_STENCIL_REFERENCE) {
      if (st->has_dyn_stencil_ref[0])   sf.reference = st->stencil_ref[0];
      if (st->has_dyn_stencil_ref[1])   sb.reference = st->stencil_ref[1];
   }
   if (pipe->dyn_mask & TU_A5XX_DYN_STENCIL_OP) {
      if (st->has_dyn_stencil_op[0]) {
         sf.fail_op = st->stencil_fail_op[0];
         sf.pass_op = st->stencil_pass_op[0];
         sf.depth_fail_op = st->stencil_depth_fail_op[0];
         sf.compare_op = st->stencil_compare_op[0];
      }
      if (st->has_dyn_stencil_op[1]) {
         sb.fail_op = st->stencil_fail_op[1];
         sb.pass_op = st->stencil_pass_op[1];
         sb.depth_fail_op = st->stencil_depth_fail_op[1];
         sb.compare_op = st->stencil_compare_op[1];
      }
   }
   bool rast_discard = ((pipe->dyn_mask & TU_A5XX_DYN_RAST_DISCARD) && st->has_dyn_rast_discard)
      ? st->rast_discard : pipe->rast_discard;
   bool stencil_enable = !rast_discard &&
      (((pipe->dyn_mask & TU_A5XX_DYN_STENCIL_TEST_ENABLE) && st->has_dyn_stencil_test)
         ? st->stencil_test_enable : pipe->stencil_test_enable);
   uint32_t tmp[16];
   unsigned ndw = tu_a5xx_hw_emit_stencil_state(
      tmp, stencil_enable && st->has_stencil, &sf, &sb);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetStencilCompareMask(VkCommandBuffer commandBuffer,
                                 VkStencilFaceFlags faceMask,
                                 uint32_t compareMask)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (faceMask & VK_STENCIL_FACE_FRONT_BIT) {
      st->has_dyn_stencil_cmask[0] = true;
      st->stencil_cmask[0] = compareMask;
   }
   if (faceMask & VK_STENCIL_FACE_BACK_BIT) {
      st->has_dyn_stencil_cmask[1] = true;
      st->stencil_cmask[1] = compareMask;
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetStencilWriteMask(VkCommandBuffer commandBuffer,
                               VkStencilFaceFlags faceMask,
                               uint32_t writeMask)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (faceMask & VK_STENCIL_FACE_FRONT_BIT) {
      st->has_dyn_stencil_wmask[0] = true;
      st->stencil_wmask[0] = writeMask;
   }
   if (faceMask & VK_STENCIL_FACE_BACK_BIT) {
      st->has_dyn_stencil_wmask[1] = true;
      st->stencil_wmask[1] = writeMask;
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetBlendConstants(VkCommandBuffer commandBuffer,
                             const float blendConstants[4])
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_blend_constants = true;
   memcpy(st->blend_constants, blendConstants, sizeof(st->blend_constants));
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetStencilReference(VkCommandBuffer commandBuffer,
                               VkStencilFaceFlags faceMask,
                               uint32_t reference)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (faceMask & VK_STENCIL_FACE_FRONT_BIT) {
      st->has_dyn_stencil_ref[0] = true;
      st->stencil_ref[0] = reference;
   }
   if (faceMask & VK_STENCIL_FACE_BACK_BIT) {
      st->has_dyn_stencil_ref[1] = true;
      st->stencil_ref[1] = reference;
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthBias(VkCommandBuffer commandBuffer,
                        float depthBiasConstantFactor,
                        float depthBiasClamp,
                        float depthBiasSlopeFactor)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_bias = true;
   st->depth_bias_constant = depthBiasConstantFactor;
   st->depth_bias_clamp = depthBiasClamp;
   st->depth_bias_slope = depthBiasSlopeFactor;
   if (st->gfx_pipeline && (st->gfx_pipeline->dyn_mask & TU_A5XX_DYN_DEPTH_BIAS)) {
      uint32_t tmp[8];
      unsigned ndw = tu_a5xx_hw_emit_depth_bias(
         tmp, depthBiasConstantFactor, depthBiasClamp, depthBiasSlopeFactor);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetViewport(VkCommandBuffer commandBuffer,
                       uint32_t firstViewport, uint32_t viewportCount,
                       const VkViewport *pViewports)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (firstViewport == 0 && viewportCount > 0 && pViewports) {
      const VkViewport *vp = &pViewports[0];
      st->vp_x = vp->x; st->vp_y = vp->y;
      st->vp_w = vp->width; st->vp_h = vp->height;
      st->vp_min_z = vp->minDepth; st->vp_max_z = vp->maxDepth;
      st->has_vp = true;
      if (st->gfx_pipeline && !st->gfx_dirty &&
          (st->gfx_pipeline->dyn_mask & TU_A5XX_DYN_VIEWPORT)) {
         const struct tu_a5xx_pipeline *p = st->gfx_pipeline;
         uint32_t sc_x = p->has_static_sc ? p->static_sc.offset.x : st->sc_x;
         uint32_t sc_y = p->has_static_sc ? p->static_sc.offset.y : st->sc_y;
         uint32_t sc_w = p->has_static_sc ? p->static_sc.extent.width : st->sc_w;
         uint32_t sc_h = p->has_static_sc ? p->static_sc.extent.height : st->sc_h;
         uint32_t tmp[32];
         unsigned ndw = tu_a5xx_hw_emit_viewport_scissor(
            tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
            st->vp_min_z, st->vp_max_z, sc_x, sc_y, sc_w, sc_h);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetScissor(VkCommandBuffer commandBuffer,
                      uint32_t firstScissor, uint32_t scissorCount,
                      const VkRect2D *pScissors)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (firstScissor == 0 && scissorCount > 0 && pScissors) {
      const VkRect2D *sc = &pScissors[0];
      st->sc_x = sc->offset.x; st->sc_y = sc->offset.y;
      st->sc_w = sc->extent.width; st->sc_h = sc->extent.height;
      st->has_sc = true;
      if (st->gfx_pipeline && !st->gfx_dirty &&
          (st->gfx_pipeline->dyn_mask & TU_A5XX_DYN_SCISSOR)) {
         const struct tu_a5xx_pipeline *p = st->gfx_pipeline;
         float vp_x = p->has_static_vp ? p->static_vp.x : st->vp_x;
         float vp_y = p->has_static_vp ? p->static_vp.y : st->vp_y;
         float vp_w = p->has_static_vp ? p->static_vp.width : st->vp_w;
         float vp_h = p->has_static_vp ? p->static_vp.height : st->vp_h;
         float vp_min_z = p->has_static_vp ? p->static_vp.minDepth : st->vp_min_z;
         float vp_max_z = p->has_static_vp ? p->static_vp.maxDepth : st->vp_max_z;
         uint32_t tmp[32];
         unsigned ndw = tu_a5xx_hw_emit_viewport_scissor(
            tmp, vp_x, vp_y, vp_w, vp_h, vp_min_z, vp_max_z,
            st->sc_x, st->sc_y, st->sc_w, st->sc_h);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
}

static void
tu_a5xx_emit_ubo_ranges(struct tu_cs *cs,
                        const struct ir3_shader_variant *v,
                        uint64_t shader_bo_iova,
                        int stage,
                        const uint64_t *ubo_addrs,
                        const uint32_t *ubo_sizes,
                        unsigned ubo_count)
{
   if (!v)
      return;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   const struct ir3_ubo_analysis_state *us = &const_state->ubo_state;
   uint32_t tmp[8];
   for (uint32_t r = 0; r < us->num_enabled; r++) {
      const struct ir3_ubo_range *rng = &us->range[r];
      uint32_t sz_bytes = rng->end - rng->start;
      uint32_t num_vec4 = sz_bytes / 16u;
      if (num_vec4 == 0)
         continue;
      uint32_t blk = rng->ubo.block;
      uint64_t base_iova = 0;
      uint32_t blk_size = 0;
      if (v->constant_data_size > 0 && blk == const_state->consts_ubo.idx) {
         base_iova = shader_bo_iova + v->info.constant_data_offset;
         blk_size = v->constant_data_size;
      } else if (!rng->ubo.bindless && blk < ubo_count && ubo_addrs[blk]) {
         base_iova = ubo_addrs[blk];
         blk_size = ubo_sizes[blk];
      }
      uint32_t dst_vec4 = rng->offset / 16u;
      uint32_t valid_vec4 = 0;
      if (base_iova && rng->start < blk_size) {
         valid_vec4 = MIN2(num_vec4, DIV_ROUND_UP(blk_size - rng->start, 16u));
         if (valid_vec4 > 0) {
            unsigned ndw = tu_a5xx_hw_emit_const_bo(
               tmp, stage, dst_vec4, valid_vec4, base_iova + rng->start);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
         }
      }
      if (valid_vec4 < num_vec4) {
         /* Zero-fill null or out-of-bounds UBO constant slots. */
         static const uint32_t zeros[64] = {};
         uint32_t zero_dw = (num_vec4 - valid_vec4) * 4u;
         uint32_t base_dw = (dst_vec4 + valid_vec4) * 4u;
         for (uint32_t off = 0; off < zero_dw; off += 64u) {
            uint32_t chunk = MIN2(zero_dw - off, 64u);
            uint32_t const_buf[4 + 64];
            unsigned cndw = tu_a5xx_hw_emit_xs_consts(
               const_buf, stage, base_dw + off, chunk, zeros);
            tu_a5xx_emit_dwords(cs, const_buf, cndw);
         }
      }
   }
}

static void
tu_a5xx_emit_xs_immediates(struct tu_cs *cs,
                           const struct ir3_shader_variant *v, int stage)
{
   const struct ir3_const_state *const_state = ir3_const_state(v);
   uint32_t base = const_state->allocs.max_const_offset_vec4;
   int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
   sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
   if (sz_vec4 <= 0)
      return;
   uint32_t base_reg = base * 4;
   uint32_t sz_dw = (uint32_t)sz_vec4 * 4;
   for (uint32_t off = 0; off < sz_dw; off += 64u) {
      uint32_t chunk = MIN2(sz_dw - off, 64u);
      uint32_t padded[64] = {};
      if (off < v->imm_state.count) {
         uint32_t copy_dw = MIN2(v->imm_state.count - off, chunk);
         memcpy(padded, v->imm_state.values + off, copy_dw * sizeof(uint32_t));
      }
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_xs_consts(
         const_buf, stage, base_reg + off, chunk, padded);
      tu_a5xx_emit_dwords(cs, const_buf, cndw);
   }
}

void
tu_a5xx_emit_gfx_immediates(struct tu_cs *cs,
                            const struct ir3_shader_variant *v, bool is_fs)
{
   tu_a5xx_emit_xs_immediates(cs, v, is_fs ? 1 : 0);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBindVertexBuffers(VkCommandBuffer commandBuffer,
                             uint32_t firstBinding,
                             uint32_t bindingCount,
                             const VkBuffer *pBuffers,
                             const VkDeviceSize *pOffsets)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   for (uint32_t i = 0; i < bindingCount; i++) {
      uint32_t b = firstBinding + i;
      if (b >= TU_A5XX_MAX_VTX_BINDINGS)
         break;
      VK_FROM_HANDLE(tu_buffer, buf, pBuffers[i]);
      if (buf) {
         st->vtx_buf_iova[b] = buf->vk.device_address + pOffsets[i];
         st->vtx_buf_size[b] = buf->vk.size - pOffsets[i];
      } else {
         st->vtx_buf_iova[b] = 0;
         st->vtx_buf_size[b] = 0;
      }
   }
   st->vtx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetLineWidth(VkCommandBuffer commandBuffer, float lineWidth)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_line_width = true;
   st->line_width = lineWidth;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetCullMode(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_cull_mode = true;
   st->cull_mode = cullMode;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetFrontFace(VkCommandBuffer commandBuffer, VkFrontFace frontFace)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_front_face = true;
   st->front_cw = (frontFace == VK_FRONT_FACE_CLOCKWISE);
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetPrimitiveTopology(VkCommandBuffer commandBuffer,
                                VkPrimitiveTopology primitiveTopology)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_topology = true;
   st->topology = (uint32_t)primitiveTopology;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetViewportWithCount(VkCommandBuffer commandBuffer,
                                uint32_t viewportCount,
                                const VkViewport *pViewports)
{
   tu_a5xx_CmdSetViewport(commandBuffer, 0, viewportCount, pViewports);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetScissorWithCount(VkCommandBuffer commandBuffer,
                               uint32_t scissorCount,
                               const VkRect2D *pScissors)
{
   tu_a5xx_CmdSetScissor(commandBuffer, 0, scissorCount, pScissors);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBindVertexBuffers2(VkCommandBuffer commandBuffer,
                              uint32_t firstBinding,
                              uint32_t bindingCount,
                              const VkBuffer *pBuffers,
                              const VkDeviceSize *pOffsets,
                              const VkDeviceSize *pSizes,
                              const VkDeviceSize *pStrides)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   for (uint32_t i = 0; i < bindingCount; i++) {
      uint32_t b = firstBinding + i;
      if (b >= TU_A5XX_MAX_VTX_BINDINGS)
         break;
      VK_FROM_HANDLE(tu_buffer, buf, pBuffers[i]);
      if (buf) {
         st->vtx_buf_iova[b] = buf->vk.device_address + pOffsets[i];
         st->vtx_buf_size[b] = (pSizes && pSizes[i] != VK_WHOLE_SIZE)
            ? pSizes[i] : (buf->vk.size - pOffsets[i]);
      } else {
         st->vtx_buf_iova[b] = 0;
         st->vtx_buf_size[b] = 0;
      }
      if (pStrides) {
         st->has_dyn_vtx_stride[b] = true;
         st->vtx_buf_stride[b] = (uint32_t)pStrides[i];
      }
   }
   st->vtx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthTestEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_test = true;
   st->depth_test_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthWriteEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_write = true;
   st->depth_write_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthCompareOp(VkCommandBuffer commandBuffer, VkCompareOp op)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_compare = true;
   st->depth_compare_op = (uint32_t)op;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthBoundsTestEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   (void)commandBuffer;
   (void)enable;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetStencilTestEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_stencil_test = true;
   st->stencil_test_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetStencilOp(VkCommandBuffer commandBuffer,
                        VkStencilFaceFlags faceMask,
                        VkStencilOp failOp,
                        VkStencilOp passOp,
                        VkStencilOp depthFailOp,
                        VkCompareOp compareOp)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (faceMask & VK_STENCIL_FACE_FRONT_BIT) {
      st->has_dyn_stencil_op[0] = true;
      st->stencil_fail_op[0] = (uint32_t)failOp;
      st->stencil_pass_op[0] = (uint32_t)passOp;
      st->stencil_depth_fail_op[0] = (uint32_t)depthFailOp;
      st->stencil_compare_op[0] = (uint32_t)compareOp;
   }
   if (faceMask & VK_STENCIL_FACE_BACK_BIT) {
      st->has_dyn_stencil_op[1] = true;
      st->stencil_fail_op[1] = (uint32_t)failOp;
      st->stencil_pass_op[1] = (uint32_t)passOp;
      st->stencil_depth_fail_op[1] = (uint32_t)depthFailOp;
      st->stencil_compare_op[1] = (uint32_t)compareOp;
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthBiasEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_bias_enable = true;
   st->depth_bias_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthClampEnableEXT(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_clamp_enable = true;
   st->depth_clamp_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetDepthClipEnableEXT(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_depth_clip_enable = true;
   st->depth_clip_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetRasterizerDiscardEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_rast_discard = true;
   st->rast_discard = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetPrimitiveRestartEnable(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_primitive_restart = true;
   st->primitive_restart_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetLogicOpEXT(VkCommandBuffer commandBuffer, VkLogicOp logicOp)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_logic_op = true;
   st->logic_op = (uint32_t)logicOp;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetLogicOpEnableEXT(VkCommandBuffer commandBuffer, VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_logic_op_enable = true;
   st->logic_op_enable = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetPolygonModeEXT(VkCommandBuffer commandBuffer,
                             VkPolygonMode polygonMode)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_polygon_mode = true;
   st->polygon_mode = (uint32_t)polygonMode;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetSampleMaskEXT(VkCommandBuffer commandBuffer,
                            VkSampleCountFlagBits samples,
                            const VkSampleMask *pSampleMask)
{
   (void)samples;
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_sample_mask = true;
   st->sample_mask = pSampleMask ? pSampleMask[0] : 0xffffffffu;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetAlphaToCoverageEnableEXT(VkCommandBuffer commandBuffer,
                                       VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_alpha_to_coverage = true;
   st->alpha_to_coverage = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetAlphaToOneEnableEXT(VkCommandBuffer commandBuffer,
                                  VkBool32 enable)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   st->has_dyn_alpha_to_one = true;
   st->alpha_to_one = !!enable;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetColorBlendEnableEXT(VkCommandBuffer commandBuffer,
                                  uint32_t firstAttachment,
                                  uint32_t attachmentCount,
                                  const VkBool32 *pColorBlendEnables)
{
   if (!pColorBlendEnables || attachmentCount == 0)
      return;
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   for (uint32_t i = 0; i < attachmentCount; i++) {
      uint32_t a = firstAttachment + i;
      if (a >= 8u)
         break;
      st->dyn_blend_enable_mask |= (uint8_t)(1u << a);
      if (pColorBlendEnables[i])
         st->dyn_blend_enable_val |= (uint8_t)(1u << a);
      else
         st->dyn_blend_enable_val &= (uint8_t)~(1u << a);
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetColorBlendEquationEXT(VkCommandBuffer commandBuffer,
                                    uint32_t firstAttachment,
                                    uint32_t attachmentCount,
                                    const VkColorBlendEquationEXT *pColorBlendEquations)
{
   if (!pColorBlendEquations || attachmentCount == 0)
      return;
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   for (uint32_t i = 0; i < attachmentCount; i++) {
      uint32_t a = firstAttachment + i;
      if (a >= 8u)
         break;
      st->dyn_blend_eq_mask |= (uint8_t)(1u << a);
      st->dyn_mrt_blends[a].src_c = (uint32_t)pColorBlendEquations[i].srcColorBlendFactor;
      st->dyn_mrt_blends[a].dst_c = (uint32_t)pColorBlendEquations[i].dstColorBlendFactor;
      st->dyn_mrt_blends[a].op_c  = (uint32_t)pColorBlendEquations[i].colorBlendOp;
      st->dyn_mrt_blends[a].src_a = (uint32_t)pColorBlendEquations[i].srcAlphaBlendFactor;
      st->dyn_mrt_blends[a].dst_a = (uint32_t)pColorBlendEquations[i].dstAlphaBlendFactor;
      st->dyn_mrt_blends[a].op_a  = (uint32_t)pColorBlendEquations[i].alphaBlendOp;
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetColorWriteMaskEXT(VkCommandBuffer commandBuffer,
                                uint32_t firstAttachment,
                                uint32_t attachmentCount,
                                const VkColorComponentFlags *pColorWriteMasks)
{
   if (!pColorWriteMasks || attachmentCount == 0)
      return;
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   if (!st->has_dyn_color_write_mask) {
      st->has_dyn_color_write_mask = true;
      st->mrt_write_masks = st->gfx_pipeline ? st->gfx_pipeline->mrt_write_masks : 0xffffffffu;
      st->color_write_mask = st->gfx_pipeline ? st->gfx_pipeline->color_write_mask : 0xfu;
   }
   for (uint32_t i = 0; i < attachmentCount; i++) {
      uint32_t a = firstAttachment + i;
      if (a >= 8u)
         break;
      uint32_t m = (uint32_t)pColorWriteMasks[i] & 0xfu;
      st->mrt_write_masks = (st->mrt_write_masks & ~(0xfu << (a * 4u))) | (m << (a * 4u));
      if (a == 0)
         st->color_write_mask = m;
   }
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBindIndexBuffer(VkCommandBuffer commandBuffer,
                           VkBuffer buffer,
                           VkDeviceSize offset,
                           VkIndexType indexType)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   VK_FROM_HANDLE(tu_buffer, buf, buffer);
   if (buf) {
      st->idx_buf_iova = buf->vk.device_address + offset;
      st->idx_buf_size = buf->vk.size - offset;
   } else {
      st->idx_buf_iova = 0;
      st->idx_buf_size = 0;
   }
   st->idx_type = indexType;
}

static void
tu_a5xx_emit_vfd_if_needed(struct tu_cs *cs,
                           struct tu_a5xx_cmd_state *st,
                           const struct tu_a5xx_pipeline *pipe)
{
   if (pipe->vtx_attr_count == 0)
      return;
   struct tu_a5xx_vfd_attr attrs[TU_A5XX_MAX_VTX_ATTRS];
   unsigned cnt = 0;
   for (uint32_t a = 0; a < pipe->vtx_attr_count; a++) {
      uint32_t fmt = 0, swap = 0;
      bool is_int = false;
      if (pipe->vtx_attrs[a].regid == (63u << 2) ||
          pipe->vtx_attrs[a].compmask == 0)
         continue;
      if (!tu_a5xx_hw_vk_to_vtx_fmt((uint32_t)pipe->vtx_attrs[a].format,
                                    &fmt, &swap, &is_int))
         continue;
      uint32_t binding = pipe->vtx_attrs[a].binding;
      uint32_t stride = 0;
      bool instanced = false;
      for (uint32_t b = 0; b < pipe->vtx_binding_count; b++) {
         if (pipe->vtx_bindings[b].binding == binding) {
            stride = pipe->vtx_bindings[b].stride;
            instanced = pipe->vtx_bindings[b].instanced;
            break;
         }
      }
      if (binding >= TU_A5XX_MAX_VTX_BINDINGS)
         continue;
      if ((pipe->dyn_mask & TU_A5XX_DYN_VTX_STRIDE) && st->has_dyn_vtx_stride[binding])
         stride = st->vtx_buf_stride[binding];
      attrs[cnt].iova = st->vtx_buf_iova[binding] + pipe->vtx_attrs[a].offset;
      attrs[cnt].size = st->vtx_buf_size[binding] > pipe->vtx_attrs[a].offset
         ? (uint32_t)(st->vtx_buf_size[binding] - pipe->vtx_attrs[a].offset)
         : 0;
      attrs[cnt].stride = stride;
      attrs[cnt].fmt = fmt;
      attrs[cnt].swap = swap;
      attrs[cnt].is_int = is_int;
      attrs[cnt].instanced = instanced;
      attrs[cnt].compmask = pipe->vtx_attrs[a].compmask;
      attrs[cnt].regid = pipe->vtx_attrs[a].regid;
      cnt++;
   }
   uint32_t vfd_buf[16 * TU_A5XX_MAX_VTX_ATTRS + 8];
   unsigned vndw = tu_a5xx_hw_emit_vfd(vfd_buf, cnt, attrs);
   tu_a5xx_emit_dwords(cs, vfd_buf, vndw);
}

static void
tu_a5xx_record_mv_patch(struct tu_a5xx_cmd_state *st, uint32_t dw_pos)
{
   if (!st)
      return;
   if (st->mv_view_patch_count >= st->mv_view_patch_cap) {
      uint32_t ncap = st->mv_view_patch_cap ? st->mv_view_patch_cap * 2u : 16u;
      uint32_t *arr = (uint32_t *)realloc(st->mv_view_patch_pos, ncap * sizeof(uint32_t));
      if (!arr)
         return;
      st->mv_view_patch_pos = arr;
      st->mv_view_patch_cap = ncap;
   }
   st->mv_view_patch_pos[st->mv_view_patch_count++] = dw_pos;
}

static void
tu_a5xx_emit_vs_driver_params(struct tu_cs *cs,
                              const struct ir3_shader_variant *v,
                              uint32_t vtxid_base, uint32_t instid_base,
                              bool is_indexed, uint32_t view_index = 0u,
                              struct tu_a5xx_cmd_state *patch_st = NULL)
{
   if (!v)
      return;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   if (const_state->num_driver_params == 0)
      return;
   struct ir3_driver_params_vs dp = {};
   dp.vtxid_base = vtxid_base;
   dp.instid_base = instid_base;
   dp.is_indexed_draw = is_indexed ? ~0u : 0u;
   dp.view_index = view_index;
   uint32_t dp_dwords = ALIGN_POT(const_state->num_driver_params, 4u);
   uint32_t dp_off =
      const_state->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
   uint32_t dp_vals[64] = {};
   memcpy(dp_vals, &dp, MIN2(sizeof(dp), (size_t)dp_dwords * 4u));
   uint32_t dp_buf[4 + 64];
   unsigned dndw = tu_a5xx_hw_emit_gfx_consts(
      dp_buf, false, dp_off, dp_dwords, dp_vals);
   if (patch_st && dp_dwords > IR3_DP_VS(view_index))
      tu_a5xx_record_mv_patch(patch_st, tu_a5xx_cs_cur_dw(cs) + 4u + IR3_DP_VS(view_index));
   tu_a5xx_emit_dwords(cs, dp_buf, dndw);
}

static void
tu_a5xx_emit_fs_driver_params(struct tu_cs *cs,
                              const struct ir3_shader_variant *v,
                              uint32_t view_index = 0u,
                              struct tu_a5xx_cmd_state *patch_st = NULL)
{
   if (!v)
      return;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   if (const_state->num_driver_params == 0)
      return;
   struct ir3_driver_params_fs dp = {};
   dp.subgroup_size = v->info.subgroup_size ? v->info.subgroup_size : 64u;
   dp.frag_invocation_count = 1u;
   dp.view_index = view_index;
   uint32_t dp_dwords = ALIGN_POT(const_state->num_driver_params, 4u);
   uint32_t dp_off =
      const_state->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
   uint32_t dp_vals[64] = {};
   memcpy(dp_vals, &dp, MIN2(sizeof(dp), (size_t)dp_dwords * 4u));
   uint32_t dp_buf[4 + 64];
   unsigned dndw = tu_a5xx_hw_emit_gfx_consts(
      dp_buf, true, dp_off, dp_dwords, dp_vals);
   if (patch_st && dp_dwords > IR3_DP_FS(view_index))
      tu_a5xx_record_mv_patch(patch_st, tu_a5xx_cs_cur_dw(cs) + 4u + IR3_DP_FS(view_index));
   tu_a5xx_emit_dwords(cs, dp_buf, dndw);
}

static void
tu_a5xx_emit_gfx_ssbos(struct tu_cs *cs, struct tu_a5xx_cmd_state *st)
{
   if (!st->layout || st->layout->total_ssbos == 0)
      return;
   uint64_t addrs[TU_A5XX_MAX_SSBOS] = {};
   uint32_t sizes[TU_A5XX_MAX_SSBOS] = {};
   unsigned count = 0;
   for (uint32_t s = 0; s < st->layout->set_count; s++) {
      struct tu_a5xx_descriptor_set *ds = st->sets[s];
      if (!ds)
         continue;
      uint32_t base = st->layout->set_ssbo_offset[s];
      uint32_t dyn_i = 0;
      for (uint32_t b = 0; b < ds->ssbo_count; b++) {
         if (base + b < TU_A5XX_MAX_SSBOS) {
            uint32_t dyn_off = 0;
            if (ds->layout) {
               for (uint32_t bi = 0; bi < ds->layout->binding_count; bi++) {
                  if (ds->layout->bindings[bi].ssbo_offset <= b &&
                      b < ds->layout->bindings[bi].ssbo_offset + ds->layout->bindings[bi].count &&
                      ds->layout->bindings[bi].type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC) {
                     if (dyn_i < st->set_dyn_counts[s])
                        dyn_off = st->set_dyn_offsets[s][dyn_i++];
                     break;
                  }
               }
            }
            addrs[base + b] = ds->ssbo_addrs[b] + dyn_off;
            sizes[base + b] = ds->ssbo_sizes[b];
            if (base + b + 1 > count)
               count = base + b + 1;
         }
      }
   }
   if (count > 0) {
      uint32_t tmp[128];
      unsigned ndw = tu_a5xx_hw_emit_ssbos(tmp, false, count, addrs, sizes);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
   }
}

static void
tu_a5xx_emit_gfx_ubos(struct tu_cs *cs, struct tu_a5xx_cmd_state *st)
{
   uint64_t ubo_addrs[TU_A5XX_MAX_UBOS] = {};
   uint32_t ubo_sizes[TU_A5XX_MAX_UBOS] = {};
   unsigned ubo_count = 0;
   if (st->layout) {
      for (uint32_t s = 0; s < st->layout->set_count; s++) {
         struct tu_a5xx_descriptor_set *ds = st->sets[s];
         if (!ds)
            continue;
         uint32_t base = st->layout->set_ubo_offset[s];
         for (uint32_t b = 0; b < ds->ubo_count; b++) {
            if (base + b < TU_A5XX_MAX_UBOS) {
               uint32_t dyn_off = tu_a5xx_get_dyn_offset(
                  st, s, ds->layout, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, b);
               ubo_addrs[base + b] = ds->ubo_addrs[b] + dyn_off;
               ubo_sizes[base + b] = ds->ubo_sizes[b];
               if (base + b + 1 > ubo_count)
                  ubo_count = base + b + 1;
            }
         }
      }
   }
   if (ubo_count > 0) {
      uint32_t tmp[128];
      unsigned ndw = tu_a5xx_hw_emit_ubos(tmp, 0, ubo_count, ubo_addrs, ubo_sizes);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ubos(tmp, 1, ubo_count, ubo_addrs, ubo_sizes);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      if (st->gfx_pipeline && st->gfx_pipeline->hs_variant) {
         ndw = tu_a5xx_hw_emit_ubos(tmp, 4, ubo_count, ubo_addrs, ubo_sizes);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
      }
      if (st->gfx_pipeline && st->gfx_pipeline->ds_variant) {
         ndw = tu_a5xx_hw_emit_ubos(tmp, 5, ubo_count, ubo_addrs, ubo_sizes);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
      }
      if (st->gfx_pipeline && st->gfx_pipeline->gs_variant) {
         ndw = tu_a5xx_hw_emit_ubos(tmp, 3, ubo_count, ubo_addrs, ubo_sizes);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
      }
   }
   if (st->gfx_pipeline) {
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->vs_variant, 0);
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->hs_variant, 4);
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->ds_variant, 5);
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->gs_variant, 3);
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->fs_variant, 1);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->vs_variant,
                              st->gfx_pipeline->vs_binary_bo.iova, 0,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->hs_variant,
                              st->gfx_pipeline->hs_binary_bo.iova, 4,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->ds_variant,
                              st->gfx_pipeline->ds_binary_bo.iova, 5,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->gs_variant,
                              st->gfx_pipeline->gs_binary_bo.iova, 3,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->fs_variant,
                              st->gfx_pipeline->fs_binary_bo.iova, 1,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->vs_variant, 0);
      if (st->gfx_pipeline->hs_variant)
         tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->hs_variant, 4);
      if (st->gfx_pipeline->ds_variant)
         tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->ds_variant, 5);
      if (st->gfx_pipeline->gs_variant)
         tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->gs_variant, 3);
      tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->fs_variant, 1);
      uint64_t g_iova = st->gfx_pipeline->device->global_bo->iova;
      uint64_t bcolor_base = g_iova + gb_offset(bcolor_builtin);
      tu_a5xx_emit_sampled_textures(cs, st, 0, st->gfx_pipeline->device, bcolor_base,
                                    g_iova + gb_offset(a5xx_tex_const[0]),
                                    g_iova + gb_offset(a5xx_tex_samp[0]));
      if (st->gfx_pipeline->hs_variant)
         tu_a5xx_emit_sampled_textures(cs, st, 4, st->gfx_pipeline->device, bcolor_base,
                                       g_iova + gb_offset(a5xx_tex_const[4]),
                                       g_iova + gb_offset(a5xx_tex_samp[4]));
      if (st->gfx_pipeline->ds_variant)
         tu_a5xx_emit_sampled_textures(cs, st, 5, st->gfx_pipeline->device, bcolor_base,
                                       g_iova + gb_offset(a5xx_tex_const[5]),
                                       g_iova + gb_offset(a5xx_tex_samp[5]));
      if (st->gfx_pipeline->gs_variant)
         tu_a5xx_emit_sampled_textures(cs, st, 3, st->gfx_pipeline->device, bcolor_base,
                                       g_iova + gb_offset(a5xx_tex_const[3]),
                                       g_iova + gb_offset(a5xx_tex_samp[3]));
      tu_a5xx_emit_sampled_textures(cs, st, 1, st->gfx_pipeline->device, bcolor_base,
                                    g_iova + gb_offset(a5xx_tex_const[1]),
                                    g_iova + gb_offset(a5xx_tex_samp[1]));
   }
}

static void
tu_a5xx_emit_draw_state(struct tu_cmd_buffer *cmd,
                        struct tu_a5xx_cmd_state *st,
                        struct tu_a5xx_pipeline *pipe)
{
   uint32_t tmp[512];
   if (st->gfx_dirty) {
      const uint64_t dm = pipe->dyn_mask;
      bool rast_discard = ((dm & TU_A5XX_DYN_RAST_DISCARD) && st->has_dyn_rast_discard)
         ? st->rast_discard : pipe->rast_discard;
      struct tu_a5xx_gfx_prog prog = pipe->gfx_hw_prog;
      if ((dm & TU_A5XX_DYN_PRIMITIVE_RESTART) && st->has_dyn_primitive_restart)
         prog.primitive_restart = st->primitive_restart_enable;
      unsigned ndw = tu_a5xx_hw_emit_gfx_program(tmp, &prog);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_raster(
         tmp,
         rast_discard ? (uint32_t)VK_CULL_MODE_FRONT_AND_BACK
                      : (((dm & TU_A5XX_DYN_CULL_MODE) && st->has_dyn_cull_mode)
                            ? st->cull_mode : pipe->cull_mode),
         ((dm & TU_A5XX_DYN_FRONT_FACE) && st->has_dyn_front_face)
            ? st->front_cw : pipe->front_cw,
         ((dm & TU_A5XX_DYN_LINE_WIDTH) && st->has_dyn_line_width)
            ? st->line_width : pipe->line_width,
         ((dm & TU_A5XX_DYN_DEPTH_BIAS_ENABLE) && st->has_dyn_depth_bias_enable)
            ? st->depth_bias_enable : pipe->depth_bias_enable,
         ((dm & TU_A5XX_DYN_POLYGON_MODE) && st->has_dyn_polygon_mode)
            ? st->polygon_mode : pipe->polygon_mode);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      bool use_dyn_db = (dm & TU_A5XX_DYN_DEPTH_BIAS) && st->has_dyn_depth_bias;
      float db_c = use_dyn_db ? st->depth_bias_constant : pipe->depth_bias_constant;
      float db_cl = use_dyn_db ? st->depth_bias_clamp : pipe->depth_bias_clamp;
      float db_s = use_dyn_db ? st->depth_bias_slope : pipe->depth_bias_slope;
      ndw = tu_a5xx_hw_emit_depth_bias(tmp, db_c, db_cl, db_s);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      bool dclamp = ((dm & TU_A5XX_DYN_DEPTH_CLAMP_ENABLE) && st->has_dyn_depth_clamp_enable)
         ? st->depth_clamp_enable : pipe->depth_clamp_enable;
      bool dclip = ((dm & TU_A5XX_DYN_DEPTH_CLIP_ENABLE) && st->has_dyn_depth_clip_enable)
         ? st->depth_clip_enable
         : (pipe->has_explicit_depth_clip ? pipe->depth_clip_enable : !dclamp);
      ndw = tu_a5xx_hw_emit_depth_state(
         tmp,
         !rast_discard && st->has_depth &&
            (((dm & TU_A5XX_DYN_DEPTH_TEST_ENABLE) && st->has_dyn_depth_test)
               ? st->depth_test_enable : pipe->depth_test_enable),
         !rast_discard && st->has_depth &&
            (((dm & TU_A5XX_DYN_DEPTH_WRITE_ENABLE) && st->has_dyn_depth_write)
               ? st->depth_write_enable : pipe->depth_write_enable),
         ((dm & TU_A5XX_DYN_DEPTH_COMPARE_OP) && st->has_dyn_depth_compare)
            ? st->depth_compare_op : pipe->depth_compare_op,
         dclamp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_stencil(&cmd->cs, st, pipe);
      bool use_dyn_cwm = (dm & TU_A5XX_DYN_COLOR_WRITE_MASK) && st->has_dyn_color_write_mask;
      uint32_t mrt_masks = use_dyn_cwm ? st->mrt_write_masks : pipe->mrt_write_masks;
      uint32_t valid_mrt_masks = 0;
      if (!rast_discard) {
         for (uint32_t mi = 0; mi < 8u; mi++) {
            if ((st->mrt_valid_mask & (1u << mi)) &&
                pipe->gfx_hw_prog.color_regid[mi] != (63u << 2))
               valid_mrt_masks |= ((mrt_masks >> (mi * 4u)) & 0xfu) << (mi * 4u);
         }
      }
      bool logic_op_en = ((dm & TU_A5XX_DYN_LOGIC_OP_ENABLE) && st->has_dyn_logic_op_enable)
         ? st->logic_op_enable : pipe->logic_op_enable;
      uint32_t active_mrt_count = 0;
      if (!rast_discard) {
         uint32_t m = st->mrt_valid_mask;
         while (m) {
            uint32_t idx = (uint32_t)(ffs(m) - 1);
            if (idx + 1u > active_mrt_count)
               active_mrt_count = idx + 1u;
            m &= ~(1u << idx);
         }
      }
      struct tu_a5xx_mrt_blend mrt_blends[8];
      memset(mrt_blends, 0, sizeof(mrt_blends));
      uint32_t mrt_blend_cnt = MAX2(pipe->mrt_blend_count, active_mrt_count);
      if (mrt_blend_cnt > 8u)
         mrt_blend_cnt = 8u;
      for (uint32_t i = 0; i < mrt_blend_cnt; i++) {
         if (i < pipe->mrt_blend_count)
            mrt_blends[i] = pipe->mrt_blends[i];
         if ((dm & TU_A5XX_DYN_COLOR_BLEND_ENABLE) && (st->dyn_blend_enable_mask & (1u << i)))
            mrt_blends[i].enable = (st->dyn_blend_enable_val & (1u << i)) != 0;
         if ((dm & TU_A5XX_DYN_COLOR_BLEND_EQUATION) && (st->dyn_blend_eq_mask & (1u << i))) {
            mrt_blends[i].src_c = st->dyn_mrt_blends[i].src_c;
            mrt_blends[i].dst_c = st->dyn_mrt_blends[i].dst_c;
            mrt_blends[i].op_c  = st->dyn_mrt_blends[i].op_c;
            mrt_blends[i].src_a = st->dyn_mrt_blends[i].src_a;
            mrt_blends[i].dst_a = st->dyn_mrt_blends[i].dst_a;
            mrt_blends[i].op_a  = st->dyn_mrt_blends[i].op_a;
         }
         if (logic_op_en)
            mrt_blends[i].enable = false;
      }
      bool blend_en = mrt_blend_cnt > 0 ? mrt_blends[0].enable : pipe->blend_enable;
      uint32_t bsrc_c = mrt_blend_cnt > 0 ? mrt_blends[0].src_c : pipe->blend_src_c;
      uint32_t bdst_c = mrt_blend_cnt > 0 ? mrt_blends[0].dst_c : pipe->blend_dst_c;
      uint32_t bop_c  = mrt_blend_cnt > 0 ? mrt_blends[0].op_c  : pipe->blend_op_c;
      uint32_t bsrc_a = mrt_blend_cnt > 0 ? mrt_blends[0].src_a : pipe->blend_src_a;
      uint32_t bdst_a = mrt_blend_cnt > 0 ? mrt_blends[0].dst_a : pipe->blend_dst_a;
      uint32_t bop_a  = mrt_blend_cnt > 0 ? mrt_blends[0].op_a  : pipe->blend_op_a;
      auto is_dual_f = [](uint32_t f) { return f >= 15u && f <= 18u; };
      bool dual_src = blend_en && !logic_op_en &&
         (is_dual_f(bsrc_c) || is_dual_f(bdst_c) || is_dual_f(bsrc_a) || is_dual_f(bdst_a));
      bool a2c = ((dm & TU_A5XX_DYN_ALPHA_TO_COVERAGE) && st->has_dyn_alpha_to_coverage)
         ? st->alpha_to_coverage : pipe->alpha_to_coverage;
      ndw = tu_a5xx_hw_emit_blend_mrt(
         tmp, blend_en && !logic_op_en,
         bsrc_c, bdst_c, bop_c, bsrc_a, bdst_a, bop_a,
         use_dyn_cwm ? st->color_write_mask : pipe->color_write_mask,
         ((dm & TU_A5XX_DYN_BLEND_CONSTANTS) && st->has_dyn_blend_constants)
            ? st->blend_constants : pipe->blend_constants,
         logic_op_en && !st->mrt0_no_logic_op,
         ((dm & TU_A5XX_DYN_LOGIC_OP) && st->has_dyn_logic_op)
            ? st->logic_op : pipe->logic_op,
         active_mrt_count,
         valid_mrt_masks,
         mrt_blend_cnt > 0 ? mrt_blends : NULL,
         mrt_blend_cnt,
         a2c,
         ((dm & TU_A5XX_DYN_ALPHA_TO_ONE) && st->has_dyn_alpha_to_one)
            ? st->alpha_to_one : pipe->alpha_to_one,
         ((dm & TU_A5XX_DYN_SAMPLE_MASK) && st->has_dyn_sample_mask)
            ? st->sample_mask : pipe->sample_mask,
         pipe->force_late_z ? (pipe->gfx_hw_prog.fragcoord_compmask ? 3u : 1u) : 0u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      uint32_t fs_mrt_count = (!rast_discard && a2c && active_mrt_count == 0) ? 1u : active_mrt_count;
      ndw = tu_a5xx_hw_emit_fs_output_cntl(tmp, fs_mrt_count,
                                           !rast_discard && pipe->fs_writes_pos, pipe->fs_posz_regid,
                                           !rast_discard && pipe->fs_writes_smask, pipe->fs_smask_regid,
                                           !rast_discard && dual_src);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_msaa(tmp, pipe->samples ? pipe->samples : 1u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (rast_discard) {
         ndw = tu_a5xx_hw_emit_viewport_scissor(
            tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
            st->vp_min_z, st->vp_max_z, 0, 0, 0, 0);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      } else {
         float vp_x = pipe->has_static_vp ? pipe->static_vp.x : st->vp_x;
         float vp_y = pipe->has_static_vp ? pipe->static_vp.y : st->vp_y;
         float vp_w = pipe->has_static_vp ? pipe->static_vp.width : st->vp_w;
         float vp_h = pipe->has_static_vp ? pipe->static_vp.height : st->vp_h;
         float vp_min_z = pipe->has_static_vp ? pipe->static_vp.minDepth : st->vp_min_z;
         float vp_max_z = pipe->has_static_vp ? pipe->static_vp.maxDepth : st->vp_max_z;
         uint32_t sc_x = pipe->has_static_sc ? pipe->static_sc.offset.x : st->sc_x;
         uint32_t sc_y = pipe->has_static_sc ? pipe->static_sc.offset.y : st->sc_y;
         uint32_t sc_w = pipe->has_static_sc ? pipe->static_sc.extent.width : st->sc_w;
         uint32_t sc_h = pipe->has_static_sc ? pipe->static_sc.extent.height : st->sc_h;
         ndw = tu_a5xx_hw_emit_viewport_scissor(
            tmp, vp_x, vp_y, vp_w, vp_h, vp_min_z, vp_max_z,
            sc_x, sc_y, sc_w, sc_h);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      ndw = tu_a5xx_hw_emit_depth_clip(tmp, dclamp, dclip);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (pipe->vs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->vs_variant, false);
      if (pipe->fs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->fs_variant, true);
      if (pipe->hs_variant && pipe->ds_variant && pipe->vs_variant) {
         struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(cmd->device);
         if (tu_a5xx_ensure_tess_bos(cmd->device)) {
            const struct ir3_shader_variant *vs = pipe->vs_variant;
            const struct ir3_shader_variant *hsv = pipe->hs_variant;
            const struct ir3_shader_variant *dsv = pipe->ds_variant;
            const struct ir3_const_state *vs_cs = ir3_const_state(vs);
            const struct ir3_const_state *hs_cs = ir3_const_state(hsv);
            const struct ir3_const_state *ds_cs = ir3_const_state(dsv);
            uint32_t cp = MAX2(1u, pipe->tess_patch_control_points);
            uint32_t vs_stride = vs->output_size * 4u;
            uint32_t vs_params[4] = { vs_stride * cp, vs_stride, 0, 0 };
            if (vs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0) {
               uint32_t off = vs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].offset_vec4 * 4u;
               ndw = tu_a5xx_hw_emit_xs_consts(tmp, 0, off, 4u, vs_params);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }
            uint64_t tfi = ds->tess_factor_bo->iova;
            uint64_t tpi = ds->tess_param_bo->iova;
            uint32_t hs_params[8] = {
               vs_stride * cp, vs_stride, hsv->output_size, cp,
               (uint32_t)tpi, (uint32_t)(tpi >> 32),
               (uint32_t)tfi, (uint32_t)(tfi >> 32),
            };
            if (hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0 ||
                hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 > 0 ||
                hsv->imm_state.count > 0) {
               uint32_t hs_consts[512] = {};
               uint32_t max_dw = 0;
               if (hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0) {
                  uint32_t off = hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].offset_vec4 * 4u;
                  if (off + 8u <= ARRAY_SIZE(hs_consts)) {
                     memcpy(hs_consts + off, hs_params, sizeof(hs_params));
                     max_dw = MAX2(max_dw, off + 8u);
                  }
               }
               if (hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 > 0) {
                  uint32_t off = hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].offset_vec4 * 4u;
                  uint32_t map_dw = ALIGN_POT(hsv->input_size, 4u);
                  uint32_t map_max = hs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 * 4u;
                  map_dw = MIN2(map_dw, map_max);
                  if (map_dw > 0 && off + map_dw <= ARRAY_SIZE(hs_consts)) {
                     memcpy(hs_consts + off, vs->output_loc,
                            MIN2(map_dw * 4u, sizeof(vs->output_loc)));
                     max_dw = MAX2(max_dw, off + map_dw);
                  }
               }
               if (hsv->imm_state.count > 0) {
                  uint32_t off = hs_cs->allocs.max_const_offset_vec4 * 4u;
                  uint32_t imm_dw = MIN2(hsv->imm_state.count,
                                         off < ARRAY_SIZE(hs_consts) ? (uint32_t)ARRAY_SIZE(hs_consts) - off : 0u);
                  if (imm_dw > 0) {
                     memcpy(hs_consts + off, hsv->imm_state.values, imm_dw * 4u);
                     max_dw = MAX2(max_dw, off + imm_dw);
                  }
               }
               if (max_dw > 0) {
                  uint32_t total_dw = MIN2(ALIGN_POT(max_dw, 16u), (uint32_t)ARRAY_SIZE(hs_consts));
                  for (uint32_t off = 0; off < total_dw; off += 64u) {
                     uint32_t chunk = MIN2(total_dw - off, 64u);
                     ndw = tu_a5xx_hw_emit_xs_consts(tmp, 4, off, chunk, hs_consts + off);
                     tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                  }
               }
            }
            uint32_t ds_prim_stride = pipe->gs_variant
               ? (dsv->output_size * 4u * MAX2(1u, (uint32_t)pipe->gs_variant->gs.vertices_in))
               : 0u;
            uint32_t ds_params[8] = {
               ds_prim_stride, dsv->output_size * 4u, hsv->output_size,
               MAX2(1u, (uint32_t)hsv->tess.tcs_vertices_out),
               (uint32_t)tpi, (uint32_t)(tpi >> 32),
               (uint32_t)tfi, (uint32_t)(tfi >> 32),
            };
            if (ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0 ||
                ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 > 0 ||
                dsv->imm_state.count > 0) {
               uint32_t ds_consts[512] = {};
               uint32_t max_dw = 0;
               if (ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0) {
                  uint32_t off = ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].offset_vec4 * 4u;
                  if (off + 8u <= ARRAY_SIZE(ds_consts)) {
                     memcpy(ds_consts + off, ds_params, sizeof(ds_params));
                     max_dw = MAX2(max_dw, off + 8u);
                  }
               }
               if (ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 > 0) {
                  uint32_t off = ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].offset_vec4 * 4u;
                  uint32_t map_dw = ALIGN_POT(dsv->input_size, 4u);
                  uint32_t map_max = ds_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 * 4u;
                  map_dw = MIN2(map_dw, map_max);
                  if (map_dw > 0 && off + map_dw <= ARRAY_SIZE(ds_consts)) {
                     memcpy(ds_consts + off, hsv->output_loc,
                            MIN2(map_dw * 4u, sizeof(hsv->output_loc)));
                     max_dw = MAX2(max_dw, off + map_dw);
                  }
               }
               if (dsv->imm_state.count > 0) {
                  uint32_t off = ds_cs->allocs.max_const_offset_vec4 * 4u;
                  uint32_t imm_dw = MIN2(dsv->imm_state.count,
                                         off < ARRAY_SIZE(ds_consts) ? (uint32_t)ARRAY_SIZE(ds_consts) - off : 0u);
                  if (imm_dw > 0) {
                     memcpy(ds_consts + off, dsv->imm_state.values, imm_dw * 4u);
                     max_dw = MAX2(max_dw, off + imm_dw);
                  }
               }
               if (max_dw > 0) {
                  uint32_t total_dw = MIN2(ALIGN_POT(max_dw, 16u), (uint32_t)ARRAY_SIZE(ds_consts));
                  for (uint32_t off = 0; off < total_dw; off += 64u) {
                     uint32_t chunk = MIN2(total_dw - off, 64u);
                     ndw = tu_a5xx_hw_emit_xs_consts(tmp, 5, off, chunk, ds_consts + off);
                     tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                  }
               }
            }
         }
      }
      if (pipe->gs_variant && pipe->vs_variant) {
         const struct ir3_shader_variant *prev = pipe->ds_variant ? pipe->ds_variant : pipe->vs_variant;
         const struct ir3_shader_variant *gsv = pipe->gs_variant;
         const struct ir3_const_state *prev_cs = ir3_const_state(prev);
         const struct ir3_const_state *gs_cs = ir3_const_state(gsv);
         uint32_t v_in = MAX2(1u, (uint32_t)gsv->gs.vertices_in);
         uint32_t prev_stride = prev->output_size * 4u;
         if (!pipe->ds_variant &&
             prev_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0) {
            uint32_t params[4] = { prev_stride * v_in, prev_stride, 0, 0 };
            uint32_t off = prev_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].offset_vec4 * 4u;
            ndw = tu_a5xx_hw_emit_xs_consts(tmp, 0, off, 4u, params);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
         /* Pack GS primitive_param, primitive_map, and immediates contiguously from c0. */
         uint32_t gs_consts[512] = {};
         uint32_t max_dw = 0;
         if (gs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].size_vec4 > 0) {
            uint32_t off = gs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_PARAM].offset_vec4 * 4u;
            if (off + 4u <= ARRAY_SIZE(gs_consts)) {
               gs_consts[off + 0] = prev->output_size * MAX2(1u, prev->view_count) * v_in * 4u;
               gs_consts[off + 1] = prev_stride;
               max_dw = MAX2(max_dw, off + 4u);
            }
         }
         if (gs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 > 0) {
            uint32_t off = gs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].offset_vec4 * 4u;
            uint32_t map_dw = ALIGN_POT(gsv->input_size, 4u);
            uint32_t map_max = gs_cs->allocs.consts[IR3_CONST_ALLOC_PRIMITIVE_MAP].size_vec4 * 4u;
            map_dw = MIN2(map_dw, map_max);
            if (map_dw > 0 && off + map_dw <= ARRAY_SIZE(gs_consts)) {
               memcpy(gs_consts + off, prev->output_loc,
                      MIN2(map_dw * 4u, sizeof(prev->output_loc)));
               max_dw = MAX2(max_dw, off + map_dw);
            }
         }
         if (gsv->imm_state.count > 0) {
            uint32_t off = gs_cs->allocs.max_const_offset_vec4 * 4u;
            uint32_t imm_dw = MIN2(gsv->imm_state.count,
                                   off < ARRAY_SIZE(gs_consts) ? (uint32_t)ARRAY_SIZE(gs_consts) - off : 0u);
            if (imm_dw > 0) {
               memcpy(gs_consts + off, gsv->imm_state.values, imm_dw * 4u);
               max_dw = MAX2(max_dw, off + imm_dw);
            }
         }
         if (max_dw > 0) {
            uint32_t total_dw = MIN2(ALIGN_POT(max_dw, 16u), (uint32_t)ARRAY_SIZE(gs_consts));
            for (uint32_t off = 0; off < total_dw; off += 64u) {
               uint32_t chunk = MIN2(total_dw - off, 64u);
               ndw = tu_a5xx_hw_emit_xs_consts(tmp, 3, off, chunk, gs_consts + off);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }
         }
      }
      st->gfx_dirty = false;
      st->cs_dirty = true;
      st->vtx_dirty = true;
   }
   if (st->vtx_dirty) {
      tu_a5xx_emit_vfd_if_needed(&cmd->cs, st, pipe);
      st->vtx_dirty = false;
   }
   if (tu_a5xx_cmd_has_uab(st)) {
      if (st->gmem_active)
         tu_a5xx_gmem_flush_to_sysmem(cmd, st);
      tu_a5xx_record_uab_patch(cmd, st, false, pipe, st);
   } else {
      tu_a5xx_emit_gfx_ubos(&cmd->cs, st);
      tu_a5xx_emit_gfx_ssbos(&cmd->cs, st);
   }
}

void
tu_a5xx_resolve_uab_patches(struct tu_cmd_buffer *cmd)
{
   if (!cmd)
      return;
   struct tu_a5xx_cmd_state *st = (struct tu_a5xx_cmd_state *)cmd->a5xx_state;
   if (!st || st->uab_patch_count == 0)
      return;
   if (!st->uab_cs_inited) {
      tu_cs_init(&st->uab_cs, cmd->device, TU_CS_MODE_GROW, 16384, "a5xx_uab");
      st->uab_cs_inited = true;
   }
   for (uint32_t i = 0; i < st->uab_patch_count; i++) {
      const auto *p = &st->uab_patches[i];
      if (p->cs_entry_idx >= cmd->cs.entry_count)
         continue;
      struct tu_a5xx_pipeline_layout tmp_layout = {};
      tmp_layout.set_count = p->layout_snap.set_count;
      memcpy(tmp_layout.set_ssbo_offset, p->layout_snap.set_ssbo_offset, sizeof(tmp_layout.set_ssbo_offset));
      memcpy(tmp_layout.set_ubo_offset, p->layout_snap.set_ubo_offset, sizeof(tmp_layout.set_ubo_offset));
      memcpy(tmp_layout.set_image_offset, p->layout_snap.set_image_offset, sizeof(tmp_layout.set_image_offset));
      memcpy(tmp_layout.set_tex_offset, p->layout_snap.set_tex_offset, sizeof(tmp_layout.set_tex_offset));
      memcpy(tmp_layout.set_samp_offset, p->layout_snap.set_samp_offset, sizeof(tmp_layout.set_samp_offset));
      tmp_layout.total_ssbos = p->layout_snap.total_ssbos;
      tmp_layout.total_ubos = p->layout_snap.total_ubos;
      tmp_layout.total_images = p->layout_snap.total_images;
      tmp_layout.total_tex = p->layout_snap.total_tex;
      tmp_layout.total_samp = p->layout_snap.total_samp;

      struct tu_a5xx_cmd_state tmp_st = {};
      tmp_st.layout = &tmp_layout;
      memcpy(tmp_st.sets, p->sets, sizeof(tmp_st.sets));
      memcpy(tmp_st.set_dyn_counts, p->set_dyn_counts, sizeof(tmp_st.set_dyn_counts));
      memcpy(tmp_st.set_dyn_offsets, p->set_dyn_offsets, sizeof(tmp_st.set_dyn_offsets));
      tmp_st.cur_view_index = p->cur_view_index;
      memcpy(tmp_st.push_constants, p->push_constants, sizeof(tmp_st.push_constants));
      if (p->is_compute)
         tmp_st.compute_pipeline = p->pipe;
      else
         tmp_st.gfx_pipeline = p->pipe;

      tu_cs_begin(&st->uab_cs);
      tu_cs_reserve_space(&st->uab_cs, 8192);
      if (p->is_compute) {
         tu_a5xx_emit_cs_descriptors(&st->uab_cs, cmd->device, &tmp_st, p->pipe);
      } else {
         tu_a5xx_emit_gfx_ubos(&st->uab_cs, &tmp_st);
         tu_a5xx_emit_gfx_ssbos(&st->uab_cs, &tmp_st);
      }
      if (tu_cs_is_empty(&st->uab_cs)) {
         uint32_t wfi[4];
         unsigned ndw = tu_a5xx_hw_emit_wfi(wfi);
         tu_a5xx_emit_dwords(&st->uab_cs, wfi, ndw);
      }
      tu_cs_end(&st->uab_cs);
      if (st->uab_cs.entry_count > 0)
         cmd->cs.entries[p->cs_entry_idx] = st->uab_cs.entries[st->uab_cs.entry_count - 1u];
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDraw(VkCommandBuffer commandBuffer,
                uint32_t vertexCount, uint32_t instanceCount,
                uint32_t firstVertex, uint32_t firstInstance)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint32_t tmp[256];

   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_vs_driver_params(&cmd->cs, pipe->vs_variant,
                                    firstVertex, firstInstance, false,
                                    cur_v, sec_defer_mv ? st : NULL);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);

      uint32_t topo = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_TOPOLOGY) && st->has_dyn_topology)
         ? st->topology : pipe->topology;
      unsigned ndw = tu_a5xx_hw_emit_draw(tmp, topo,
                                          vertexCount, instanceCount, firstVertex, firstInstance);
      if (pipe->gfx_hw_prog.has_tess) {
         st->gmem_has_gs = true;
         uint32_t ptype = (pipe->gfx_hw_prog.tess_mode == IR3_TESS_QUADS) ? 0u :
                          (pipe->gfx_hw_prog.tess_mode == IR3_TESS_TRIANGLES) ? 1u : 2u;
         tu_a5xx_hw_set_draw_tess_enable(tmp, ndw, pipe->gfx_hw_prog.has_gs,
                                         ptype, pipe->gfx_hw_prog.tess_patch_control_points);
      } else if (pipe->gfx_hw_prog.has_gs) {
         st->gmem_has_gs = true;
         tu_a5xx_hw_set_draw_gs_enable(tmp, ndw);
      }
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   st->cur_view_index = 0;
}



static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDrawIndirectByteCountEXT(VkCommandBuffer commandBuffer,
                                    uint32_t instanceCount,
                                    uint32_t firstInstance,
                                    VkBuffer counterBuffer,
                                    VkDeviceSize counterBufferOffset,
                                    uint32_t counterOffset,
                                    uint32_t vertexStride)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, cbuf, counterBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline || !cbuf)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint32_t tmp[256];

   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_vs_driver_params(&cmd->cs, pipe->vs_variant,
                                    0, firstInstance, false,
                                    cur_v, sec_defer_mv ? st : NULL);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);

      uint32_t topo = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_TOPOLOGY) && st->has_dyn_topology)
         ? st->topology : pipe->topology;
      unsigned ndw = tu_a5xx_hw_emit_draw_auto(tmp, topo, instanceCount,
                                               firstInstance,
                                               cbuf->vk.device_address + counterBufferOffset,
                                               counterOffset, vertexStride);
      if (pipe->gfx_hw_prog.has_tess) {
         st->gmem_has_gs = true;
         uint32_t ptype = (pipe->gfx_hw_prog.tess_mode == IR3_TESS_QUADS) ? 0u :
                          (pipe->gfx_hw_prog.tess_mode == IR3_TESS_TRIANGLES) ? 1u : 2u;
         tu_a5xx_hw_set_draw_tess_enable(tmp, ndw, pipe->gfx_hw_prog.has_gs,
                                         ptype, pipe->gfx_hw_prog.tess_patch_control_points);
      } else if (pipe->gfx_hw_prog.has_gs) {
         st->gmem_has_gs = true;
         tu_a5xx_hw_set_draw_gs_enable(tmp, ndw);
      }
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   st->cur_view_index = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBindTransformFeedbackBuffersEXT(VkCommandBuffer commandBuffer,
                                           uint32_t firstBinding,
                                           uint32_t bindingCount,
                                           const VkBuffer *pBuffers,
                                           const VkDeviceSize *pOffsets,
                                           const VkDeviceSize *pSizes)
{
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   for (uint32_t i = 0; i < bindingCount; i++) {
      uint32_t b = firstBinding + i;
      if (b >= 4)
         break;
      VK_FROM_HANDLE(tu_buffer, buf, pBuffers[i]);
      if (buf) {
         uint64_t off = pOffsets ? pOffsets[i] : 0;
         uint64_t max_sz = buf->vk.size > off ? (buf->vk.size - off) : 0;
         uint64_t sz = (pSizes && pSizes[i] != VK_WHOLE_SIZE) ? pSizes[i] : max_sz;
         st->xfb_buf_iova[b] = buf->vk.device_address;
         st->xfb_buf_offset[b] = (uint32_t)MIN2(off, (uint64_t)UINT32_MAX);
         st->xfb_buf_size[b] = (uint32_t)MIN2(off + sz, (uint64_t)UINT32_MAX);
      } else {
         st->xfb_buf_iova[b] = 0;
         st->xfb_buf_offset[b] = 0;
         st->xfb_buf_size[b] = 0;
      }
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBeginTransformFeedbackEXT(VkCommandBuffer commandBuffer,
                                     uint32_t firstCounterBuffer,
                                     uint32_t counterBufferCount,
                                     const VkBuffer *pCounterBuffers,
                                     const VkDeviceSize *pCounterBufferOffsets)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   uint32_t tmp[64];
   uint32_t active_mask = 0;

   for (unsigned i = 0; i < 4; i++) {
      if (!st->xfb_buf_iova[i])
         continue;
      active_mask |= (1u << i);
      uint64_t flush_iova = cmd->device->global_bo->iova + 1024u + i * 32u;
      uint64_t counter_in_iova = 0;
      bool has_counter_in = false;
      if (pCounterBuffers && i >= firstCounterBuffer &&
          (i - firstCounterBuffer) < counterBufferCount) {
         uint32_t ci = i - firstCounterBuffer;
         if (pCounterBuffers[ci] != VK_NULL_HANDLE) {
            VK_FROM_HANDLE(tu_buffer, cbuf, pCounterBuffers[ci]);
            uint64_t coff = pCounterBufferOffsets ? pCounterBufferOffsets[ci] : 0;
            counter_in_iova = cbuf->vk.device_address + coff;
            has_counter_in = true;
         }
      }
      unsigned ndw = tu_a5xx_hw_emit_so_buffer(tmp, i,
                                               st->xfb_buf_iova[i],
                                               st->xfb_buf_size[i],
                                               st->xfb_buf_offset[i],
                                               flush_iova,
                                               counter_in_iova,
                                               has_counter_in);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }

   st->xfb_active = true;
   st->xfb_active_mask = active_mask;
   st->gmem_has_xfb = true;
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndTransformFeedbackEXT(VkCommandBuffer commandBuffer,
                                   uint32_t firstCounterBuffer,
                                   uint32_t counterBufferCount,
                                   const VkBuffer *pCounterBuffers,
                                   const VkDeviceSize *pCounterBufferOffsets)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   uint32_t tmp[64];
   uint64_t flush_iova[4] = {};
   uint64_t counter_out_iova[4] = {};

   for (unsigned i = 0; i < 4; i++) {
      flush_iova[i] = cmd->device->global_bo->iova + 1024u + i * 32u;
      if (pCounterBuffers && i >= firstCounterBuffer &&
          (i - firstCounterBuffer) < counterBufferCount) {
         uint32_t ci = i - firstCounterBuffer;
         if (pCounterBuffers[ci] != VK_NULL_HANDLE) {
            VK_FROM_HANDLE(tu_buffer, cbuf, pCounterBuffers[ci]);
            uint64_t coff = pCounterBufferOffsets ? pCounterBufferOffsets[ci] : 0;
            counter_out_iova[i] = cbuf->vk.device_address + coff;
         }
      }
   }

   unsigned ndw = tu_a5xx_hw_emit_so_end(tmp, st->xfb_active_mask,
                                         flush_iova, counter_out_iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   st->xfb_active = false;
   st->xfb_active_mask = 0;
}

void
tu_a5xx_copy_image_region(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_image *src,
                          struct tu_a5xx_image *dst,
                          const VkImageCopy2 *rg)
{
   uint32_t smip = rg->srcSubresource.mipLevel;
   uint32_t dmip = rg->dstSubresource.mipLevel;
   if (smip >= src->mip_levels || dmip >= dst->mip_levels)
      return;

   if (src->is_depth && dst->is_depth && src->format == dst->format &&
       src->samples == dst->samples) {
      uint32_t d = rg->extent.depth ? rg->extent.depth : 1u;
      VkImageBlit2 brg = {
         .sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2,
         .srcSubresource = rg->srcSubresource,
         .srcOffsets = {
            rg->srcOffset,
            { rg->srcOffset.x + (int32_t)rg->extent.width,
              rg->srcOffset.y + (int32_t)rg->extent.height,
              rg->srcOffset.z + (int32_t)d },
         },
         .dstSubresource = rg->dstSubresource,
         .dstOffsets = {
            rg->dstOffset,
            { rg->dstOffset.x + (int32_t)rg->extent.width,
              rg->dstOffset.y + (int32_t)rg->extent.height,
              rg->dstOffset.z + (int32_t)d },
         },
      };
      tu_a5xx_emit_ds_blit_region(cmd, src, dst, &brg);
      return;
   }

   if (dst->is_depth)
      dst->depth_linear = src->depth_linear;

   if (src->format == VK_FORMAT_D24_UNORM_S8_UINT &&
       dst->format == VK_FORMAT_D24_UNORM_S8_UINT &&
       rg->srcSubresource.aspectMask != (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) {
      uint32_t mask = 0;
      if (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT)
         mask |= 0x00ffffffu;
      if (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT)
         mask |= 0xff000000u;
      if (mask) {
         tu_a5xx_copy_d24s8_masked(cmd, src, dst, rg, mask);
         return;
      }
   }

   bool has_stencil_aspect =
      (src->has_separate_stencil && dst->has_separate_stencil &&
       (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT));
   bool copy_stencil =
      has_stencil_aspect && !(rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT);

   uint32_t spitch = copy_stencil ? src->stencil_pitch
                                  : (src->mip_pitch[smip] ? src->mip_pitch[smip] : src->pitch);
   uint32_t dpitch = copy_stencil ? dst->stencil_pitch
                                  : (dst->mip_pitch[dmip] ? dst->mip_pitch[dmip] : dst->pitch);
   uint32_t scpp = copy_stencil ? 1u : src->cpp * (src->samples > 1u ? src->samples : 1u);
   uint32_t dcpp = copy_stencil ? 1u : dst->cpp * (dst->samples > 1u ? dst->samples : 1u);
   uint32_t sbx = copy_stencil ? 1u : src->block_w;
   uint32_t sby = copy_stencil ? 1u : src->block_h;

   uint32_t w_blks = DIV_ROUND_UP(rg->extent.width, sbx);
   uint32_t h_blks = DIV_ROUND_UP(rg->extent.height, sby);
   uint32_t row_bytes = w_blks * MIN2(scpp, dcpp);
   uint32_t sx_byte = (rg->srcOffset.x / sbx) * scpp;
   uint32_t sy_blk = rg->srcOffset.y / sby;
   uint32_t dx_byte = (rg->dstOffset.x / (copy_stencil ? 1u : dst->block_w)) * dcpp;
   uint32_t dy_blk = rg->dstOffset.y / (copy_stencil ? 1u : dst->block_h);

   uint32_t count = 1u;
   if (src->is_3d && dst->is_3d)
      count = rg->extent.depth ? rg->extent.depth : 1u;
   else if (src->is_3d || dst->is_3d)
      count = MAX2(rg->extent.depth ? rg->extent.depth : 1u,
                   rg->srcSubresource.layerCount ? rg->srcSubresource.layerCount : 1u);
   else
      count = rg->srcSubresource.layerCount ? rg->srcSubresource.layerCount : 1u;

   uint32_t tmp[128];
   unsigned pre_ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, pre_ndw);
   pre_ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, pre_ndw);
   for (uint32_t i = 0; i < count; i++) {
      uint64_t sbase = copy_stencil ? src->stencil_iova : (src->iova + src->mip_offset[smip]);
      uint64_t dbase = copy_stencil ? dst->stencil_iova : (dst->iova + dst->mip_offset[dmip]);
      if (src->is_3d)
         sbase += (uint64_t)(rg->srcOffset.z + i) * src->mip_slice_size[smip];
      else if (!copy_stencil)
         sbase += (uint64_t)(rg->srcSubresource.baseArrayLayer + i) * src->layer_size;
      if (dst->is_3d)
         dbase += (uint64_t)(rg->dstOffset.z + i) * dst->mip_slice_size[dmip];
      else if (!copy_stencil)
         dbase += (uint64_t)(rg->dstSubresource.baseArrayLayer + i) * dst->layer_size;

      /* Use BLIT2D fast path when src offset is 0,0 (BLIT2D ignores non-zero sx/sy). */
      if (!src->is_depth && !dst->is_depth && !copy_stencil &&
          src->block_w == 1 && src->block_h == 1 &&
          dst->block_w == 1 && dst->block_h == 1 &&
          src->samples == dst->samples && scpp == dcpp &&
          (src->cpp == 1u || src->cpp == 2u || src->cpp == 4u) &&
          rg->srcOffset.x == 0 && rg->srcOffset.y == 0 &&
          rg->extent.width > 0 && rg->extent.height > 0 &&
          (sbase & 63u) == 0 && (dbase & 63u) == 0 &&
          (spitch & 63u) == 0 && (dpitch & 63u) == 0) {
         uint32_t samp = src->samples > 1u ? src->samples : 1u;
         uint32_t sw = MAX2(1u, src->width >> smip) * samp;
         uint32_t sh = MAX2(1u, src->height >> smip);
         unsigned bndw = tu_a5xx_hw_emit_blit_2d(
            tmp, cmd->device->physical_device->info->highest_bank_bit,
            cmd->device->physical_device->info->num_sp_cores,
            src->cpp, 0u /* LINEAR */, 0u /* LINEAR */,
            sbase, spitch, spitch * sh, sw, sh,
            0u, 0u,
            dbase, dpitch, dst->size,
            (uint32_t)rg->dstOffset.x * samp, (uint32_t)rg->dstOffset.y,
            rg->extent.width * samp, rg->extent.height);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, bndw);
         unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
         continue;
      }

      if (tu_a5xx_emit_memcpy_2d_cs(cmd,
                                    sbase + (uint64_t)sy_blk * spitch + sx_byte, spitch,
                                    dbase + (uint64_t)dy_blk * dpitch + dx_byte, dpitch,
                                    row_bytes, h_blks))
         continue;

      uint32_t row_dwords = row_bytes / 4u;
      for (uint32_t y = 0; y < h_blks; y++) {
         uint64_t sa = sbase + (uint64_t)(sy_blk + y) * spitch + sx_byte;
         uint64_t da = dbase + (uint64_t)(dy_blk + y) * dpitch + dx_byte;
         for (uint32_t x = 0; x < row_dwords; x++) {
            unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + x * 4u, sa + x * 4u);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
         /* Handle trailing <4 bytes if row_bytes is not a multiple of 4. */
         if (row_bytes & 3u) {
            uint64_t tail = row_dwords * 4u;
            unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + tail, sa + tail);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
   }

   /* If both DEPTH and STENCIL aspects are requested on a separate-stencil format,
    * copy the stencil plane as well. */
   if (has_stencil_aspect && !copy_stencil) {
      VkImageCopy2 srg = *rg;
      srg.srcSubresource.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
      srg.dstSubresource.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
      tu_a5xx_copy_image_region(cmd, src, dst, &srg);
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDrawIndexed(VkCommandBuffer commandBuffer,
                       uint32_t indexCount, uint32_t instanceCount,
                       uint32_t firstIndex, int32_t vertexOffset,
                       uint32_t firstInstance)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint32_t tmp[256];

   bool is_u16 = (st->idx_type == VK_INDEX_TYPE_UINT16);
   uint32_t elem_sz = is_u16 ? 2u : 4u;
   uint64_t idx_iova = st->idx_buf_iova + (uint64_t)firstIndex * elem_sz;
   uint32_t max_indices = st->idx_buf_size > (uint64_t)firstIndex * elem_sz
      ? (uint32_t)((st->idx_buf_size - (uint64_t)firstIndex * elem_sz) / elem_sz)
      : 0;
   bool prim_restart = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_RESTART) && st->has_dyn_primitive_restart)
      ? st->primitive_restart_enable : pipe->gfx_hw_prog.primitive_restart;
   uint32_t topo = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_TOPOLOGY) && st->has_dyn_topology)
      ? st->topology : pipe->topology;

   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_vs_driver_params(&cmd->cs, pipe->vs_variant,
                                    (uint32_t)vertexOffset, firstInstance, true,
                                    cur_v, sec_defer_mv ? st : NULL);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);

      unsigned ndw = tu_a5xx_hw_emit_draw_indexed(
         tmp, topo,
         indexCount, instanceCount, vertexOffset, firstInstance,
         idx_iova, max_indices, is_u16, prim_restart);
      if (pipe->gfx_hw_prog.has_tess) {
         st->gmem_has_gs = true;
         uint32_t ptype = (pipe->gfx_hw_prog.tess_mode == IR3_TESS_QUADS) ? 0u :
                          (pipe->gfx_hw_prog.tess_mode == IR3_TESS_TRIANGLES) ? 1u : 2u;
         tu_a5xx_hw_set_draw_tess_enable(tmp, ndw, pipe->gfx_hw_prog.has_gs,
                                         ptype, pipe->gfx_hw_prog.tess_patch_control_points);
      } else if (pipe->gfx_hw_prog.has_gs) {
         st->gmem_has_gs = true;
         tu_a5xx_hw_set_draw_gs_enable(tmp, ndw);
      }
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   st->cur_view_index = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDrawIndirect(VkCommandBuffer commandBuffer,
                        VkBuffer buffer,
                        VkDeviceSize offset,
                        uint32_t drawCount,
                        uint32_t stride)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, buf, buffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline || !buf || drawCount == 0)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint32_t tmp[256];

   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);

      for (uint32_t i = 0; i < drawCount; i++) {
         uint64_t iova = buf->vk.device_address + offset + (uint64_t)i * stride;
         if (pipe->vs_variant && ir3_const_state(pipe->vs_variant)->num_driver_params > 0) {
            const struct ir3_const_state *cs_info = ir3_const_state(pipe->vs_variant);
            uint32_t dp_off =
               cs_info->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
            uint64_t scratch = cmd->device->global_bo->iova + 2048 +
                               (uint64_t)(st->indirect_seq++ & 15u) * 128u;
            uint32_t cp_buf[8];
            unsigned cndw = tu_a5xx_hw_emit_mem_write(cp_buf, scratch + 0, i, 1);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_mem_to_mem(cp_buf, scratch + 4, iova + 8);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_mem_to_mem(cp_buf, scratch + 8, iova + 12);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_mem_write(cp_buf, scratch + 12, 0, 1);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_cache_flush_ts(
               cp_buf, cmd->device->global_bo->iova, 0);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            uint32_t dp_buf[8];
            unsigned dndw = tu_a5xx_hw_emit_const_bo(
               dp_buf, 0, dp_off / 4, 1, scratch);
            tu_a5xx_emit_dwords(&cmd->cs, dp_buf, dndw);
            if (cs_info->num_driver_params > 4u) {
               uint32_t dp2[4] = { 0u, cur_v, 0u, 0u };
               uint32_t dp2_buf[4 + 4];
               unsigned d2ndw = tu_a5xx_hw_emit_gfx_consts(dp2_buf, false, dp_off + 4u, 4u, dp2);
               if (sec_defer_mv)
                  tu_a5xx_record_mv_patch(st, tu_a5xx_cs_cur_dw(&cmd->cs) + 4u + 1u);
               tu_a5xx_emit_dwords(&cmd->cs, dp2_buf, d2ndw);
            }
         }
         uint32_t topo = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_TOPOLOGY) && st->has_dyn_topology)
            ? st->topology : pipe->topology;
         unsigned ndw = tu_a5xx_hw_emit_draw_indirect(tmp, topo, iova);
         if (pipe->gfx_hw_prog.has_tess) {
            st->gmem_has_gs = true;
            uint32_t ptype = (pipe->gfx_hw_prog.tess_mode == IR3_TESS_QUADS) ? 0u :
                             (pipe->gfx_hw_prog.tess_mode == IR3_TESS_TRIANGLES) ? 1u : 2u;
            tu_a5xx_hw_set_draw_tess_enable(tmp, ndw, pipe->gfx_hw_prog.has_gs,
                                            ptype, pipe->gfx_hw_prog.tess_patch_control_points);
         } else if (pipe->gfx_hw_prog.has_gs) {
            st->gmem_has_gs = true;
            tu_a5xx_hw_set_draw_gs_enable(tmp, ndw);
         }
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
   st->cur_view_index = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDrawIndexedIndirect(VkCommandBuffer commandBuffer,
                               VkBuffer buffer,
                               VkDeviceSize offset,
                               uint32_t drawCount,
                               uint32_t stride)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, buf, buffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline || !buf || drawCount == 0)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint32_t tmp[256];

   bool is_u16 = (st->idx_type == VK_INDEX_TYPE_UINT16);
   uint32_t elem_sz = is_u16 ? 2u : 4u;
   uint32_t max_indices = (uint32_t)(st->idx_buf_size / elem_sz);

   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);

      for (uint32_t i = 0; i < drawCount; i++) {
         uint64_t iova = buf->vk.device_address + offset + (uint64_t)i * stride;
         if (pipe->vs_variant && ir3_const_state(pipe->vs_variant)->num_driver_params > 0) {
            const struct ir3_const_state *cs_info = ir3_const_state(pipe->vs_variant);
            uint32_t dp_off =
               cs_info->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
            uint64_t scratch = cmd->device->global_bo->iova + 2048 +
                               (uint64_t)(st->indirect_seq++ & 15u) * 128u;
            uint32_t cp_buf[8];
            unsigned cndw = tu_a5xx_hw_emit_mem_write(cp_buf, scratch + 0, i, 1);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_mem_to_mem(cp_buf, scratch + 4, iova + 12);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_mem_to_mem(cp_buf, scratch + 8, iova + 16);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_mem_write(cp_buf, scratch + 12, 0, 1);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            cndw = tu_a5xx_hw_emit_cache_flush_ts(
               cp_buf, cmd->device->global_bo->iova, 0);
            tu_a5xx_emit_dwords(&cmd->cs, cp_buf, cndw);
            uint32_t dp_buf[8];
            unsigned dndw = tu_a5xx_hw_emit_const_bo(
               dp_buf, 0, dp_off / 4, 1, scratch);
            tu_a5xx_emit_dwords(&cmd->cs, dp_buf, dndw);
            if (cs_info->num_driver_params > 4u) {
               uint32_t dp2[4] = { ~0u, cur_v, 0u, 0u };
               uint32_t dp2_buf[4 + 4];
               unsigned d2ndw = tu_a5xx_hw_emit_gfx_consts(dp2_buf, false, dp_off + 4u, 4u, dp2);
               if (sec_defer_mv)
                  tu_a5xx_record_mv_patch(st, tu_a5xx_cs_cur_dw(&cmd->cs) + 4u + 1u);
               tu_a5xx_emit_dwords(&cmd->cs, dp2_buf, d2ndw);
            }
         }
         bool prim_restart = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_RESTART) && st->has_dyn_primitive_restart)
            ? st->primitive_restart_enable : pipe->gfx_hw_prog.primitive_restart;
         uint32_t topo = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_TOPOLOGY) && st->has_dyn_topology)
            ? st->topology : pipe->topology;
         unsigned ndw = tu_a5xx_hw_emit_draw_indexed_indirect(
            tmp, topo,
            st->idx_buf_iova, max_indices, is_u16, prim_restart, iova);
         if (pipe->gfx_hw_prog.has_tess) {
            st->gmem_has_gs = true;
            uint32_t ptype = (pipe->gfx_hw_prog.tess_mode == IR3_TESS_QUADS) ? 0u :
                             (pipe->gfx_hw_prog.tess_mode == IR3_TESS_TRIANGLES) ? 1u : 2u;
            tu_a5xx_hw_set_draw_tess_enable(tmp, ndw, pipe->gfx_hw_prog.has_gs,
                                            ptype, pipe->gfx_hw_prog.tess_patch_control_points);
         } else if (pipe->gfx_hw_prog.has_gs) {
            st->gmem_has_gs = true;
            tu_a5xx_hw_set_draw_gs_enable(tmp, ndw);
         }
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
   st->cur_view_index = 0;
}

static uint64_t
tu_a5xx_ensure_cond_bo(struct tu_device *device)
{
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   if (!ds->cond_bo) {
      if (tu_bo_init_new(device, NULL, &ds->cond_bo, 4096u,
                         (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                         "a5xx_cond_exec") != VK_SUCCESS)
         return 0;
      if (tu_bo_map(device, ds->cond_bo, NULL) == VK_SUCCESS) {
         uint32_t *p = (uint32_t *)ds->cond_bo->map;
         p[0] = 0; /* flag */
         p[1] = 1; /* constant 1 */
         p[2] = 0; /* constant 0 */
      }
   }
   return ds->cond_bo->iova;
}

static void
tu_a5xx_emit_indirect_draw_one(struct tu_cmd_buffer *cmd,
                               struct tu_a5xx_cmd_state *st,
                               struct tu_a5xx_pipeline *pipe,
                               uint64_t iova,
                               bool indexed,
                               uint32_t max_indices,
                               bool is_u16,
                               uint64_t count_iova,
                               uint32_t draw_idx,
                               uint64_t cond_iova,
                               uint32_t view_idx = 0u,
                               struct tu_a5xx_cmd_state *patch_st = NULL)
{
   uint32_t seq = st->indirect_seq++;
   uint64_t draw_iova = iova;
   if (cond_iova && count_iova) {
      /* Copy indirect args to scratch and zero vertex/index + instance counts iff *count < draw_idx + 1 */
      uint64_t scratch_draw = cond_iova + 64u + (uint64_t)(seq & 15u) * 32u;
      uint32_t nwords = indexed ? 5u : 4u;
      uint32_t hdr[128];
      unsigned hndw = 0;
      for (uint32_t w = 0; w < nwords; w++)
         hndw += tu_a5xx_hw_emit_mem_to_mem(hdr + hndw, scratch_draw + w * 4u, iova + w * 4u);
      hndw += tu_a5xx_hw_emit_cache_flush_ts(hdr + hndw, cmd->device->global_bo->iova, 0);
      hndw += tu_a5xx_hw_emit_cond_write_lt(hdr + hndw, count_iova, draw_idx + 1u,
                                            scratch_draw + 0u, 0u);
      hndw += tu_a5xx_hw_emit_cond_write_lt(hdr + hndw, count_iova, draw_idx + 1u,
                                            scratch_draw + 4u, 0u);
      hndw += tu_a5xx_hw_emit_cache_flush_ts(hdr + hndw, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, hdr, hndw);
      draw_iova = scratch_draw;
   }

   uint32_t body[128];
   unsigned bndw = 0;
   if (pipe->vs_variant && ir3_const_state(pipe->vs_variant)->num_driver_params > 0) {
      const struct ir3_const_state *cs_info = ir3_const_state(pipe->vs_variant);
      uint32_t dp_off =
         cs_info->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
      uint64_t scratch = cmd->device->global_bo->iova + 2048 +
                         (uint64_t)(seq & 15u) * 128u;
      bndw += tu_a5xx_hw_emit_mem_write(body + bndw, scratch + 0, draw_idx, 1);
      bndw += tu_a5xx_hw_emit_mem_to_mem(body + bndw, scratch + 4, draw_iova + (indexed ? 12u : 8u));
      bndw += tu_a5xx_hw_emit_mem_to_mem(body + bndw, scratch + 8, draw_iova + (indexed ? 16u : 12u));
      bndw += tu_a5xx_hw_emit_mem_write(body + bndw, scratch + 12, 0, 1);
      bndw += tu_a5xx_hw_emit_cache_flush_ts(body + bndw, cmd->device->global_bo->iova, 0);
      bndw += tu_a5xx_hw_emit_const_bo(body + bndw, 0, dp_off / 4, 1, scratch);
      if (cs_info->num_driver_params > 4u) {
         uint32_t dp2[4] = { indexed ? ~0u : 0u, view_idx, 0u, 0u };
         if (patch_st)
            tu_a5xx_record_mv_patch(patch_st, tu_a5xx_cs_cur_dw(&cmd->cs) + bndw + 4u + 1u);
         bndw += tu_a5xx_hw_emit_gfx_consts(body + bndw, false, dp_off + 4u, 4u, dp2);
      }
   }
   uint32_t topo = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_TOPOLOGY) && st->has_dyn_topology)
      ? st->topology : pipe->topology;
   bool prim_restart = ((pipe->dyn_mask & TU_A5XX_DYN_PRIMITIVE_RESTART) && st->has_dyn_primitive_restart)
      ? st->primitive_restart_enable : pipe->gfx_hw_prog.primitive_restart;
   if (indexed)
      bndw += tu_a5xx_hw_emit_draw_indexed_indirect(
         body + bndw, topo, st->idx_buf_iova, max_indices, is_u16, prim_restart, draw_iova);
   else
      bndw += tu_a5xx_hw_emit_draw_indirect(body + bndw, topo, draw_iova);
   if (pipe->gfx_hw_prog.has_gs) {
      st->gmem_has_gs = true;
      tu_a5xx_hw_set_draw_gs_enable(body, bndw);
   }
   tu_a5xx_emit_dwords(&cmd->cs, body, bndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDrawIndirectCount(VkCommandBuffer commandBuffer,
                             VkBuffer buffer,
                             VkDeviceSize offset,
                             VkBuffer countBuffer,
                             VkDeviceSize countBufferOffset,
                             uint32_t maxDrawCount,
                             uint32_t stride)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, buf, buffer);
   VK_FROM_HANDLE(tu_buffer, cbuf, countBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline || !buf || !cbuf || maxDrawCount == 0)
      return;
   uint64_t cond_iova = tu_a5xx_ensure_cond_bo(cmd->device);
   if (!cond_iova)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint64_t count_iova = cbuf->vk.device_address + countBufferOffset;
   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);
      for (uint32_t i = 0; i < maxDrawCount; i++) {
         uint64_t iova = buf->vk.device_address + offset + (uint64_t)i * stride;
         tu_a5xx_emit_indirect_draw_one(cmd, st, pipe, iova, false, 0, false,
                                        count_iova, i, cond_iova,
                                        cur_v, sec_defer_mv ? st : NULL);
      }
   }
   st->cur_view_index = 0;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdDrawIndexedIndirectCount(VkCommandBuffer commandBuffer,
                                    VkBuffer buffer,
                                    VkDeviceSize offset,
                                    VkBuffer countBuffer,
                                    VkDeviceSize countBufferOffset,
                                    uint32_t maxDrawCount,
                                    uint32_t stride)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, buf, buffer);
   VK_FROM_HANDLE(tu_buffer, cbuf, countBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if (!st || !st->gfx_pipeline || !buf || !cbuf || maxDrawCount == 0)
      return;
   uint64_t cond_iova = tu_a5xx_ensure_cond_bo(cmd->device);
   if (!cond_iova)
      return;
   struct tu_a5xx_pipeline *pipe = st->gfx_pipeline;
   uint64_t count_iova = cbuf->vk.device_address + countBufferOffset;
   bool is_u16 = (st->idx_type == VK_INDEX_TYPE_UINT16);
   uint32_t elem_sz = is_u16 ? 2u : 4u;
   uint32_t max_indices = (uint32_t)(st->idx_buf_size / elem_sz);
   uint32_t vmask = (st->rp && st->cur_subpass < st->rp->subpass_count)
      ? st->rp->subpasses[st->cur_subpass].view_mask
      : st->inherited_view_mask;
   bool sec_defer_mv = (cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
                        !st->fb && vmask != 0u);
   uint32_t iter_mask = (vmask && !sec_defer_mv) ? vmask : 1u;
   u_foreach_bit(view_idx, iter_mask) {
      uint32_t cur_v = (vmask && !sec_defer_mv) ? view_idx : 0u;
      if (vmask && !sec_defer_mv && st->rp && st->fb) {
         st->cur_view_index = cur_v;
         tu_a5xx_bind_subpass_mrts(cmd, st, st->rp, st->fb, st->cur_subpass, cur_v);
      }
      tu_a5xx_emit_draw_state(cmd, st, pipe);
      tu_a5xx_emit_fs_driver_params(&cmd->cs, pipe->fs_variant,
                                    cur_v, sec_defer_mv ? st : NULL);
      for (uint32_t i = 0; i < maxDrawCount; i++) {
         uint64_t iova = buf->vk.device_address + offset + (uint64_t)i * stride;
         tu_a5xx_emit_indirect_draw_one(cmd, st, pipe, iova, true, max_indices, is_u16,
                                        count_iova, i, cond_iova,
                                        cur_v, sec_defer_mv ? st : NULL);
      }
   }
   st->cur_view_index = 0;
}

/* -------------------------------------------------------------------------
 * Dispatch & device lifecycle
 * ------------------------------------------------------------------------- */

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateComputePipelines(VkDevice _device,
                               VkPipelineCache pipelineCache,
                               uint32_t count,
                               const VkComputePipelineCreateInfo *pCreateInfos,
                               const VkAllocationCallbacks *pAllocator,
                               VkPipeline *pPipelines)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   mtx_lock(&device->pipeline_mutex);
   VkResult res = tu_a5xx_CreateComputePipelines_locked(
      _device, pipelineCache, count, pCreateInfos, pAllocator, pPipelines);
   mtx_unlock(&device->pipeline_mutex);
   return res;
}

static VKAPI_ATTR VkResult VKAPI_CALL
tu_a5xx_CreateGraphicsPipelines(VkDevice _device,
                                VkPipelineCache pipelineCache,
                                uint32_t count,
                                const VkGraphicsPipelineCreateInfo *pCreateInfos,
                                const VkAllocationCallbacks *pAllocator,
                                VkPipeline *pPipelines)
{
   VK_FROM_HANDLE(tu_device, device, _device);
   mtx_lock(&device->pipeline_mutex);
   VkResult res = tu_a5xx_CreateGraphicsPipelines_locked(
      _device, pipelineCache, count, pCreateInfos, pAllocator, pPipelines);
   mtx_unlock(&device->pipeline_mutex);
   return res;
}

void
tu_a5xx_create_device_dispatch(struct vk_device_dispatch_table *dispatch_table)
{
   tu_a5xx_orig_BeginCommandBuffer = dispatch_table->BeginCommandBuffer;
   dispatch_table->BeginCommandBuffer = tu_a5xx_BeginCommandBuffer;
   dispatch_table->EndCommandBuffer = tu_a5xx_EndCommandBuffer;
   dispatch_table->CmdExecuteCommands = tu_a5xx_CmdExecuteCommands;
   dispatch_table->CmdPipelineBarrier = tu_a5xx_CmdPipelineBarrier;
   dispatch_table->CmdPipelineBarrier2 = tu_a5xx_CmdPipelineBarrier2;
   dispatch_table->CmdSetEvent = tu_a5xx_CmdSetEvent;
   dispatch_table->CmdSetEvent2 = tu_a5xx_CmdSetEvent2;
   dispatch_table->CmdResetEvent = tu_a5xx_CmdResetEvent;
   dispatch_table->CmdResetEvent2 = tu_a5xx_CmdResetEvent2;
   dispatch_table->CmdWaitEvents = tu_a5xx_CmdWaitEvents;
   dispatch_table->CmdWaitEvents2 = tu_a5xx_CmdWaitEvents2;
   dispatch_table->CmdResetQueryPool = tu_a5xx_CmdResetQueryPool;
   dispatch_table->CmdBeginQuery = tu_a5xx_CmdBeginQuery;
   dispatch_table->CmdEndQuery = tu_a5xx_CmdEndQuery;
   dispatch_table->GetQueryPoolResults = tu_a5xx_GetQueryPoolResults;
   dispatch_table->ResetQueryPool = tu_a5xx_ResetQueryPool;
   dispatch_table->CmdWriteTimestamp = tu_a5xx_CmdWriteTimestamp;
   dispatch_table->CmdBeginQueryIndexedEXT = tu_a5xx_CmdBeginQueryIndexedEXT;
   dispatch_table->CmdEndQueryIndexedEXT = tu_a5xx_CmdEndQueryIndexedEXT;
   dispatch_table->CmdCopyQueryPoolResults = tu_a5xx_CmdCopyQueryPoolResults;
   dispatch_table->CmdWriteTimestamp2 = tu_a5xx_CmdWriteTimestamp2;
   dispatch_table->CmdFillBuffer = tu_a5xx_CmdFillBuffer;
   dispatch_table->CmdUpdateBuffer = tu_a5xx_CmdUpdateBuffer;
   dispatch_table->CmdCopyBuffer = tu_a5xx_CmdCopyBuffer;
   dispatch_table->CmdCopyBuffer2 = tu_a5xx_CmdCopyBuffer2;
   dispatch_table->CmdCopyImage = tu_a5xx_CmdCopyImage;
   dispatch_table->CmdCopyImage2 = tu_a5xx_CmdCopyImage2;
   dispatch_table->CmdBlitImage = tu_a5xx_CmdBlitImage;
   dispatch_table->CmdBlitImage2 = tu_a5xx_CmdBlitImage2;
   dispatch_table->CmdResolveImage = tu_a5xx_CmdResolveImage;
   dispatch_table->CmdResolveImage2 = tu_a5xx_CmdResolveImage2;
   dispatch_table->CmdCopyBufferToImage = tu_a5xx_CmdCopyBufferToImage;
   dispatch_table->CmdCopyBufferToImage2 = tu_a5xx_CmdCopyBufferToImage2;
   dispatch_table->CmdCopyImageToBuffer = tu_a5xx_CmdCopyImageToBuffer;
   dispatch_table->CmdCopyImageToBuffer2 = tu_a5xx_CmdCopyImageToBuffer2;
   dispatch_table->CmdClearColorImage = tu_a5xx_CmdClearColorImage;
   dispatch_table->CmdClearDepthStencilImage = tu_a5xx_CmdClearDepthStencilImage;
   dispatch_table->CmdClearAttachments = tu_a5xx_CmdClearAttachments;
   dispatch_table->CreateDescriptorSetLayout = tu_a5xx_CreateDescriptorSetLayout;
   dispatch_table->DestroyDescriptorSetLayout = tu_a5xx_DestroyDescriptorSetLayout;
   dispatch_table->CreatePipelineLayout = tu_a5xx_CreatePipelineLayout;
   dispatch_table->DestroyPipelineLayout = tu_a5xx_DestroyPipelineLayout;
   dispatch_table->CreateDescriptorPool = tu_a5xx_CreateDescriptorPool;
   dispatch_table->DestroyDescriptorPool = tu_a5xx_DestroyDescriptorPool;
   dispatch_table->ResetDescriptorPool = tu_a5xx_ResetDescriptorPool;
   dispatch_table->AllocateDescriptorSets = tu_a5xx_AllocateDescriptorSets;
   dispatch_table->FreeDescriptorSets = tu_a5xx_FreeDescriptorSets;
   dispatch_table->UpdateDescriptorSets = tu_a5xx_UpdateDescriptorSets;
   dispatch_table->CreateDescriptorUpdateTemplate = vk_common_CreateDescriptorUpdateTemplate;
   dispatch_table->DestroyDescriptorUpdateTemplate = vk_common_DestroyDescriptorUpdateTemplate;
   dispatch_table->UpdateDescriptorSetWithTemplate = tu_a5xx_UpdateDescriptorSetWithTemplate;
   dispatch_table->CreateComputePipelines = tu_a5xx_CreateComputePipelines;
   dispatch_table->CreateGraphicsPipelines = tu_a5xx_CreateGraphicsPipelines;
   dispatch_table->DestroyPipeline = tu_a5xx_DestroyPipeline;
   dispatch_table->CreateImage = tu_a5xx_CreateImage;
   dispatch_table->DestroyImage = tu_a5xx_DestroyImage;
   dispatch_table->GetImageMemoryRequirements = tu_a5xx_GetImageMemoryRequirements;
   dispatch_table->GetImageMemoryRequirements2 = tu_a5xx_GetImageMemoryRequirements2;
   dispatch_table->GetImageSparseMemoryRequirements = tu_a5xx_GetImageSparseMemoryRequirements;
   dispatch_table->GetImageSparseMemoryRequirements2 = tu_a5xx_GetImageSparseMemoryRequirements2;
   dispatch_table->GetDeviceImageMemoryRequirements = tu_a5xx_GetDeviceImageMemoryRequirements;
   dispatch_table->GetDeviceImageSparseMemoryRequirements = tu_a5xx_GetDeviceImageSparseMemoryRequirements;
   dispatch_table->GetImageSubresourceLayout = tu_a5xx_GetImageSubresourceLayout;
   dispatch_table->GetImageSubresourceLayout2 = tu_a5xx_GetImageSubresourceLayout2;
   dispatch_table->GetDeviceImageSubresourceLayout = tu_a5xx_GetDeviceImageSubresourceLayout;
   dispatch_table->BindImageMemory = tu_a5xx_BindImageMemory;
   dispatch_table->BindImageMemory2 = tu_a5xx_BindImageMemory2;
   dispatch_table->CreateBufferView = tu_a5xx_CreateBufferView;
   dispatch_table->CreateImageView = tu_a5xx_CreateImageView;
   dispatch_table->DestroyImageView = tu_a5xx_DestroyImageView;
   dispatch_table->CreateSampler = tu_a5xx_CreateSampler;
   dispatch_table->DestroySampler = tu_a5xx_DestroySampler;
   dispatch_table->CreateRenderPass = tu_a5xx_CreateRenderPass;
   dispatch_table->CreateRenderPass2 = tu_a5xx_CreateRenderPass2;
   dispatch_table->DestroyRenderPass = tu_a5xx_DestroyRenderPass;
   dispatch_table->CreateFramebuffer = tu_a5xx_CreateFramebuffer;
   dispatch_table->DestroyFramebuffer = tu_a5xx_DestroyFramebuffer;
   dispatch_table->CmdBindPipeline = tu_a5xx_CmdBindPipeline;
   dispatch_table->CmdBindDescriptorSets = tu_a5xx_CmdBindDescriptorSets;
   dispatch_table->CmdPushConstants = tu_a5xx_CmdPushConstants;
   dispatch_table->CmdDispatch = tu_a5xx_CmdDispatch;
   dispatch_table->CmdDispatchBase = tu_a5xx_CmdDispatchBase;
   dispatch_table->CmdDispatchIndirect = tu_a5xx_CmdDispatchIndirect;
   dispatch_table->CmdBeginRenderPass = tu_a5xx_CmdBeginRenderPass;
   dispatch_table->CmdBeginRenderPass2 = tu_a5xx_CmdBeginRenderPass2;
   dispatch_table->CmdBeginRendering = tu_a5xx_CmdBeginRendering;
   dispatch_table->CmdEndRendering = tu_a5xx_CmdEndRendering;
   dispatch_table->CmdNextSubpass = tu_a5xx_CmdNextSubpass;
   dispatch_table->CmdNextSubpass2 = tu_a5xx_CmdNextSubpass2;
   dispatch_table->CmdEndRenderPass = tu_a5xx_CmdEndRenderPass;
   dispatch_table->CmdEndRenderPass2 = tu_a5xx_CmdEndRenderPass2;
   dispatch_table->CmdSetViewport = tu_a5xx_CmdSetViewport;
   dispatch_table->CmdSetScissor = tu_a5xx_CmdSetScissor;
   dispatch_table->CmdSetDepthBias = tu_a5xx_CmdSetDepthBias;
   dispatch_table->CmdSetStencilCompareMask = tu_a5xx_CmdSetStencilCompareMask;
   dispatch_table->CmdSetStencilWriteMask = tu_a5xx_CmdSetStencilWriteMask;
   dispatch_table->CmdSetStencilReference = tu_a5xx_CmdSetStencilReference;
   dispatch_table->CmdSetBlendConstants = tu_a5xx_CmdSetBlendConstants;
   dispatch_table->CmdBindVertexBuffers = tu_a5xx_CmdBindVertexBuffers;
   dispatch_table->CmdBindVertexBuffers2 = tu_a5xx_CmdBindVertexBuffers2;
   dispatch_table->CmdSetCullMode = tu_a5xx_CmdSetCullMode;
   dispatch_table->CmdSetLineWidth = tu_a5xx_CmdSetLineWidth;
   dispatch_table->CmdSetFrontFace = tu_a5xx_CmdSetFrontFace;
   dispatch_table->CmdSetPrimitiveTopology = tu_a5xx_CmdSetPrimitiveTopology;
   dispatch_table->CmdSetViewportWithCount = tu_a5xx_CmdSetViewportWithCount;
   dispatch_table->CmdSetScissorWithCount = tu_a5xx_CmdSetScissorWithCount;
   dispatch_table->CmdSetDepthTestEnable = tu_a5xx_CmdSetDepthTestEnable;
   dispatch_table->CmdSetDepthWriteEnable = tu_a5xx_CmdSetDepthWriteEnable;
   dispatch_table->CmdSetDepthCompareOp = tu_a5xx_CmdSetDepthCompareOp;
   dispatch_table->CmdSetDepthBoundsTestEnable = tu_a5xx_CmdSetDepthBoundsTestEnable;
   dispatch_table->CmdSetStencilTestEnable = tu_a5xx_CmdSetStencilTestEnable;
   dispatch_table->CmdSetStencilOp = tu_a5xx_CmdSetStencilOp;
   dispatch_table->CmdSetDepthBiasEnable = tu_a5xx_CmdSetDepthBiasEnable;
   dispatch_table->CmdSetDepthClampEnableEXT = tu_a5xx_CmdSetDepthClampEnableEXT;
   dispatch_table->CmdSetDepthClipEnableEXT = tu_a5xx_CmdSetDepthClipEnableEXT;
   dispatch_table->CmdSetRasterizerDiscardEnable = tu_a5xx_CmdSetRasterizerDiscardEnable;
   dispatch_table->CmdSetPrimitiveRestartEnable = tu_a5xx_CmdSetPrimitiveRestartEnable;
   dispatch_table->CmdSetLogicOpEXT = tu_a5xx_CmdSetLogicOpEXT;
   dispatch_table->CmdSetLogicOpEnableEXT = tu_a5xx_CmdSetLogicOpEnableEXT;
   dispatch_table->CmdSetPolygonModeEXT = tu_a5xx_CmdSetPolygonModeEXT;
   dispatch_table->CmdSetSampleMaskEXT = tu_a5xx_CmdSetSampleMaskEXT;
   dispatch_table->CmdSetAlphaToCoverageEnableEXT = tu_a5xx_CmdSetAlphaToCoverageEnableEXT;
   dispatch_table->CmdSetAlphaToOneEnableEXT = tu_a5xx_CmdSetAlphaToOneEnableEXT;
   dispatch_table->CmdSetColorBlendEnableEXT = tu_a5xx_CmdSetColorBlendEnableEXT;
   dispatch_table->CmdSetColorBlendEquationEXT = tu_a5xx_CmdSetColorBlendEquationEXT;
   dispatch_table->CmdSetColorWriteMaskEXT = tu_a5xx_CmdSetColorWriteMaskEXT;
   dispatch_table->CmdBindIndexBuffer = tu_a5xx_CmdBindIndexBuffer;
   dispatch_table->CmdDraw = tu_a5xx_CmdDraw;
   dispatch_table->CmdDrawIndexed = tu_a5xx_CmdDrawIndexed;
   dispatch_table->CmdDrawIndirect = tu_a5xx_CmdDrawIndirect;
   dispatch_table->CmdDrawIndexedIndirect = tu_a5xx_CmdDrawIndexedIndirect;
   dispatch_table->CmdDrawIndirectCount = tu_a5xx_CmdDrawIndirectCount;
   dispatch_table->CmdDrawIndexedIndirectCount = tu_a5xx_CmdDrawIndexedIndirectCount;
   dispatch_table->CmdBindTransformFeedbackBuffersEXT = tu_a5xx_CmdBindTransformFeedbackBuffersEXT;
   dispatch_table->CmdBeginTransformFeedbackEXT = tu_a5xx_CmdBeginTransformFeedbackEXT;
   dispatch_table->CmdEndTransformFeedbackEXT = tu_a5xx_CmdEndTransformFeedbackEXT;
   dispatch_table->CmdDrawIndirectByteCountEXT = tu_a5xx_CmdDrawIndirectByteCountEXT;
}

VkResult
tu_a5xx_device_init(struct tu_device *device)
{
   device->a5xx_state = calloc(1, sizeof(struct tu_a5xx_device_state));
   if (!device->a5xx_state)
      return vk_error(device, VK_ERROR_OUT_OF_HOST_MEMORY);

   struct tu_cs cs;
   tu_cs_init(&cs, device, TU_CS_MODE_GROW, 64, "a5xx_preamble");
   tu_cs_begin(&cs);
   tu_a5xx_emit_preamble(device, &cs);
   tu_cs_end(&cs);
   tu_cs_finish(&cs);
   return VK_SUCCESS;
}

static void
tu_a5xx_cs_cache_entry_finish(struct tu_device *device,
                              struct tu_a5xx_cs_cache_entry *e)
{
   if (e->ready) {
      tu_suballoc_bo_free(&device->pipeline_suballoc, &e->bo);
      e->ready = false;
   }
}

void
tu_a5xx_device_finish(struct tu_device *device)
{
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   if (!ds)
      return;

   tu_a5xx_cs_cache_entry_finish(device, &ds->memcpy_cs);
   tu_a5xx_cs_cache_entry_finish(device, &ds->fill_pat_cs);
   tu_a5xx_cs_cache_entry_finish(device, &ds->d24s8_mask_cs);
   tu_a5xx_cs_cache_entry_finish(device, &ds->s8_merge_cs);
   tu_a5xx_cs_cache_entry_finish(device, &ds->s8_cs);
   for (unsigned m = 0; m < TU_RESOLVE_MODE_COUNT; m++) {
      for (unsigned v = 0; v < 2; v++)
         tu_a5xx_cs_cache_entry_finish(device, &ds->msaa_resolve_cs[m][v]);
   }
   for (unsigned c = 0; c < 3; c++)
      tu_a5xx_cs_cache_entry_finish(device, &ds->ds_resolve_cs[c]);
   if (ds->dummy_fs_ready) {
      tu_suballoc_bo_free(&device->pipeline_suballoc, &ds->dummy_fs_bo);
      ds->dummy_fs_ready = false;
   }

   if (ds->vsc_size_bo)
      tu_bo_finish(device, ds->vsc_size_bo);
   if (ds->vsc_pipe_bo)
      tu_bo_finish(device, ds->vsc_pipe_bo);
   if (ds->tess_factor_bo)
      tu_bo_finish(device, ds->tess_factor_bo);
   if (ds->tess_param_bo)
      tu_bo_finish(device, ds->tess_param_bo);
   if (ds->staging_bo)
      tu_bo_finish(device, ds->staging_bo);
   if (ds->cond_bo)
      tu_bo_finish(device, ds->cond_bo);

   free(ds);
   device->a5xx_state = NULL;
}

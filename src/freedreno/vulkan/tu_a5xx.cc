/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#include "tu_a5xx.h"
#include "tu_wsi.h"
#include "util/format_rgb9e5.h"
#include "tu_event.h"
#include "tu_buffer_view.h"
#include "tu_query_pool.h"
#include "vk_descriptor_update_template.h"
#include "tu_a5xx_hw.h"

#include "tu_buffer.h"
#include "tu_cmd_buffer.h"
#include "tu_cs.h"
#include "tu_device.h"
#include "tu_queue.h"
#include "tu_suballoc.h"

#include "common/freedreno_uuid.h"
#include "compiler/nir/nir.h"
#include "compiler/nir/nir_builder.h"
#include "compiler/spirv/nir_spirv.h"
#include "ir3/ir3_compiler.h"
#include "ir3/ir3_nir.h"
#include "ir3/ir3_shader.h"
#include "util/hash_table.h"
#include "util/simple_mtx.h"
#include "vk_device.h"
#include "vk_object.h"
#include "vk_physical_device.h"
#include "vk_pipeline.h"

#define TU_A5XX_MAX_SETS 4
#define TU_A5XX_MAX_SSBOS 16
#define TU_A5XX_MAX_UBOS 16
#define TU_A5XX_MAX_IMAGES 16
#define TU_A5XX_MAX_TEXTURES 32
#define TU_A5XX_MAX_VTX_ATTRS 16
#define TU_A5XX_MAX_VTX_BINDINGS 16

/* -------------------------------------------------------------------------
 * Minimal A5XX Vulkan objects (kept self-contained so A6XX+ structs stay
 * untouched).
 * ------------------------------------------------------------------------- */

struct tu_a5xx_image_view;
struct tu_a5xx_sampler;

struct tu_a5xx_descriptor_set_layout {
   struct vk_object_base base;
   uint32_t binding_count;
   struct {
      uint32_t binding;
      VkDescriptorType type;
      uint32_t count;
      uint32_t ssbo_offset;
      uint32_t ubo_offset;
      uint32_t image_offset;
      uint32_t tex_offset;
      uint32_t samp_offset;
   } bindings[TU_A5XX_MAX_SSBOS + TU_A5XX_MAX_UBOS + TU_A5XX_MAX_IMAGES + TU_A5XX_MAX_TEXTURES];
   uint32_t total_ssbos;
   uint32_t total_ubos;
   uint32_t total_images;
   uint32_t total_tex;
   uint32_t total_samp;
   bool has_immutable_samplers;
   struct tu_a5xx_sampler *immutable_samplers[TU_A5XX_MAX_TEXTURES];
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_descriptor_set_layout, base,
                               VkDescriptorSetLayout,
                               VK_OBJECT_TYPE_DESCRIPTOR_SET_LAYOUT)

struct tu_a5xx_pipeline_layout {
   struct vk_object_base base;
   uint32_t set_count;
   uint32_t set_ssbo_offset[TU_A5XX_MAX_SETS];
   uint32_t set_ubo_offset[TU_A5XX_MAX_SETS];
   uint32_t set_image_offset[TU_A5XX_MAX_SETS];
   uint32_t set_tex_offset[TU_A5XX_MAX_SETS];
   uint32_t set_samp_offset[TU_A5XX_MAX_SETS];
   uint32_t total_ssbos;
   uint32_t total_ubos;
   uint32_t total_images;
   uint32_t total_tex;
   uint32_t total_samp;
   uint32_t push_const_size;
   struct {
      uint32_t set;
      uint32_t binding;
      bool is_ubo;
      bool is_image;
      bool is_tex;
      bool is_samp;
      uint32_t slot;
      uint32_t samp_slot;
   } map[TU_A5XX_MAX_SETS * 32];
   uint32_t map_count;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_pipeline_layout, base,
                               VkPipelineLayout,
                               VK_OBJECT_TYPE_PIPELINE_LAYOUT)

struct tu_a5xx_descriptor_pool {
   struct vk_object_base base;
   uint32_t max_sets;
   uint32_t used_sets;
   struct list_head sets;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_descriptor_pool, base,
                               VkDescriptorPool,
                               VK_OBJECT_TYPE_DESCRIPTOR_POOL)

struct tu_a5xx_sampler {
   struct vk_object_base base;
   uint32_t mag_filter;
   uint32_t min_filter;
   uint32_t mipmap_mode;
   uint32_t addr_u;
   uint32_t addr_v;
   uint32_t addr_w;
   float mip_lod_bias;
   float min_lod;
   float max_lod;
   bool compare_enable;
   uint32_t compare_op;
   bool unnorm_coords;
   bool aniso_enable;
   float max_aniso;
   uint32_t border_color;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_sampler, base,
                               VkSampler,
                               VK_OBJECT_TYPE_SAMPLER)

struct tu_a5xx_descriptor_set {
   struct vk_object_base base;
   struct list_head link;
   const struct tu_a5xx_descriptor_set_layout *layout;
   uint64_t ssbo_addrs[TU_A5XX_MAX_SSBOS];
   uint32_t ssbo_sizes[TU_A5XX_MAX_SSBOS];
   uint32_t ssbo_count;
   uint64_t ubo_addrs[TU_A5XX_MAX_UBOS];
   uint32_t ubo_sizes[TU_A5XX_MAX_UBOS];
   uint32_t ubo_count;
   struct tu_a5xx_image_view *image_views[TU_A5XX_MAX_IMAGES];
   uint32_t image_count;
   struct tu_a5xx_image_view *tex_views[TU_A5XX_MAX_TEXTURES];
   uint32_t tex_count;
   struct tu_a5xx_sampler *samplers[TU_A5XX_MAX_TEXTURES];
   uint32_t samp_count;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_descriptor_set, base,
                               VkDescriptorSet,
                               VK_OBJECT_TYPE_DESCRIPTOR_SET)

struct tu_a5xx_image {
   struct vk_object_base base;
   VkFormat format;
   uint32_t width;
   uint32_t height;
   uint32_t depth;
   uint32_t array_layers;
   uint64_t layer_size;
   uint32_t pitch;
   uint64_t size;
   uint32_t cpp;
   uint32_t samples;
   uint32_t block_w;
   uint32_t block_h;
   uint32_t mip_levels;
   uint32_t pitch_align;
   uint32_t mip_offset[16];
   uint32_t mip_pitch[16];
   uint32_t mip_slice_size[16];
   uint64_t iova;
   uint64_t stencil_iova;
   uint32_t stencil_offset;
   uint32_t stencil_pitch;
   uint32_t stencil_size;
   uint32_t stencil_layer_size;
   uint32_t stencil_pitch_align;
   uint32_t stencil_mip_offset[16];
   uint32_t stencil_mip_pitch[16];
   VkExternalMemoryHandleTypeFlags external_handle_types;
   bool has_separate_stencil;
   bool is_bgra;
   bool is_depth;
   bool depth_linear;
   bool is_snorm;
   bool is_3d;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_image, base,
                               VkImage,
                               VK_OBJECT_TYPE_IMAGE)

struct tu_a5xx_image_view {
   struct vk_object_base base;
   struct tu_a5xx_image *image;
   VkFormat format;
   VkImageViewType view_type;
   VkComponentMapping components;
   VkImageAspectFlags aspect_mask;
   uint32_t base_mip_level;
   uint32_t level_count;
   uint32_t base_array_layer;
   uint32_t layer_count;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_image_view, base,
                               VkImageView,
                               VK_OBJECT_TYPE_IMAGE_VIEW)

struct tu_a5xx_buffer_view {
   struct vk_buffer_view vk;
   struct tu_a5xx_image fake_img;
   struct tu_a5xx_image_view fake_view;
};

struct tu_a5xx_render_pass {
   struct vk_object_base base;
   uint32_t attachment_count;
   VkFormat *formats;
   VkAttachmentLoadOp *load_ops;
   VkAttachmentLoadOp *stencil_load_ops;
   uint32_t subpass_count;
   bool has_input_att;
   bool has_self_dep;
   struct {
      uint32_t color_count;
      int32_t color_att[8];
      int32_t resolve_att[8];
      int32_t depth_att;
   } *subpasses;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_render_pass, base,
                               VkRenderPass,
                               VK_OBJECT_TYPE_RENDER_PASS)

struct tu_a5xx_framebuffer {
   struct vk_object_base base;
   uint32_t width;
   uint32_t height;
   uint32_t layers;
   uint32_t attachment_count;
   struct tu_a5xx_image_view *attachments[];
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_framebuffer, base,
                               VkFramebuffer,
                               VK_OBJECT_TYPE_FRAMEBUFFER)

struct tu_a5xx_pipeline {
   struct vk_object_base base;
   bool is_compute;
   struct tu_device *device;
   /* Compute */
   struct ir3_shader *cs_shader;
   struct ir3_shader_variant *cs_variant;
   struct tu_suballoc_bo cs_binary_bo;
   struct tu_bo *cs_pvtmem_bo;
   struct tu_a5xx_cs_prog cs_hw_prog;
   /* Graphics */
   struct ir3_shader *vs_shader;
   struct ir3_shader_variant *vs_variant;
   struct tu_suballoc_bo vs_binary_bo;
   struct ir3_shader *fs_shader;
   struct ir3_shader_variant *fs_variant;
   struct tu_suballoc_bo fs_binary_bo;
   struct tu_a5xx_gfx_prog gfx_hw_prog;
   uint32_t topology;
   uint32_t vtx_binding_count;
   struct {
      uint32_t binding;
      uint32_t stride;
      bool instanced;
   } vtx_bindings[TU_A5XX_MAX_VTX_BINDINGS];
   uint32_t vtx_attr_count;
   struct {
      uint32_t location;
      uint32_t binding;
      VkFormat format;
      uint32_t offset;
      uint32_t regid;
      uint32_t compmask;
   } vtx_attrs[TU_A5XX_MAX_VTX_ATTRS];
   /* Rasterization */
   uint32_t cull_mode;
   uint32_t polygon_mode;
   bool front_cw;
   float line_width;
   bool depth_bias_enable;
   float depth_bias_constant;
   float depth_bias_clamp;
   float depth_bias_slope;
   /* Blend MRT0 */
   bool blend_enable;
   bool logic_op_enable;
   uint32_t logic_op;
   bool alpha_to_coverage;
   bool alpha_to_one;
   uint32_t sample_mask;
   bool force_late_z;
   bool fs_writes_pos;
   uint32_t fs_posz_regid;
   bool fs_writes_smask;
   uint32_t fs_smask_regid;
   uint32_t blend_src_c, blend_dst_c, blend_op_c;
   uint32_t blend_src_a, blend_dst_a, blend_op_a;
   uint32_t color_write_mask;
   uint32_t mrt_write_masks;
   float blend_constants[4];
   /* Static viewport / scissor */
   bool has_static_vp;
   VkViewport static_vp;
   bool has_static_sc;
   VkRect2D static_sc;
   /* Depth state */
   bool depth_test_enable;
   bool depth_write_enable;
   uint32_t depth_compare_op;
   /* Stencil state */
   bool stencil_test_enable;
   struct tu_a5xx_stencil_op_state stencil_front;
   struct tu_a5xx_stencil_op_state stencil_back;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_pipeline, base,
                               VkPipeline,
                               VK_OBJECT_TYPE_PIPELINE)

struct tu_a5xx_cmd_state {
   struct tu_a5xx_pipeline *compute_pipeline;
   struct tu_a5xx_pipeline *gfx_pipeline;
   struct tu_a5xx_descriptor_set *sets[TU_A5XX_MAX_SETS];
   uint32_t set_dyn_offsets[TU_A5XX_MAX_SETS][TU_A5XX_MAX_SSBOS + TU_A5XX_MAX_UBOS];
   uint32_t set_dyn_counts[TU_A5XX_MAX_SETS];
   struct tu_a5xx_pipeline_layout *layout;
   struct tu_a5xx_descriptor_set *cs_sets[TU_A5XX_MAX_SETS];
   uint32_t cs_set_dyn_offsets[TU_A5XX_MAX_SETS][TU_A5XX_MAX_SSBOS + TU_A5XX_MAX_UBOS];
   uint32_t cs_set_dyn_counts[TU_A5XX_MAX_SETS];
   struct tu_a5xx_pipeline_layout *cs_layout;
   struct tu_a5xx_framebuffer *fb;
   struct tu_a5xx_render_pass *rp;
   VkRect2D rp_area;
   uint32_t cur_subpass;
   uint32_t mrt_count;
   bool mrt0_no_logic_op;
   bool has_stencil;
   bool cs_dirty;
   bool gfx_dirty;
   float vp_x, vp_y, vp_w, vp_h, vp_min_z, vp_max_z;
   uint32_t sc_x, sc_y, sc_w, sc_h;
   bool has_vp;
   bool has_dyn_depth_bias;
   float depth_bias_constant;
   float depth_bias_clamp;
   float depth_bias_slope;
   bool has_dyn_blend_constants;
   float blend_constants[4];
   bool has_dyn_stencil_cmask[2];
   uint32_t stencil_cmask[2];
   bool has_dyn_stencil_wmask[2];
   uint32_t stencil_wmask[2];
   bool has_dyn_stencil_ref[2];
   uint32_t stencil_ref[2];
   uint64_t vtx_buf_iova[TU_A5XX_MAX_VTX_BINDINGS];
   uint64_t vtx_buf_size[TU_A5XX_MAX_VTX_BINDINGS];
   bool vtx_dirty;
   uint64_t idx_buf_iova;
   uint64_t idx_buf_size;
   VkIndexType idx_type;
   uint32_t indirect_seq;
   uint8_t push_constants[MAX_PUSH_CONSTANTS_SIZE];
   /* GMEM render pass recording state */
   bool gmem_active;
   struct tu_cs gmem_saved_cs;
   struct tu_cs gmem_rp_cs;
   struct tu_a5xx_image *gmem_cimg;
   struct tu_a5xx_image *gmem_dimg;
   uint32_t gmem_width, gmem_height;
   uint32_t gmem_bin_w, gmem_bin_h;
   uint32_t gmem_rb_fmt, gmem_swap;
   bool gmem_srgb;
   uint32_t gmem_depth_fmt, gmem_depth_cpp;
   bool gmem_clear_color, gmem_clear_depth;
   uint32_t gmem_clear_rgba, gmem_clear_zs, gmem_clear_zs_mask;
   /* Deferred CmdClearAttachments for secondary CBs without framebuffer */
   struct {
      uint32_t att_count;
      uint32_t rect_count;
      VkClearAttachment *atts;
      VkClearRect *rects;
   } *deferred_clears;
   uint32_t deferred_clear_count;
};

static simple_mtx_t tu_a5xx_state_mtx = SIMPLE_MTX_INITIALIZER;
static struct hash_table *tu_a5xx_cmd_states = NULL;

static struct tu_a5xx_cmd_state *
tu_a5xx_get_cmd_state(VkCommandBuffer commandBuffer, bool create)
{
   simple_mtx_lock(&tu_a5xx_state_mtx);
   if (!tu_a5xx_cmd_states) {
      if (!create) {
         simple_mtx_unlock(&tu_a5xx_state_mtx);
         return NULL;
      }
      tu_a5xx_cmd_states =
         _mesa_hash_table_create(NULL, _mesa_hash_pointer, _mesa_key_pointer_equal);
   }
   struct hash_entry *entry =
      _mesa_hash_table_search(tu_a5xx_cmd_states, commandBuffer);
   struct tu_a5xx_cmd_state *st = entry ? (struct tu_a5xx_cmd_state *)entry->data : NULL;
   if (!st && create) {
      st = (struct tu_a5xx_cmd_state *)calloc(1, sizeof(*st));
      _mesa_hash_table_insert(tu_a5xx_cmd_states, commandBuffer, st);
   }
   simple_mtx_unlock(&tu_a5xx_state_mtx);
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
      .KHR_copy_commands2 = true,
      .KHR_dedicated_allocation = true,
      .KHR_external_memory = true,
      .KHR_external_memory_fd = true,
      .KHR_get_memory_requirements2 = true,
      .KHR_maintenance1 = true,
      .KHR_maintenance2 = true,
      .KHR_maintenance3 = true,
      .KHR_relaxed_block_layout = true,
      .KHR_storage_buffer_storage_class = true,
#ifdef TU_USE_WSI_PLATFORM
      .KHR_swapchain = true,
#endif
      .EXT_external_memory_dma_buf = true,
      .EXT_host_query_reset = true,
      .EXT_pipeline_creation_cache_control = true,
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
   features->hostQueryReset = true;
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
   props->maxBoundDescriptorSets = TU_A5XX_MAX_SETS;
   props->maxPerStageDescriptorSamplers = 16;
   props->maxPerStageDescriptorUniformBuffers = 16;
   props->maxPerStageDescriptorStorageBuffers = TU_A5XX_MAX_SSBOS;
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
   props->maxComputeWorkGroupInvocations = 512;
   props->maxComputeWorkGroupSize[0] = 512;
   props->maxComputeWorkGroupSize[1] = 512;
   props->maxComputeWorkGroupSize[2] = 64;
   props->subPixelPrecisionBits = 8;
   props->subTexelPrecisionBits = 8;
   props->mipmapPrecisionBits = 8;
   props->maxDrawIndexedIndexValue = UINT32_MAX;
   props->maxDrawIndirectCount = UINT32_MAX;
   props->maxSamplerLodBias = 4095.0f / 256.0f;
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
   props->pointSizeRange[1] = 1.0f;
   props->lineWidthRange[0] = 1.0f;
   props->lineWidthRange[1] = 1.0f;
   props->pointSizeGranularity = 0.0f;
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
   props->maxPerSetDescriptors = 1024;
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

/* -------------------------------------------------------------------------
 * Preamble & command buffer lifecycle
 * ------------------------------------------------------------------------- */

static inline void
tu_a5xx_emit_dwords(struct tu_cs *cs, const uint32_t *dw, unsigned ndw)
{
   tu_cs_reserve_space(cs, ndw);
   for (unsigned i = 0; i < ndw; i++)
      tu_cs_emit(cs, dw[i]);
}

void
tu_a5xx_emit_preamble(struct tu_device *device, struct tu_cs *cs)
{
   uint32_t tmp[96];
   unsigned ndw = tu_a5xx_hw_emit_preamble(tmp, device->physical_device->info->highest_bank_bit);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

static void
tu_a5xx_clear_cmd_state(VkCommandBuffer commandBuffer)
{
   simple_mtx_lock(&tu_a5xx_state_mtx);
   if (tu_a5xx_cmd_states) {
      struct hash_entry *e = _mesa_hash_table_search(tu_a5xx_cmd_states, commandBuffer);
      if (e) {
         struct tu_a5xx_cmd_state *st = (struct tu_a5xx_cmd_state *)e->data;
         if (st->gmem_active) {
            tu_cs_finish(&st->gmem_rp_cs);
            st->gmem_active = false;
         }
         for (uint32_t i = 0; i < st->deferred_clear_count; i++) {
            free(st->deferred_clears[i].atts);
            free(st->deferred_clears[i].rects);
         }
         free(st->deferred_clears);
         free(st);
         _mesa_hash_table_remove(tu_a5xx_cmd_states, e);
      }
   }
   simple_mtx_unlock(&tu_a5xx_state_mtx);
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
      }
      if (inh->framebuffer) {
         VK_FROM_HANDLE(tu_a5xx_framebuffer, fb, inh->framebuffer);
         st->fb = fb;
         if (st->rp && st->cur_subpass < st->rp->subpass_count) {
            const auto *sp = &st->rp->subpasses[st->cur_subpass];
            st->mrt_count = sp->color_count;
            if (sp->depth_att >= 0 && (uint32_t)sp->depth_att < fb->attachment_count &&
                fb->attachments[sp->depth_att] && fb->attachments[sp->depth_att]->image) {
               struct tu_a5xx_image *di = fb->attachments[sp->depth_att]->image;
               st->has_stencil = (di->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                                  di->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                                  di->format == VK_FORMAT_S8_UINT);
            }
         } else {
            uint32_t mc = 0;
            for (uint32_t i = 0; i < fb->attachment_count; i++) {
               if (!fb->attachments[i] || !fb->attachments[i]->image)
                  continue;
               if (fb->attachments[i]->image->is_depth) {
                  struct tu_a5xx_image *di = fb->attachments[i]->image;
                  if (di->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                      di->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                      di->format == VK_FORMAT_S8_UINT)
                     st->has_stencil = true;
               } else {
                  mc++;
               }
            }
            st->mrt_count = mc;
         }
      }
   }
   return res;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearAttachments(VkCommandBuffer commandBuffer,
                            uint32_t attachmentCount,
                            const VkClearAttachment *pAttachments,
                            uint32_t rectCount,
                            const VkClearRect *pRects);

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdExecuteCommands(VkCommandBuffer commandBuffer,
                           uint32_t commandBufferCount,
                           const VkCommandBuffer *pCommandBuffers)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   for (uint32_t i = 0; i < commandBufferCount; i++) {
      VK_FROM_HANDLE(tu_cmd_buffer, sec, pCommandBuffers[i]);
      if (!sec)
         continue;
      for (uint32_t e = 0; e < sec->cs.entry_count; e++) {
         const struct tu_cs_entry *ent = &sec->cs.entries[e];
         const uint32_t *dw =
            (const uint32_t *)((const uint8_t *)ent->bo->map + ent->offset);
         tu_a5xx_emit_dwords(&cmd->cs, dw, ent->size / 4u);
      }
      struct tu_a5xx_cmd_state *sec_st =
         tu_a5xx_get_cmd_state(pCommandBuffers[i], false);
      if (sec_st && sec_st->deferred_clear_count) {
         for (uint32_t c = 0; c < sec_st->deferred_clear_count; c++) {
            tu_a5xx_CmdClearAttachments(
               commandBuffer,
               sec_st->deferred_clears[c].att_count,
               sec_st->deferred_clears[c].atts,
               sec_st->deferred_clears[c].rect_count,
               sec_st->deferred_clears[c].rects);
         }
      }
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
   if (!(cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
         st && st->deferred_clear_count > 0))
      tu_a5xx_clear_cmd_state(commandBuffer);
   return vk_command_buffer_end(&cmd->vk);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetEvent(VkCommandBuffer commandBuffer, VkEvent _event,
                    VkPipelineStageFlags stageMask)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_event, event, _event);
   (void)stageMask;
   if (!event)
      return;
   uint32_t tmp[16];
   unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
      tmp, cmd->device->global_bo->iova, 0);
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
   (void)stageMask;
   if (!event)
      return;
   uint32_t tmp[16];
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
   (void)commandBuffer; (void)eventCount; (void)pEvents;
   (void)srcStageMask; (void)dstStageMask;
   (void)memoryBarrierCount; (void)pMemoryBarriers;
   (void)bufferMemoryBarrierCount; (void)pBufferMemoryBarriers;
   (void)imageMemoryBarrierCount; (void)pImageMemoryBarriers;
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
   (void)commandBuffer; (void)eventCount; (void)pEvents; (void)pDependencyInfos;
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
   (void)index;
   tu_a5xx_CmdBeginQuery(commandBuffer, queryPool, query, flags);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdEndQueryIndexedEXT(VkCommandBuffer commandBuffer,
                              VkQueryPool queryPool, uint32_t query,
                              uint32_t index)
{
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
   (void)pDependencyInfo;
   uint32_t tmp[16];
   unsigned ndw = tu_a5xx_hw_emit_cache_flush_ts(
      tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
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

static struct tu_device *tu_a5xx_memcpy_dev = NULL;
static struct tu_suballoc_bo tu_a5xx_memcpy_bo;
static struct tu_a5xx_cs_prog tu_a5xx_memcpy_prog;
static uint32_t tu_a5xx_memcpy_pc_reg;
static uint32_t tu_a5xx_memcpy_imm_base_reg;
static uint32_t tu_a5xx_memcpy_imm_sz_dw;
static uint32_t tu_a5xx_memcpy_imm_values[64];
static bool tu_a5xx_memcpy_ready = false;

static bool
tu_a5xx_ensure_memcpy_cs(struct tu_device *device)
{
   if (tu_a5xx_memcpy_ready && tu_a5xx_memcpy_dev == device)
      return true;
   tu_a5xx_memcpy_ready = false;
   tu_a5xx_memcpy_dev = device;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE, ir3_get_compiler_options(device->compiler),
      "a5xx_memcpy_u32");
   b.shader->info.workgroup_size[0] = 64;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   nir_def *pc = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *count = nir_channel(&b, pc, 0);
   nir_def *wgid = nir_channel(&b, nir_load_workgroup_id(&b), 0);
   nir_def *lid = nir_channel(&b, nir_load_local_invocation_id(&b), 0);
   nir_def *gid = nir_iadd(&b, nir_imul_imm(&b, wgid, 64), lid);
   nir_push_if(&b, nir_ult(&b, gid, count));
   nir_def *off = nir_ishl_imm(&b, gid, 2);
   nir_def *val = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), off, .align_mul = 4);
   nir_store_ssbo(&b, val, nir_imm_int(&b, 1), off, .write_mask = 1, .align_mul = 4);
   nir_pop_if(&b, NULL);

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
   opts.push_consts_dwords = 4;
   ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 1, 4);
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&tu_a5xx_memcpy_bo, &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&tu_a5xx_memcpy_bo), v->bin, bin_bytes);
   memset(&tu_a5xx_memcpy_prog, 0, sizeof(tu_a5xx_memcpy_prog));
   tu_a5xx_memcpy_prog.shader_iova = tu_a5xx_memcpy_bo.iova;
   tu_a5xx_memcpy_prog.instrlen = v->instrlen;
   tu_a5xx_memcpy_prog.constlen = ALIGN_POT(v->constlen, 4);
   tu_a5xx_memcpy_prog.max_reg = v->info.max_reg;
   tu_a5xx_memcpy_prog.max_half_reg = v->info.max_half_reg;
   tu_a5xx_memcpy_prog.branchstack = ir3_shader_branchstack_hw(v);
   tu_a5xx_memcpy_prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   tu_a5xx_memcpy_prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   tu_a5xx_memcpy_prog.local_size[0] = 64;
   tu_a5xx_memcpy_prog.local_size[1] = 1;
   tu_a5xx_memcpy_prog.local_size[2] = 1;
   tu_a5xx_memcpy_prog.double_threadsize = v->info.double_threadsize;
   tu_a5xx_memcpy_prog.has_ssbo = true;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   tu_a5xx_memcpy_pc_reg = const_state->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
   tu_a5xx_memcpy_imm_base_reg = 0;
   tu_a5xx_memcpy_imm_sz_dw = 0;
   memset(tu_a5xx_memcpy_imm_values, 0, sizeof(tu_a5xx_memcpy_imm_values));
   {
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         tu_a5xx_memcpy_imm_base_reg = base * 4;
         tu_a5xx_memcpy_imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 4);
         memcpy(tu_a5xx_memcpy_imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }
   ir3_shader_destroy(sh);
   tu_a5xx_memcpy_ready = true;
   return true;
}

static struct tu_device *tu_a5xx_fill_pat_dev = NULL;
static struct tu_suballoc_bo tu_a5xx_fill_pat_bo;
static struct tu_a5xx_cs_prog tu_a5xx_fill_pat_prog;
static uint32_t tu_a5xx_fill_pat_pc_reg;
static uint32_t tu_a5xx_fill_pat_imm_base_reg;
static uint32_t tu_a5xx_fill_pat_imm_sz_dw;
static uint32_t tu_a5xx_fill_pat_imm_values[64];
static bool tu_a5xx_fill_pat_ready = false;

static bool
tu_a5xx_ensure_fill_pat_cs(struct tu_device *device)
{
   if (tu_a5xx_fill_pat_ready && tu_a5xx_fill_pat_dev == device)
      return true;
   tu_a5xx_fill_pat_ready = false;
   tu_a5xx_fill_pat_dev = device;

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

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
   opts.push_consts_dwords = 8;
   ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 2, 4);
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&tu_a5xx_fill_pat_bo, &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&tu_a5xx_fill_pat_bo), v->bin, bin_bytes);
   memset(&tu_a5xx_fill_pat_prog, 0, sizeof(tu_a5xx_fill_pat_prog));
   tu_a5xx_fill_pat_prog.shader_iova = tu_a5xx_fill_pat_bo.iova;
   tu_a5xx_fill_pat_prog.instrlen = v->instrlen;
   tu_a5xx_fill_pat_prog.constlen = ALIGN_POT(v->constlen, 4);
   tu_a5xx_fill_pat_prog.max_reg = v->info.max_reg;
   tu_a5xx_fill_pat_prog.max_half_reg = v->info.max_half_reg;
   tu_a5xx_fill_pat_prog.branchstack = ir3_shader_branchstack_hw(v);
   tu_a5xx_fill_pat_prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   tu_a5xx_fill_pat_prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   tu_a5xx_fill_pat_prog.local_size[0] = 8;
   tu_a5xx_fill_pat_prog.local_size[1] = 8;
   tu_a5xx_fill_pat_prog.local_size[2] = 1;
   tu_a5xx_fill_pat_prog.double_threadsize = v->info.double_threadsize;
   tu_a5xx_fill_pat_prog.has_ssbo = true;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   tu_a5xx_fill_pat_pc_reg = const_state->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
   tu_a5xx_fill_pat_imm_base_reg = 0;
   tu_a5xx_fill_pat_imm_sz_dw = 0;
   memset(tu_a5xx_fill_pat_imm_values, 0, sizeof(tu_a5xx_fill_pat_imm_values));
   {
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         tu_a5xx_fill_pat_imm_base_reg = base * 4;
         tu_a5xx_fill_pat_imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 4);
         memcpy(tu_a5xx_fill_pat_imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }
   ir3_shader_destroy(sh);
   tu_a5xx_fill_pat_ready = true;
   return true;
}

static void tu_a5xx_emit_byte_copy_row(struct tu_cmd_buffer *cmd,
                                       uint64_t sa, uint64_t da,
                                       uint32_t row_bytes);

static VKAPI_ATTR void VKAPI_CALL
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
         unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_memcpy_prog);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
         if (tu_a5xx_memcpy_imm_sz_dw > 0) {
            uint32_t const_buf[3 + 64];
            unsigned cndw = tu_a5xx_hw_emit_cs_consts(
               const_buf, tu_a5xx_memcpy_imm_base_reg,
               tu_a5xx_memcpy_imm_sz_dw, tu_a5xx_memcpy_imm_values);
            tu_a5xx_emit_dwords(cs, const_buf, cndw);
         }
         uint64_t rem = sz / 4u;
         uint64_t off = 0;
         while (rem > 0) {
            uint32_t chunk = (uint32_t)MIN2(rem, 65535ull * 64ull);
            uint32_t pc[4] = { chunk, 0, 0, 0 };
            ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_memcpy_pc_reg, 4, pc);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            uint64_t saddrs[2] = { sa + off, da + off };
            uint32_t ssizes[2] = { chunk * 4u, chunk * 4u };
            ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
            tu_a5xx_emit_dwords(cs, tmp, ndw);
            uint32_t groups = DIV_ROUND_UP(chunk, 64u);
            ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_memcpy_prog.local_size, groups, 1, 1);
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

   uint32_t ssbo_off = 0, ubo_off = 0, img_off = 0, tex_off = 0, samp_off = 0;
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
      layout->bindings[i].image_offset = img_off;
      layout->bindings[i].tex_offset = tex_off;
      layout->bindings[i].samp_offset = samp_off;
      if (b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
          b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC) {
         ssbo_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) {
         ubo_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) {
         img_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) {
         if (b->pImmutableSamplers) {
            for (uint32_t k = 0; k < b->descriptorCount && (samp_off + k) < TU_A5XX_MAX_TEXTURES; k++) {
               VK_FROM_HANDLE(tu_a5xx_sampler, sp, b->pImmutableSamplers[k]);
               layout->immutable_samplers[samp_off + k] = sp;
            }
            layout->has_immutable_samplers = true;
         }
         tex_off += b->descriptorCount;
         samp_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
                 b->descriptorType == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT) {
         tex_off += b->descriptorCount;
      } else if (b->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER) {
         if (b->pImmutableSamplers) {
            for (uint32_t k = 0; k < b->descriptorCount && (samp_off + k) < TU_A5XX_MAX_TEXTURES; k++) {
               VK_FROM_HANDLE(tu_a5xx_sampler, sp, b->pImmutableSamplers[k]);
               layout->immutable_samplers[samp_off + k] = sp;
            }
            layout->has_immutable_samplers = true;
         }
         samp_off += b->descriptorCount;
      }
      layout->binding_count++;
   }
   layout->total_ssbos = ssbo_off;
   layout->total_ubos = ubo_off;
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
   if (!layout)
      return;
   vk_object_base_finish(&layout->base);
   vk_free2(&device->vk.alloc, pAllocator, layout);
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
                           dt == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);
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
      set->ssbo_count = dsl ? dsl->total_ssbos : 0;
      set->ubo_count = dsl ? dsl->total_ubos : 0;
      set->image_count = dsl ? dsl->total_images : 0;
      set->tex_count = dsl ? dsl->total_tex : 0;
      set->samp_count = dsl ? dsl->total_samp : 0;
      if (dsl && dsl->has_immutable_samplers)
         memcpy(set->samplers, dsl->immutable_samplers, sizeof(set->samplers));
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
      vk_object_base_finish(&set->base);
      vk_free(&device->vk.alloc, set);
   }
   return VK_SUCCESS;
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
                  if (is_texel_buf) {
                     struct tu_a5xx_buffer_view *bv =
                        (struct tu_a5xx_buffer_view *)tu_buffer_view_from_handle(wr->pTexelBufferView[i]);
                     set->tex_views[slot] = bv ? &bv->fake_view : NULL;
                  } else {
                     VK_FROM_HANDLE(tu_a5xx_image_view, iv, wr->pImageInfo[i].imageView);
                     set->tex_views[slot] = iv;
                  }
               }
            }
            if (is_samp) {
               uint32_t sslot = base_samp_slot + wr->dstArrayElement + i;
               if (sslot < TU_A5XX_MAX_TEXTURES && !set->layout->immutable_samplers[sslot]) {
                  VK_FROM_HANDLE(tu_a5xx_sampler, sp, wr->pImageInfo[i].sampler);
                  set->samplers[sslot] = sp;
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
            if (is_texel_buf) {
               struct tu_a5xx_buffer_view *bv =
                  (struct tu_a5xx_buffer_view *)tu_buffer_view_from_handle(wr->pTexelBufferView[i]);
               set->image_views[slot] = bv ? &bv->fake_view : NULL;
            } else {
               VK_FROM_HANDLE(tu_a5xx_image_view, iv, wr->pImageInfo[i].imageView);
               set->image_views[slot] = iv;
            }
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
         if (!buf)
            continue;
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
               dst->image_views[di] = src->image_views[si];
         }
         if (is_tex) {
            uint32_t si = sb->tex_offset + cp->srcArrayElement + i;
            uint32_t di = db->tex_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_TEXTURES && di < TU_A5XX_MAX_TEXTURES)
               dst->tex_views[di] = src->tex_views[si];
         }
         if (is_samp) {
            uint32_t si = sb->samp_offset + cp->srcArrayElement + i;
            uint32_t di = db->samp_offset + cp->dstArrayElement + i;
            if (si < TU_A5XX_MAX_TEXTURES && di < TU_A5XX_MAX_TEXTURES &&
                !dst->layout->immutable_samplers[di])
               dst->samplers[di] = src->samplers[si];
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

static bool
tu_a5xx_lower_image_derefs(nir_builder *b, nir_intrinsic_instr *intr,
                           void *data)
{
   const struct tu_a5xx_pipeline_layout *layout =
      (const struct tu_a5xx_pipeline_layout *)data;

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
   if (layout) {
      for (uint32_t m = 0; m < layout->map_count; m++) {
         if (layout->map[m].set == set &&
             layout->map[m].binding == binding &&
             layout->map[m].is_image) {
            slot = layout->map[m].slot;
            break;
         }
      }
   }

   b->cursor = nir_before_instr(&intr->instr);
   if (intr->intrinsic == nir_intrinsic_image_deref_store &&
       nir_intrinsic_format(intr) == PIPE_FORMAT_R8G8B8A8_SNORM) {
      nir_def *val = intr->src[3].ssa;
      nir_def *packed = nir_pack_snorm_4x8(b, val);
      nir_def *v4 = nir_vec4(b, packed, packed, packed, packed);
      nir_src_rewrite(&intr->src[3], v4);
      nir_intrinsic_set_format(intr, PIPE_FORMAT_R32_UINT);
      nir_intrinsic_set_src_type(intr, nir_type_uint32);
   }
   if (intr->intrinsic == nir_intrinsic_image_deref_load &&
       nir_intrinsic_format(intr) == PIPE_FORMAT_R8G8B8A8_SNORM) {
      nir_def *idx = nir_imm_int(b, slot);
      if (deref->deref_type == nir_deref_type_array)
         idx = nir_iadd(b, idx, deref->arr.index.ssa);
      nir_intrinsic_set_format(intr, PIPE_FORMAT_R32_UINT);
      nir_intrinsic_set_dest_type(intr, nir_type_uint32);
      nir_rewrite_image_intrinsic(intr, idx, nir_image_intrinsic_type_default);
      b->cursor = nir_after_instr(&intr->instr);
      nir_def *raw = nir_channel(b, &intr->def, 0);
      nir_def *unpacked = nir_unpack_snorm_4x8(b, raw);
      nir_def_rewrite_uses_after(&intr->def, unpacked);
      return true;
   }
   nir_def *idx = nir_imm_int(b, slot);
   if (deref->deref_type == nir_deref_type_array) {
      idx = nir_iadd(b, idx, deref->arr.index.ssa);
   }
   nir_rewrite_image_intrinsic(intr, idx, nir_image_intrinsic_type_default);
   return true;
}

static bool
tu_a5xx_lower_layer_id_cb(nir_builder *b, nir_intrinsic_instr *intr, void *data)
{
   if (intr->intrinsic != nir_intrinsic_load_layer_id &&
       intr->intrinsic != nir_intrinsic_load_view_index)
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
                              uint64_t bcolor_base,
                              uint64_t tex_const_base,
                              uint64_t tex_samp_base)
{
   if (!st->layout || (st->layout->total_tex == 0 && st->layout->total_samp == 0))
      return;
   bool use_indirect = (st->layout->total_tex > 16u || st->layout->total_samp > 16u) &&
                       tex_const_base && tex_samp_base && stage < 3u;
   uint32_t tmp[32];
   uint32_t mw_tmp[32];
   for (uint32_t s = 0; s < st->layout->set_count; s++) {
      struct tu_a5xx_descriptor_set *ds = st->sets[s];
      if (!ds)
         continue;
      uint32_t tbase = st->layout->set_tex_offset[s];
      uint32_t sbase = st->layout->set_samp_offset[s];
      for (uint32_t b = 0; b < ds->tex_count; b++) {
         struct tu_a5xx_image_view *iv = ds->tex_views[b];
         if (!iv || !iv->image)
            continue;
         struct tu_a5xx_image *img = iv->image;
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
         uint64_t iova = img->iova + img->mip_offset[lvl];
         switch (iv->view_type) {
         case VK_IMAGE_VIEW_TYPE_1D:
         case VK_IMAGE_VIEW_TYPE_1D_ARRAY:
            tex_type = 0; /* A5XX_TEX_1D */
            iova += (uint64_t)base_layer * img->layer_size;
            break;
         case VK_IMAGE_VIEW_TYPE_CUBE:
         case VK_IMAGE_VIEW_TYPE_CUBE_ARRAY:
            tex_type = 2; /* A5XX_TEX_CUBE */
            tex_depth = layer_cnt / 6u;
            if (!tex_depth) tex_depth = 1u;
            iova += (uint64_t)base_layer * img->layer_size;
            break;
         case VK_IMAGE_VIEW_TYPE_3D:
            tex_type = 3; /* A5XX_TEX_3D */
            tex_depth = img->depth >> lvl;
            if (!tex_depth) tex_depth = 1u;
            arr_pitch = img->mip_slice_size[lvl];
            min_layersz = MIN2(arr_pitch, img->mip_slice_size[img->mip_levels - 1u]);
            break;
         default:
            tex_type = 1; /* A5XX_TEX_2D */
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
         unsigned ndw = tu_a5xx_hw_emit_sampled_image(
            tmp, stage, tbase + b, sfmt,
            tex_type,
            w, h, tex_depth, spitch, arr_pitch, min_layersz,
            cnt, spa, img->samples,
            cr, cg, cb, ca,
            iova, sis_depth);
         if (use_indirect && (tbase + b) < TU_A5XX_MAX_TEXTURES) {
            unsigned mndw = tu_a5xx_hw_emit_mem_write_pattern(
               mw_tmp, tex_const_base + (uint64_t)(tbase + b) * 64u,
               tmp + 4, 12u, 1u);
            tu_a5xx_emit_dwords(cs, mw_tmp, mndw);
         }
         if ((tbase + b) < 16u) {
            tu_a5xx_emit_dwords(cs, tmp, ndw);
         }
      }
      for (uint32_t b = 0; b < ds->samp_count; b++) {
         struct tu_a5xx_sampler *sp = ds->samplers[b];
         if (!sp)
            continue;
         unsigned ndw = tu_a5xx_hw_emit_sampler(
            tmp, stage, sbase + b,
            sp->mag_filter, sp->min_filter, sp->mipmap_mode,
            sp->addr_u, sp->addr_v, sp->addr_w,
            sp->mip_lod_bias, sp->min_lod, sp->max_lod,
            sp->compare_enable, sp->compare_op, sp->unnorm_coords,
            sp->aniso_enable, sp->max_aniso, sp->border_color);
         if (use_indirect && (sbase + b) < TU_A5XX_MAX_TEXTURES) {
            unsigned mndw = tu_a5xx_hw_emit_mem_write_pattern(
               mw_tmp, tex_samp_base + (uint64_t)(sbase + b) * 16u,
               tmp + 4, 4u, 1u);
            tu_a5xx_emit_dwords(cs, mw_tmp, mndw);
         }
         if ((sbase + b) < 16u) {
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
   unsigned cndw = tu_a5xx_hw_emit_tex_count(tmp, stage, st->layout->total_tex);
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
         struct tu_a5xx_image_view *iv = ds->image_views[b];
         if (!iv || !iv->image)
            continue;
         struct tu_a5xx_image *img = iv->image;
         uint32_t tex_slot = 0xffu;
         if (m->image_to_tex[idx] != UAV_INVALID)
            tex_slot = m->image_to_tex[idx] + m->tex_base;
         uint32_t ssbo_slot = v->num_ssbos + idx;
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
         unsigned ndw = tu_a5xx_hw_emit_storage_image(
            tmp, ssbo_slot, tex_slot, stage, (uint32_t)iv->format,
            st_w, st_h,
            st_depth, st_pitch, st_arr_pitch,
            img->cpp, st_iova, img->is_3d);
         tu_a5xx_emit_dwords(cs, tmp, ndw);
      }
   }
}

static simple_mtx_t tu_a5xx_compile_mtx = SIMPLE_MTX_INITIALIZER;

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
   spirv_opts.shared_addr_format = nir_address_format_32bit_offset;

   for (uint32_t i = 0; i < count; i++)
      pPipelines[i] = VK_NULL_HANDLE;
   for (uint32_t i = 0; i < count; i++) {
      const VkComputePipelineCreateInfo *ci = &pCreateInfos[i];
      VK_FROM_HANDLE(tu_a5xx_pipeline_layout, layout, ci->layout);
      nir_shader *nir = NULL;

      VkResult res = vk_pipeline_shader_stage_to_nir(
         &device->vk, ci->flags, &ci->stage, &spirv_opts,
         nir_options, NULL, &nir);
      if (res != VK_SUCCESS || !nir)
         return res != VK_SUCCESS ? res : VK_ERROR_INVALID_SHADER_NV;

      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_ssbo | nir_var_mem_ubo,
               nir_address_format_32bit_index_offset);
      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_push_const,
               nir_address_format_32bit_offset);
      NIR_PASS(_, nir, nir_lower_vars_to_explicit_types,
               nir_var_mem_shared, tu_a5xx_shared_type_info);
      NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_shared,
               nir_address_format_32bit_offset);
      NIR_PASS(_, nir, nir_lower_global_vars_to_local);
      NIR_PASS(_, nir, nir_lower_vars_to_ssa);
      NIR_PASS(_, nir, nir_lower_frexp);
      NIR_PASS(_, nir, nir_lower_system_values);
      const nir_lower_compute_system_values_options compute_sysval_opts = {
         .has_base_workgroup_id = true,
      };
      NIR_PASS(_, nir, nir_lower_compute_system_values, &compute_sysval_opts);
      NIR_PASS(_, nir, nir_shader_intrinsics_pass,
               tu_a5xx_lower_vk_resource_index, nir_metadata_none, layout);
      NIR_PASS(_, nir, nir_shader_intrinsics_pass,
               tu_a5xx_lower_image_derefs, nir_metadata_none, layout);
      tu_a5xx_lower_tex_derefs(nir, layout);
      const nir_lower_tex_options tex_opts = {
         .lower_txp = ~0u,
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

   return VK_SUCCESS;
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
      if (pipe->vs_shader) {
         tu_suballoc_bo_free(&device->pipeline_suballoc, &pipe->vs_binary_bo);
         ir3_shader_destroy(pipe->vs_shader);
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
      ndw = tu_a5xx_hw_emit_gfx_consts(tmp, stage == 1, a->offset_vec4 * 4, sz_dw,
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
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }

   tu_a5xx_emit_storage_images(&cmd->cs, st, pipe->cs_variant, 2);
   tu_a5xx_emit_sampled_textures(
      &cmd->cs, st, 2,
      cmd->device->global_bo->iova + gb_offset(bcolor_builtin),
      cmd->device->global_bo->iova + gb_offset(a5xx_tex_const[2]),
      cmd->device->global_bo->iova + gb_offset(a5xx_tex_samp[2]));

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
         tu_a5xx_emit_dwords(&cmd->cs, tmp, undw);
      }
      tu_a5xx_emit_ubo_ranges(&cmd->cs, pipe->cs_variant,
                              pipe->cs_binary_bo.iova, 2,
                              ubo_addrs, ubo_sizes, ubo_count);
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
      uint32_t pitch_align = 64u;
      if (img->is_depth) {
         if (img->format == VK_FORMAT_S8_UINT)
            pitch_align = (eff_cpp == 1u) ? 128u : 256u;
         else
            pitch_align = 256u;
      }
      img->pitch_align = 0;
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

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageMemoryRequirements(VkDevice _device, VkImage _image,
                                   VkMemoryRequirements *pMemoryRequirements)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
   pMemoryRequirements->size = ALIGN_POT(img->size, 4096ULL);
   pMemoryRequirements->alignment = 4096u;
   pMemoryRequirements->memoryTypeBits = 1;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_GetImageSubresourceLayout(VkDevice _device,
                                  VkImage _image,
                                  const VkImageSubresource *pSubresource,
                                  VkSubresourceLayout *pLayout)
{
   VK_FROM_HANDLE(tu_a5xx_image, img, _image);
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
   tu_a5xx_GetImageMemoryRequirements(_device, pInfo->image,
                                      &pMemoryRequirements->memoryRequirements);
   vk_foreach_struct(sType, ext, pMemoryRequirements->pNext) {
      if (sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS) {
         VkMemoryDedicatedRequirements *req =
            static_cast<VkMemoryDedicatedRequirements *>(ext);
         req->requiresDedicatedAllocation = img->external_handle_types != 0;
         req->prefersDedicatedAllocation = req->requiresDedicatedAllocation;
      }
   }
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
      if (!rp->formats || !rp->load_ops || !rp->stencil_load_ops) {
         vk_free2(&device->vk.alloc, pAllocator, rp->formats);
         vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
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
   for (uint32_t s = 0; s < rp->subpass_count; s++) {
      const VkSubpassDescription *sp = &pCreateInfo->pSubpasses[s];
      uint32_t cc = MIN2(sp->colorAttachmentCount, 8u);
      rp->subpasses[s].color_count = cc;
      for (uint32_t c = 0; c < cc; c++) {
         uint32_t a = sp->pColorAttachments[c].attachment;
         rp->subpasses[s].color_att[c] =
            (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count) ? (int32_t)a : -1;
         if (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count && used)
            used[a] = true;
         uint32_t ra = sp->pResolveAttachments ? sp->pResolveAttachments[c].attachment : VK_ATTACHMENT_UNUSED;
         rp->subpasses[s].resolve_att[c] =
            (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count) ? (int32_t)ra : -1;
         if (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count && used)
            used[ra] = true;
      }
      if (sp->inputAttachmentCount > 0) {
         rp->has_input_att = true;
         for (uint32_t k = 0; k < sp->inputAttachmentCount; k++) {
            uint32_t ia = sp->pInputAttachments[k].attachment;
            if (ia != VK_ATTACHMENT_UNUSED && ia < rp->attachment_count && used)
               used[ia] = true;
         }
      }
      for (uint32_t k = 0; k < sp->preserveAttachmentCount; k++) {
         uint32_t pa = sp->pPreserveAttachments[k];
         if (pa != VK_ATTACHMENT_UNUSED && pa < rp->attachment_count && used)
            used[pa] = true;
      }
      if (sp->pDepthStencilAttachment &&
          sp->pDepthStencilAttachment->attachment != VK_ATTACHMENT_UNUSED &&
          sp->pDepthStencilAttachment->attachment < rp->attachment_count) {
         rp->subpasses[s].depth_att = (int32_t)sp->pDepthStencilAttachment->attachment;
         if (used)
            used[sp->pDepthStencilAttachment->attachment] = true;
      } else {
         rp->subpasses[s].depth_att = -1;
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
   for (uint32_t i = 0; i < fb->attachment_count; i++) {
      VK_FROM_HANDLE(tu_a5xx_image_view, iv, pCreateInfo->pAttachments[i]);
      fb->attachments[i] = iv;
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
   spirv_opts.shared_addr_format = nir_address_format_32bit_offset;

   for (uint32_t i = 0; i < count; i++)
      pPipelines[i] = VK_NULL_HANDLE;
   for (uint32_t i = 0; i < count; i++) {
      const VkGraphicsPipelineCreateInfo *ci = &pCreateInfos[i];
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
      bool rast_discard = ci->pRasterizationState &&
                          ci->pRasterizationState->rasterizerDiscardEnable;
      VK_FROM_HANDLE(tu_a5xx_render_pass, rp, ci->renderPass);
      bool has_color_att = false, has_depth_att = false;
      if (!rast_discard && rp && ci->subpass < rp->subpass_count) {
         const auto *sp = &rp->subpasses[ci->subpass];
         for (uint32_t c = 0; c < sp->color_count; c++)
            if (sp->color_att[c] >= 0) has_color_att = true;
         has_depth_att = (sp->depth_att >= 0);
      } else if (!rast_discard) {
         has_color_att = true;
         has_depth_att = true;
      }
      pipe->sample_mask = 0xffffu;
      if (!rast_discard && ci->pMultisampleState) {
         pipe->alpha_to_coverage = ci->pMultisampleState->alphaToCoverageEnable;
         pipe->alpha_to_one = ci->pMultisampleState->alphaToOneEnable;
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
         if (ci->pColorBlendState->attachmentCount > 0 &&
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
            for (uint32_t a = 0; a < ci->pColorBlendState->attachmentCount && a < 8u; a++)
               pipe->mrt_write_masks |=
                  ((uint32_t)ci->pColorBlendState->pAttachments[a].colorWriteMask & 0xfu) << (a * 4u);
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
         bool dyn_vp = false, dyn_sc = false;
         if (ci->pDynamicState) {
            for (uint32_t d = 0; d < ci->pDynamicState->dynamicStateCount; d++) {
               if (ci->pDynamicState->pDynamicStates[d] == VK_DYNAMIC_STATE_VIEWPORT)
                  dyn_vp = true;
               if (ci->pDynamicState->pDynamicStates[d] == VK_DYNAMIC_STATE_SCISSOR)
                  dyn_sc = true;
            }
         }
         if (!dyn_vp && ci->pViewportState->viewportCount > 0 &&
             ci->pViewportState->pViewports) {
            pipe->has_static_vp = true;
            pipe->static_vp = ci->pViewportState->pViewports[0];
         }
         if (!dyn_sc && ci->pViewportState->scissorCount > 0 &&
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

      for (uint32_t s = 0; s < ci->stageCount; s++) {
         const VkPipelineShaderStageCreateInfo *st = &ci->pStages[s];
         nir_shader *nir = NULL;
         VkResult res = vk_pipeline_shader_stage_to_nir(
            &device->vk, ci->flags, st, &spirv_opts, nir_options, NULL, &nir);
         if (res != VK_SUCCESS || !nir) {
            tu_a5xx_DestroyPipeline(_device, tu_a5xx_pipeline_to_handle(pipe), pAllocator);
            return res != VK_SUCCESS ? res : VK_ERROR_INVALID_SHADER_NV;
         }

         NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_ssbo | nir_var_mem_ubo,
                  nir_address_format_32bit_index_offset);
         NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_push_const,
                  nir_address_format_32bit_offset);
         NIR_PASS(_, nir, nir_lower_global_vars_to_local);
         NIR_PASS(_, nir, nir_lower_vars_to_ssa);
         NIR_PASS(_, nir, nir_lower_frexp);
         NIR_PASS(_, nir, nir_lower_system_values);
         NIR_PASS(_, nir, nir_shader_intrinsics_pass,
                  tu_a5xx_lower_vk_resource_index, nir_metadata_none, layout);
         if (nir->info.stage == MESA_SHADER_FRAGMENT) {
            const nir_input_attachment_options att_options = {};
            NIR_PASS(_, nir, nir_lower_input_attachments, &att_options);
         }
         NIR_PASS(_, nir, nir_shader_intrinsics_pass,
                  tu_a5xx_lower_layer_id_cb, nir_metadata_control_flow, NULL);
         NIR_PASS(_, nir, nir_shader_intrinsics_pass,
                  tu_a5xx_lower_image_derefs, nir_metadata_none, layout);
         tu_a5xx_lower_tex_derefs(nir, layout);
         const nir_lower_tex_options tex_opts = {
            .lower_txp = ~0u,
         };
         NIR_PASS(_, nir, nir_lower_tex, &tex_opts);
         ir3_nir_lower_io_vars_to_temporaries(nir);
         nir_assign_io_var_locations(nir, nir_var_shader_in);
         nir_assign_io_var_locations(nir, nir_var_shader_out);
         ir3_nir_lower_io(nir);
         nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));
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
         struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
         if (!v) {
            ir3_shader_destroy(sh);
            tu_a5xx_DestroyPipeline(_device, tu_a5xx_pipeline_to_handle(pipe), pAllocator);
            return VK_ERROR_UNKNOWN;
         }

         uint32_t bin_bytes = v->info.sizedwords * 4;
         uint32_t alloc_bytes = MAX2(bin_bytes, v->info.size);
         struct tu_suballoc_bo *bo = (st->stage == VK_SHADER_STAGE_VERTEX_BIT)
            ? &pipe->vs_binary_bo : &pipe->fs_binary_bo;
         res = tu_suballoc_bo_alloc(bo, &device->pipeline_suballoc, alloc_bytes, 128);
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

         struct tu_a5xx_gfx_stage *gs = (st->stage == VK_SHADER_STAGE_VERTEX_BIT)
            ? &pipe->gfx_hw_prog.vs : &pipe->gfx_hw_prog.fs;
         gs->shader_iova = bo->iova;
         gs->instrlen = v->instrlen;
         gs->constlen = ALIGN_POT(v->constlen, 4);
         gs->max_reg = v->info.max_reg;
         gs->max_half_reg = v->info.max_half_reg;
         gs->branchstack = ir3_shader_branchstack_hw(v);
         gs->double_threadsize = v->info.double_threadsize;
         gs->has_ssbo = v->has_ssbo;

         if (st->stage == VK_SHADER_STAGE_VERTEX_BIT) {
            pipe->vs_shader = sh;
            pipe->vs_variant = v;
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
         static struct tu_device *tu_a5xx_dummy_fs_dev = NULL;
         static struct tu_suballoc_bo tu_a5xx_dummy_fs_bo;
         static bool tu_a5xx_dummy_fs_ready = false;
         if (!tu_a5xx_dummy_fs_ready || tu_a5xx_dummy_fs_dev != device) {
            tu_a5xx_dummy_fs_ready = false;
            tu_a5xx_dummy_fs_dev = device;
            if (tu_suballoc_bo_alloc(&tu_a5xx_dummy_fs_bo,
                                     &device->pipeline_suballoc,
                                     128, 128) == VK_SUCCESS) {
               uint32_t *map = (uint32_t *)tu_suballoc_bo_map(&tu_a5xx_dummy_fs_bo);
               memset(map, 0, 128);
               map[0] = 0x00000000u;
               map[1] = 0x03000000u; /* end */
               tu_a5xx_dummy_fs_ready = true;
            }
         }
         if (tu_a5xx_dummy_fs_ready) {
            gp->fs.shader_iova = tu_a5xx_dummy_fs_bo.iova;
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
      struct ir3_shader_variant *fs = pipe->fs_variant;
      gp->vertex_regid = vs ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_VERTEX_ID_ZERO_BASE) : (63u << 2);
      gp->instance_regid = vs ? ir3_find_sysval_regid(vs, SYSTEM_VALUE_INSTANCE_ID) : (63u << 2);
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
      gp->ij_regid[0] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_PIXEL) : (63u << 2);
      gp->ij_regid[1] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_LINEAR_PIXEL) : (63u << 2);
      gp->ij_regid[2] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_CENTROID) : (63u << 2);
      gp->ij_regid[3] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_LINEAR_CENTROID) : (63u << 2);
      gp->ij_regid[4] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_PERSP_SAMPLE) : (63u << 2);
      gp->ij_regid[5] = fs ? ir3_find_sysval_regid(fs, SYSTEM_VALUE_BARYCENTRIC_LINEAR_SAMPLE) : (63u << 2);

      for (unsigned k = 0; k < 8; k++) {
         uint32_t reg = fs ? ir3_find_output_regid(fs, FRAG_RESULT_DATA0 + k) : (63u << 2);
         if (fs && k == 0 && reg == (63u << 2))
            reg = ir3_find_output_regid(fs, FRAG_RESULT_COLOR);
         gp->color_regid[k] = reg;
      }

      struct ir3_shader_linkage l = {};
      if (vs && fs) {
         ir3_link_shaders(&l, vs, fs, true);
         memcpy(gp->varmask, l.varmask, sizeof(gp->varmask));
         memset(gp->vinterp, 0, sizeof(gp->vinterp));
         for (int j = -1; (j = ir3_next_varying(fs, j)) < (int)fs->inputs_count;) {
            if (fs->inputs[j].flat) {
               uint32_t loc = fs->inputs[j].inloc;
               unsigned compmask = fs->inputs[j].compmask;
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
      gp->pos_loc = l.max_loc;
      if (gp->pos_regid != (63u << 2))
         ir3_link_add(&l, VARYING_SLOT_POS, gp->pos_regid, 0xf, l.max_loc);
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
      gp->vs_out_cnt = MIN2(l.cnt, 32u);
      gp->max_loc = l.max_loc;
      for (unsigned k = 0; k < gp->vs_out_cnt; k++) {
         gp->vs_out_regid[k] = l.var[k].regid;
         gp->vs_out_compmask[k] = l.var[k].compmask;
         gp->vs_out_loc[k] = l.var[k].loc;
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

   return VK_SUCCESS;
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

static uint32_t
tu_a5xx_pack_clear_rgba(const VkClearColorValue *c)
{
   uint32_t r = tu_a5xx_pack_unorm8(c->float32[0]);
   uint32_t g = tu_a5xx_pack_unorm8(c->float32[1]);
   uint32_t b = tu_a5xx_pack_unorm8(c->float32[2]);
   uint32_t a = tu_a5xx_pack_unorm8(c->float32[3]);
   return r | (g << 8) | (b << 16) | (a << 24);
}

static uint32_t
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

static uint32_t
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

static void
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

static void
tu_a5xx_clear_image_rect_cpu_dw_cmd(struct tu_cmd_buffer *cmd,
                                    struct tu_cs *cs, struct tu_a5xx_image *img,
                                    int32_t x, int32_t y, int32_t w, int32_t h,
                                    uint32_t dword_val);

static bool tu_a5xx_vk_fmt_is_srgb(VkFormat fmt);

static void
tu_a5xx_fill_pat_cs_setup(struct tu_device *device, struct tu_cs *cs,
                          uint32_t w, uint32_t h, uint32_t pitch,
                          uint32_t ndw_px, const uint32_t dw[4])
{
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, device->global_bo->iova);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_fill_pat_prog);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   if (tu_a5xx_fill_pat_imm_sz_dw > 0) {
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         tmp, tu_a5xx_fill_pat_imm_base_reg, tu_a5xx_fill_pat_imm_sz_dw,
         tu_a5xx_fill_pat_imm_values);
      tu_a5xx_emit_dwords(cs, tmp, cndw);
   }
   uint32_t pc[8] = { w, h, pitch / 4u, ndw_px, dw[0], dw[1], dw[2], dw[3] };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_fill_pat_pc_reg, 8, pc);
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
   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_fill_pat_prog.local_size,
                                     DIV_ROUND_UP(w, 8u), DIV_ROUND_UP(h, 8u), 1u);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(cs, tmp, ndw);
}

static bool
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

static void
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
      unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_fill_pat_prog);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      if (tu_a5xx_fill_pat_imm_sz_dw > 0) {
         unsigned cndw = tu_a5xx_hw_emit_cs_consts(
            tmp, tu_a5xx_fill_pat_imm_base_reg, tu_a5xx_fill_pat_imm_sz_dw,
            tu_a5xx_fill_pat_imm_values);
         tu_a5xx_emit_dwords(cs, tmp, cndw);
      }
      uint32_t pc[8] = { w, h, img->pitch / 4u, ndw_px, dw[0], dw[1], dw[2], dw[3] };
      ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_fill_pat_pc_reg, 8, pc);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      uint64_t saddrs[1] = { dst };
      uint32_t ssizes[1] = { (uint32_t)MIN2(sz, (uint64_t)UINT32_MAX) };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 1, saddrs, ssizes);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_fill_pat_prog.local_size,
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

static bool tu_a5xx_vk_fmt_is_srgb(VkFormat fmt);
static uint64_t tu_a5xx_get_staging_iova(struct tu_device *device, uint64_t need);
static void tu_a5xx_emit_byte_copy_row(struct tu_cmd_buffer *cmd,
                                       uint64_t sa, uint64_t da,
                                       uint32_t row_bytes);

static void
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

static bool
tu_a5xx_clear_d24s8_rect_masked(struct tu_cmd_buffer *cmd,
                                struct tu_a5xx_image *dimg,
                                uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                uint32_t dword_val, uint32_t zs_mask);

static bool
tu_a5xx_clear_zs_rect_blit2d(struct tu_cmd_buffer *cmd,
                             struct tu_a5xx_image *dimg,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t dword_val, uint32_t zs_mask)
{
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
   return true;
}

static void
tu_a5xx_clear_image_rect_cpu_dw(struct tu_cs *cs, struct tu_a5xx_image *img,
                                int32_t x, int32_t y, int32_t w, int32_t h,
                                uint32_t dword_val)
{
   tu_a5xx_clear_image_rect_cpu_dw_cmd(NULL, cs, img, x, y, w, h, dword_val);
}

static bool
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

static bool tu_a5xx_vk_fmt_is_srgb(VkFormat fmt);
static uint64_t tu_a5xx_get_staging_iova(struct tu_device *device, uint64_t need);

static inline uint64_t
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
                          uint32_t subpass)
{
   uint32_t tmp[64];
   unsigned ndw;
   struct tu_a5xx_image_view *mrt_ivs[8] = {};
   struct tu_a5xx_image *mrts[8] = {};
   uint32_t mrt_count = 0;

   if (rp && subpass < rp->subpass_count) {
      for (uint32_t c = 0; c < rp->subpasses[subpass].color_count; c++) {
         int32_t att = rp->subpasses[subpass].color_att[c];
         if (att >= 0 && (uint32_t)att < fb->attachment_count &&
             fb->attachments[att] && fb->attachments[att]->image &&
             !fb->attachments[att]->image->is_depth) {
            mrt_ivs[mrt_count] = fb->attachments[att];
            mrts[mrt_count++] = fb->attachments[att]->image;
         }
      }
   } else {
      for (uint32_t i = 0; i < fb->attachment_count && mrt_count < 8u; i++) {
         if (fb->attachments[i] && fb->attachments[i]->image &&
             !fb->attachments[i]->image->is_depth) {
            mrt_ivs[mrt_count] = fb->attachments[i];
            mrts[mrt_count++] = fb->attachments[i]->image;
         }
      }
   }

   if (mrt_count > 0) {
      uint32_t rb_fmt = 0, swap = 0;
      VkFormat m0_fmt = mrt_ivs[0]->format;
      tu_a5xx_hw_vk_to_rb_fmt((uint32_t)m0_fmt, &rb_fmt, &swap);
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt, swap,
                                      tu_a5xx_vk_fmt_is_srgb(m0_fmt),
                                      tu_a5xx_iv_iova(mrt_ivs[0]),
                                      tu_a5xx_iv_pitch(mrt_ivs[0]), mrts[0]->size);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      for (uint32_t m = 1; m < mrt_count; m++) {
         uint32_t mfmt = 0, mswap = 0;
         VkFormat mm_fmt = mrt_ivs[m]->format;
         tu_a5xx_hw_vk_to_rb_fmt((uint32_t)mm_fmt, &mfmt, &mswap);
         ndw = tu_a5xx_hw_emit_mrt_slot(tmp, m, mfmt, mswap,
                                        tu_a5xx_vk_fmt_is_srgb(mm_fmt),
                                        tu_a5xx_iv_iova(mrt_ivs[m]),
                                        tu_a5xx_iv_pitch(mrt_ivs[m]), mrts[m]->size);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   } else {
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_mrt_count(tmp, mrt_count);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   struct tu_a5xx_image *dimg = NULL;
   if (rp && subpass < rp->subpass_count) {
      int32_t datt = rp->subpasses[subpass].depth_att;
      if (datt >= 0 && (uint32_t)datt < fb->attachment_count &&
          fb->attachments[datt] && fb->attachments[datt]->image)
         dimg = fb->attachments[datt]->image;
   }
   if (dimg) {
      uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
      uint32_t dsize = dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                          ? dimg->stencil_offset : dimg->size;
      uint64_t diova = dimg->iova;
      uint32_t dpitch = dimg->pitch;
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
         ndw = tu_a5xx_hw_emit_stencil_buf(tmp, dimg->stencil_iova,
                                           dimg->stencil_pitch,
                                           dimg->stencil_size);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      st->has_stencil = (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                         dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                         dimg->format == VK_FORMAT_S8_UINT);
   } else {
      ndw = tu_a5xx_hw_emit_depth_buf(tmp, 0, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      st->has_stencil = false;
   }

   uint32_t msaa_samples = (mrt_count > 0 && mrts[0]) ? mrts[0]->samples : (dimg ? dimg->samples : 1u);
   ndw = tu_a5xx_hw_emit_msaa(tmp, msaa_samples);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   st->mrt_count = mrt_count;
   st->mrt0_no_logic_op = (mrt_count > 0 && mrt_ivs[0] &&
                           (tu_a5xx_vk_fmt_is_srgb(mrt_ivs[0]->format) ||
                            vk_format_is_float(mrt_ivs[0]->format)));
   st->gfx_dirty = true;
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
   st->fb = fb;
   st->rp = rp;
   st->rp_area = pRenderPassBegin->renderArea;
   st->cur_subpass = 0;
   st->gfx_dirty = true;
   st->vtx_dirty = true;

   if (!fb || fb->attachment_count == 0)
      return;

   int color_idx = -1, depth_idx = -1;
   uint32_t color_count = 0;
   int color_idxs[8];
   if (rp && rp->subpass_count > 0) {
      const auto *sp = &rp->subpasses[0];
      for (uint32_t c = 0; c < sp->color_count; c++) {
         int32_t ca = sp->color_att[c];
         if (ca < 0 || (uint32_t)ca >= fb->attachment_count)
            continue;
         if (!fb->attachments[ca] || !fb->attachments[ca]->image)
            continue;
         if (color_idx < 0) color_idx = ca;
         if (color_count < 8u)
            color_idxs[color_count++] = ca;
      }
      if (sp->depth_att >= 0 && (uint32_t)sp->depth_att < fb->attachment_count &&
          fb->attachments[sp->depth_att] && fb->attachments[sp->depth_att]->image) {
         depth_idx = sp->depth_att;
      }
   }
   if (color_count == 0 && depth_idx < 0) {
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
   if (!ref)
      return;

   /* GMEM tile-based rendering fast path for large single-color (+ optional depth) passes */
   const struct tu_a5xx_image_view *civ = color_idx >= 0 ? fb->attachments[color_idx] : NULL;
   VkFormat cfmt = civ ? civ->format : (cimg ? cimg->format : VK_FORMAT_UNDEFINED);
   const char *gmem_env = getenv("TU_A5XX_GMEM");
   bool allow_gmem = (!gmem_env || gmem_env[0] != '0');
   bool gmem_ok = allow_gmem &&
      (!rp || (rp->subpass_count <= 1u && !rp->has_input_att && !rp->has_self_dep)) &&
      fb->width >= 256u && fb->height >= 256u &&
      color_count == 1u && cimg && cimg->cpp == 4u && cimg->samples == 1u &&
      fb->attachments[color_idx]->base_array_layer == 0u &&
      fb->attachments[color_idx]->base_mip_level == 0u &&
      (!dimg || (dimg->samples == 1u &&
                 fb->attachments[depth_idx]->base_array_layer == 0u &&
                 fb->attachments[depth_idx]->base_mip_level == 0u)) &&
      !vk_format_is_snorm(cfmt) && !tu_a5xx_vk_fmt_is_srgb(cfmt) &&
      !vk_format_is_int(cfmt) &&
      (!dimg || (!dimg->has_separate_stencil &&
                 (dimg->format == VK_FORMAT_D16_UNORM ||
                  dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                  dimg->format == VK_FORMAT_X8_D24_UNORM_PACK32 ||
                  dimg->format == VK_FORMAT_D32_SFLOAT))) &&
      (!rp || (uint32_t)color_idx >= rp->attachment_count ||
       rp->load_ops[color_idx] == VK_ATTACHMENT_LOAD_OP_CLEAR) &&
      (!dimg || !rp || (uint32_t)depth_idx >= rp->attachment_count ||
       rp->load_ops[depth_idx] != VK_ATTACHMENT_LOAD_OP_LOAD);

   if (gmem_ok) {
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
          rp->load_ops[depth_idx] == VK_ATTACHMENT_LOAD_OP_CLEAR &&
          (uint32_t)depth_idx < pRenderPassBegin->clearValueCount &&
          pRenderPassBegin->pClearValues) {
         const VkClearDepthStencilValue *ds =
            &pRenderPassBegin->pClearValues[depth_idx].depthStencil;
         st->gmem_clear_depth = true;
         st->gmem_clear_zs = tu_a5xx_pack_clear_depth_dword(
            dimg->format, ds->depth, ds->stencil);
         st->gmem_clear_zs_mask =
            (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT) ? 0x3u : 0x1u;
      }
      st->mrt_count = 1u;
      st->mrt0_no_logic_op = (cimg &&
                              (tu_a5xx_vk_fmt_is_srgb(cfmt) ||
                               vk_format_is_float(cfmt)));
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
      cimg ? cimg->size : 0, cimg ? tu_a5xx_vk_fmt_is_bgra(cfmt) : false);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (cimg) {
      uint32_t rb_fmt = 0, swap = 0;
      tu_a5xx_hw_vk_to_rb_fmt((uint32_t)cfmt, &rb_fmt, &swap);
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt, swap,
                                      tu_a5xx_vk_fmt_is_srgb(cfmt),
                                      c_iova, c_pitch, cimg->size);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   } else {
      ndw = tu_a5xx_hw_emit_color_rt0(tmp, 0xff, 0, false, 0, 0, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }

   if (color_count > 1u) {
      for (uint32_t m = 1; m < color_count; m++) {
         const struct tu_a5xx_image_view *miv = fb->attachments[color_idxs[m]];
         struct tu_a5xx_image *mi = miv->image;
         VkFormat m_vk_fmt = miv->format;
         uint32_t mfmt = 0, mswap = 0;
         tu_a5xx_hw_vk_to_rb_fmt((uint32_t)m_vk_fmt, &mfmt, &mswap);
         ndw = tu_a5xx_hw_emit_mrt_slot(tmp, m, mfmt, mswap,
                                        tu_a5xx_vk_fmt_is_srgb(m_vk_fmt),
                                        tu_a5xx_iv_iova(miv), tu_a5xx_iv_pitch(miv), mi->size);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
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
   st->mrt0_no_logic_op = (cimg &&
                           (tu_a5xx_vk_fmt_is_srgb(cfmt) ||
                            vk_format_is_float(cfmt)));
   st->has_stencil = dimg && (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT ||
                              dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
                              dimg->format == VK_FORMAT_S8_UINT);

   if (dimg) {
      uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
      uint32_t dsize = dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                          ? dimg->stencil_offset : dimg->size;
      uint64_t diova = dimg->iova;
      uint32_t dpitch = dimg->pitch;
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
         ndw = tu_a5xx_hw_emit_stencil_buf(tmp, dimg->stencil_iova,
                                           dimg->stencil_pitch,
                                           dimg->stencil_size);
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
            for (uint32_t fl = 0; fl < fb->layers; fl++) {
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
            for (uint32_t fl = 0; fl < fb->layers; fl++) {
               uint64_t liova = a_iova + (uint64_t)fl * a_stride;
               if ((int)a != color_idx || fl > 0) {
                  ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt_clr, swap_clr,
                                                  tu_a5xx_vk_fmt_is_srgb(afmt),
                                                  liova, a_pitch, aimg->size);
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
      if (rt0_dirty && cimg) {
         uint32_t rb_fmt_clr = 0, swap_clr = 0;
         tu_a5xx_hw_vk_to_rb_fmt((uint32_t)cfmt, &rb_fmt_clr, &swap_clr);
         ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt_clr, swap_clr,
                                         tu_a5xx_vk_fmt_is_srgb(cfmt),
                                         c_iova, c_pitch, cimg->size);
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
         struct tu_a5xx_image *adimg = fb->attachments[a]->image;
         bool clr_d = (rp->load_ops[a] == VK_ATTACHMENT_LOAD_OP_CLEAR);
         bool clr_s = (rp->stencil_load_ops[a] == VK_ATTACHMENT_LOAD_OP_CLEAR);
         if (!clr_d && !clr_s)
            continue;
         const VkClearDepthStencilValue *ds = &pRenderPassBegin->pClearValues[a].depthStencil;
         if ((clr_d || (clr_s && adimg->format == VK_FORMAT_D24_UNORM_S8_UINT)) &&
             adimg->format != VK_FORMAT_S8_UINT) {
            uint32_t val = tu_a5xx_pack_clear_depth_dword(adimg->format, ds->depth, ds->stencil);
            if (adimg->depth_linear) {
               tu_a5xx_clear_image_rect_cpu_dw_cmd(cmd, &cmd->cs, adimg, ra_x, ra_y, ra_w, ra_h, val);
            } else {
               if ((int)a != depth_idx) {
                  uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)adimg->format);
                  uint32_t dsize = adimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                                      ? adimg->stencil_offset : adimg->size;
                  ndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, adimg->iova, adimg->pitch, dsize);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
                  depth_dirty = true;
               }
               uint32_t zs_mask = 0;
               if (clr_d) zs_mask |= 0x1u;
               if (clr_s && adimg->format == VK_FORMAT_D24_UNORM_S8_UINT) zs_mask |= 0x2u;
               bool unaligned_zs = (ra_x & 15u) || (ra_y & 3u) || (ra_w & 15u) || (ra_h & 3u);
               if (unaligned_zs &&
                   tu_a5xx_clear_zs_rect_blit2d(cmd, adimg, ra_x, ra_y, ra_w, ra_h, val, zs_mask)) {
                  /* cleared with 1x1 granularity */
               } else {
                  ndw = tu_a5xx_hw_emit_clear_zs_rect(tmp, ra_x, ra_y, ra_w, ra_h,
                                                      val, zs_mask, cmd->device->global_bo->iova);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
               }
            }
            any_cleared = true;
         }
         if (clr_s && adimg->has_separate_stencil) {
            uint32_t sb = ds->stencil & 0xffu;
            uint32_t sval = sb | (sb << 8) | (sb << 16) | (sb << 24);
            bool full_st = (ra_x == 0 && ra_y == 0 &&
                            ra_w == adimg->width && ra_h == adimg->height);
            if (full_st) {
               uint32_t dwords = adimg->stencil_size / 4u;
               uint64_t dst = adimg->stencil_iova;
               uint32_t ctmp[2 + 64];
               while (dwords > 0) {
                  uint32_t chunk = MIN2(dwords, 64u);
                  unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, dst, sval, chunk);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                  dst += (uint64_t)chunk * 4u;
                  dwords -= chunk;
               }
            } else {
               uint32_t st_tile = adimg->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
               uint32_t fill_pitch = ALIGN_POT(ra_w, 64u);
               uint32_t fill_size = fill_pitch * ra_h;
               uint64_t fill_iova = (st_tile != 0u) ? tu_a5xx_get_staging_iova(cmd->device, fill_size) : 0;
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
                  uint32_t btmp[128];
                  unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                     btmp,
                     cmd->device->physical_device->info->highest_bank_bit,
                     cmd->device->physical_device->info->num_sp_cores,
                     1u, 0u /* TILE5_LINEAR */, st_tile,
                     fill_iova, fill_pitch, fill_size, ra_w, ra_h,
                     0u, 0u,
                     adimg->stencil_iova, adimg->stencil_pitch, adimg->stencil_size,
                     ra_x, ra_y, ra_w, ra_h);
                  tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
               } else {
                  for (uint32_t y = ra_y; y < ra_y + ra_h; y++) {
                     uint64_t row_addr = adimg->stencil_iova + (uint64_t)y * adimg->stencil_pitch + ra_x;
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
         uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
         uint32_t dsize = dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT
                             ? dimg->stencil_offset : dimg->size;
         uint64_t diova = dimg->iova;
         uint32_t dpitch = dimg->pitch;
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
            ndw = tu_a5xx_hw_emit_stencil_buf(tmp, dimg->stencil_iova,
                                              dimg->stencil_pitch,
                                              dimg->stencil_size);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
      if (any_cleared) {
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

static bool
tu_a5xx_emit_msaa_resolve_region(struct tu_cmd_buffer *cmd,
                                 const struct tu_a5xx_image *src,
                                 const struct tu_a5xx_image *dst,
                                 const VkImageResolve2 *rg);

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
      tu_a5xx_emit_msaa_resolve_region(cmd, src, dst, &rg);
      src->format = saved_src_fmt;
      dst->format = saved_dst_fmt;
      src->is_bgra = saved_src_bgra;
      dst->is_bgra = saved_dst_bgra;
      src->is_snorm = saved_src_snorm;
      dst->is_snorm = saved_dst_snorm;
      any = true;
   }
   if (any) {
      uint32_t tmp[16];
      unsigned ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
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

static struct tu_device *tu_a5xx_vsc_dev = NULL;
static struct tu_bo *tu_a5xx_vsc_size_bo = NULL;
static struct tu_bo *tu_a5xx_vsc_pipe_bo = NULL;
#define TU_A5XX_VSC_PIPE_STRIDE 0x10000u /* 64 KB per pipe, 1 MB total */

static bool
tu_a5xx_ensure_vsc_bos(struct tu_device *device)
{
   if (tu_a5xx_vsc_dev == device && tu_a5xx_vsc_size_bo && tu_a5xx_vsc_pipe_bo)
      return true;
   if (tu_a5xx_vsc_dev) {
      if (tu_a5xx_vsc_size_bo) tu_bo_finish(tu_a5xx_vsc_dev, tu_a5xx_vsc_size_bo);
      if (tu_a5xx_vsc_pipe_bo) tu_bo_finish(tu_a5xx_vsc_dev, tu_a5xx_vsc_pipe_bo);
   }
   tu_a5xx_vsc_size_bo = NULL;
   tu_a5xx_vsc_pipe_bo = NULL;
   tu_a5xx_vsc_dev = device;
   if (tu_bo_init_new(device, NULL, &tu_a5xx_vsc_size_bo, 4096u,
                      (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                      "a5xx_vsc_size") != VK_SUCCESS)
      return false;
   if (tu_bo_init_new(device, NULL, &tu_a5xx_vsc_pipe_bo,
                      16u * TU_A5XX_VSC_PIPE_STRIDE,
                      (enum tu_bo_alloc_flags)TU_BO_ALLOC_INTERNAL_RESOURCE,
                      "a5xx_vsc_pipe") != VK_SUCCESS) {
      tu_bo_finish(device, tu_a5xx_vsc_size_bo);
      tu_a5xx_vsc_size_bo = NULL;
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
      if (!rp->formats || !rp->load_ops || !rp->stencil_load_ops) {
         vk_free2(&device->vk.alloc, pAllocator, rp->formats);
         vk_free2(&device->vk.alloc, pAllocator, rp->load_ops);
         vk_free2(&device->vk.alloc, pAllocator, rp->stencil_load_ops);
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
   for (uint32_t s = 0; s < rp->subpass_count; s++) {
      const VkSubpassDescription2 *sp = &pCreateInfo->pSubpasses[s];
      uint32_t cc = MIN2(sp->colorAttachmentCount, 8u);
      rp->subpasses[s].color_count = cc;
      for (uint32_t c = 0; c < cc; c++) {
         uint32_t a = sp->pColorAttachments[c].attachment;
         rp->subpasses[s].color_att[c] =
            (a != VK_ATTACHMENT_UNUSED && a < rp->attachment_count) ? (int32_t)a : -1;
         uint32_t ra = sp->pResolveAttachments ? sp->pResolveAttachments[c].attachment : VK_ATTACHMENT_UNUSED;
         rp->subpasses[s].resolve_att[c] =
            (ra != VK_ATTACHMENT_UNUSED && ra < rp->attachment_count) ? (int32_t)ra : -1;
      }
      if (sp->inputAttachmentCount > 0)
         rp->has_input_att = true;
      if (sp->pDepthStencilAttachment &&
          sp->pDepthStencilAttachment->attachment != VK_ATTACHMENT_UNUSED &&
          sp->pDepthStencilAttachment->attachment < rp->attachment_count)
         rp->subpasses[s].depth_att = (int32_t)sp->pDepthStencilAttachment->attachment;
      else
         rp->subpasses[s].depth_att = -1;
   }
   for (uint32_t d = 0; d < pCreateInfo->dependencyCount; d++) {
      if (pCreateInfo->pDependencies[d].srcSubpass == pCreateInfo->pDependencies[d].dstSubpass)
         rp->has_self_dep = true;
   }
   *pRenderPass = tu_a5xx_render_pass_to_handle(rp);
   return VK_SUCCESS;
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
      bool allow_vsc = (!hwbin_env || hwbin_env[0] != '0');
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
            tmp, w, h, bw, bh, tu_a5xx_vsc_size_bo->iova,
            pipes, tu_a5xx_vsc_pipe_bo->iova, TU_A5XX_VSC_PIPE_STRIDE);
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
                  tu_a5xx_vsc_pipe_bo->iova + (uint64_t)pidx * TU_A5XX_VSC_PIPE_STRIDE,
                  tu_a5xx_vsc_size_bo->iova);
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

      ndw = tu_a5xx_hw_emit_gmem_fini(
         tmp, cmd->device->physical_device->info->num_sp_cores, ts_addr);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

      tu_cs_finish(&st->gmem_rp_cs);
      st->gmem_active = false;
      return;
   }
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   tu_a5xx_resolve_subpass(cmd, st);
   if (st) {
      st->rp = NULL;
      st->fb = NULL;
   }
}

static void
tu_a5xx_emit_pipe_stencil(struct tu_cs *cs,
                          struct tu_a5xx_cmd_state *st,
                          const struct tu_a5xx_pipeline *pipe)
{
   struct tu_a5xx_stencil_op_state sf = pipe->stencil_front;
   struct tu_a5xx_stencil_op_state sb = pipe->stencil_back;
   if (st->has_dyn_stencil_cmask[0]) sf.compare_mask = st->stencil_cmask[0];
   if (st->has_dyn_stencil_cmask[1]) sb.compare_mask = st->stencil_cmask[1];
   if (st->has_dyn_stencil_wmask[0]) sf.write_mask = st->stencil_wmask[0];
   if (st->has_dyn_stencil_wmask[1]) sb.write_mask = st->stencil_wmask[1];
   if (st->has_dyn_stencil_ref[0])   sf.reference = st->stencil_ref[0];
   if (st->has_dyn_stencil_ref[1])   sb.reference = st->stencil_ref[1];
   uint32_t tmp[16];
   unsigned ndw = tu_a5xx_hw_emit_stencil_state(
      tmp, pipe->stencil_test_enable && st->has_stencil, &sf, &sb);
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
   uint32_t tmp[8];
   unsigned ndw = tu_a5xx_hw_emit_depth_bias(
      tmp, depthBiasConstantFactor, depthBiasClamp, depthBiasSlopeFactor);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetViewport(VkCommandBuffer commandBuffer,
                       uint32_t firstViewport, uint32_t viewportCount,
                       const VkViewport *pViewports)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   const VkViewport *vp = &pViewports[0];
   st->vp_x = vp->x; st->vp_y = vp->y;
   st->vp_w = vp->width; st->vp_h = vp->height;
   st->vp_min_z = vp->minDepth; st->vp_max_z = vp->maxDepth;
   st->has_vp = true;
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_viewport_scissor(
      tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
      st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdSetScissor(VkCommandBuffer commandBuffer,
                      uint32_t firstScissor, uint32_t scissorCount,
                      const VkRect2D *pScissors)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   const VkRect2D *sc = &pScissors[0];
   st->sc_x = sc->offset.x; st->sc_y = sc->offset.y;
   st->sc_w = sc->extent.width; st->sc_h = sc->extent.height;
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_viewport_scissor(
      tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
      st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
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
      uint32_t blk = rng->ubo.block;
      uint64_t base_iova = 0;
      uint32_t blk_size = 0;
      if (v->constant_data_size > 0 && blk == const_state->consts_ubo.idx) {
         base_iova = shader_bo_iova + v->info.constant_data_offset;
         blk_size = v->constant_data_size;
      } else if (!rng->ubo.bindless && blk < ubo_count && ubo_addrs[blk]) {
         base_iova = ubo_addrs[blk];
         blk_size = ubo_sizes[blk];
      } else {
         continue;
      }
      if (rng->start >= blk_size)
         continue;
      uint32_t sz_bytes = rng->end - rng->start;
      uint32_t num_vec4 = sz_bytes / 16u;
      if (num_vec4 == 0)
         continue;
      unsigned ndw = tu_a5xx_hw_emit_const_bo(
         tmp, stage, rng->offset / 16u, num_vec4, base_iova + rng->start);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
   }
}

static void
tu_a5xx_emit_gfx_immediates(struct tu_cs *cs,
                            const struct ir3_shader_variant *v, bool is_fs)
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
      unsigned cndw = tu_a5xx_hw_emit_gfx_consts(
         const_buf, is_fs, base_reg + off, chunk, padded);
      tu_a5xx_emit_dwords(cs, const_buf, cndw);
   }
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
tu_a5xx_emit_vs_driver_params(struct tu_cs *cs,
                              const struct ir3_shader_variant *v,
                              uint32_t vtxid_base, uint32_t instid_base,
                              bool is_indexed)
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
   uint32_t dp_dwords = ALIGN_POT(const_state->num_driver_params, 4u);
   uint32_t dp_off =
      const_state->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
   uint32_t dp_vals[64] = {};
   memcpy(dp_vals, &dp, MIN2(sizeof(dp), (size_t)dp_dwords * 4u));
   uint32_t dp_buf[3 + 64];
   unsigned dndw = tu_a5xx_hw_emit_gfx_consts(
      dp_buf, false, dp_off, dp_dwords, dp_vals);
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
   }
   if (st->gfx_pipeline) {
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->vs_variant, 0);
      tu_a5xx_emit_push_consts(cs, st, st->gfx_pipeline->fs_variant, 1);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->vs_variant,
                              st->gfx_pipeline->vs_binary_bo.iova, 0,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_ubo_ranges(cs, st->gfx_pipeline->fs_variant,
                              st->gfx_pipeline->fs_binary_bo.iova, 1,
                              ubo_addrs, ubo_sizes, ubo_count);
      tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->vs_variant, 0);
      tu_a5xx_emit_storage_images(cs, st, st->gfx_pipeline->fs_variant, 1);
      uint64_t g_iova = st->gfx_pipeline->device->global_bo->iova;
      uint64_t bcolor_base = g_iova + gb_offset(bcolor_builtin);
      tu_a5xx_emit_sampled_textures(cs, st, 0, bcolor_base,
                                    g_iova + gb_offset(a5xx_tex_const[0]),
                                    g_iova + gb_offset(a5xx_tex_samp[0]));
      tu_a5xx_emit_sampled_textures(cs, st, 1, bcolor_base,
                                    g_iova + gb_offset(a5xx_tex_const[1]),
                                    g_iova + gb_offset(a5xx_tex_samp[1]));
   }
}

static void
tu_a5xx_emit_pipe_vp_sc(struct tu_cs *cs,
                        struct tu_a5xx_cmd_state *st,
                        const struct tu_a5xx_pipeline *pipe)
{
   bool changed = false;
   if (pipe->has_static_vp) {
      st->vp_x = pipe->static_vp.x;
      st->vp_y = pipe->static_vp.y;
      st->vp_w = pipe->static_vp.width;
      st->vp_h = pipe->static_vp.height;
      st->vp_min_z = pipe->static_vp.minDepth;
      st->vp_max_z = pipe->static_vp.maxDepth;
      st->has_vp = true;
      changed = true;
   }
   if (pipe->has_static_sc) {
      st->sc_x = pipe->static_sc.offset.x;
      st->sc_y = pipe->static_sc.offset.y;
      st->sc_w = pipe->static_sc.extent.width;
      st->sc_h = pipe->static_sc.extent.height;
      changed = true;
   }
   if (changed) {
      uint32_t tmp[32];
      unsigned ndw = tu_a5xx_hw_emit_viewport_scissor(
         tmp, st->vp_x, st->vp_y, st->vp_w, st->vp_h,
         st->vp_min_z, st->vp_max_z, st->sc_x, st->sc_y, st->sc_w, st->sc_h);
      tu_a5xx_emit_dwords(cs, tmp, ndw);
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

   if (st->gfx_dirty) {
      unsigned ndw = tu_a5xx_hw_emit_gfx_program(tmp, &pipe->gfx_hw_prog);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_raster(tmp, pipe->cull_mode, pipe->front_cw,
                                   pipe->line_width, pipe->depth_bias_enable,
                                   pipe->polygon_mode);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_bias(
         tmp,
         st->has_dyn_depth_bias ? st->depth_bias_constant : pipe->depth_bias_constant,
         st->has_dyn_depth_bias ? st->depth_bias_clamp : pipe->depth_bias_clamp,
         st->has_dyn_depth_bias ? st->depth_bias_slope : pipe->depth_bias_slope);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_state(tmp, pipe->depth_test_enable,
                                        pipe->depth_write_enable,
                                        pipe->depth_compare_op);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_stencil(&cmd->cs, st, pipe);
      uint32_t valid_mrt_masks = 0;
      for (uint32_t mi = 0; mi < 8u; mi++) {
         if (pipe->gfx_hw_prog.color_regid[mi] != (63u << 2))
            valid_mrt_masks |= ((pipe->mrt_write_masks >> (mi * 4u)) & 0xfu) << (mi * 4u);
      }
      ndw = tu_a5xx_hw_emit_blend_mrt0(tmp, pipe->blend_enable && !pipe->logic_op_enable,
                                       pipe->blend_src_c, pipe->blend_dst_c, pipe->blend_op_c,
                                       pipe->blend_src_a, pipe->blend_dst_a, pipe->blend_op_a,
                                       pipe->color_write_mask,
                                       st->has_dyn_blend_constants ? st->blend_constants : pipe->blend_constants,
                                       pipe->logic_op_enable && !st->mrt0_no_logic_op, pipe->logic_op,
                                       st->mrt_count,
                                       valid_mrt_masks,
                                       pipe->alpha_to_coverage, pipe->alpha_to_one,
                                       pipe->sample_mask,
                                       pipe->force_late_z ? (pipe->gfx_hw_prog.fragcoord_compmask ? 3u : 1u) : 0u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_fs_output_cntl(tmp, st->mrt_count,
                                           pipe->fs_writes_pos, pipe->fs_posz_regid,
                                           pipe->fs_writes_smask, pipe->fs_smask_regid);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_vp_sc(&cmd->cs, st, pipe);
      if (pipe->vs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->vs_variant, false);
      if (pipe->fs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->fs_variant, true);
      st->gfx_dirty = false;
      st->vtx_dirty = true;
   }
   if (st->vtx_dirty) {
      tu_a5xx_emit_vfd_if_needed(&cmd->cs, st, pipe);
      st->vtx_dirty = false;
   }
   tu_a5xx_emit_gfx_ubos(&cmd->cs, st);
   tu_a5xx_emit_gfx_ssbos(&cmd->cs, st);
   tu_a5xx_emit_vs_driver_params(&cmd->cs, pipe->vs_variant,
                                 firstVertex, firstInstance, false);

   unsigned ndw = tu_a5xx_hw_emit_draw(tmp, pipe->topology, vertexCount,
                                       instanceCount, firstVertex, firstInstance);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static void
tu_a5xx_copy_d24s8_masked(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_image *src,
                          struct tu_a5xx_image *dst,
                          const VkImageCopy2 *rg,
                          uint32_t mask);

static void
tu_a5xx_emit_ds_blit_region(struct tu_cmd_buffer *cmd,
                            struct tu_a5xx_image *src,
                            struct tu_a5xx_image *dst,
                            const VkImageBlit2 *rg);

static void
tu_a5xx_copy_image_region(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_image *src,
                          struct tu_a5xx_image *dst,
                          const VkImageCopy2 *rg)
{
   uint32_t smip = rg->srcSubresource.mipLevel;
   uint32_t dmip = rg->dstSubresource.mipLevel;
   if (smip >= src->mip_levels || dmip >= dst->mip_levels)
      return;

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
tu_a5xx_CmdCopyImage(VkCommandBuffer commandBuffer,
                     VkImage srcImage, VkImageLayout srcLayout,
                     VkImage dstImage, VkImageLayout dstLayout,
                     uint32_t regionCount, const VkImageCopy *pRegions)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, src, srcImage);
   VK_FROM_HANDLE(tu_a5xx_image, dst, dstImage);
   for (uint32_t r = 0; r < regionCount; r++) {
      VkImageCopy2 rg = {
         .sType = VK_STRUCTURE_TYPE_IMAGE_COPY_2,
         .srcSubresource = pRegions[r].srcSubresource,
         .srcOffset = pRegions[r].srcOffset,
         .dstSubresource = pRegions[r].dstSubresource,
         .dstOffset = pRegions[r].dstOffset,
         .extent = pRegions[r].extent,
      };
      tu_a5xx_copy_image_region(cmd, src, dst, &rg);
   }
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImage2(VkCommandBuffer commandBuffer,
                      const VkCopyImageInfo2 *pInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, src, pInfo->srcImage);
   VK_FROM_HANDLE(tu_a5xx_image, dst, pInfo->dstImage);
   for (uint32_t r = 0; r < pInfo->regionCount; r++)
      tu_a5xx_copy_image_region(cmd, src, dst, &pInfo->pRegions[r]);
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

/* -------------------------------------------------------------------------
 * CmdBlitImage / CmdBlitImage2 (2D fast path + 3D fullscreen-triangle blit)
 * ------------------------------------------------------------------------- */

struct tu_a5xx_blit_prog_set {
   struct tu_device *dev;
   bool ready;
   struct tu_suballoc_bo vs_bo;
   struct tu_suballoc_bo fs_bo[3];    /* 2D: 0=float, 1=uint, 2=sint */
   struct tu_suballoc_bo fs_bo_3d[3]; /* 3D: 0=float, 1=uint, 2=sint */
   struct tu_a5xx_gfx_prog prog[3];
   struct tu_a5xx_gfx_prog prog_3d[3];
   uint32_t vs_pc_reg;
   uint32_t fs_3d_pc_reg[3];
   struct ir3_shader *vs_sh;
   struct ir3_shader_variant *vs_v;
   struct ir3_shader *fs_sh[3];
   struct ir3_shader_variant *fs_v[3];
   struct ir3_shader *fs_sh_3d[3];
   struct ir3_shader_variant *fs_v_3d[3];
};

static struct tu_a5xx_blit_prog_set tu_a5xx_blit_progs;

static bool
tu_a5xx_ensure_blit_progs(struct tu_device *device)
{
   struct tu_a5xx_blit_prog_set *bp = &tu_a5xx_blit_progs;
   if (bp->ready && bp->dev == device)
      return true;
   bp->ready = false;
   bp->dev = device;

   const nir_shader_compiler_options *nir_opts =
      ir3_get_compiler_options(device->compiler);

   /* VS: fullscreen triangle with UV computed from push constant vec4(u0, v0, du, dv) */
   nir_builder vb = nir_builder_init_simple_shader(MESA_SHADER_VERTEX, nir_opts,
                                                   "a5xx_blit_vs");
   vb.shader->info.num_ubos = 0;

   nir_variable *pos_var =
      nir_variable_create(vb.shader, nir_var_shader_out, glsl_vec4_type(), "gl_Position");
   pos_var->data.location = VARYING_SLOT_POS;
   nir_variable *uv_var =
      nir_variable_create(vb.shader, nir_var_shader_out, glsl_vec2_type(), "uv");
   uv_var->data.location = VARYING_SLOT_VAR0;

   nir_def *vid = nir_load_vertex_id_zero_base(&vb);
   nir_def *x = nir_bcsel(&vb, nir_ieq_imm(&vb, vid, 1),
                          nir_imm_float(&vb, 3.0f), nir_imm_float(&vb, -1.0f));
   nir_def *y = nir_bcsel(&vb, nir_ieq_imm(&vb, vid, 2),
                          nir_imm_float(&vb, 3.0f), nir_imm_float(&vb, -1.0f));
   nir_store_var(&vb, pos_var,
                 nir_vec4(&vb, x, y, nir_imm_float(&vb, 0.0f), nir_imm_float(&vb, 1.0f)),
                 0xf);

   nir_def *pc = nir_load_const_ir3(&vb, 4, 32, nir_imm_int(&vb, 0), .base = 0);
   nir_def *tx = nir_fadd_imm(&vb, nir_fmul_imm(&vb, x, 0.5f), 0.5f);
   nir_def *ty = nir_fadd_imm(&vb, nir_fmul_imm(&vb, y, 0.5f), 0.5f);
   nir_def *u = nir_fadd(&vb, nir_fmul(&vb, tx, nir_channel(&vb, pc, 2)), nir_channel(&vb, pc, 0));
   nir_def *v = nir_fadd(&vb, nir_fmul(&vb, ty, nir_channel(&vb, pc, 3)), nir_channel(&vb, pc, 1));
   nir_store_var(&vb, uv_var, nir_vec2(&vb, u, v), 0x3);

   NIR_PASS(_, vb.shader, nir_lower_system_values);
   ir3_nir_lower_io_vars_to_temporaries(vb.shader);
   nir_assign_io_var_locations(vb.shader, nir_var_shader_in);
   nir_assign_io_var_locations(vb.shader, nir_var_shader_out);
   ir3_nir_lower_io(vb.shader);
   nir_shader_gather_info(vb.shader, nir_shader_get_entrypoint(vb.shader));

   struct ir3_shader_options vs_opts = {};
   vs_opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
   vs_opts.push_consts_dwords = 16;
   ir3_const_alloc(&vs_opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 4, 4);
   struct ir3_shader *vs_sh = ir3_shader_from_nir(device->compiler, vb.shader, &vs_opts);
   if (!vs_sh)
      return false;
   struct ir3_shader_key vs_key = {};
   struct ir3_shader_variant *vs_v = ir3_shader_create_variant(vs_sh, &vs_key, false);
   if (!vs_v) {
      ir3_shader_destroy(vs_sh);
      return false;
   }
   uint32_t vs_bin_bytes = vs_v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&bp->vs_bo, &device->pipeline_suballoc,
                                       MAX2(vs_bin_bytes, vs_v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(vs_sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&bp->vs_bo), vs_v->bin, vs_bin_bytes);
   bp->vs_sh = vs_sh;
   bp->vs_v = vs_v;
   bp->vs_pc_reg =
      ir3_const_state(vs_v)->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;

   static const nir_alu_type types[3] = {
      nir_type_float32, nir_type_uint32, nir_type_int32,
   };
   static const char *names[3] = {
      "a5xx_blit_fs_f32", "a5xx_blit_fs_u32", "a5xx_blit_fs_i32",
   };
   static const char *names_3d[3] = {
      "a5xx_blit_fs3d_f32", "a5xx_blit_fs3d_u32", "a5xx_blit_fs3d_i32",
   };
   const struct glsl_type *out_types[3] = {
      glsl_vec4_type(), glsl_uvec4_type(), glsl_ivec4_type(),
   };

   for (int is_3d = 0; is_3d < 2; is_3d++) {
      for (int t = 0; t < 3; t++) {
         nir_builder fb = nir_builder_init_simple_shader(
            MESA_SHADER_FRAGMENT, nir_opts, "%s", is_3d ? names_3d[t] : names[t]);
         nir_variable *fuv =
            nir_variable_create(fb.shader, nir_var_shader_in, glsl_vec2_type(), "uv");
         fuv->data.location = VARYING_SLOT_VAR0;
         nir_variable *fout =
            nir_variable_create(fb.shader, nir_var_shader_out, out_types[t], "color");
         fout->data.location = FRAG_RESULT_DATA0;

         nir_def *coord = nir_load_var(&fb, fuv);
         if (is_3d) {
            nir_def *w = nir_load_const_ir3(&fb, 1, 32, nir_imm_int(&fb, 0), .base = 0);
            coord = nir_vec3(&fb, nir_channel(&fb, coord, 0), nir_channel(&fb, coord, 1), w);
         }

         nir_tex_instr *tex = nir_tex_instr_create(fb.shader, 1);
         tex->op = nir_texop_tex;
         tex->sampler_dim = is_3d ? GLSL_SAMPLER_DIM_3D : GLSL_SAMPLER_DIM_2D;
         tex->coord_components = is_3d ? 3 : 2;
         tex->dest_type = types[t];
         tex->texture_index = 0;
         tex->sampler_index = 0;
         tex->src[0] = nir_tex_src_for_ssa(nir_tex_src_coord, coord);
         nir_def_init(&tex->instr, &tex->def, 4, 32);
         nir_builder_instr_insert(&fb, &tex->instr);
         nir_store_var(&fb, fout, &tex->def, 0xf);

         ir3_nir_lower_io_vars_to_temporaries(fb.shader);
         nir_assign_io_var_locations(fb.shader, nir_var_shader_in);
         nir_assign_io_var_locations(fb.shader, nir_var_shader_out);
         ir3_nir_lower_io(fb.shader);
         nir_shader_gather_info(fb.shader, nir_shader_get_entrypoint(fb.shader));

         struct ir3_shader_options fs_opts = {};
         if (is_3d) {
            fs_opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
            fs_opts.push_consts_dwords = 16;
            ir3_const_alloc(&fs_opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 4, 4);
         }
         struct ir3_shader *fs_sh = ir3_shader_from_nir(device->compiler, fb.shader, &fs_opts);
         if (!fs_sh)
            return false;
         struct ir3_shader_key fs_key = {};
         struct ir3_shader_variant *fs_v = ir3_shader_create_variant(fs_sh, &fs_key, false);
         if (!fs_v) {
            ir3_shader_destroy(fs_sh);
            return false;
         }
         uint32_t fs_bin_bytes = fs_v->info.sizedwords * 4;
         struct tu_suballoc_bo *fs_bo = is_3d ? &bp->fs_bo_3d[t] : &bp->fs_bo[t];
         res = tu_suballoc_bo_alloc(fs_bo, &device->pipeline_suballoc,
                                    MAX2(fs_bin_bytes, fs_v->info.size), 128);
         if (res != VK_SUCCESS) {
            ir3_shader_destroy(fs_sh);
            return false;
         }
         memcpy(tu_suballoc_bo_map(fs_bo), fs_v->bin, fs_bin_bytes);
         if (is_3d) {
            bp->fs_sh_3d[t] = fs_sh;
            bp->fs_v_3d[t] = fs_v;
            bp->fs_3d_pc_reg[t] =
               ir3_const_state(fs_v)->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
         } else {
            bp->fs_sh[t] = fs_sh;
            bp->fs_v[t] = fs_v;
         }

         struct tu_a5xx_gfx_prog *gp = is_3d ? &bp->prog_3d[t] : &bp->prog[t];
         memset(gp, 0, sizeof(*gp));
         gp->vs.shader_iova = bp->vs_bo.iova;
         gp->vs.instrlen = vs_v->instrlen;
         gp->vs.constlen = ALIGN_POT(vs_v->constlen, 4);
         gp->vs.max_reg = vs_v->info.max_reg;
         gp->vs.max_half_reg = vs_v->info.max_half_reg;
         gp->vs.branchstack = ir3_shader_branchstack_hw(vs_v);
         gp->fs.shader_iova = fs_bo->iova;
         gp->fs.instrlen = fs_v->instrlen;
         gp->fs.constlen = ALIGN_POT(fs_v->constlen, 4);
         gp->fs.max_reg = fs_v->info.max_reg;
         gp->fs.max_half_reg = fs_v->info.max_half_reg;
         gp->fs.branchstack = ir3_shader_branchstack_hw(fs_v);
         gp->fs.double_threadsize = fs_v->info.double_threadsize;

         gp->vertex_regid = ir3_find_sysval_regid(vs_v, SYSTEM_VALUE_VERTEX_ID_ZERO_BASE);
         gp->instance_regid = (63u << 2);
         gp->pos_regid = ir3_find_output_regid(vs_v, VARYING_SLOT_POS);
         gp->face_regid = (63u << 2);
         gp->samp_id_regid = (63u << 2);
         gp->samp_mask_regid = (63u << 2);
         gp->coord_regid = (63u << 2);
         gp->zwcoord_regid = (63u << 2);
         gp->fs_total_in = fs_v->total_in;
         gp->fragcoord_compmask = fs_v->fragcoord_compmask;
         gp->fs_need_pixlod = fs_v->need_pixlod;
         gp->fs_need_full_quad = fs_v->need_full_quad;
         for (int k = 0; k < 6; k++)
            gp->ij_regid[k] = (63u << 2);
         gp->ij_regid[0] = ir3_find_sysval_regid(fs_v, SYSTEM_VALUE_BARYCENTRIC_PERSP_PIXEL);
         for (int k = 0; k < 8; k++)
            gp->color_regid[k] = (63u << 2);
         gp->color_regid[0] = ir3_find_output_regid(fs_v, FRAG_RESULT_DATA0);

         struct ir3_shader_linkage l = {};
         ir3_link_shaders(&l, vs_v, fs_v, true);
         memcpy(gp->varmask, l.varmask, sizeof(gp->varmask));
         gp->pos_loc = l.max_loc;
         if (gp->pos_regid != (63u << 2))
            ir3_link_add(&l, VARYING_SLOT_POS, gp->pos_regid, 0xf, l.max_loc);
         gp->psize_loc = 0xffu;
         gp->writes_psize = false;
         gp->vs_out_cnt = MIN2(l.cnt, 32u);
         gp->max_loc = l.max_loc;
         for (unsigned k = 0; k < gp->vs_out_cnt; k++) {
            gp->vs_out_regid[k] = l.var[k].regid;
            gp->vs_out_compmask[k] = l.var[k].compmask;
            gp->vs_out_loc[k] = l.var[k].loc;
         }
      }
   }

   bp->ready = true;
   return true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBlitImage2(VkCommandBuffer commandBuffer,
                      const VkBlitImageInfo2 *pBlitImageInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, src, pBlitImageInfo->srcImage);
   VK_FROM_HANDLE(tu_a5xx_image, dst, pBlitImageInfo->dstImage);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, true);
   uint32_t tmp[256];

   if (src->is_depth || dst->is_depth) {
      if (src->is_depth && dst->is_depth && src->format == dst->format) {
         dst->depth_linear = src->depth_linear;
         for (uint32_t r = 0; r < pBlitImageInfo->regionCount; r++) {
            const VkImageBlit2 *rg = &pBlitImageInfo->pRegions[r];
            int32_t sx0 = rg->srcOffsets[0].x, sy0 = rg->srcOffsets[0].y;
            int32_t sx1 = rg->srcOffsets[1].x, sy1 = rg->srcOffsets[1].y;
            int32_t dx0 = rg->dstOffsets[0].x, dy0 = rg->dstOffsets[0].y;
            int32_t dx1 = rg->dstOffsets[1].x, dy1 = rg->dstOffsets[1].y;
            uint32_t sw = (uint32_t)abs(sx1 - sx0);
            uint32_t sh = (uint32_t)abs(sy1 - sy0);
            uint32_t dw = (uint32_t)abs(dx1 - dx0);
            uint32_t dh = (uint32_t)abs(dy1 - dy0);
            if (sw == dw && sh == dh && sx0 < sx1 && sy0 < sy1 && dx0 < dx1 && dy0 < dy1) {
               VkImageCopy2 crg = {
                  .sType = VK_STRUCTURE_TYPE_IMAGE_COPY_2,
                  .srcSubresource = rg->srcSubresource,
                  .srcOffset = { sx0, sy0, rg->srcOffsets[0].z },
                  .dstSubresource = rg->dstSubresource,
                  .dstOffset = { dx0, dy0, rg->dstOffsets[0].z },
                  .extent = { dw, dh, (uint32_t)MAX2(1, abs(rg->dstOffsets[1].z - rg->dstOffsets[0].z)) },
               };
               tu_a5xx_copy_image_region(cmd, src, dst, &crg);
            } else {
               tu_a5xx_emit_ds_blit_region(cmd, src, dst, rg);
            }
         }
         unsigned ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      return;
   }

   bool is_uint = vk_format_is_uint(dst->format) && vk_format_is_uint(src->format);
   bool is_sint = vk_format_is_sint(dst->format) && vk_format_is_sint(src->format);
   int prog_idx = is_uint ? 1 : (is_sint ? 2 : 0);

   bool progs_ok = tu_a5xx_ensure_blit_progs(cmd->device);

   for (uint32_t r = 0; r < pBlitImageInfo->regionCount; r++) {
      const VkImageBlit2 *rg = &pBlitImageInfo->pRegions[r];
      int32_t sx0 = rg->srcOffsets[0].x, sy0 = rg->srcOffsets[0].y, sz0 = rg->srcOffsets[0].z;
      int32_t sx1 = rg->srcOffsets[1].x, sy1 = rg->srcOffsets[1].y, sz1 = rg->srcOffsets[1].z;
      int32_t dx0 = rg->dstOffsets[0].x, dy0 = rg->dstOffsets[0].y, dz0 = rg->dstOffsets[0].z;
      int32_t dx1 = rg->dstOffsets[1].x, dy1 = rg->dstOffsets[1].y, dz1 = rg->dstOffsets[1].z;

      /* Normalize dst rect to positive extent, flipping src accordingly. */
      if (dx0 > dx1) {
         int32_t t = dx0; dx0 = dx1; dx1 = t;
         t = sx0; sx0 = sx1; sx1 = t;
      }
      if (dy0 > dy1) {
         int32_t t = dy0; dy0 = dy1; dy1 = t;
         t = sy0; sy0 = sy1; sy1 = t;
      }
      if (dz0 > dz1) {
         int32_t t = dz0; dz0 = dz1; dz1 = t;
         t = sz0; sz0 = sz1; sz1 = t;
      }
      uint32_t dw = (uint32_t)(dx1 - dx0);
      uint32_t dh = (uint32_t)(dy1 - dy0);
      uint32_t dd = (src->is_3d || dst->is_3d) ? (uint32_t)(dz1 - dz0) : 1u;
      if (dw == 0 || dh == 0 || dd == 0)
         continue;

      uint32_t smip = rg->srcSubresource.mipLevel;
      uint32_t dmip = rg->dstSubresource.mipLevel;
      uint32_t sw_full = MAX2(1u, src->width >> smip);
      uint32_t sh_full = MAX2(1u, src->height >> smip);
      uint32_t sd_full = MAX2(1u, src->depth >> smip);
      uint32_t dw_full = MAX2(1u, dst->width >> dmip);
      uint32_t dh_full = MAX2(1u, dst->height >> dmip);
      uint32_t spitch = src->mip_pitch[smip] ? src->mip_pitch[smip] : src->pitch;
      uint32_t dpitch = dst->mip_pitch[dmip] ? dst->mip_pitch[dmip] : dst->pitch;
      uint32_t src_off_mip = src->mip_offset[smip];
      uint32_t dst_off_mip = dst->mip_offset[dmip];

      bool use_3d = src->is_3d;
      uint32_t layers = (src->is_3d || dst->is_3d) ? 1u : rg->dstSubresource.layerCount;
      bool can_2d = false; /* Always use 3D blit path for correct subrect/filter handling. */

      for (uint32_t l = 0; l < layers; l++) {
         for (uint32_t z = 0; z < dd; z++) {
            uint32_t slayer = rg->srcSubresource.baseArrayLayer + l;
            uint32_t dlayer = rg->dstSubresource.baseArrayLayer + l;
            uint64_t siova = src->iova + src_off_mip +
                             (src->is_3d ? 0ULL : (uint64_t)slayer * src->layer_size);
            uint64_t diova = dst->iova + dst_off_mip +
                             (dst->is_3d ? (uint64_t)(dz0 + z) * dst->mip_slice_size[dmip]
                                         : (uint64_t)dlayer * dst->layer_size);

            if (can_2d) {
               unsigned ndw = tu_a5xx_hw_emit_blit_2d(
                  tmp, cmd->device->physical_device->info->highest_bank_bit,
                  cmd->device->physical_device->info->num_sp_cores,
                  src->cpp, 0u /* LINEAR */, 0u /* LINEAR */,
                  siova, spitch, src->layer_size, sw_full, sh_full,
                  (uint32_t)sx0, (uint32_t)sy0,
                  diova, dpitch, dst->layer_size,
                  (uint32_t)dx0, (uint32_t)dy0, dw, dh);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
               continue;
            }

            if (!progs_ok)
               continue;

            struct tu_a5xx_blit_prog_set *bp = &tu_a5xx_blit_progs;
            struct tu_a5xx_gfx_prog *gp = use_3d ? &bp->prog_3d[prog_idx] : &bp->prog[prog_idx];
            struct ir3_shader_variant *fsv = use_3d ? bp->fs_v_3d[prog_idx] : bp->fs_v[prog_idx];
            uint32_t rb_fmt = 0, rb_swap = 0;
            tu_a5xx_hw_vk_to_rb_fmt((uint32_t)dst->format, &rb_fmt, &rb_swap);
            uint32_t dsize = dpitch * dh_full;

            unsigned ndw = tu_a5xx_hw_emit_sysmem_prep(
               tmp, cmd->device->physical_device->info->num_sp_cores,
               dw_full, dh_full, diova, dpitch, dsize, dst->is_bgra);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            ndw = tu_a5xx_hw_emit_color_rt0(tmp, rb_fmt, rb_swap,
                                            tu_a5xx_vk_fmt_is_srgb(dst->format),
                                            diova, dpitch, dsize);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            ndw = tu_a5xx_hw_emit_depth_state(tmp, false, false, VK_COMPARE_OP_ALWAYS);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_stencil_state(tmp, false, NULL, NULL);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_raster(tmp, VK_CULL_MODE_NONE, false, 1.0f, false,
                                         VK_POLYGON_MODE_FILL);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            float zero_bc[4] = {};
            ndw = tu_a5xx_hw_emit_blend_mrt0(tmp, false, 0, 0, 0, 0, 0, 0, 0xf,
                                             zero_bc, false, 0, 1, 0xfu,
                                             false, false, 0xffffu, false);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_viewport_scissor(
               tmp, (float)dx0, (float)dy0, (float)dw, (float)dh, 0.0f, 1.0f,
               (uint32_t)dx0, (uint32_t)dy0, dw, dh);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            ndw = tu_a5xx_hw_emit_gfx_program(tmp, gp);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            tu_a5xx_emit_gfx_immediates(&cmd->cs, bp->vs_v, false);
            tu_a5xx_emit_gfx_immediates(&cmd->cs, fsv, true);

            float u0 = (float)sx0 / (float)sw_full;
            float v0 = (float)sy0 / (float)sh_full;
            float u1 = (float)sx1 / (float)sw_full;
            float v1 = (float)sy1 / (float)sh_full;
            float pc[4] = { u0, v0, u1 - u0, v1 - v0 };
            ndw = tu_a5xx_hw_emit_gfx_consts(tmp, false, bp->vs_pc_reg, 4, (const uint32_t *)pc);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            if (use_3d) {
               float w0 = (float)sz0 / (float)sd_full;
               float w1 = (float)sz1 / (float)sd_full;
               float tz = ((float)z + 0.5f) / (float)dd;
               float fpc[4] = { w0 + tz * (w1 - w0), 0.0f, 0.0f, 0.0f };
               ndw = tu_a5xx_hw_emit_gfx_consts(tmp, true, bp->fs_3d_pc_reg[prog_idx],
                                                4, (const uint32_t *)fpc);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            }

            ndw = tu_a5xx_hw_emit_vfd(tmp, 0, NULL);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            uint32_t flt = pBlitImageInfo->filter == VK_FILTER_LINEAR ? 1u : 0u;
            ndw = tu_a5xx_hw_emit_sampled_image(
               tmp, 1, 0, (uint32_t)src->format,
               use_3d ? 3u /* A5XX_TEX_3D */ : 1u /* A5XX_TEX_2D */,
               sw_full, sh_full, use_3d ? sd_full : 1u, spitch,
               use_3d ? src->mip_slice_size[smip] : src->layer_size,
               use_3d ? src->mip_slice_size[smip] : 0u,
               1, src->pitch_align, 1,
               VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
               VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
               siova, false);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_sampler(
               tmp, 1, 0, flt, flt, 0,
               VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
               VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
               VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
               0.0f, 0.0f, 0.0f, false, 0, false, false, 1.0f, 0u);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_tex_count(tmp, 1, 1);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            ndw = tu_a5xx_hw_emit_draw(tmp, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                       3, 1, 0, 0);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

            ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
   }

   st->gfx_dirty = true;
   st->vtx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBlitImage(VkCommandBuffer commandBuffer,
                     VkImage srcImage, VkImageLayout srcImageLayout,
                     VkImage dstImage, VkImageLayout dstImageLayout,
                     uint32_t regionCount, const VkImageBlit *pRegions,
                     VkFilter filter)
{
   VkImageBlit2 r2[16];
   uint32_t n = 0;
   while (n < regionCount) {
      uint32_t batch = MIN2(regionCount - n, 16u);
      for (uint32_t i = 0; i < batch; i++) {
         r2[i].sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2;
         r2[i].pNext = NULL;
         r2[i].srcSubresource = pRegions[n + i].srcSubresource;
         r2[i].srcOffsets[0] = pRegions[n + i].srcOffsets[0];
         r2[i].srcOffsets[1] = pRegions[n + i].srcOffsets[1];
         r2[i].dstSubresource = pRegions[n + i].dstSubresource;
         r2[i].dstOffsets[0] = pRegions[n + i].dstOffsets[0];
         r2[i].dstOffsets[1] = pRegions[n + i].dstOffsets[1];
      }
      VkBlitImageInfo2 info = {
         .sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2,
         .srcImage = srcImage,
         .srcImageLayout = srcImageLayout,
         .dstImage = dstImage,
         .dstImageLayout = dstImageLayout,
         .regionCount = batch,
         .pRegions = r2,
         .filter = filter,
      };
      tu_a5xx_CmdBlitImage2(commandBuffer, &info);
      n += batch;
   }
}

enum tu_a5xx_resolve_mode {
   TU_RESOLVE_UNORM8_4 = 0,
   TU_RESOLVE_UNORM8_2,
   TU_RESOLVE_UNORM8_1,
   TU_RESOLVE_SNORM8_4,
   TU_RESOLVE_SNORM8_2,
   TU_RESOLVE_SNORM8_1,
   TU_RESOLVE_SRGB8_4,
   TU_RESOLVE_UNORM16_4,
   TU_RESOLVE_UNORM16_1,
   TU_RESOLVE_SNORM16_4,
   TU_RESOLVE_SNORM16_1,
   TU_RESOLVE_F16_4,
   TU_RESOLVE_F16_1,
   TU_RESOLVE_F32,
   TU_RESOLVE_SAMPLE0_32,
   TU_RESOLVE_SAMPLE0_16,
   TU_RESOLVE_SAMPLE0_8,
   TU_RESOLVE_RGB565,
   TU_RESOLVE_A2RGB10,
   TU_RESOLVE_MODE_COUNT,
};

struct tu_a5xx_resolve_cs_entry {
   struct tu_suballoc_bo bo;
   struct tu_a5xx_cs_prog prog;
   uint32_t pc_reg;
   uint32_t imm_base_reg;
   uint32_t imm_sz_dw;
   uint32_t imm_values[64];
   bool ready;
};

static struct tu_device *tu_a5xx_msaa_resolve_dev = NULL;
static struct tu_a5xx_resolve_cs_entry tu_a5xx_msaa_resolve_cs[TU_RESOLVE_MODE_COUNT][2];

static enum tu_a5xx_resolve_mode
tu_a5xx_vk_to_resolve_mode(VkFormat fmt, uint32_t cpp, uint32_t *out_nwords, uint32_t *out_px_per_wg)
{
   *out_nwords = 1u;
   *out_px_per_wg = 1u;
   switch (fmt) {
   case VK_FORMAT_R8G8B8A8_UNORM:
   case VK_FORMAT_B8G8R8A8_UNORM:
   case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
      return TU_RESOLVE_UNORM8_4;
   case VK_FORMAT_R8G8_UNORM:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_UNORM8_2;
   case VK_FORMAT_R8_UNORM:
      *out_px_per_wg = 4u;
      return TU_RESOLVE_UNORM8_1;
   case VK_FORMAT_R8G8B8A8_SNORM:
   case VK_FORMAT_B8G8R8A8_SNORM:
   case VK_FORMAT_A8B8G8R8_SNORM_PACK32:
      return TU_RESOLVE_SNORM8_4;
   case VK_FORMAT_R8G8_SNORM:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_SNORM8_2;
   case VK_FORMAT_R8_SNORM:
      *out_px_per_wg = 4u;
      return TU_RESOLVE_SNORM8_1;
   case VK_FORMAT_R8G8B8A8_SRGB:
   case VK_FORMAT_B8G8R8A8_SRGB:
   case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
      return TU_RESOLVE_SRGB8_4;
   case VK_FORMAT_R16_UNORM:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_UNORM16_1;
   case VK_FORMAT_R16G16_UNORM:
   case VK_FORMAT_R16G16B16A16_UNORM:
      *out_nwords = cpp / 4u;
      return TU_RESOLVE_UNORM16_4;
   case VK_FORMAT_R16_SNORM:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_SNORM16_1;
   case VK_FORMAT_R16G16_SNORM:
   case VK_FORMAT_R16G16B16A16_SNORM:
      *out_nwords = cpp / 4u;
      return TU_RESOLVE_SNORM16_4;
   case VK_FORMAT_R16_SFLOAT:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_F16_1;
   case VK_FORMAT_R16G16_SFLOAT:
   case VK_FORMAT_R16G16B16A16_SFLOAT:
      *out_nwords = cpp / 4u;
      return TU_RESOLVE_F16_4;
   case VK_FORMAT_R32_SFLOAT:
   case VK_FORMAT_R32G32_SFLOAT:
   case VK_FORMAT_R32G32B32A32_SFLOAT:
      *out_nwords = cpp / 4u;
      return TU_RESOLVE_F32;
   case VK_FORMAT_R5G6B5_UNORM_PACK16:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_RGB565;
   case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
   case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
      return TU_RESOLVE_A2RGB10;
   default:
      if (vk_format_is_int(fmt)) {
         if (cpp == 1u) {
            *out_px_per_wg = 4u;
            return TU_RESOLVE_SAMPLE0_8;
         } else if (cpp == 2u) {
            *out_px_per_wg = 2u;
            return TU_RESOLVE_SAMPLE0_16;
         } else if (cpp % 4u == 0u) {
            *out_nwords = cpp / 4u;
            return TU_RESOLVE_SAMPLE0_32;
         }
      }
      return TU_RESOLVE_MODE_COUNT;
   }
}

static nir_def *
tu_a5xx_resolve_fpow(nir_builder *b, nir_def *x, float y)
{
   return nir_fexp2(b, nir_fmul_imm(b, nir_flog2(b, nir_fmax(b, x, nir_imm_float(b, 1e-10f))), y));
}

static nir_def *
tu_a5xx_resolve_srgb_to_lin(nir_builder *b, nir_def *c)
{
   nir_def *u = nir_fmul_imm(b, c, 1.0f / 255.0f);
   nir_def *lo = nir_fmul_imm(b, u, 1.0f / 12.92f);
   nir_def *hi = tu_a5xx_resolve_fpow(b, nir_fmul_imm(b, nir_fadd_imm(b, u, 0.055f), 1.0f / 1.055f), 2.4f);
   return nir_bcsel(b, nir_fle_imm(b, u, 0.04045f), lo, hi);
}

static nir_def *
tu_a5xx_resolve_lin_to_srgb(nir_builder *b, nir_def *v)
{
   v = nir_fsat(b, v);
   nir_def *lo = nir_fmul_imm(b, v, 12.92f);
   nir_def *hi = nir_fadd_imm(b, nir_fmul_imm(b, tu_a5xx_resolve_fpow(b, v, 1.0f / 2.4f), 1.055f), -0.055f);
   return nir_fsat(b, nir_bcsel(b, nir_fle_imm(b, v, 0.0031308f), lo, hi));
}

static nir_def *
tu_a5xx_resolve_combine(nir_builder *b, enum tu_a5xx_resolve_mode mode,
                        uint32_t nsamp, uint32_t samp_shift, nir_def *s[4])
{
   uint32_t round_bias = nsamp / 2u;
   float inv_n = 1.0f / (float)nsamp;

   switch (mode) {
   case TU_RESOLVE_SAMPLE0_32:
   case TU_RESOLVE_SAMPLE0_16:
   case TU_RESOLVE_SAMPLE0_8:
      return s[0];

   case TU_RESOLVE_UNORM8_4:
   case TU_RESOLVE_UNORM8_2:
   case TU_RESOLVE_UNORM8_1: {
      uint32_t nc = (mode == TU_RESOLVE_UNORM8_4) ? 4u : (mode == TU_RESOLVE_UNORM8_2 ? 2u : 1u);
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < nc; c++) {
         nir_def *sum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            sum = nir_iadd(b, sum, nir_iand_imm(b, nir_ushr_imm(b, s[i], c * 8u), 0xffu));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, sum, samp_shift), c * 8u));
      }
      return out;
   }

   case TU_RESOLVE_SNORM8_4:
   case TU_RESOLVE_SNORM8_2:
   case TU_RESOLVE_SNORM8_1: {
      uint32_t nc = (mode == TU_RESOLVE_SNORM8_4) ? 4u : (mode == TU_RESOLVE_SNORM8_2 ? 2u : 1u);
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < nc; c++) {
         nir_def *sum = nir_imm_float(b, 0.0f);
         for (uint32_t i = 0; i < nsamp; i++) {
            nir_def *ch = nir_ishr_imm(b, nir_ishl_imm(b, nir_ushr_imm(b, s[i], c * 8u), 24), 24);
            nir_def *f = nir_fmax(b, nir_fmin(b, nir_fmul_imm(b, nir_i2f32(b, ch), 1.0f / 127.0f),
                                              nir_imm_float(b, 1.0f)), nir_imm_float(b, -1.0f));
            sum = nir_fadd(b, sum, f);
         }
         nir_def *avg = nir_fmul_imm(b, sum, inv_n * 127.0f);
         nir_def *q = nir_f2i32(b, nir_fround_even(b, avg));
         q = nir_imax(b, nir_imin(b, q, nir_imm_int(b, 127)), nir_imm_int(b, -127));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_iand_imm(b, q, 0xffu), c * 8u));
      }
      return out;
   }

   case TU_RESOLVE_SRGB8_4: {
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < 3; c++) {
         nir_def *sum = nir_imm_float(b, 0.0f);
         for (uint32_t i = 0; i < nsamp; i++) {
            nir_def *ch = nir_u2f32(b, nir_iand_imm(b, nir_ushr_imm(b, s[i], c * 8u), 0xffu));
            sum = nir_fadd(b, sum, tu_a5xx_resolve_srgb_to_lin(b, ch));
         }
         nir_def *sr = tu_a5xx_resolve_lin_to_srgb(b, nir_fmul_imm(b, sum, inv_n));
         nir_def *q = nir_f2u32(b, nir_fadd_imm(b, nir_fmul_imm(b, sr, 255.0f), 0.5f));
         q = nir_umin(b, q, nir_imm_int(b, 255));
         out = nir_ior(b, out, nir_ishl_imm(b, q, c * 8u));
      }
      nir_def *asum = nir_imm_int(b, round_bias);
      for (uint32_t i = 0; i < nsamp; i++)
         asum = nir_iadd(b, asum, nir_iand_imm(b, nir_ushr_imm(b, s[i], 24), 0xffu));
      out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, asum, samp_shift), 24));
      return out;
   }

   case TU_RESOLVE_UNORM16_4:
   case TU_RESOLVE_UNORM16_1: {
      uint32_t nc = (mode == TU_RESOLVE_UNORM16_4) ? 2u : 1u;
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < nc; c++) {
         nir_def *sum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            sum = nir_iadd(b, sum, nir_iand_imm(b, nir_ushr_imm(b, s[i], c * 16u), 0xffffu));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, sum, samp_shift), c * 16u));
      }
      return out;
   }

   case TU_RESOLVE_SNORM16_4:
   case TU_RESOLVE_SNORM16_1: {
      uint32_t nc = (mode == TU_RESOLVE_SNORM16_4) ? 2u : 1u;
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < nc; c++) {
         nir_def *sum = nir_imm_float(b, 0.0f);
         for (uint32_t i = 0; i < nsamp; i++) {
            nir_def *ch = nir_ishr_imm(b, nir_ishl_imm(b, nir_ushr_imm(b, s[i], c * 16u), 16), 16);
            nir_def *f = nir_fmax(b, nir_fmin(b, nir_fmul_imm(b, nir_i2f32(b, ch), 1.0f / 32767.0f),
                                              nir_imm_float(b, 1.0f)), nir_imm_float(b, -1.0f));
            sum = nir_fadd(b, sum, f);
         }
         nir_def *avg = nir_fmul_imm(b, sum, inv_n * 32767.0f);
         nir_def *q = nir_f2i32(b, nir_fround_even(b, avg));
         q = nir_imax(b, nir_imin(b, q, nir_imm_int(b, 32767)), nir_imm_int(b, -32767));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_iand_imm(b, q, 0xffffu), c * 16u));
      }
      return out;
   }

   case TU_RESOLVE_F16_4:
   case TU_RESOLVE_F16_1: {
      nir_def *sum0 = nir_imm_float(b, 0.0f);
      nir_def *sum1 = nir_imm_float(b, 0.0f);
      for (uint32_t i = 0; i < nsamp; i++) {
         nir_def *u = nir_unpack_half_2x16(b, s[i]);
         sum0 = nir_fadd(b, sum0, nir_channel(b, u, 0));
         if (mode == TU_RESOLVE_F16_4)
            sum1 = nir_fadd(b, sum1, nir_channel(b, u, 1));
      }
      nir_def *a0 = nir_fmul_imm(b, sum0, inv_n);
      nir_def *a1 = (mode == TU_RESOLVE_F16_4) ? nir_fmul_imm(b, sum1, inv_n) : nir_imm_float(b, 0.0f);
      return nir_pack_half_2x16_split(b, a0, a1);
   }

   case TU_RESOLVE_F32: {
      nir_def *sum = nir_imm_float(b, 0.0f);
      for (uint32_t i = 0; i < nsamp; i++)
         sum = nir_fadd(b, sum, s[i]);
      return nir_fmul_imm(b, sum, inv_n);
   }

   case TU_RESOLVE_RGB565: {
      static const uint32_t shifts[3] = { 0, 5, 11 };
      static const uint32_t masks[3]  = { 0x1fu, 0x3fu, 0x1fu };
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < 3; c++) {
         nir_def *sum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            sum = nir_iadd(b, sum, nir_iand_imm(b, nir_ushr_imm(b, s[i], shifts[c]), masks[c]));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, sum, samp_shift), shifts[c]));
      }
      return out;
   }

   case TU_RESOLVE_A2RGB10: {
      static const uint32_t shifts[4] = { 0, 10, 20, 30 };
      static const uint32_t masks[4]  = { 0x3ffu, 0x3ffu, 0x3ffu, 0x3u };
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < 4; c++) {
         nir_def *sum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            sum = nir_iadd(b, sum, nir_iand_imm(b, nir_ushr_imm(b, s[i], shifts[c]), masks[c]));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, sum, samp_shift), shifts[c]));
      }
      return out;
   }

   default:
      return s[0];
   }
}

static bool
tu_a5xx_ensure_msaa_resolve_cs(struct tu_device *device,
                               enum tu_a5xx_resolve_mode mode,
                               int v_idx)
{
   if (mode >= TU_RESOLVE_MODE_COUNT || (v_idx != 0 && v_idx != 1))
      return false;
   if (tu_a5xx_msaa_resolve_dev != device) {
      memset(tu_a5xx_msaa_resolve_cs, 0, sizeof(tu_a5xx_msaa_resolve_cs));
      tu_a5xx_msaa_resolve_dev = device;
   }
   struct tu_a5xx_resolve_cs_entry *e = &tu_a5xx_msaa_resolve_cs[mode][v_idx];
   if (e->ready)
      return true;

   uint32_t nsamp = (v_idx == 0) ? 2u : 4u;
   uint32_t samp_shift = (v_idx == 0) ? 1u : 2u;

   bool is_cpp1 = (mode == TU_RESOLVE_UNORM8_1 || mode == TU_RESOLVE_SNORM8_1 || mode == TU_RESOLVE_SAMPLE0_8);
   bool is_cpp2 = (mode == TU_RESOLVE_UNORM8_2 || mode == TU_RESOLVE_SNORM8_2 ||
                   mode == TU_RESOLVE_UNORM16_1 || mode == TU_RESOLVE_SNORM16_1 ||
                   mode == TU_RESOLVE_F16_1 || mode == TU_RESOLVE_SAMPLE0_16 ||
                   mode == TU_RESOLVE_RGB565);
   uint32_t px_per_wg = is_cpp1 ? 4u : (is_cpp2 ? 2u : 1u);
   uint32_t elem_bytes = is_cpp1 ? 1u : (is_cpp2 ? 2u : 4u);
   uint32_t elem_mask = is_cpp1 ? 0xffu : (is_cpp2 ? 0xffffu : 0xffffffffu);

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE, ir3_get_compiler_options(device->compiler),
      "a5xx_msaa_resolve_m%d_%ux", (int)mode, nsamp);
   b.shader->info.workgroup_size[0] = 1;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   /* pc0: (spitch_bytes, dpitch_bytes, sx0, sy0); pc1: (dx0, dy0, nwords, 0) */
   nir_def *pc0 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *pc1 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 4);
   nir_def *spitch_b = nir_channel(&b, pc0, 0);
   nir_def *dpitch_b = nir_channel(&b, pc0, 1);
   nir_def *sx0 = nir_channel(&b, pc0, 2);
   nir_def *sy0 = nir_channel(&b, pc0, 3);
   nir_def *dx0 = nir_channel(&b, pc1, 0);
   nir_def *dy0 = nir_channel(&b, pc1, 1);
   nir_def *nwords = nir_channel(&b, pc1, 2);

   nir_def *wgid = nir_load_workgroup_id(&b);
   nir_def *gx = nir_channel(&b, wgid, 0);
   nir_def *y = nir_channel(&b, wgid, 1);
   nir_def *gz = nir_channel(&b, wgid, 2);
   nir_def *sy = nir_iadd(&b, sy0, y);
   nir_def *dy = nir_iadd(&b, dy0, y);
   nir_def *srow = nir_imul(&b, sy, spitch_b);
   nir_def *drow = nir_imul(&b, dy, dpitch_b);

   nir_def *out = nir_imm_int(&b, 0);
   for (uint32_t k = 0; k < px_per_wg; k++) {
      nir_def *x = nir_iadd_imm(&b, nir_imul_imm(&b, gx, px_per_wg), k);
      nir_def *sx = nir_iadd(&b, sx0, x);
      nir_def *s[4];
      if (elem_bytes == 4u) {
         nir_def *base_dw = nir_iadd(&b, nir_imul(&b, nir_ishl_imm(&b, sx, samp_shift), nwords), gz);
         nir_def *soff = nir_iadd(&b, srow, nir_ishl_imm(&b, base_dw, 2));
         for (uint32_t i = 0; i < nsamp; i++)
            s[i] = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0),
                                 nir_iadd(&b, soff, nir_ishl_imm(&b, nir_imul_imm(&b, nwords, i), 2)),
                                 .align_mul = 4);
      } else {
         nir_def *sbase_b = nir_iadd(&b, srow, nir_imul_imm(&b, nir_ishl_imm(&b, sx, samp_shift), elem_bytes));
         for (uint32_t i = 0; i < nsamp; i++) {
            nir_def *boff = nir_iadd_imm(&b, sbase_b, i * elem_bytes);
            nir_def *aoff = nir_iand_imm(&b, boff, ~3u);
            nir_def *sh = nir_ishl_imm(&b, nir_iand_imm(&b, boff, 3u), 3);
            nir_def *dw = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), aoff, .align_mul = 4);
            s[i] = nir_iand_imm(&b, nir_ushr(&b, dw, sh), elem_mask);
         }
      }
      nir_def *px = tu_a5xx_resolve_combine(&b, mode, nsamp, samp_shift, s);
      if (px_per_wg == 1u)
         out = px;
      else
         out = nir_ior(&b, out, nir_ishl_imm(&b, nir_iand_imm(&b, px, elem_mask), k * elem_bytes * 8u));
   }

   nir_def *doff;
   if (elem_bytes == 4u) {
      nir_def *dx = nir_iadd(&b, dx0, gx);
      doff = nir_iadd(&b, drow, nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, dx, nwords), gz), 2));
   } else {
      nir_def *dx = nir_iadd(&b, dx0, nir_imul_imm(&b, gx, px_per_wg));
      doff = nir_iadd(&b, drow, nir_imul_imm(&b, dx, elem_bytes));
   }
   nir_store_ssbo(&b, out, nir_imm_int(&b, 1), doff, .write_mask = 1, .align_mul = 4);

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
   opts.push_consts_dwords = 8;
   ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 2, 4);
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&e->bo, &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&e->bo), v->bin, bin_bytes);
   memset(&e->prog, 0, sizeof(e->prog));
   e->prog.shader_iova = e->bo.iova;
   e->prog.instrlen = v->instrlen;
   e->prog.constlen = ALIGN_POT(v->constlen, 4);
   e->prog.max_reg = v->info.max_reg;
   e->prog.max_half_reg = v->info.max_half_reg;
   e->prog.branchstack = ir3_shader_branchstack_hw(v);
   e->prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   e->prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   e->prog.local_size[0] = 1;
   e->prog.local_size[1] = 1;
   e->prog.local_size[2] = 1;
   e->prog.double_threadsize = v->info.double_threadsize;
   e->prog.has_ssbo = true;
   const struct ir3_const_state *const_state = ir3_const_state(v);
   e->pc_reg = const_state->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
   e->imm_base_reg = 0;
   e->imm_sz_dw = 0;
   memset(e->imm_values, 0, sizeof(e->imm_values));
   {
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         e->imm_base_reg = base * 4;
         e->imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 4);
         memcpy(e->imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }
   ir3_shader_destroy(sh);
   e->ready = true;
   return true;
}

static bool
tu_a5xx_emit_msaa_resolve_region(struct tu_cmd_buffer *cmd,
                                 const struct tu_a5xx_image *src,
                                 const struct tu_a5xx_image *dst,
                                 const VkImageResolve2 *rg)
{
   if ((src->samples != 2 && src->samples != 4) || dst->samples != 1 || src->cpp != dst->cpp)
      return false;
   uint32_t nwords = 1u, px_per_wg = 1u;
   enum tu_a5xx_resolve_mode mode = tu_a5xx_vk_to_resolve_mode(src->format, src->cpp, &nwords, &px_per_wg);
   if (mode == TU_RESOLVE_MODE_COUNT)
      return false;
   uint32_t w = rg->extent.width;
   uint32_t h = rg->extent.height;
   if ((w % px_per_wg) != 0 || ((uint32_t)rg->dstOffset.x % px_per_wg) != 0)
      return false;

   int v_idx = (src->samples == 2) ? 0 : 1;
   if (!tu_a5xx_ensure_msaa_resolve_cs(cmd->device, mode, v_idx))
      return false;
   struct tu_a5xx_resolve_cs_entry *e = &tu_a5xx_msaa_resolve_cs[mode][v_idx];

   uint32_t smip = rg->srcSubresource.mipLevel;
   uint32_t dmip = rg->dstSubresource.mipLevel;
   uint32_t spitch = src->mip_pitch[smip] ? src->mip_pitch[smip] : src->pitch;
   uint32_t dpitch = dst->mip_pitch[dmip] ? dst->mip_pitch[dmip] : dst->pitch;
   uint32_t s_layers = src->is_3d ? MAX2(1u, src->depth >> smip) : src->array_layers;
   uint32_t d_layers = dst->is_3d ? MAX2(1u, dst->depth >> dmip) : dst->array_layers;
   uint32_t s_stride = src->is_3d ? src->mip_slice_size[smip] : src->layer_size;
   uint32_t d_stride = dst->is_3d ? dst->mip_slice_size[dmip] : dst->layer_size;
   uint32_t s_base = (src->is_3d && rg->srcOffset.z > 0) ? (uint32_t)rg->srcOffset.z : rg->srcSubresource.baseArrayLayer;
   uint32_t d_base = (dst->is_3d && rg->dstOffset.z > 0) ? (uint32_t)rg->dstOffset.z : rg->dstSubresource.baseArrayLayer;
   uint32_t layers = rg->srcSubresource.layerCount ? rg->srcSubresource.layerCount : 1u;
   if (layers == VK_REMAINING_ARRAY_LAYERS)
      layers = s_layers > s_base ? s_layers - s_base : 0u;
   if ((src->is_3d || dst->is_3d) && rg->extent.depth > layers)
      layers = rg->extent.depth;
   if (w == 0 || h == 0 || layers == 0)
      return true;

   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &e->prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   uint32_t pc[8] = {
      spitch, dpitch,
      (uint32_t)rg->srcOffset.x, (uint32_t)rg->srcOffset.y,
      (uint32_t)rg->dstOffset.x, (uint32_t)rg->dstOffset.y,
      nwords, 0u,
   };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, e->pc_reg, 8, pc);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (e->imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, e->imm_base_reg, e->imm_sz_dw, e->imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }
   for (uint32_t l = 0; l < layers; l++) {
      uint32_t sal = s_base + l;
      uint32_t dal = d_base + l;
      if (sal >= s_layers || dal >= d_layers)
         break;
      uint64_t saddrs[2] = {
         src->iova + src->mip_offset[smip] + (uint64_t)sal * s_stride,
         dst->iova + dst->mip_offset[dmip] + (uint64_t)dal * d_stride,
      };
      uint32_t ssizes[2] = { s_stride ? s_stride : src->size,
                             d_stride ? d_stride : dst->size };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, e->prog.local_size, w / px_per_wg, h, nwords);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   return true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResolveImage2(VkCommandBuffer commandBuffer,
                         const VkResolveImageInfo2 *pResolveImageInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, src, pResolveImageInfo->srcImage);
   VK_FROM_HANDLE(tu_a5xx_image, dst, pResolveImageInfo->dstImage);
   if (!src || !dst)
      return;

   for (uint32_t r = 0; r < pResolveImageInfo->regionCount; r++) {
      const VkImageResolve2 *rg = &pResolveImageInfo->pRegions[r];
      if (tu_a5xx_emit_msaa_resolve_region(cmd, src, dst, rg))
         continue;
      VkImageCopy2 crg = {
         .sType = VK_STRUCTURE_TYPE_IMAGE_COPY_2,
         .srcSubresource = rg->srcSubresource,
         .srcOffset = rg->srcOffset,
         .dstSubresource = rg->dstSubresource,
         .dstOffset = rg->dstOffset,
         .extent = rg->extent,
      };
      tu_a5xx_copy_image_region(cmd, src, dst, &crg);
   }
   uint32_t tmp[8];
   unsigned ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResolveImage(VkCommandBuffer commandBuffer,
                        VkImage srcImage, VkImageLayout srcImageLayout,
                        VkImage dstImage, VkImageLayout dstImageLayout,
                        uint32_t regionCount, const VkImageResolve *pRegions)
{
   VkImageResolve2 r2[16];
   uint32_t n = 0;
   while (n < regionCount) {
      uint32_t batch = MIN2(regionCount - n, 16u);
      for (uint32_t i = 0; i < batch; i++) {
         r2[i].sType = VK_STRUCTURE_TYPE_IMAGE_RESOLVE_2;
         r2[i].pNext = NULL;
         r2[i].srcSubresource = pRegions[n + i].srcSubresource;
         r2[i].srcOffset = pRegions[n + i].srcOffset;
         r2[i].dstSubresource = pRegions[n + i].dstSubresource;
         r2[i].dstOffset = pRegions[n + i].dstOffset;
         r2[i].extent = pRegions[n + i].extent;
      }
      VkResolveImageInfo2 info = {
         .sType = VK_STRUCTURE_TYPE_RESOLVE_IMAGE_INFO_2,
         .srcImage = srcImage,
         .srcImageLayout = srcImageLayout,
         .dstImage = dstImage,
         .dstImageLayout = dstImageLayout,
         .regionCount = batch,
         .pRegions = r2,
      };
      tu_a5xx_CmdResolveImage2(commandBuffer, &info);
      n += batch;
   }
}

static void
tu_a5xx_emit_ds_blit_plane(struct tu_cmd_buffer *cmd,
                           uint64_t siova, uint32_t spitch, uint32_t ssize,
                           uint32_t sw_full, uint32_t sh_full,
                           uint64_t diova, uint32_t dpitch, uint32_t dsize,
                           uint32_t cpp,
                           int32_t sx0, int32_t sy0, int32_t sx1, int32_t sy1,
                           int32_t dx0, int32_t dy0, uint32_t dw, uint32_t dh);

static void
tu_a5xx_emit_byte_copy_row(struct tu_cmd_buffer *cmd,
                           uint64_t sa, uint64_t da, uint32_t row_bytes)
{
   if (row_bytes == 0)
      return;
   uint32_t sx0 = (uint32_t)(sa & 3u);
   uint32_t dx0 = (uint32_t)(da & 3u);
   uint64_t sbase = sa & ~3ULL;
   uint64_t dbase = da & ~3ULL;
   uint32_t spitch = ALIGN_POT(sx0 + row_bytes, 4u);
   uint32_t dpitch = ALIGN_POT(dx0 + row_bytes, 4u);
   tu_a5xx_emit_ds_blit_plane(cmd,
                              sbase, spitch, spitch,
                              sx0 + row_bytes, 1u,
                              dbase, dpitch, dpitch,
                              1u,
                              (int32_t)sx0, 0, (int32_t)(sx0 + row_bytes), 1,
                              (int32_t)dx0, 0, row_bytes, 1u);
}

static void
tu_a5xx_emit_copy_row(struct tu_cmd_buffer *cmd,
                      struct tu_buffer *src, uint64_t src_off,
                      uint64_t da, uint32_t row_bytes)
{
   uint32_t tmp[8];
   uint64_t sa = src->vk.device_address + src_off;
   uint32_t row_dwords = row_bytes / 4u;
   if ((sa & 3u) == 0 && (da & 3u) == 0 && (row_bytes & 3u) == 0) {
      for (uint32_t x = 0; x < row_dwords; x++) {
         unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + x * 4u, sa + x * 4u);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      return;
   }
   tu_a5xx_emit_byte_copy_row(cmd, sa, da, row_bytes);
}

static void
tu_a5xx_copy_buf_to_d24s8_stencil(struct tu_cmd_buffer *cmd,
                                  uint64_t src_iova, uint32_t src_pitch,
                                  const struct tu_a5xx_image *dst,
                                  uint32_t lvl, uint32_t layer,
                                  int32_t dx, int32_t dy, uint32_t w, uint32_t h);

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBufferToImage(VkCommandBuffer commandBuffer,
                             VkBuffer srcBuffer,
                             VkImage dstImage,
                             VkImageLayout dstImageLayout,
                             uint32_t regionCount,
                             const VkBufferImageCopy *pRegions)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, src, srcBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, dst, dstImage);
   uint32_t tmp[8];
   if (dst->is_depth && !dst->depth_linear) {
      dst->depth_linear = true;
      if (dst->mip_levels > 1u && dst->samples <= 1u) {
         uint32_t cpp_shift = dst->cpp ? (uint32_t)(ffs(dst->cpp) - 1) : 0u;
         uint32_t pa_bytes = 64u << cpp_shift;
         dst->pitch_align = cpp_shift;
         uint32_t pitch0 = ALIGN_POT(dst->width * dst->cpp, pa_bytes);
         uint64_t running = 0;
         for (uint32_t l = 0; l < dst->mip_levels; l++) {
            uint32_t lp = ALIGN_POT(MAX2(1u, pitch0 >> l), pa_bytes);
            uint32_t lh = MAX2(1u, dst->height >> l);
            if (l == dst->mip_levels - 1u)
               lh = ALIGN_POT(lh, 32u);
            dst->mip_offset[l] = running;
            dst->mip_pitch[l] = lp;
            dst->mip_slice_size[l] = lh * lp;
            running += lh * lp;
         }
         dst->pitch = dst->mip_pitch[0];
         dst->layer_size = ALIGN_POT(running, 4096u);
         if (dst->format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
            uint32_t sp_bytes = 64u;
            uint32_t spitch0 = ALIGN_POT(dst->width, sp_bytes);
            uint32_t srun = 0;
            dst->stencil_pitch_align = 0;
            for (uint32_t l = 0; l < dst->mip_levels; l++) {
               uint32_t lp = ALIGN_POT(MAX2(1u, spitch0 >> l), sp_bytes);
               uint32_t lh = MAX2(1u, dst->height >> l);
               if (l == dst->mip_levels - 1u)
                  lh = ALIGN_POT(lh, 32u);
               dst->stencil_mip_offset[l] = srun;
               dst->stencil_mip_pitch[l] = lp;
               srun += lh * lp;
            }
            dst->stencil_pitch = dst->stencil_mip_pitch[0];
            dst->stencil_layer_size = ALIGN_POT(srun, 4096u);
         } else if (dst->format == VK_FORMAT_S8_UINT) {
            dst->stencil_pitch_align = dst->pitch_align;
            dst->stencil_pitch = dst->pitch;
            dst->stencil_layer_size = dst->layer_size;
            for (uint32_t l = 0; l < dst->mip_levels; l++) {
               dst->stencil_mip_offset[l] = dst->mip_offset[l];
               dst->stencil_mip_pitch[l] = dst->mip_pitch[l];
            }
         }
      }
   }

   for (uint32_t r = 0; r < regionCount; r++) {
      const VkBufferImageCopy *rg = &pRegions[r];
      uint32_t lvl = rg->imageSubresource.mipLevel;
      if (lvl >= dst->mip_levels)
         continue;
      bool copy_stencil = (dst->format == VK_FORMAT_D32_SFLOAT_S8_UINT &&
                           rg->imageSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT);
      if (dst->format == VK_FORMAT_D24_UNORM_S8_UINT &&
          rg->imageSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT) {
         uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
         uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
         uint32_t src_slice = row_len * img_h;
         uint32_t max_layers = (dst->array_layers > rg->imageSubresource.baseArrayLayer)
            ? dst->array_layers - rg->imageSubresource.baseArrayLayer : 0u;
         uint32_t layers = rg->imageSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS
            ? max_layers
            : MIN2(rg->imageSubresource.layerCount ? rg->imageSubresource.layerCount : 1u, max_layers);
         for (uint32_t layer = 0; layer < layers; layer++) {
            tu_a5xx_copy_buf_to_d24s8_stencil(
               cmd, src->vk.device_address + rg->bufferOffset + (uint64_t)layer * src_slice,
               row_len, dst, lvl, rg->imageSubresource.baseArrayLayer + layer,
               rg->imageOffset.x, rg->imageOffset.y,
               rg->imageExtent.width, rg->imageExtent.height);
         }
         continue;
      }
      uint32_t dcpp = copy_stencil ? 1u : dst->cpp;
      uint32_t dpitch = copy_stencil ? dst->stencil_mip_pitch[lvl] : dst->mip_pitch[lvl];
      uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
      uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
      uint32_t row_len_blks = DIV_ROUND_UP(row_len, dst->block_w);
      uint32_t img_h_blks = DIV_ROUND_UP(img_h, dst->block_h);
      uint32_t src_pitch = row_len_blks * dcpp;
      uint32_t src_slice = src_pitch * img_h_blks;
      uint32_t row_bytes = DIV_ROUND_UP(rg->imageExtent.width, dst->block_w) * dcpp;
      uint32_t y_cnt = DIV_ROUND_UP(rg->imageExtent.height, dst->block_h);
      uint32_t y_off = rg->imageOffset.y / dst->block_h;
      uint32_t x_off = rg->imageOffset.x / dst->block_w;
      uint32_t max_layers = (dst->array_layers > rg->imageSubresource.baseArrayLayer)
         ? dst->array_layers - rg->imageSubresource.baseArrayLayer : 0u;
      uint32_t layers = rg->imageSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS
         ? max_layers
         : MIN2(rg->imageSubresource.layerCount ? rg->imageSubresource.layerCount : 1u, max_layers);
      uint32_t depths = rg->imageExtent.depth ? rg->imageExtent.depth : 1u;
      for (uint32_t layer = 0; layer < layers; layer++) {
         uint32_t al = rg->imageSubresource.baseArrayLayer + layer;
         if (al >= dst->array_layers)
            continue;
         for (uint32_t z = 0; z < depths; z++) {
            uint64_t da_base = copy_stencil
               ? (dst->stencil_iova + dst->stencil_mip_offset[lvl] +
                  (uint64_t)al * dst->stencil_layer_size)
               : (dst->iova + dst->mip_offset[lvl] +
                  (dst->is_3d ? (uint64_t)(rg->imageOffset.z + z) * dst->mip_slice_size[lvl]
                              : (uint64_t)al * dst->layer_size));
            uint64_t sa_base = src->vk.device_address + rg->bufferOffset +
                               (uint64_t)(dst->is_3d ? z : layer) * src_slice;
            uint32_t w = rg->imageExtent.width;
            if ((!dst->is_depth || copy_stencil) && dst->block_w == 1 && dst->block_h == 1 &&
                (dcpp == 1 || dcpp == 2 || dcpp == 4) &&
                w > 0 && y_cnt > 0 &&
                (sa_base & 63u) == 0 && (da_base & 63u) == 0 &&
                (src_pitch & 63u) == 0 && (dpitch & 63u) == 0) {
               uint32_t btmp[128];
               unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                  btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
                  dcpp, 0u /* TILE5_LINEAR */, 0u /* TILE5_LINEAR */,
                  sa_base, src_pitch, src_pitch * y_cnt,
                  w, y_cnt, 0, 0,
                  da_base, dpitch, copy_stencil ? dst->stencil_size : dst->size,
                  x_off, y_off, w, y_cnt);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
               unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
               continue;
            }
            if (row_bytes >= 256u && y_cnt > 0u &&
                (sa_base & 3u) == 0u && (da_base & 3u) == 0u &&
                (src_pitch & 3u) == 0u && (dpitch & 3u) == 0u &&
                (row_bytes & 3u) == 0u &&
                tu_a5xx_ensure_memcpy_cs(cmd->device)) {
               uint32_t row_dw = row_bytes / 4u;
               uint32_t ctmp[64];
               unsigned cndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               cndw = tu_a5xx_hw_emit_cs_program(ctmp, &tu_a5xx_memcpy_prog);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               if (tu_a5xx_memcpy_imm_sz_dw > 0) {
                  uint32_t const_buf[3 + 64];
                  unsigned indw = tu_a5xx_hw_emit_cs_consts(
                     const_buf, tu_a5xx_memcpy_imm_base_reg,
                     tu_a5xx_memcpy_imm_sz_dw, tu_a5xx_memcpy_imm_values);
                  tu_a5xx_emit_dwords(&cmd->cs, const_buf, indw);
               }
               uint32_t pc[4] = { row_dw, 0, 0, 0 };
               cndw = tu_a5xx_hw_emit_cs_consts(ctmp, tu_a5xx_memcpy_pc_reg, 4, pc);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               uint32_t groups = DIV_ROUND_UP(row_dw, 64u);
               uint32_t ssizes[2] = { row_bytes, row_bytes };
               for (uint32_t y = 0; y < y_cnt; y++) {
                  uint64_t saddrs[2] = {
                     sa_base + (uint64_t)y * src_pitch,
                     da_base + (uint64_t)(y_off + y) * dpitch + (uint64_t)x_off * dcpp,
                  };
                  cndw = tu_a5xx_hw_emit_cs_ssbos(ctmp, 2, saddrs, ssizes);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                  cndw = tu_a5xx_hw_emit_cs_dispatch(ctmp, tu_a5xx_memcpy_prog.local_size, groups, 1, 1);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               }
               cndw = tu_a5xx_hw_emit_cache_flush_ts(ctmp, cmd->device->global_bo->iova, 0);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               continue;
            }
            for (uint32_t y = 0; y < y_cnt; y++) {
               uint64_t soff = rg->bufferOffset +
                               (uint64_t)(dst->is_3d ? z : layer) * src_slice +
                               (uint64_t)y * src_pitch;
               uint64_t da = da_base +
                             (uint64_t)(y_off + y) * dpitch +
                             (uint64_t)x_off * dcpp;
               tu_a5xx_emit_copy_row(cmd, src, soff, da, row_bytes);
            }
         }
      }
   }
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static struct tu_bo *tu_a5xx_staging_bo = NULL;
static uint64_t tu_a5xx_staging_size = 0;
static struct tu_device *tu_a5xx_staging_dev = NULL;

static uint64_t
tu_a5xx_get_staging_iova(struct tu_device *device, uint64_t need)
{
   if (tu_a5xx_staging_dev != device) {
      if (tu_a5xx_staging_bo && tu_a5xx_staging_dev)
         tu_bo_finish(tu_a5xx_staging_dev, tu_a5xx_staging_bo);
      tu_a5xx_staging_bo = NULL;
      tu_a5xx_staging_size = 0;
      tu_a5xx_staging_dev = device;
   }
   if (!tu_a5xx_staging_bo || tu_a5xx_staging_size < need) {
      if (tu_a5xx_staging_bo)
         tu_bo_finish(device, tu_a5xx_staging_bo);
      uint64_t alloc_sz = ALIGN_POT(MAX2(need, 1024u * 1024u), 4096u);
      VkResult res = tu_bo_init_new(
         device, NULL, &tu_a5xx_staging_bo, alloc_sz,
         (enum tu_bo_alloc_flags)(TU_BO_ALLOC_INTERNAL_RESOURCE),
         "a5xx_depth_staging");
      if (res != VK_SUCCESS) {
         tu_a5xx_staging_bo = NULL;
         tu_a5xx_staging_size = 0;
         return 0;
      }
      tu_a5xx_staging_size = alloc_sz;
   }
   return tu_a5xx_staging_bo->iova;
}

static void
tu_a5xx_copy_depth_to_buf(struct tu_cmd_buffer *cmd,
                          const struct tu_a5xx_image *src,
                          uint32_t lvl, uint32_t layer,
                          uint64_t dst_base, uint32_t dst_pitch,
                          int32_t sx, int32_t sy, uint32_t w, uint32_t h)
{
   uint32_t src_tile = src->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
   uint64_t src_iova = src->iova + src->mip_offset[lvl] +
                       (uint64_t)layer * src->layer_size;
   uint32_t src_pitch = src->mip_pitch[lvl] ? src->mip_pitch[lvl] : src->pitch;
   uint32_t src_size = src->mip_slice_size[lvl] ? src->mip_slice_size[lvl] : src->size;
   uint32_t src_w = MAX2(1u, src->width >> lvl);
   uint32_t src_h = MAX2(1u, src->height >> lvl);
   uint32_t btmp[128];
   if (src->depth_linear) {
      uint32_t row_bytes = w * src->cpp;
      for (uint32_t y = 0; y < h; y++) {
         uint64_t sa = src_iova + (uint64_t)(sy + y) * src_pitch + (uint64_t)sx * src->cpp;
         uint64_t da = dst_base + (uint64_t)y * dst_pitch;
         if ((sa & 3u) == 0 && (da & 3u) == 0 && (row_bytes & 3u) == 0) {
            uint32_t row_dwords = row_bytes / 4u;
            for (uint32_t x = 0; x < row_dwords; x++) {
               unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(btmp, da + x * 4u, sa + x * 4u);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, ndw);
            }
         } else {
            tu_a5xx_emit_byte_copy_row(cmd, sa, da, row_bytes);
         }
      }
      unsigned fndw = tu_a5xx_hw_emit_wfi(btmp);
      tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
      return;
   }
   if ((dst_pitch & 63u) == 0 && (dst_base & 63u) == 0) {
      unsigned bndw = tu_a5xx_hw_emit_blit_2d(
         btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
         src->cpp, src_tile, 0u /* TILE5_LINEAR */,
         src_iova, src_pitch, src_size, src_w, src_h,
         (uint32_t)sx, (uint32_t)sy,
         dst_base, dst_pitch, dst_pitch * h,
         0, 0, w, h);
      tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
      unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
      return;
   }

   uint32_t st_pitch = ALIGN_POT(w * src->cpp, 64u);
   uint32_t st_size = st_pitch * h;
   uint64_t st_iova = tu_a5xx_get_staging_iova(cmd->device, st_size);
   if (!st_iova)
      return;
   unsigned bndw = tu_a5xx_hw_emit_blit_2d(
      btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
      src->cpp, 3u /* TILE5_3 */, 0u /* TILE5_LINEAR */,
      src_iova, src_pitch, src_size, src_w, src_h,
      (uint32_t)sx, (uint32_t)sy,
      st_iova, st_pitch, st_size,
      0, 0, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
   unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);

   uint32_t row_bytes = w * src->cpp;
   uint32_t tmp[8];
   for (uint32_t y = 0; y < h; y++) {
      uint64_t sa = st_iova + (uint64_t)y * st_pitch;
      uint64_t da = dst_base + (uint64_t)y * dst_pitch;
      if ((sa & 3u) == 0 && (da & 3u) == 0 && (row_bytes & 3u) == 0) {
         uint32_t row_dwords = row_bytes / 4u;
         for (uint32_t x = 0; x < row_dwords; x++) {
            unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + x * 4u, sa + x * 4u);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      } else {
         tu_a5xx_emit_byte_copy_row(cmd, sa, da, row_bytes);
      }
   }
   unsigned wndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, wndw);
}

static struct tu_device *tu_a5xx_d24s8_mask_dev = NULL;
static struct tu_suballoc_bo tu_a5xx_d24s8_mask_bo;
static struct tu_a5xx_cs_prog tu_a5xx_d24s8_mask_prog;
static bool tu_a5xx_d24s8_mask_ready = false;
static uint32_t tu_a5xx_d24s8_mask_pc_reg = 0;

static bool
tu_a5xx_ensure_d24s8_mask_cs(struct tu_device *device)
{
   if (tu_a5xx_d24s8_mask_ready && tu_a5xx_d24s8_mask_dev == device)
      return true;
   tu_a5xx_d24s8_mask_ready = false;
   tu_a5xx_d24s8_mask_dev = device;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE,
      ir3_get_compiler_options(device->compiler),
      "a5xx_d24s8_mask_copy");
   b.shader->info.workgroup_size[0] = 1;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   nir_def *gid = nir_channel(&b, nir_load_workgroup_id(&b), 0);
   nir_def *off = nir_ishl_imm(&b, gid, 2);
   nir_def *mask = nir_load_const_ir3(&b, 1, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *src_w = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), off, .align_mul = 4);
   nir_def *dst_w = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 1), off, .align_mul = 4);
   nir_def *out = nir_ior(&b, nir_iand(&b, dst_w, nir_inot(&b, mask)),
                          nir_iand(&b, src_w, mask));
   nir_store_ssbo(&b, out, nir_imm_int(&b, 1), off, .write_mask = 1, .align_mul = 4);

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
   opts.push_consts_dwords = 16;
   ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 4, 4);
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&tu_a5xx_d24s8_mask_bo,
                                       &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&tu_a5xx_d24s8_mask_bo), v->bin, bin_bytes);
   memset(&tu_a5xx_d24s8_mask_prog, 0, sizeof(tu_a5xx_d24s8_mask_prog));
   tu_a5xx_d24s8_mask_prog.shader_iova = tu_a5xx_d24s8_mask_bo.iova;
   tu_a5xx_d24s8_mask_prog.instrlen = v->instrlen;
   tu_a5xx_d24s8_mask_prog.constlen = ALIGN_POT(v->constlen, 4);
   tu_a5xx_d24s8_mask_prog.max_reg = v->info.max_reg;
   tu_a5xx_d24s8_mask_prog.max_half_reg = v->info.max_half_reg;
   tu_a5xx_d24s8_mask_prog.branchstack = ir3_shader_branchstack_hw(v);
   tu_a5xx_d24s8_mask_prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   tu_a5xx_d24s8_mask_prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   tu_a5xx_d24s8_mask_prog.local_size[0] = 1;
   tu_a5xx_d24s8_mask_prog.local_size[1] = 1;
   tu_a5xx_d24s8_mask_prog.local_size[2] = 1;
   tu_a5xx_d24s8_mask_prog.double_threadsize = v->info.double_threadsize;
   tu_a5xx_d24s8_mask_prog.has_ssbo = true;
   tu_a5xx_d24s8_mask_pc_reg =
      ir3_const_state(v)->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
   ir3_shader_destroy(sh);
   tu_a5xx_d24s8_mask_ready = true;
   return true;
}

static void
tu_a5xx_copy_d24s8_masked(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_image *src,
                          struct tu_a5xx_image *dst,
                          const VkImageCopy2 *rg,
                          uint32_t mask)
{
   if (!tu_a5xx_ensure_d24s8_mask_cs(cmd->device))
      return;
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_d24s8_mask_prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   uint32_t pc[4] = { mask, 0, 0, 0 };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_d24s8_mask_pc_reg, 4, pc);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   for (uint32_t y = 0; y < rg->extent.height; y++) {
      uint64_t saddrs[2] = {
         src->iova + (uint64_t)(rg->srcOffset.y + y) * src->pitch + (uint64_t)rg->srcOffset.x * 4u,
         dst->iova + (uint64_t)(rg->dstOffset.y + y) * dst->pitch + (uint64_t)rg->dstOffset.x * 4u,
      };
      uint32_t ssizes[2] = { rg->extent.width * 4u, rg->extent.width * 4u };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_d24s8_mask_prog.local_size,
                                        rg->extent.width, 1, 1);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

struct tu_a5xx_ds_blit_cs_set {
   struct tu_device *dev;
   bool ready;
   struct tu_suballoc_bo bo[3]; /* 0: cpp=1, 1: cpp=2, 2: cpp=4 */
   struct tu_a5xx_cs_prog prog[3];
   uint32_t pc_reg[3];
   uint32_t imm_base_reg[3];
   uint32_t imm_sz_dw[3];
   uint32_t imm_values[3][64];
};

static struct tu_a5xx_ds_blit_cs_set tu_a5xx_ds_blit_cs;

static bool
tu_a5xx_ensure_ds_blit_cs(struct tu_device *device)
{
   struct tu_a5xx_ds_blit_cs_set *cs = &tu_a5xx_ds_blit_cs;
   if (cs->ready && cs->dev == device)
      return true;
   cs->ready = false;
   cs->dev = device;

   static const char *names[3] = { "a5xx_ds_blit_b8", "a5xx_ds_blit_b16", "a5xx_ds_blit_b32" };
   const nir_shader_compiler_options *nir_opts = ir3_get_compiler_options(device->compiler);

   for (int v_idx = 0; v_idx < 3; v_idx++) {
      uint32_t cpp = 1u << v_idx;
      uint32_t lanes = 4u / cpp; /* 4 for b8, 2 for b16, 1 for b32 */
      uint32_t lane_shift = (v_idx == 0) ? 2u : (v_idx == 1 ? 1u : 0u);
      uint32_t bit_shift = (v_idx == 0) ? 3u : (v_idx == 1 ? 4u : 5u);
      nir_builder b = nir_builder_init_simple_shader(MESA_SHADER_COMPUTE, nir_opts, "%s", names[v_idx]);
      b.shader->info.workgroup_size[0] = 1;
      b.shader->info.workgroup_size[1] = 1;
      b.shader->info.workgroup_size[2] = 1;
      b.shader->info.num_ssbos = 2;

      /* pc0: (u0, v0, du, dv) float; pc1: (spitch_dw, dpitch_dw, sw_m1, sh_m1) int; pc2: (dx0, dy0, dw, 0) int */
      nir_def *pc0 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 0);
      nir_def *pc1 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 4);
      nir_def *pc2 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 8);

      nir_def *u0 = nir_channel(&b, pc0, 0);
      nir_def *v0 = nir_channel(&b, pc0, 1);
      nir_def *du = nir_channel(&b, pc0, 2);
      nir_def *dv = nir_channel(&b, pc0, 3);
      nir_def *spitch_dw = nir_channel(&b, pc1, 0);
      nir_def *dpitch_dw = nir_channel(&b, pc1, 1);
      nir_def *sw_m1 = nir_channel(&b, pc1, 2);
      nir_def *sh_m1 = nir_channel(&b, pc1, 3);
      nir_def *dx0 = nir_channel(&b, pc2, 0);
      nir_def *dy0 = nir_channel(&b, pc2, 1);
      nir_def *dw_lim = nir_iadd(&b, dx0, nir_channel(&b, pc2, 2));

      nir_def *wgid = nir_load_workgroup_id(&b);
      nir_def *wx = nir_channel(&b, wgid, 0);
      nir_def *y = nir_channel(&b, wgid, 1);
      nir_def *dy = nir_iadd(&b, dy0, y);

      nir_def *sy_f = nir_fadd(&b, v0, nir_fmul(&b, nir_fadd_imm(&b, nir_i2f32(&b, y), 0.5f), dv));
      nir_def *sy = nir_imin(&b, nir_imax(&b, nir_f2i32(&b, nir_ffloor(&b, sy_f)), nir_imm_int(&b, 0)), sh_m1);
      nir_def *dst_word_x = nir_iadd(&b, nir_ushr_imm(&b, dx0, lane_shift), wx);
      nir_def *dst_off = nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, dy, dpitch_dw), dst_word_x), 2);

      nir_def *dst_old = (lanes > 1)
         ? nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 1), dst_off, .align_mul = 4)
         : nir_imm_int(&b, 0);
      nir_def *dst_val = nir_imm_int(&b, 0);
      nir_def *lane_vals[4] = {};

      for (uint32_t lane = 0; lane < lanes; lane++) {
         nir_def *dx = nir_iadd_imm(&b, nir_ishl_imm(&b, dst_word_x, lane_shift), lane);
         nir_def *x_rel = nir_isub(&b, dx, dx0);
         nir_def *sx_f = nir_fadd(&b, u0, nir_fmul(&b, nir_fadd_imm(&b, nir_i2f32(&b, x_rel), 0.5f), du));
         nir_def *sx = nir_imin(&b, nir_imax(&b, nir_f2i32(&b, nir_ffloor(&b, sx_f)), nir_imm_int(&b, 0)), sw_m1);

         nir_def *src_word_x = nir_ushr_imm(&b, sx, lane_shift);
         nir_def *src_off = nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, sy, spitch_dw), src_word_x), 2);
         nir_def *sw = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), src_off, .align_mul = 4);

         if (lanes == 1) {
            dst_val = sw;
         } else {
            uint32_t bits = cpp * 8u;
            uint32_t dshift = lane * bits;
            nir_def *src_lane = nir_iand_imm(&b, sx, lanes - 1u);
            nir_def *sw_sh = nir_ushr(&b, sw, nir_ishl_imm(&b, src_lane, bit_shift));
            nir_def *sval = nir_ushr_imm(&b, nir_ishl_imm(&b, sw_sh, 32u - bits), 32u - bits);
            nir_def *in_bounds = nir_iand(&b, nir_ige(&b, dx, dx0), nir_ilt(&b, dx, dw_lim));
            nir_def *old_sh = nir_ushr_imm(&b, dst_old, dshift);
            nir_def *old_lane = nir_ushr_imm(&b, nir_ishl_imm(&b, old_sh, 32u - bits), 32u - bits);
            lane_vals[lane] = nir_bcsel(&b, in_bounds, sval, old_lane);
         }
      }
      if (lanes == 2) {
         dst_val = nir_ior(&b, lane_vals[0], nir_ishl_imm(&b, lane_vals[1], 16));
      } else if (lanes == 4) {
         dst_val = nir_ior(&b,
                           nir_ior(&b, lane_vals[0], nir_ishl_imm(&b, lane_vals[1], 8)),
                           nir_ior(&b, nir_ishl_imm(&b, lane_vals[2], 16), nir_ishl_imm(&b, lane_vals[3], 24)));
      }
      nir_store_ssbo(&b, dst_val, nir_imm_int(&b, 1), dst_off, .write_mask = 1, .align_mul = 4);

      NIR_PASS(_, b.shader, nir_lower_system_values);
      NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

      struct ir3_shader_options opts = {};
      opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
      opts.push_consts_dwords = 16;
      ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 4, 4);
      struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
      if (!sh)
         return false;
      struct ir3_shader_key key = {};
      struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
      if (!v) {
         ir3_shader_destroy(sh);
         return false;
      }
      uint32_t bin_bytes = v->info.sizedwords * 4;
      VkResult res = tu_suballoc_bo_alloc(&cs->bo[v_idx], &device->pipeline_suballoc,
                                          MAX2(bin_bytes, v->info.size), 128);
      if (res != VK_SUCCESS) {
         ir3_shader_destroy(sh);
         return false;
      }
      memcpy(tu_suballoc_bo_map(&cs->bo[v_idx]), v->bin, bin_bytes);
      memset(&cs->prog[v_idx], 0, sizeof(cs->prog[v_idx]));
      cs->prog[v_idx].shader_iova = cs->bo[v_idx].iova;
      cs->prog[v_idx].instrlen = v->instrlen;
      cs->prog[v_idx].constlen = ALIGN_POT(v->constlen, 4);
      cs->prog[v_idx].max_reg = v->info.max_reg;
      cs->prog[v_idx].max_half_reg = v->info.max_half_reg;
      cs->prog[v_idx].branchstack = ir3_shader_branchstack_hw(v);
      cs->prog[v_idx].wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
      cs->prog[v_idx].localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
      cs->prog[v_idx].local_size[0] = 1;
      cs->prog[v_idx].local_size[1] = 1;
      cs->prog[v_idx].local_size[2] = 1;
      cs->prog[v_idx].double_threadsize = v->info.double_threadsize;
      cs->prog[v_idx].has_ssbo = true;
      const struct ir3_const_state *const_state = ir3_const_state(v);
      cs->pc_reg[v_idx] =
         const_state->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
      cs->imm_base_reg[v_idx] = 0;
      cs->imm_sz_dw[v_idx] = 0;
      memset(cs->imm_values[v_idx], 0, sizeof(cs->imm_values[v_idx]));
      {
         uint32_t base = const_state->allocs.max_const_offset_vec4;
         int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
         sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
         if (sz_vec4 > 0) {
            cs->imm_base_reg[v_idx] = base * 4;
            cs->imm_sz_dw[v_idx] = ALIGN_POT((uint32_t)sz_vec4 * 4, 4);
            memcpy(cs->imm_values[v_idx], v->imm_state.values,
                   MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
         }
      }
      ir3_shader_destroy(sh);
   }

   cs->ready = true;
   return true;
}

static void
tu_a5xx_emit_ds_blit_plane(struct tu_cmd_buffer *cmd,
                           uint64_t siova, uint32_t spitch, uint32_t ssize,
                           uint32_t sw_full, uint32_t sh_full,
                           uint64_t diova, uint32_t dpitch, uint32_t dsize,
                           uint32_t cpp,
                           int32_t sx0, int32_t sy0, int32_t sx1, int32_t sy1,
                           int32_t dx0, int32_t dy0, uint32_t dw, uint32_t dh)
{
   int v_idx = (cpp == 1) ? 0 : (cpp == 2 ? 1 : 2);
   uint32_t lanes = 4u / cpp;
   if (!tu_a5xx_ensure_ds_blit_cs(cmd->device))
      return;
   struct tu_a5xx_ds_blit_cs_set *cs = &tu_a5xx_ds_blit_cs;
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &cs->prog[v_idx]);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   float pc_f[4] = {
      (float)sx0, (float)sy0,
      (float)(sx1 - sx0) / (float)dw,
      (float)(sy1 - sy0) / (float)dh,
   };
   uint32_t pc_all[12] = {
      0, 0, 0, 0,
      spitch / 4u, dpitch / 4u, sw_full - 1u, sh_full - 1u,
      (uint32_t)dx0, (uint32_t)dy0, dw, 0u,
   };
   memcpy(pc_all, pc_f, sizeof(pc_f));
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, cs->pc_reg[v_idx], 12, pc_all);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (cs->imm_sz_dw[v_idx] > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, cs->imm_base_reg[v_idx],
         cs->imm_sz_dw[v_idx], cs->imm_values[v_idx]);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }

   uint64_t saddrs[2] = { siova, diova };
   uint32_t ssizes[2] = { ssize, dsize };
   ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint32_t w_words = ((uint32_t)dx0 + dw + lanes - 1u) / lanes - ((uint32_t)dx0 / lanes);
   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, cs->prog[v_idx].local_size, w_words, dh, 1);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static void
tu_a5xx_emit_ds_blit_region(struct tu_cmd_buffer *cmd,
                            struct tu_a5xx_image *src,
                            struct tu_a5xx_image *dst,
                            const VkImageBlit2 *rg)
{
   int32_t sx0 = rg->srcOffsets[0].x, sy0 = rg->srcOffsets[0].y;
   int32_t sx1 = rg->srcOffsets[1].x, sy1 = rg->srcOffsets[1].y;
   int32_t dx0 = rg->dstOffsets[0].x, dy0 = rg->dstOffsets[0].y;
   int32_t dx1 = rg->dstOffsets[1].x, dy1 = rg->dstOffsets[1].y;
   if (dx0 > dx1) { int32_t t = dx0; dx0 = dx1; dx1 = t; t = sx0; sx0 = sx1; sx1 = t; }
   if (dy0 > dy1) { int32_t t = dy0; dy0 = dy1; dy1 = t; t = sy0; sy0 = sy1; sy1 = t; }
   uint32_t dw = (uint32_t)(dx1 - dx0);
   uint32_t dh = (uint32_t)(dy1 - dy0);
   if (dw == 0 || dh == 0)
      return;

   bool do_depth = (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
   bool do_stencil = (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
   if (src->format == VK_FORMAT_S8_UINT) {
      do_depth = false;
      do_stencil = true;
   }

   if (do_depth || (do_stencil && !src->has_separate_stencil)) {
      tu_a5xx_emit_ds_blit_plane(cmd,
                                 src->iova, src->pitch, src->size,
                                 src->width, src->height,
                                 dst->iova, dst->pitch, dst->size,
                                 src->cpp, sx0, sy0, sx1, sy1, dx0, dy0, dw, dh);
   }
   if (do_stencil && src->has_separate_stencil && dst->has_separate_stencil) {
      tu_a5xx_emit_ds_blit_plane(cmd,
                                 src->stencil_iova, src->stencil_pitch, src->stencil_size,
                                 src->width, src->height,
                                 dst->stencil_iova, dst->stencil_pitch, dst->stencil_size,
                                 1u, sx0, sy0, sx1, sy1, dx0, dy0, dw, dh);
   }
}

static struct tu_device *tu_a5xx_s8_merge_cs_dev = NULL;
static struct tu_suballoc_bo tu_a5xx_s8_merge_cs_bo;
static struct tu_a5xx_cs_prog tu_a5xx_s8_merge_cs_prog;
static bool tu_a5xx_s8_merge_cs_ready = false;
static uint32_t tu_a5xx_s8_merge_cs_imm_base_reg = 0;
static uint32_t tu_a5xx_s8_merge_cs_imm_sz_dw = 0;
static uint32_t tu_a5xx_s8_merge_cs_imm_values[64];

static bool
tu_a5xx_ensure_s8_merge_cs(struct tu_device *device)
{
   if (tu_a5xx_s8_merge_cs_ready && tu_a5xx_s8_merge_cs_dev == device)
      return true;
   tu_a5xx_s8_merge_cs_ready = false;
   tu_a5xx_s8_merge_cs_dev = device;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE,
      ir3_get_compiler_options(device->compiler),
      "a5xx_s8_merge");
   b.shader->info.workgroup_size[0] = 1;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   nir_def *gid = nir_channel(&b, nir_load_workgroup_id(&b), 0);
   nir_def *src_w = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0),
                                  nir_ishl_imm(&b, gid, 2), .align_mul = 4);
   nir_def *base = nir_ishl_imm(&b, gid, 4);
   nir_def *one = nir_imm_int(&b, 1);
   nir_def *mask24 = nir_imm_int(&b, 0x00ffffffu);
   for (int i = 0; i < 4; i++) {
      nir_def *off = nir_iadd_imm(&b, base, i * 4);
      nir_def *dst_w = nir_load_ssbo(&b, 1, 32, one, off, .align_mul = 4);
      nir_def *sb = nir_iand_imm(&b, nir_ushr_imm(&b, src_w, i * 8), 0xffu);
      nir_def *out = nir_ior(&b, nir_iand(&b, dst_w, mask24), nir_ishl_imm(&b, sb, 24));
      nir_store_ssbo(&b, out, one, off, .write_mask = 1, .align_mul = 4);
   }

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&tu_a5xx_s8_merge_cs_bo,
                                       &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&tu_a5xx_s8_merge_cs_bo), v->bin, bin_bytes);

   memset(&tu_a5xx_s8_merge_cs_prog, 0, sizeof(tu_a5xx_s8_merge_cs_prog));
   tu_a5xx_s8_merge_cs_prog.shader_iova = tu_a5xx_s8_merge_cs_bo.iova;
   tu_a5xx_s8_merge_cs_prog.instrlen = v->instrlen;
   tu_a5xx_s8_merge_cs_prog.constlen = ALIGN_POT(v->constlen, 4);
   tu_a5xx_s8_merge_cs_prog.max_reg = v->info.max_reg;
   tu_a5xx_s8_merge_cs_prog.max_half_reg = v->info.max_half_reg;
   tu_a5xx_s8_merge_cs_prog.branchstack = ir3_shader_branchstack_hw(v);
   tu_a5xx_s8_merge_cs_prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   tu_a5xx_s8_merge_cs_prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   tu_a5xx_s8_merge_cs_prog.local_size[0] = 1;
   tu_a5xx_s8_merge_cs_prog.local_size[1] = 1;
   tu_a5xx_s8_merge_cs_prog.local_size[2] = 1;
   tu_a5xx_s8_merge_cs_prog.double_threadsize = v->info.double_threadsize;
   tu_a5xx_s8_merge_cs_prog.has_ssbo = true;

   tu_a5xx_s8_merge_cs_imm_base_reg = 0;
   tu_a5xx_s8_merge_cs_imm_sz_dw = 0;
   memset(tu_a5xx_s8_merge_cs_imm_values, 0, sizeof(tu_a5xx_s8_merge_cs_imm_values));
   {
      const struct ir3_const_state *const_state = ir3_const_state(v);
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         tu_a5xx_s8_merge_cs_imm_base_reg = base * 4;
         tu_a5xx_s8_merge_cs_imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 16);
         memcpy(tu_a5xx_s8_merge_cs_imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }

   ir3_shader_destroy(sh);
   tu_a5xx_s8_merge_cs_ready = true;
   return true;
}

static void
tu_a5xx_copy_buf_to_d24s8_stencil(struct tu_cmd_buffer *cmd,
                                  uint64_t src_iova, uint32_t src_pitch,
                                  const struct tu_a5xx_image *dst,
                                  uint32_t lvl, uint32_t layer,
                                  int32_t dx, int32_t dy, uint32_t w, uint32_t h)
{
   if (w == 0 || h == 0 || (w & 3u) != 0 || (src_iova & 3u) != 0)
      return;
   if (!tu_a5xx_ensure_s8_merge_cs(cmd->device))
      return;

   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_s8_merge_cs_prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (tu_a5xx_s8_merge_cs_imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, tu_a5xx_s8_merge_cs_imm_base_reg,
         tu_a5xx_s8_merge_cs_imm_sz_dw, tu_a5xx_s8_merge_cs_imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }

   uint64_t dst_base = dst->iova + dst->mip_offset[lvl] +
                       (uint64_t)layer * dst->layer_size;
   uint32_t dst_pitch = dst->mip_pitch[lvl];
   uint32_t num_dw = w / 4u;
   for (uint32_t y = 0; y < h; y++) {
      uint64_t saddrs[2] = {
         src_iova + (uint64_t)y * src_pitch,
         dst_base + (uint64_t)(dy + y) * dst_pitch + (uint64_t)dx * 4u,
      };
      uint32_t ssizes[2] = { w, w * 4u };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_s8_merge_cs_prog.local_size,
                                        num_dw, 1, 1);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static struct tu_device *tu_a5xx_s8_cs_dev = NULL;
static struct tu_suballoc_bo tu_a5xx_s8_cs_bo;
static struct tu_a5xx_cs_prog tu_a5xx_s8_cs_prog;
static bool tu_a5xx_s8_cs_ready = false;
static uint32_t tu_a5xx_s8_cs_imm_base_reg = 0;
static uint32_t tu_a5xx_s8_cs_imm_sz_dw = 0;
static uint32_t tu_a5xx_s8_cs_imm_values[64];

static bool
tu_a5xx_ensure_s8_extract_cs(struct tu_device *device)
{
   if (tu_a5xx_s8_cs_ready && tu_a5xx_s8_cs_dev == device)
      return true;
   tu_a5xx_s8_cs_ready = false;
   tu_a5xx_s8_cs_dev = device;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE,
      ir3_get_compiler_options(device->compiler),
      "a5xx_s8_extract");
   b.shader->info.workgroup_size[0] = 1;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   nir_def *gid = nir_channel(&b, nir_load_workgroup_id(&b), 0);
   nir_def *base = nir_ishl_imm(&b, gid, 4);
   nir_def *z = nir_imm_int(&b, 0);
   nir_def *s0 = nir_load_ssbo(&b, 1, 32, z, base, .align_mul = 4);
   nir_def *s1 = nir_load_ssbo(&b, 1, 32, z, nir_iadd_imm(&b, base, 4), .align_mul = 4);
   nir_def *s2 = nir_load_ssbo(&b, 1, 32, z, nir_iadd_imm(&b, base, 8), .align_mul = 4);
   nir_def *s3 = nir_load_ssbo(&b, 1, 32, z, nir_iadd_imm(&b, base, 12), .align_mul = 4);
   nir_def *b0 = nir_ushr_imm(&b, s0, 24);
   nir_def *b1 = nir_ishl_imm(&b, nir_ushr_imm(&b, s1, 24), 8);
   nir_def *b2 = nir_ishl_imm(&b, nir_ushr_imm(&b, s2, 24), 16);
   nir_def *b3 = nir_ishl_imm(&b, nir_ushr_imm(&b, s3, 24), 24);
   nir_def *packed = nir_ior(&b, nir_ior(&b, b0, b1), nir_ior(&b, b2, b3));
   nir_store_ssbo(&b, packed, nir_imm_int(&b, 1), nir_ishl_imm(&b, gid, 2),
                  .write_mask = 1, .align_mul = 4);

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   uint32_t alloc_bytes = MAX2(bin_bytes, v->info.size);
   VkResult res = tu_suballoc_bo_alloc(&tu_a5xx_s8_cs_bo,
                                       &device->pipeline_suballoc,
                                       alloc_bytes, 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint8_t *map = (uint8_t *)tu_suballoc_bo_map(&tu_a5xx_s8_cs_bo);
   memcpy(map, v->bin, bin_bytes);

   memset(&tu_a5xx_s8_cs_prog, 0, sizeof(tu_a5xx_s8_cs_prog));
   tu_a5xx_s8_cs_prog.shader_iova = tu_a5xx_s8_cs_bo.iova;
   tu_a5xx_s8_cs_prog.instrlen = v->instrlen;
   tu_a5xx_s8_cs_prog.constlen = ALIGN_POT(v->constlen, 4);
   tu_a5xx_s8_cs_prog.max_reg = v->info.max_reg;
   tu_a5xx_s8_cs_prog.max_half_reg = v->info.max_half_reg;
   tu_a5xx_s8_cs_prog.branchstack = ir3_shader_branchstack_hw(v);
   tu_a5xx_s8_cs_prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   tu_a5xx_s8_cs_prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   tu_a5xx_s8_cs_prog.local_size[0] = 1;
   tu_a5xx_s8_cs_prog.local_size[1] = 1;
   tu_a5xx_s8_cs_prog.local_size[2] = 1;
   tu_a5xx_s8_cs_prog.double_threadsize = v->info.double_threadsize;
   tu_a5xx_s8_cs_prog.has_ssbo = true;

   tu_a5xx_s8_cs_imm_base_reg = 0;
   tu_a5xx_s8_cs_imm_sz_dw = 0;
   memset(tu_a5xx_s8_cs_imm_values, 0, sizeof(tu_a5xx_s8_cs_imm_values));
   {
      const struct ir3_const_state *const_state = ir3_const_state(v);
      uint32_t base = const_state->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         tu_a5xx_s8_cs_imm_base_reg = base * 4;
         tu_a5xx_s8_cs_imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 16);
         memcpy(tu_a5xx_s8_cs_imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }

   ir3_shader_destroy(sh);
   tu_a5xx_s8_cs_ready = true;
   return true;
}

struct tu_a5xx_d24s8_clr_cs_entry {
   struct tu_device *dev;
   bool ready;
   struct tu_suballoc_bo bo;
   struct tu_a5xx_cs_prog prog;
   uint32_t pc_reg;
   uint32_t imm_base_reg;
   uint32_t imm_sz_dw;
   uint32_t imm_values[64];
};
static struct tu_a5xx_d24s8_clr_cs_entry tu_a5xx_d24s8_clr_cs[2]; /* 0: depth, 1: stencil */

static bool
tu_a5xx_ensure_d24s8_clr_cs(struct tu_device *device, unsigned idx)
{
   struct tu_a5xx_d24s8_clr_cs_entry *e = &tu_a5xx_d24s8_clr_cs[idx];
   if (e->ready && e->dev == device)
      return true;
   e->ready = false;
   e->dev = device;

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE,
      ir3_get_compiler_options(device->compiler),
      idx == 0 ? "a5xx_d24s8_clr_d" : "a5xx_d24s8_clr_s");
   b.shader->info.workgroup_size[0] = 1;
   b.shader->info.workgroup_size[1] = 1;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 2;

   nir_def *gid = nir_channel(&b, nir_load_workgroup_id(&b), 0);
   nir_def *off = nir_ishl_imm(&b, gid, 2);
   nir_def *fill_w = nir_load_const_ir3(&b, 1, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *src_w = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), off, .align_mul = 4);
   nir_def *out;
   if (idx == 0) {
      /* keep stencil [31:24] from src_w, take depth [23:0] from fill_w */
      nir_def *keep_s = nir_ishl_imm(&b, nir_ushr_imm(&b, src_w, 24), 24);
      nir_def *new_d = nir_ushr_imm(&b, nir_ishl_imm(&b, fill_w, 8), 8);
      out = nir_ior(&b, keep_s, new_d);
   } else {
      /* keep depth [23:0] from src_w, take stencil [31:24] from fill_w */
      nir_def *keep_d = nir_ushr_imm(&b, nir_ishl_imm(&b, src_w, 8), 8);
      nir_def *new_s = nir_ishl_imm(&b, nir_ushr_imm(&b, fill_w, 24), 24);
      out = nir_ior(&b, keep_d, new_s);
   }
   nir_store_ssbo(&b, out, nir_imm_int(&b, 1), off, .write_mask = 1, .align_mul = 4);

   NIR_PASS(_, b.shader, nir_lower_system_values);
   NIR_PASS(_, b.shader, nir_lower_compute_system_values, NULL);

   struct ir3_shader_options opts = {};
   opts.push_consts_type = IR3_PUSH_CONSTS_PER_STAGE;
   opts.push_consts_dwords = 16;
   ir3_const_alloc(&opts.const_allocs, IR3_CONST_ALLOC_PUSH_CONSTS, 4, 4);
   struct ir3_shader *sh = ir3_shader_from_nir(device->compiler, b.shader, &opts);
   if (!sh)
      return false;
   struct ir3_shader_key key = {};
   struct ir3_shader_variant *v = ir3_shader_create_variant(sh, &key, false);
   if (!v) {
      ir3_shader_destroy(sh);
      return false;
   }
   uint32_t bin_bytes = v->info.sizedwords * 4;
   VkResult res = tu_suballoc_bo_alloc(&e->bo, &device->pipeline_suballoc,
                                       MAX2(bin_bytes, v->info.size), 128);
   if (res != VK_SUCCESS) {
      ir3_shader_destroy(sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&e->bo), v->bin, bin_bytes);
   memset(&e->prog, 0, sizeof(e->prog));
   e->prog.shader_iova = e->bo.iova;
   e->prog.instrlen = v->instrlen;
   e->prog.constlen = ALIGN_POT(v->constlen, 4);
   e->prog.max_reg = v->info.max_reg;
   e->prog.max_half_reg = v->info.max_half_reg;
   e->prog.branchstack = ir3_shader_branchstack_hw(v);
   e->prog.wgid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_WORKGROUP_ID);
   e->prog.localid_regid = ir3_find_sysval_regid(v, SYSTEM_VALUE_LOCAL_INVOCATION_ID);
   e->prog.local_size[0] = 1;
   e->prog.local_size[1] = 1;
   e->prog.local_size[2] = 1;
   e->prog.double_threadsize = v->info.double_threadsize;
   e->prog.has_ssbo = true;
   const struct ir3_const_state *cstate = ir3_const_state(v);
   e->pc_reg = cstate->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;
   e->imm_sz_dw = 0;
   if (v->imm_state.count > 0) {
      unsigned base = cstate->allocs.max_const_offset_vec4;
      int sz_vec4 = (int)DIV_ROUND_UP(v->imm_state.count, 4);
      sz_vec4 = MIN2(sz_vec4 + (int)base, (int)v->constlen) - (int)base;
      if (sz_vec4 > 0) {
         e->imm_base_reg = base * 4;
         e->imm_sz_dw = ALIGN_POT((uint32_t)sz_vec4 * 4, 16);
         memcpy(e->imm_values, v->imm_state.values,
                MIN2(v->imm_state.count, 64u) * sizeof(uint32_t));
      }
   }
   ir3_shader_destroy(sh);
   e->ready = true;
   return true;
}

static bool
tu_a5xx_clear_d24s8_rect_masked(struct tu_cmd_buffer *cmd,
                                struct tu_a5xx_image *dimg,
                                uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                uint32_t dword_val, uint32_t zs_mask)
{
   unsigned idx = (zs_mask == 0x1u) ? 0u : 1u;
   if (w == 0 || h == 0 || !tu_a5xx_ensure_d24s8_clr_cs(cmd->device, idx))
      return false;
   struct tu_a5xx_d24s8_clr_cs_entry *e = &tu_a5xx_d24s8_clr_cs[idx];
   uint32_t pitch = ALIGN_POT(w * 4u, 64u);
   uint32_t sz = pitch * h;
   uint64_t stage_iova = tu_a5xx_get_staging_iova(cmd->device, sz);
   uint64_t out_iova = tu_a5xx_get_staging_iova(cmd->device, sz);
   if (!stage_iova || !out_iova)
      return false;
   uint32_t tmp[128];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint32_t hbb = cmd->device->physical_device->info->highest_bank_bit;
   uint32_t nsp = cmd->device->physical_device->info->num_sp_cores;
   ndw = tu_a5xx_hw_emit_blit_2d(tmp, hbb, nsp, 4u, 3u /* TILE5_3 */, 0u /* TILE5_LINEAR */,
      dimg->iova, dimg->pitch, dimg->size, dimg->width, dimg->height,
      x, y,
      stage_iova, pitch, sz, 0u, 0u, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint32_t num_dw = sz / 4u;
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &e->prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   uint32_t pc[4] = { dword_val, 0, 0, 0 };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, e->pc_reg, 4, pc);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (e->imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, e->imm_base_reg, e->imm_sz_dw, e->imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }
   uint64_t saddrs[2] = { stage_iova, out_iova };
   uint32_t ssizes[2] = { sz, sz };
   ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, e->prog.local_size, num_dw, 1, 1);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_blit_2d(tmp, hbb, nsp, 4u, 0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
      out_iova, pitch, sz, w, h,
      0u, 0u,
      dimg->iova, dimg->pitch, dimg->size, x, y, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   return true;
}

static void
tu_a5xx_copy_stencil_to_buf(struct tu_cmd_buffer *cmd,
                            const struct tu_a5xx_image *src,
                            uint64_t dst_base, uint32_t dst_pitch,
                            int32_t sx, int32_t sy, uint32_t w, uint32_t h)
{
   if (w == 0 || h == 0)
      return;
   if (!tu_a5xx_ensure_s8_extract_cs(cmd->device))
      return;

   bool fast = ((w & 3u) == 0 && dst_pitch == w && (dst_base & 3u) == 0 &&
                ALIGN_POT(w * 4u, 64u) == w * 4u);
   uint32_t w_pad = fast ? w : ALIGN_POT(w, 16u);
   uint32_t lin_pitch = ALIGN_POT(w_pad * 4u, 64u);
   uint32_t lin_size = lin_pitch * h;
   uint64_t stg_iova = tu_a5xx_get_staging_iova(cmd->device, lin_size);
   if (!stg_iova)
      return;
   uint64_t out_iova = dst_base;
   uint32_t out_size = w_pad * h;
   if (!fast) {
      out_iova = tu_a5xx_get_staging_iova(cmd->device, ALIGN_POT(out_size, 64u));
      if (!out_iova)
         return;
   }

   uint32_t src_tile = src->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
   /* Untile D24S8 from TILE5_3 (or copy if linear) into linear staging buffer */
   uint32_t btmp[128];
   unsigned bndw = tu_a5xx_hw_emit_blit_2d(
      btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
      4u, src_tile, 0u /* TILE5_LINEAR */,
      src->iova, src->pitch, src->size, src->width, src->height,
      (uint32_t)sx, (uint32_t)sy,
      stg_iova, lin_pitch, lin_size,
      0, 0, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);

   uint32_t num_dw = out_size / 4u;
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_s8_cs_prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (tu_a5xx_s8_cs_imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, tu_a5xx_s8_cs_imm_base_reg,
         tu_a5xx_s8_cs_imm_sz_dw, tu_a5xx_s8_cs_imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }

   uint64_t saddrs[2] = { stg_iova, out_iova };
   uint32_t ssizes[2] = { lin_size, num_dw * 4u };
   ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_s8_cs_prog.local_size,
                                     num_dw, 1, 1);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (!fast) {
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      for (uint32_t y = 0; y < h; y++) {
         uint64_t sa = out_iova + (uint64_t)y * w_pad;
         uint64_t da = dst_base + (uint64_t)y * dst_pitch;
         if ((sa & 3u) == 0 && (da & 3u) == 0 && (w & 3u) == 0) {
            uint32_t row_dw = w / 4u;
            for (uint32_t x = 0; x < row_dw; x++) {
               unsigned mndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + x * 4u, sa + x * 4u);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, mndw);
            }
         } else {
            tu_a5xx_emit_byte_copy_row(cmd, sa, da, w);
         }
      }
      ndw = tu_a5xx_hw_emit_wfi(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

static void
tu_a5xx_copy_image_to_buffer_region(struct tu_cmd_buffer *cmd,
                                    const struct tu_a5xx_image *src,
                                    struct tu_buffer *dst,
                                    const VkBufferImageCopy2 *rg)
{
   uint32_t tmp[8];
   uint32_t lvl = rg->imageSubresource.mipLevel;
   if (lvl >= src->mip_levels)
      return;
   uint32_t max_layers = (src->array_layers > rg->imageSubresource.baseArrayLayer)
      ? src->array_layers - rg->imageSubresource.baseArrayLayer : 0u;
   uint32_t layers = rg->imageSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS
      ? max_layers
      : MIN2(rg->imageSubresource.layerCount ? rg->imageSubresource.layerCount : 1u, max_layers);
   if (layers == 0)
      return;

   if (src->is_depth && rg->imageSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT) {
      uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
      uint64_t dst_base = dst->vk.device_address + rg->bufferOffset;
      if (src->has_separate_stencil) {
         uint32_t w = rg->imageExtent.width;
         uint32_t h = rg->imageExtent.height;
         uint32_t lin_pitch = ALIGN_POT(row_len, 64u);
         uint32_t st_tile = src->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
         if (lin_pitch == row_len && (dst_base & 63u) == 0) {
            uint32_t btmp[128];
            unsigned bndw = tu_a5xx_hw_emit_blit_2d(
               btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
               1u, st_tile, 0u /* TILE5_LINEAR */,
               src->stencil_iova, src->stencil_pitch, src->stencil_size,
               src->width, src->height,
               (uint32_t)rg->imageOffset.x, (uint32_t)rg->imageOffset.y,
               dst_base, lin_pitch, lin_pitch * h,
               0, 0, w, h);
            tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
            unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
         } else {
            uint32_t lin_size = lin_pitch * h;
            uint64_t stg_iova = tu_a5xx_get_staging_iova(cmd->device, lin_size);
            if (stg_iova) {
               uint32_t btmp[128];
               unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                  btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
                  1u, st_tile, 0u /* TILE5_LINEAR */,
                  src->stencil_iova, src->stencil_pitch, src->stencil_size,
                  src->width, src->height,
                  (uint32_t)rg->imageOffset.x, (uint32_t)rg->imageOffset.y,
                  stg_iova, lin_pitch, lin_size,
                  0, 0, w, h);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
               unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
               for (uint32_t y = 0; y < h; y++) {
                  uint64_t sa = stg_iova + (uint64_t)y * lin_pitch;
                  uint64_t da = dst_base + (uint64_t)y * row_len;
                  if ((sa & 3u) == 0 && (da & 3u) == 0 && (w & 3u) == 0) {
                     uint32_t row_dw = w / 4u;
                     for (uint32_t x = 0; x < row_dw; x++) {
                        unsigned mndw = tu_a5xx_hw_emit_mem_to_mem(
                           tmp, da + x * 4u, sa + x * 4u);
                        tu_a5xx_emit_dwords(&cmd->cs, tmp, mndw);
                     }
                  } else {
                     tu_a5xx_emit_byte_copy_row(cmd, sa, da, w);
                  }
               }
            }
         }
      } else if (src->format == VK_FORMAT_D24_UNORM_S8_UINT) {
         tu_a5xx_copy_stencil_to_buf(cmd, src, dst_base,
                                     row_len, rg->imageOffset.x, rg->imageOffset.y,
                                     rg->imageExtent.width, rg->imageExtent.height);
      }
      return;
   }

   uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
   uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
   uint32_t bx = src->block_w ? src->block_w : 1u;
   uint32_t by = src->block_h ? src->block_h : 1u;
   uint32_t row_len_blks = DIV_ROUND_UP(row_len, bx);
   uint32_t img_h_blks = DIV_ROUND_UP(img_h, by);
   uint32_t dst_pitch = row_len_blks * src->cpp;
   uint32_t dst_slice = dst_pitch * img_h_blks;
   uint32_t depths = rg->imageExtent.depth ? rg->imageExtent.depth : 1u;
   uint64_t dst_base = dst->vk.device_address + rg->bufferOffset;
   if (src->is_depth && (src->cpp == 2 || src->cpp == 4)) {
      for (uint32_t layer = 0; layer < layers; layer++) {
         tu_a5xx_copy_depth_to_buf(cmd, src, lvl,
                                   rg->imageSubresource.baseArrayLayer + layer,
                                   dst_base + (uint64_t)layer * dst_slice,
                                   dst_pitch,
                                   rg->imageOffset.x, rg->imageOffset.y,
                                   rg->imageExtent.width, rg->imageExtent.height);
      }
      return;
   }

   uint32_t spitch = src->mip_pitch[lvl];
   uint32_t mw = MAX2(1u, src->width >> lvl);
   uint32_t mh = MAX2(1u, src->height >> lvl);
   uint32_t y_cnt = DIV_ROUND_UP(rg->imageExtent.height, by);
   uint32_t x_off_bytes = (rg->imageOffset.x / bx) * src->cpp;
   uint32_t y_off_blks = rg->imageOffset.y / by;
   uint32_t row_bytes = DIV_ROUND_UP(rg->imageExtent.width, bx) * src->cpp;
   uint32_t row_dwords = (row_bytes + 3u) / 4u;

   for (uint32_t layer = 0; layer < layers; layer++) {
      uint32_t al = rg->imageSubresource.baseArrayLayer + layer;
      for (uint32_t z = 0; z < depths; z++) {
         uint64_t sa_base = src->iova + src->mip_offset[lvl] +
            (src->is_3d ? (uint64_t)(rg->imageOffset.z + z) * src->mip_slice_size[lvl]
                        : (uint64_t)al * src->layer_size);
         uint64_t da_base = dst_base + (uint64_t)(src->is_3d ? z : layer) * dst_slice;
         if (!src->is_depth && bx == 1 && by == 1 &&
             (src->cpp == 1 || src->cpp == 2 || src->cpp == 4) &&
             rg->imageOffset.x == 0 && rg->imageOffset.y == 0 &&
             rg->imageExtent.width > 0 && rg->imageExtent.height > 0 &&
             (sa_base & 63u) == 0 && (da_base & 63u) == 0 &&
             (spitch & 63u) == 0 && (dst_pitch & 63u) == 0) {
            uint32_t btmp[128];
            unsigned bndw = tu_a5xx_hw_emit_blit_2d(
               btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
               src->cpp, 0u /* TILE5_LINEAR */, 0u /* TILE5_LINEAR */,
               sa_base, spitch, src->is_3d ? src->mip_slice_size[lvl] : src->size,
               mw, mh,
               (uint32_t)rg->imageOffset.x, (uint32_t)rg->imageOffset.y,
               da_base, dst_pitch, dst_pitch * rg->imageExtent.height,
               0, 0, rg->imageExtent.width, rg->imageExtent.height);
            tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
            unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
            continue;
         }
         for (uint32_t y = 0; y < y_cnt; y++) {
            uint64_t sa = sa_base + (uint64_t)(y_off_blks + y) * spitch + x_off_bytes;
            uint64_t da = da_base + (uint64_t)y * dst_pitch;
            if ((sa & 3u) == 0 && (da & 3u) == 0 && (row_bytes & 3u) == 0) {
               for (uint32_t x = 0; x < row_dwords; x++) {
                  unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + x * 4u, sa + x * 4u);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
               }
            } else {
               tu_a5xx_emit_byte_copy_row(cmd, sa, da, row_bytes);
            }
         }
      }
   }
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImageToBuffer(VkCommandBuffer commandBuffer,
                             VkImage srcImage,
                             VkImageLayout srcImageLayout,
                             VkBuffer dstBuffer,
                             uint32_t regionCount,
                             const VkBufferImageCopy *pRegions)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, src, srcImage);
   VK_FROM_HANDLE(tu_buffer, dst, dstBuffer);
   uint32_t tmp[8];

   for (uint32_t r = 0; r < regionCount; r++) {
      VkBufferImageCopy2 rg2 = {
         .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
         .bufferOffset = pRegions[r].bufferOffset,
         .bufferRowLength = pRegions[r].bufferRowLength,
         .bufferImageHeight = pRegions[r].bufferImageHeight,
         .imageSubresource = pRegions[r].imageSubresource,
         .imageOffset = pRegions[r].imageOffset,
         .imageExtent = pRegions[r].imageExtent,
      };
      tu_a5xx_copy_image_to_buffer_region(cmd, src, dst, &rg2);
   }
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBuffer2(VkCommandBuffer commandBuffer,
                       const VkCopyBufferInfo2 *pInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, src, pInfo->srcBuffer);
   VK_FROM_HANDLE(tu_buffer, dst, pInfo->dstBuffer);
   uint32_t tmp[8];
   for (uint32_t r = 0; r < pInfo->regionCount; r++) {
      uint64_t sa = src->vk.device_address + pInfo->pRegions[r].srcOffset;
      uint64_t da = dst->vk.device_address + pInfo->pRegions[r].dstOffset;
      uint64_t sz = pInfo->pRegions[r].size & ~3ull;
      for (uint64_t off = 0; off < sz; off += 4) {
         unsigned ndw = tu_a5xx_hw_emit_mem_to_mem(tmp, da + off, sa + off);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBufferToImage2(VkCommandBuffer commandBuffer,
                              const VkCopyBufferToImageInfo2 *pInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, src, pInfo->srcBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, dst, pInfo->dstImage);
   uint32_t tmp[8];
   if (dst->is_depth && !dst->depth_linear) {
      dst->depth_linear = true;
      if (dst->mip_levels > 1u && dst->samples <= 1u) {
         uint32_t cpp_shift = dst->cpp ? (uint32_t)(ffs(dst->cpp) - 1) : 0u;
         uint32_t pa_bytes = 64u << cpp_shift;
         dst->pitch_align = cpp_shift;
         uint32_t pitch0 = ALIGN_POT(dst->width * dst->cpp, pa_bytes);
         uint64_t running = 0;
         for (uint32_t l = 0; l < dst->mip_levels; l++) {
            uint32_t lp = ALIGN_POT(MAX2(1u, pitch0 >> l), pa_bytes);
            uint32_t lh = MAX2(1u, dst->height >> l);
            if (l == dst->mip_levels - 1u)
               lh = ALIGN_POT(lh, 32u);
            dst->mip_offset[l] = running;
            dst->mip_pitch[l] = lp;
            dst->mip_slice_size[l] = lh * lp;
            running += lh * lp;
         }
         dst->pitch = dst->mip_pitch[0];
         dst->layer_size = ALIGN_POT(running, 4096u);
         if (dst->format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
            uint32_t sp_bytes = 64u;
            uint32_t spitch0 = ALIGN_POT(dst->width, sp_bytes);
            uint32_t srun = 0;
            dst->stencil_pitch_align = 0;
            for (uint32_t l = 0; l < dst->mip_levels; l++) {
               uint32_t lp = ALIGN_POT(MAX2(1u, spitch0 >> l), sp_bytes);
               uint32_t lh = MAX2(1u, dst->height >> l);
               if (l == dst->mip_levels - 1u)
                  lh = ALIGN_POT(lh, 32u);
               dst->stencil_mip_offset[l] = srun;
               dst->stencil_mip_pitch[l] = lp;
               srun += lh * lp;
            }
            dst->stencil_pitch = dst->stencil_mip_pitch[0];
            dst->stencil_layer_size = ALIGN_POT(srun, 4096u);
         } else if (dst->format == VK_FORMAT_S8_UINT) {
            dst->stencil_pitch_align = dst->pitch_align;
            dst->stencil_pitch = dst->pitch;
            dst->stencil_layer_size = dst->layer_size;
            for (uint32_t l = 0; l < dst->mip_levels; l++) {
               dst->stencil_mip_offset[l] = dst->mip_offset[l];
               dst->stencil_mip_pitch[l] = dst->mip_pitch[l];
            }
         }
      }
   }
   for (uint32_t r = 0; r < pInfo->regionCount; r++) {
      const VkBufferImageCopy2 *rg = &pInfo->pRegions[r];
      uint32_t lvl = rg->imageSubresource.mipLevel;
      if (lvl >= dst->mip_levels)
         continue;
      bool copy_stencil = (dst->format == VK_FORMAT_D32_SFLOAT_S8_UINT &&
                           rg->imageSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT);
      if (dst->format == VK_FORMAT_D24_UNORM_S8_UINT &&
          rg->imageSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT) {
         uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
         uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
         uint32_t src_slice = row_len * img_h;
         uint32_t max_layers = (dst->array_layers > rg->imageSubresource.baseArrayLayer)
            ? dst->array_layers - rg->imageSubresource.baseArrayLayer : 0u;
         uint32_t layers = rg->imageSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS
            ? max_layers
            : MIN2(rg->imageSubresource.layerCount ? rg->imageSubresource.layerCount : 1u, max_layers);
         for (uint32_t layer = 0; layer < layers; layer++) {
            tu_a5xx_copy_buf_to_d24s8_stencil(
               cmd, src->vk.device_address + rg->bufferOffset + (uint64_t)layer * src_slice,
               row_len, dst, lvl, rg->imageSubresource.baseArrayLayer + layer,
               rg->imageOffset.x, rg->imageOffset.y,
               rg->imageExtent.width, rg->imageExtent.height);
         }
         continue;
      }
      uint32_t dcpp = copy_stencil ? 1u : dst->cpp;
      uint32_t dpitch = copy_stencil ? dst->stencil_mip_pitch[lvl] : dst->mip_pitch[lvl];
      uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
      uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
      uint32_t row_len_blks = DIV_ROUND_UP(row_len, dst->block_w);
      uint32_t img_h_blks = DIV_ROUND_UP(img_h, dst->block_h);
      uint32_t src_pitch = row_len_blks * dcpp;
      uint32_t src_slice = src_pitch * img_h_blks;
      uint32_t row_bytes = DIV_ROUND_UP(rg->imageExtent.width, dst->block_w) * dcpp;
      uint32_t y_cnt = DIV_ROUND_UP(rg->imageExtent.height, dst->block_h);
      uint32_t y_off = rg->imageOffset.y / dst->block_h;
      uint32_t x_off = rg->imageOffset.x / dst->block_w;
      uint32_t max_layers = (dst->array_layers > rg->imageSubresource.baseArrayLayer)
         ? dst->array_layers - rg->imageSubresource.baseArrayLayer : 0u;
      uint32_t layers = rg->imageSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS
         ? max_layers
         : MIN2(rg->imageSubresource.layerCount ? rg->imageSubresource.layerCount : 1u, max_layers);
      uint32_t depths = rg->imageExtent.depth ? rg->imageExtent.depth : 1u;
      for (uint32_t layer = 0; layer < layers; layer++) {
         uint32_t al = rg->imageSubresource.baseArrayLayer + layer;
         if (al >= dst->array_layers)
            continue;
         for (uint32_t z = 0; z < depths; z++) {
            uint64_t da_base = copy_stencil
               ? (dst->stencil_iova + dst->stencil_mip_offset[lvl] +
                  (uint64_t)al * dst->stencil_layer_size)
               : (dst->iova + dst->mip_offset[lvl] +
                  (dst->is_3d ? (uint64_t)(rg->imageOffset.z + z) * dst->mip_slice_size[lvl]
                              : (uint64_t)al * dst->layer_size));
            uint64_t sa_base = src->vk.device_address + rg->bufferOffset +
                               (uint64_t)(dst->is_3d ? z : layer) * src_slice;
            uint32_t w = rg->imageExtent.width;
            if ((!dst->is_depth || copy_stencil) && dst->block_w == 1 && dst->block_h == 1 &&
                (dcpp == 1 || dcpp == 2 || dcpp == 4) &&
                w > 0 && y_cnt > 0 &&
                (sa_base & 63u) == 0 && (da_base & 63u) == 0 &&
                (src_pitch & 63u) == 0 && (dpitch & 63u) == 0) {
               uint32_t btmp[128];
               unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                  btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
                  dcpp, 0u /* TILE5_LINEAR */, 0u /* TILE5_LINEAR */,
                  sa_base, src_pitch, src_pitch * y_cnt,
                  w, y_cnt, 0, 0,
                  da_base, dpitch, copy_stencil ? dst->stencil_size : dst->size,
                  x_off, y_off, w, y_cnt);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
               unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
               continue;
            }
            if (row_bytes >= 256u && y_cnt > 0u &&
                (sa_base & 3u) == 0u && (da_base & 3u) == 0u &&
                (src_pitch & 3u) == 0u && (dpitch & 3u) == 0u &&
                (row_bytes & 3u) == 0u &&
                tu_a5xx_ensure_memcpy_cs(cmd->device)) {
               uint32_t row_dw = row_bytes / 4u;
               uint32_t ctmp[64];
               unsigned cndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               cndw = tu_a5xx_hw_emit_cs_program(ctmp, &tu_a5xx_memcpy_prog);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               if (tu_a5xx_memcpy_imm_sz_dw > 0) {
                  uint32_t const_buf[3 + 64];
                  unsigned indw = tu_a5xx_hw_emit_cs_consts(
                     const_buf, tu_a5xx_memcpy_imm_base_reg,
                     tu_a5xx_memcpy_imm_sz_dw, tu_a5xx_memcpy_imm_values);
                  tu_a5xx_emit_dwords(&cmd->cs, const_buf, indw);
               }
               uint32_t pc[4] = { row_dw, 0, 0, 0 };
               cndw = tu_a5xx_hw_emit_cs_consts(ctmp, tu_a5xx_memcpy_pc_reg, 4, pc);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               uint32_t groups = DIV_ROUND_UP(row_dw, 64u);
               uint32_t ssizes[2] = { row_bytes, row_bytes };
               for (uint32_t y = 0; y < y_cnt; y++) {
                  uint64_t saddrs[2] = {
                     sa_base + (uint64_t)y * src_pitch,
                     da_base + (uint64_t)(y_off + y) * dpitch + (uint64_t)x_off * dcpp,
                  };
                  cndw = tu_a5xx_hw_emit_cs_ssbos(ctmp, 2, saddrs, ssizes);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                  cndw = tu_a5xx_hw_emit_cs_dispatch(ctmp, tu_a5xx_memcpy_prog.local_size, groups, 1, 1);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               }
               cndw = tu_a5xx_hw_emit_cache_flush_ts(ctmp, cmd->device->global_bo->iova, 0);
               tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
               continue;
            }
            for (uint32_t y = 0; y < y_cnt; y++) {
               uint64_t soff = rg->bufferOffset +
                               (uint64_t)(dst->is_3d ? z : layer) * src_slice +
                               (uint64_t)y * src_pitch;
               uint64_t da = da_base +
                             (uint64_t)(y_off + y) * dpitch +
                             (uint64_t)x_off * dcpp;
               tu_a5xx_emit_copy_row(cmd, src, soff, da, row_bytes);
            }
         }
      }
   }
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImageToBuffer2(VkCommandBuffer commandBuffer,
                              const VkCopyImageToBufferInfo2 *pInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, src, pInfo->srcImage);
   VK_FROM_HANDLE(tu_buffer, dst, pInfo->dstBuffer);
   uint32_t tmp[8];
   for (uint32_t r = 0; r < pInfo->regionCount; r++) {
      tu_a5xx_copy_image_to_buffer_region(cmd, src, dst, &pInfo->pRegions[r]);
   }
   unsigned ndw = tu_a5xx_hw_emit_wfi(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearAttachments(VkCommandBuffer commandBuffer,
                            uint32_t attachmentCount,
                            const VkClearAttachment *pAttachments,
                            uint32_t rectCount,
                            const VkClearRect *pRects)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   struct tu_a5xx_cmd_state *st = tu_a5xx_get_cmd_state(commandBuffer, false);
   if ((!st || !st->fb) && cmd->vk.level == VK_COMMAND_BUFFER_LEVEL_SECONDARY &&
       attachmentCount && rectCount) {
      st = tu_a5xx_get_cmd_state(commandBuffer, true);
      auto *arr = (decltype(st->deferred_clears))realloc(
         st->deferred_clears,
         (st->deferred_clear_count + 1) * sizeof(*st->deferred_clears));
      if (arr) {
         st->deferred_clears = arr;
         auto *dc = &st->deferred_clears[st->deferred_clear_count];
         dc->att_count = attachmentCount;
         dc->rect_count = rectCount;
         dc->atts = (VkClearAttachment *)malloc(attachmentCount * sizeof(*dc->atts));
         dc->rects = (VkClearRect *)malloc(rectCount * sizeof(*dc->rects));
         if (dc->atts && dc->rects) {
            memcpy(dc->atts, pAttachments, attachmentCount * sizeof(*dc->atts));
            memcpy(dc->rects, pRects, rectCount * sizeof(*dc->rects));
            st->deferred_clear_count++;
         } else {
            free(dc->atts);
            free(dc->rects);
         }
      }
      return;
   }
   if (!st || !st->fb || st->fb->attachment_count == 0)
      return;
   struct tu_a5xx_image *dimg = NULL;
   if (st->rp && st->cur_subpass < st->rp->subpass_count) {
      int32_t da = st->rp->subpasses[st->cur_subpass].depth_att;
      if (da >= 0 && (uint32_t)da < st->fb->attachment_count &&
          st->fb->attachments[da] && st->fb->attachments[da]->image &&
          st->fb->attachments[da]->image->is_depth)
         dimg = st->fb->attachments[da]->image;
   } else {
      for (uint32_t i = 0; i < st->fb->attachment_count; i++) {
         if (!st->fb->attachments[i] || !st->fb->attachments[i]->image)
            continue;
         if (st->fb->attachments[i]->image->is_depth) {
            if (!dimg) dimg = st->fb->attachments[i]->image;
         }
      }
   }
   uint32_t tmp[32];
   /* Flush any prior color/depth CCU writes before direct linear clear */
   unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(
      tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
   for (uint32_t a = 0; a < attachmentCount; a++) {
      if (pAttachments[a].aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) {
         uint32_t ca_idx = pAttachments[a].colorAttachment;
         const struct tu_a5xx_image_view *civ = NULL;
         if (st->rp && st->cur_subpass < st->rp->subpass_count) {
            const auto *sp = &st->rp->subpasses[st->cur_subpass];
            if (ca_idx < sp->color_count) {
               int32_t att = sp->color_att[ca_idx];
               if (att >= 0 && (uint32_t)att < st->fb->attachment_count)
                  civ = st->fb->attachments[att];
            }
         } else {
            uint32_t seen = 0;
            for (uint32_t i = 0; i < st->fb->attachment_count; i++) {
               if (st->fb->attachments[i] && st->fb->attachments[i]->image &&
                   !st->fb->attachments[i]->image->is_depth) {
                  if (seen++ == ca_idx) {
                     civ = st->fb->attachments[i];
                     break;
                  }
               }
            }
         }
         struct tu_a5xx_image *acimg = civ ? civ->image : NULL;
         if (acimg && !acimg->is_depth) {
            uint32_t lvl = civ->base_mip_level < acimg->mip_levels ? civ->base_mip_level : 0u;
            uint32_t lw = MAX2(1u, acimg->width >> lvl);
            uint32_t lh = MAX2(1u, acimg->height >> lvl);
            uint32_t lpitch = acimg->mip_pitch[lvl] ? acimg->mip_pitch[lvl] : acimg->pitch;
            uint32_t lstride = acimg->is_3d ? acimg->mip_slice_size[lvl] : acimg->layer_size;
            uint64_t base_iova = tu_a5xx_iv_iova(civ);
            uint64_t saved_iova = acimg->iova;
            uint32_t saved_pitch = acimg->pitch;
            uint32_t saved_w = acimg->width;
            uint32_t saved_h = acimg->height;
            acimg->pitch = lpitch;
            acimg->width = lw;
            acimg->height = lh;
            for (uint32_t r = 0; r < rectCount; r++) {
               int32_t rx = pRects[r].rect.offset.x;
               int32_t ry = pRects[r].rect.offset.y;
               int32_t rw = (int32_t)pRects[r].rect.extent.width;
               int32_t rh = (int32_t)pRects[r].rect.extent.height;
               if (rx < 0) { rw += rx; rx = 0; }
               if (ry < 0) { rh += ry; ry = 0; }
               if (rx + rw > (int32_t)lw) rw = (int32_t)lw - rx;
               if (ry + rh > (int32_t)lh) rh = (int32_t)lh - ry;
               if (rw <= 0 || rh <= 0)
                  continue;
               uint32_t layers = pRects[r].layerCount ? pRects[r].layerCount : 1u;
               for (uint32_t l = 0; l < layers; l++) {
                  uint32_t al = civ->base_array_layer + pRects[r].baseArrayLayer + l;
                  if (al >= acimg->array_layers)
                     break;
                  acimg->iova = base_iova + (uint64_t)(pRects[r].baseArrayLayer + l) * lstride;
                  tu_a5xx_clear_image_fmt_rect(cmd, &cmd->cs, acimg,
                     (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh,
                     &pAttachments[a].clearValue.color);
               }
            }
            acimg->iova = saved_iova;
            acimg->pitch = saved_pitch;
            acimg->width = saved_w;
            acimg->height = saved_h;
         }
      }
      if ((pAttachments[a].aspectMask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) && dimg) {
         const VkClearDepthStencilValue *ds = &pAttachments[a].clearValue.depthStencil;
         if ((pAttachments[a].aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) &&
             dimg->has_separate_stencil) {
            uint32_t sb = ds->stencil & 0xffu;
            uint32_t sval = sb | (sb << 8) | (sb << 16) | (sb << 24);
            for (uint32_t r = 0; r < rectCount; r++) {
               int32_t rx = pRects[r].rect.offset.x;
               int32_t ry = pRects[r].rect.offset.y;
               int32_t rw = (int32_t)pRects[r].rect.extent.width;
               int32_t rh = (int32_t)pRects[r].rect.extent.height;
               if (rx < 0) { rw += rx; rx = 0; }
               if (ry < 0) { rh += ry; ry = 0; }
               if (rx + rw > (int32_t)dimg->width) rw = (int32_t)dimg->width - rx;
               if (ry + rh > (int32_t)dimg->height) rh = (int32_t)dimg->height - ry;
               if (rw <= 0 || rh <= 0)
                  continue;
               uint32_t layers = pRects[r].layerCount ? pRects[r].layerCount : 1u;
               bool full_st = (rx == 0 && ry == 0 &&
                               (uint32_t)rw == dimg->width && (uint32_t)rh == dimg->height);
               uint32_t st_tile = dimg->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
               uint64_t fill_iova = 0;
               uint32_t fill_pitch = 0, fill_size = 0;
               if (!full_st && st_tile != 0u) {
                  fill_pitch = ALIGN_POT((uint32_t)rw, 64u);
                  fill_size = fill_pitch * (uint32_t)rh;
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
                     unsigned cindw = tu_a5xx_hw_emit_ccu_invalidate(ctmp);
                     tu_a5xx_emit_dwords(&cmd->cs, ctmp, cindw);
                  }
               }
               for (uint32_t l = 0; l < layers; l++) {
                  uint32_t al = pRects[r].baseArrayLayer + l;
                  if (al >= dimg->array_layers)
                     break;
                  uint64_t sbase = dimg->stencil_iova +
                                   (uint64_t)al * dimg->stencil_layer_size;
                  if (full_st) {
                     uint32_t dwords = dimg->stencil_layer_size / 4u;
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
                        1u, 0u /* TILE5_LINEAR */, st_tile,
                        fill_iova, fill_pitch, fill_size,
                        (uint32_t)rw, (uint32_t)rh,
                        0u, 0u,
                        sbase, dimg->stencil_pitch, dimg->stencil_size,
                        (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh);
                     tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
                  } else {
                     for (int32_t y = ry; y < ry + rh; y++) {
                        uint64_t row_addr = sbase + (uint64_t)y * dimg->stencil_pitch + (uint32_t)rx;
                        uint32_t rem = (uint32_t)rw;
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
            }
            if (!(pAttachments[a].aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) ||
                dimg->format == VK_FORMAT_S8_UINT)
               continue;
         }
         uint32_t val = tu_a5xx_pack_clear_depth_dword(dimg->format, ds->depth, ds->stencil);
         uint32_t zs_mask = 0;
         if (pAttachments[a].aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT)
            zs_mask |= 0x1u;
         if ((pAttachments[a].aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) &&
             dimg->format == VK_FORMAT_D24_UNORM_S8_UINT)
            zs_mask |= 0x2u;
         for (uint32_t r = 0; r < rectCount; r++) {
            int32_t rx = pRects[r].rect.offset.x;
            int32_t ry = pRects[r].rect.offset.y;
            int32_t rw = (int32_t)pRects[r].rect.extent.width;
            int32_t rh = (int32_t)pRects[r].rect.extent.height;
            if (rx < 0) { rw += rx; rx = 0; }
            if (ry < 0) { rh += ry; ry = 0; }
            if (rx + rw > (int32_t)dimg->width) rw = (int32_t)dimg->width - rx;
            if (ry + rh > (int32_t)dimg->height) rh = (int32_t)dimg->height - ry;
            if (rw <= 0 || rh <= 0)
               continue;
            if (!dimg->depth_linear && zs_mask) {
               bool unaligned_zs = ((uint32_t)rx & 15u) || ((uint32_t)ry & 3u) ||
                                   ((uint32_t)rw & 15u) || ((uint32_t)rh & 3u);
               if (unaligned_zs &&
                   tu_a5xx_clear_zs_rect_blit2d(cmd, dimg,
                      (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh, val, zs_mask)) {
                  /* cleared with 1x1 granularity */
               } else {
                  unsigned zndw = tu_a5xx_hw_emit_clear_zs_rect(
                     tmp, (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh,
                     val, zs_mask, cmd->device->global_bo->iova);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, zndw);
               }
            } else {
               tu_a5xx_clear_image_rect_cpu_dw_cmd(cmd, &cmd->cs, dimg,
                  rx, ry, rw, rh, val);
            }
         }
      }
   }
   unsigned f2ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, f2ndw);
   unsigned wndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, wndw);
   st->gfx_dirty = true;
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearColorImage(VkCommandBuffer commandBuffer,
                           VkImage image,
                           VkImageLayout imageLayout,
                           const VkClearColorValue *pColor,
                           uint32_t rangeCount,
                           const VkImageSubresourceRange *pRanges)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, img, image);
   if (!img || !pColor)
      return;
   uint32_t tmp[256];
   bool use_cpu_clear = (img->is_snorm || img->cpp != 4u ||
                         vk_format_is_int(img->format) ||
                         img->format == VK_FORMAT_R32_SFLOAT ||
                         img->format == VK_FORMAT_R16G16_SFLOAT ||
                         img->format == VK_FORMAT_R16G16_UNORM ||
                         img->format == VK_FORMAT_R16G16_SNORM ||
                         img->format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
                         img->format == VK_FORMAT_A2R10G10B10_UNORM_PACK32 ||
                         img->format == VK_FORMAT_B10G11R11_UFLOAT_PACK32 ||
                         img->format == VK_FORMAT_E5B9G9R9_UFLOAT_PACK32);
   uint32_t rgba = tu_a5xx_vk_fmt_is_srgb(img->format)
      ? tu_a5xx_pack_clear_rgba_srgb(pColor)
      : tu_a5xx_pack_clear_rgba(pColor);

   for (uint32_t r = 0; r < rangeCount; r++) {
      const VkImageSubresourceRange *rg = &pRanges[r];
      if (rg->baseMipLevel >= img->mip_levels)
         continue;
      uint32_t max_lvls = img->mip_levels - rg->baseMipLevel;
      uint32_t lvls = rg->levelCount == VK_REMAINING_MIP_LEVELS
         ? max_lvls : MIN2(rg->levelCount, max_lvls);
      if (rg->baseArrayLayer >= img->array_layers)
         continue;
      uint32_t max_layers = img->array_layers - rg->baseArrayLayer;
      uint32_t layers = rg->layerCount == VK_REMAINING_ARRAY_LAYERS
         ? max_layers : MIN2(rg->layerCount, max_layers);
      for (uint32_t l = 0; l < lvls; l++) {
         uint32_t lvl = rg->baseMipLevel + l;
         uint32_t mw = MAX2(1u, img->width >> lvl);
         uint32_t mh = MAX2(1u, img->height >> lvl);
         uint32_t mp = img->mip_pitch[lvl] ? img->mip_pitch[lvl] : img->pitch;
         uint32_t msz = img->layer_size ? img->layer_size : img->size;
         uint32_t slices = img->is_3d ? MAX2(1u, img->depth >> lvl) : layers;
         uint64_t base_iova = img->iova + img->mip_offset[lvl] +
            (img->is_3d ? 0ull : (uint64_t)rg->baseArrayLayer * img->layer_size);
         uint64_t slice_stride = img->is_3d ? img->mip_slice_size[lvl] : img->layer_size;
         if (use_cpu_clear &&
             tu_a5xx_clear_image_fmt_rect_cs(cmd, &cmd->cs, img, mw, mh, slices,
                                             base_iova, slice_stride, mp, pColor))
            continue;
         for (uint32_t s = 0; s < slices; s++) {
            uint64_t iova = img->iova + img->mip_offset[lvl] +
               (img->is_3d ? (uint64_t)s * img->mip_slice_size[lvl]
                           : (uint64_t)(rg->baseArrayLayer + s) * img->layer_size);
            if (use_cpu_clear) {
               uint64_t saved_iova = img->iova;
               uint32_t saved_pitch = img->pitch;
               uint32_t saved_w = img->width;
               uint32_t saved_h = img->height;
               img->iova = iova;
               img->pitch = mp;
               img->width = mw;
               img->height = mh;
               tu_a5xx_clear_image_fmt_rect(cmd, &cmd->cs, img, 0, 0, mw, mh, pColor);
               img->iova = saved_iova;
               img->pitch = saved_pitch;
               img->width = saved_w;
               img->height = saved_h;
               unsigned cndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, cndw);
               continue;
            }
            unsigned ndw = tu_a5xx_hw_emit_sysmem_prep(
               tmp, cmd->device->physical_device->info->num_sp_cores,
               mw, mh, iova, mp, msz, img->is_bgra);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_msaa(tmp, img->samples);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_clear_mrt0(tmp, mw, mh, rgba,
                                             cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }
      }
   }
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
}

static VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearDepthStencilImage(VkCommandBuffer commandBuffer,
                                  VkImage image,
                                  VkImageLayout imageLayout,
                                  const VkClearDepthStencilValue *pDepthStencil,
                                  uint32_t rangeCount,
                                  const VkImageSubresourceRange *pRanges)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, img, image);
   if (!img || !pDepthStencil)
      return;
   uint32_t tmp[32];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   uint32_t val = tu_a5xx_pack_clear_depth_dword(
      img->format, pDepthStencil->depth, pDepthStencil->stencil);
   uint32_t sb = pDepthStencil->stencil & 0xffu;
   uint32_t sval = sb | (sb << 8) | (sb << 16) | (sb << 24);
   for (uint32_t r = 0; r < rangeCount; r++) {
      const VkImageSubresourceRange *rg = &pRanges[r];
      if (rg->baseMipLevel >= img->mip_levels)
         continue;
      uint32_t max_lvls = img->mip_levels - rg->baseMipLevel;
      uint32_t lvls = rg->levelCount == VK_REMAINING_MIP_LEVELS
         ? max_lvls : MIN2(rg->levelCount, max_lvls);
      if (rg->baseArrayLayer >= img->array_layers)
         continue;
      uint32_t max_layers = img->array_layers - rg->baseArrayLayer;
      uint32_t layers = rg->layerCount == VK_REMAINING_ARRAY_LAYERS
         ? max_layers : MIN2(rg->layerCount, max_layers);
      bool clr_d = (rg->aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) &&
                   img->format != VK_FORMAT_S8_UINT;
      bool clr_s = (rg->aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT);
      for (uint32_t l = 0; l < lvls; l++) {
         uint32_t lvl = rg->baseMipLevel + l;
         uint32_t mw = MAX2(1u, img->width >> lvl);
         uint32_t mh = MAX2(1u, img->height >> lvl);
         uint32_t mp = img->mip_pitch[lvl] ? img->mip_pitch[lvl] : img->pitch;
         uint32_t msz = img->mip_slice_size[lvl] ? img->mip_slice_size[lvl]
                           : ((img->format == VK_FORMAT_D32_SFLOAT_S8_UINT)
                                 ? img->stencil_offset : img->size);
         for (uint32_t s = 0; s < layers; s++) {
            uint64_t layer_off = (uint64_t)(rg->baseArrayLayer + s) * img->layer_size;
            if ((clr_d || (clr_s && img->format == VK_FORMAT_D24_UNORM_S8_UINT)) &&
                img->format != VK_FORMAT_S8_UINT) {
               uint64_t dst = img->iova + img->mip_offset[lvl] + layer_off;
               if (img->format == VK_FORMAT_D24_UNORM_S8_UINT && !img->depth_linear &&
                   (clr_d != clr_s)) {
                  uint32_t zs_mask = (clr_d ? 0x1u : 0u) | (clr_s ? 0x2u : 0u);
                  unsigned zndw = tu_a5xx_hw_emit_depth_buf(
                     tmp, tu_a5xx_hw_vk_to_depth_fmt((uint32_t)img->format),
                     dst, mp, msz);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, zndw);
                  zndw = tu_a5xx_hw_emit_clear_zs_rect(
                     tmp, 0, 0, mw, mh, val, zs_mask, cmd->device->global_bo->iova);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, zndw);
               } else if (lvl == 0 && layers == img->array_layers && img->array_layers == 1) {
                  tu_a5xx_clear_image_rect_cpu_dw(&cmd->cs, img, 0, 0, img->width, img->height, val);
               } else {
                  uint32_t dwords = msz / 4u;
                  uint32_t ctmp[2 + 64];
                  while (dwords > 0) {
                     uint32_t chunk = MIN2(dwords, 64u);
                     unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, dst, val, chunk);
                     tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                     dst += (uint64_t)chunk * 4u;
                     dwords -= chunk;
                  }
               }
            }
            if (clr_s && img->has_separate_stencil) {
               uint32_t sp = img->stencil_mip_pitch[lvl] ? img->stencil_mip_pitch[lvl] : img->stencil_pitch;
               uint32_t sh = ALIGN_POT(mh, 32u);
               uint32_t ssz = sp * sh;
               uint32_t dwords = ssz / 4u;
               uint64_t dst = img->stencil_iova + img->stencil_mip_offset[lvl] +
                  (uint64_t)(rg->baseArrayLayer + s) * img->stencil_layer_size;
               uint32_t ctmp[2 + 64];
               while (dwords > 0) {
                  uint32_t chunk = MIN2(dwords, 64u);
                  unsigned cndw = tu_a5xx_hw_emit_mem_write(ctmp, dst, sval, chunk);
                  tu_a5xx_emit_dwords(&cmd->cs, ctmp, cndw);
                  dst += (uint64_t)chunk * 4u;
                  dwords -= chunk;
               }
            }
         }
      }
   }
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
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

   if (st->gfx_dirty) {
      unsigned ndw = tu_a5xx_hw_emit_gfx_program(tmp, &pipe->gfx_hw_prog);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_raster(tmp, pipe->cull_mode, pipe->front_cw,
                                   pipe->line_width, pipe->depth_bias_enable,
                                   pipe->polygon_mode);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_bias(
         tmp,
         st->has_dyn_depth_bias ? st->depth_bias_constant : pipe->depth_bias_constant,
         st->has_dyn_depth_bias ? st->depth_bias_clamp : pipe->depth_bias_clamp,
         st->has_dyn_depth_bias ? st->depth_bias_slope : pipe->depth_bias_slope);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_state(tmp, pipe->depth_test_enable,
                                        pipe->depth_write_enable,
                                        pipe->depth_compare_op);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_stencil(&cmd->cs, st, pipe);
      uint32_t valid_mrt_masks = 0;
      for (uint32_t mi = 0; mi < 8u; mi++) {
         if (pipe->gfx_hw_prog.color_regid[mi] != (63u << 2))
            valid_mrt_masks |= ((pipe->mrt_write_masks >> (mi * 4u)) & 0xfu) << (mi * 4u);
      }
      ndw = tu_a5xx_hw_emit_blend_mrt0(tmp, pipe->blend_enable && !pipe->logic_op_enable,
                                       pipe->blend_src_c, pipe->blend_dst_c, pipe->blend_op_c,
                                       pipe->blend_src_a, pipe->blend_dst_a, pipe->blend_op_a,
                                       pipe->color_write_mask,
                                       st->has_dyn_blend_constants ? st->blend_constants : pipe->blend_constants,
                                       pipe->logic_op_enable && !st->mrt0_no_logic_op, pipe->logic_op,
                                       st->mrt_count,
                                       valid_mrt_masks,
                                       pipe->alpha_to_coverage, pipe->alpha_to_one,
                                       pipe->sample_mask,
                                       pipe->force_late_z ? (pipe->gfx_hw_prog.fragcoord_compmask ? 3u : 1u) : 0u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_fs_output_cntl(tmp, st->mrt_count,
                                           pipe->fs_writes_pos, pipe->fs_posz_regid,
                                           pipe->fs_writes_smask, pipe->fs_smask_regid);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_vp_sc(&cmd->cs, st, pipe);
      if (pipe->vs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->vs_variant, false);
      if (pipe->fs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->fs_variant, true);
      st->gfx_dirty = false;
      st->vtx_dirty = true;
   }
   if (st->vtx_dirty) {
      tu_a5xx_emit_vfd_if_needed(&cmd->cs, st, pipe);
      st->vtx_dirty = false;
   }
   tu_a5xx_emit_gfx_ubos(&cmd->cs, st);
   tu_a5xx_emit_gfx_ssbos(&cmd->cs, st);
   tu_a5xx_emit_vs_driver_params(&cmd->cs, pipe->vs_variant,
                                 (uint32_t)vertexOffset, firstInstance, true);

   bool is_u16 = (st->idx_type == VK_INDEX_TYPE_UINT16);
   uint32_t elem_sz = is_u16 ? 2u : 4u;
   uint64_t idx_iova = st->idx_buf_iova + (uint64_t)firstIndex * elem_sz;
   uint32_t max_indices = st->idx_buf_size > (uint64_t)firstIndex * elem_sz
      ? (uint32_t)((st->idx_buf_size - (uint64_t)firstIndex * elem_sz) / elem_sz)
      : 0;
   unsigned ndw = tu_a5xx_hw_emit_draw_indexed(
      tmp, pipe->topology, indexCount, instanceCount,
      vertexOffset, firstInstance, idx_iova, max_indices, is_u16);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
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

   if (st->gfx_dirty) {
      unsigned ndw = tu_a5xx_hw_emit_gfx_program(tmp, &pipe->gfx_hw_prog);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_raster(tmp, pipe->cull_mode, pipe->front_cw,
                                   pipe->line_width, pipe->depth_bias_enable,
                                   pipe->polygon_mode);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_bias(
         tmp,
         st->has_dyn_depth_bias ? st->depth_bias_constant : pipe->depth_bias_constant,
         st->has_dyn_depth_bias ? st->depth_bias_clamp : pipe->depth_bias_clamp,
         st->has_dyn_depth_bias ? st->depth_bias_slope : pipe->depth_bias_slope);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_state(tmp, pipe->depth_test_enable,
                                        pipe->depth_write_enable,
                                        pipe->depth_compare_op);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_stencil(&cmd->cs, st, pipe);
      uint32_t valid_mrt_masks = 0;
      for (uint32_t mi = 0; mi < 8u; mi++) {
         if (pipe->gfx_hw_prog.color_regid[mi] != (63u << 2))
            valid_mrt_masks |= ((pipe->mrt_write_masks >> (mi * 4u)) & 0xfu) << (mi * 4u);
      }
      ndw = tu_a5xx_hw_emit_blend_mrt0(tmp, pipe->blend_enable && !pipe->logic_op_enable,
                                       pipe->blend_src_c, pipe->blend_dst_c, pipe->blend_op_c,
                                       pipe->blend_src_a, pipe->blend_dst_a, pipe->blend_op_a,
                                       pipe->color_write_mask,
                                       st->has_dyn_blend_constants ? st->blend_constants : pipe->blend_constants,
                                       pipe->logic_op_enable && !st->mrt0_no_logic_op, pipe->logic_op,
                                       st->mrt_count,
                                       valid_mrt_masks,
                                       pipe->alpha_to_coverage, pipe->alpha_to_one,
                                       pipe->sample_mask,
                                       pipe->force_late_z ? (pipe->gfx_hw_prog.fragcoord_compmask ? 3u : 1u) : 0u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_fs_output_cntl(tmp, st->mrt_count,
                                           pipe->fs_writes_pos, pipe->fs_posz_regid,
                                           pipe->fs_writes_smask, pipe->fs_smask_regid);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (pipe->vs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->vs_variant, false);
      if (pipe->fs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->fs_variant, true);
      st->gfx_dirty = false;
      st->vtx_dirty = true;
   }
   if (st->vtx_dirty) {
      tu_a5xx_emit_vfd_if_needed(&cmd->cs, st, pipe);
      st->vtx_dirty = false;
   }
   tu_a5xx_emit_gfx_ubos(&cmd->cs, st);
   tu_a5xx_emit_gfx_ssbos(&cmd->cs, st);

   for (uint32_t i = 0; i < drawCount; i++) {
      uint64_t iova = buf->vk.device_address + offset + (uint64_t)i * stride;
      if (pipe->vs_variant && ir3_const_state(pipe->vs_variant)->num_driver_params > 0) {
         const struct ir3_const_state *cs_info = ir3_const_state(pipe->vs_variant);
         uint32_t dp_off =
            cs_info->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
         uint64_t scratch = cmd->device->global_bo->iova + 2048 +
                            (uint64_t)(st->indirect_seq++ & 15u) * 128u;
         uint32_t cp_buf[8];
         unsigned cndw = tu_a5xx_hw_emit_mem_write(cp_buf, scratch + 0, 0, 1);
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
      }
      unsigned ndw = tu_a5xx_hw_emit_draw_indirect(tmp, pipe->topology, iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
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

   if (st->gfx_dirty) {
      unsigned ndw = tu_a5xx_hw_emit_gfx_program(tmp, &pipe->gfx_hw_prog);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_raster(tmp, pipe->cull_mode, pipe->front_cw,
                                   pipe->line_width, pipe->depth_bias_enable,
                                   pipe->polygon_mode);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_bias(
         tmp,
         st->has_dyn_depth_bias ? st->depth_bias_constant : pipe->depth_bias_constant,
         st->has_dyn_depth_bias ? st->depth_bias_clamp : pipe->depth_bias_clamp,
         st->has_dyn_depth_bias ? st->depth_bias_slope : pipe->depth_bias_slope);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_depth_state(tmp, pipe->depth_test_enable,
                                        pipe->depth_write_enable,
                                        pipe->depth_compare_op);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      tu_a5xx_emit_pipe_stencil(&cmd->cs, st, pipe);
      uint32_t valid_mrt_masks = 0;
      for (uint32_t mi = 0; mi < 8u; mi++) {
         if (pipe->gfx_hw_prog.color_regid[mi] != (63u << 2))
            valid_mrt_masks |= ((pipe->mrt_write_masks >> (mi * 4u)) & 0xfu) << (mi * 4u);
      }
      ndw = tu_a5xx_hw_emit_blend_mrt0(tmp, pipe->blend_enable && !pipe->logic_op_enable,
                                       pipe->blend_src_c, pipe->blend_dst_c, pipe->blend_op_c,
                                       pipe->blend_src_a, pipe->blend_dst_a, pipe->blend_op_a,
                                       pipe->color_write_mask,
                                       st->has_dyn_blend_constants ? st->blend_constants : pipe->blend_constants,
                                       pipe->logic_op_enable && !st->mrt0_no_logic_op, pipe->logic_op,
                                       st->mrt_count,
                                       valid_mrt_masks,
                                       pipe->alpha_to_coverage, pipe->alpha_to_one,
                                       pipe->sample_mask,
                                       pipe->force_late_z ? (pipe->gfx_hw_prog.fragcoord_compmask ? 3u : 1u) : 0u);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_fs_output_cntl(tmp, st->mrt_count,
                                           pipe->fs_writes_pos, pipe->fs_posz_regid,
                                           pipe->fs_writes_smask, pipe->fs_smask_regid);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      if (pipe->vs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->vs_variant, false);
      if (pipe->fs_variant)
         tu_a5xx_emit_gfx_immediates(&cmd->cs, pipe->fs_variant, true);
      st->gfx_dirty = false;
      st->vtx_dirty = true;
   }
   if (st->vtx_dirty) {
      tu_a5xx_emit_vfd_if_needed(&cmd->cs, st, pipe);
      st->vtx_dirty = false;
   }
   tu_a5xx_emit_gfx_ubos(&cmd->cs, st);
   tu_a5xx_emit_gfx_ssbos(&cmd->cs, st);

   bool is_u16 = (st->idx_type == VK_INDEX_TYPE_UINT16);
   uint32_t elem_sz = is_u16 ? 2u : 4u;
   uint32_t max_indices = (uint32_t)(st->idx_buf_size / elem_sz);
   for (uint32_t i = 0; i < drawCount; i++) {
      uint64_t iova = buf->vk.device_address + offset + (uint64_t)i * stride;
      if (pipe->vs_variant && ir3_const_state(pipe->vs_variant)->num_driver_params > 0) {
         const struct ir3_const_state *cs_info = ir3_const_state(pipe->vs_variant);
         uint32_t dp_off =
            cs_info->allocs.consts[IR3_CONST_ALLOC_DRIVER_PARAMS].offset_vec4 * 4;
         uint64_t scratch = cmd->device->global_bo->iova + 2048 +
                            (uint64_t)(st->indirect_seq++ & 15u) * 128u;
         uint32_t cp_buf[8];
         unsigned cndw = tu_a5xx_hw_emit_mem_write(cp_buf, scratch + 0, 0, 1);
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
      }
      unsigned ndw = tu_a5xx_hw_emit_draw_indexed_indirect(
         tmp, pipe->topology, st->idx_buf_iova, max_indices, is_u16, iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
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
   simple_mtx_lock(&tu_a5xx_compile_mtx);
   VkResult res = tu_a5xx_CreateComputePipelines_locked(
      _device, pipelineCache, count, pCreateInfos, pAllocator, pPipelines);
   simple_mtx_unlock(&tu_a5xx_compile_mtx);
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
   simple_mtx_lock(&tu_a5xx_compile_mtx);
   VkResult res = tu_a5xx_CreateGraphicsPipelines_locked(
      _device, pipelineCache, count, pCreateInfos, pAllocator, pPipelines);
   simple_mtx_unlock(&tu_a5xx_compile_mtx);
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
   dispatch_table->GetImageSubresourceLayout = tu_a5xx_GetImageSubresourceLayout;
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
   dispatch_table->CmdBindIndexBuffer = tu_a5xx_CmdBindIndexBuffer;
   dispatch_table->CmdDraw = tu_a5xx_CmdDraw;
   dispatch_table->CmdDrawIndexed = tu_a5xx_CmdDrawIndexed;
   dispatch_table->CmdDrawIndirect = tu_a5xx_CmdDrawIndirect;
   dispatch_table->CmdDrawIndexedIndirect = tu_a5xx_CmdDrawIndexedIndirect;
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
   if (tu_a5xx_staging_dev == device && tu_a5xx_staging_bo) {
      tu_bo_finish(device, tu_a5xx_staging_bo);
      tu_a5xx_staging_bo = NULL;
      tu_a5xx_staging_size = 0;
      tu_a5xx_staging_dev = NULL;
   }
}

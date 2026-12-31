/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#ifndef TU_A5XX_INTERNAL_H
#define TU_A5XX_INTERNAL_H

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
#define TU_A5XX_MAX_TEXTURES 128
#define TU_A5XX_MAX_VTX_ATTRS 16
#define TU_A5XX_MAX_VTX_BINDINGS 16


struct tu_a5xx_image_view;
struct tu_a5xx_sampler;

struct tu_a5xx_sampler_desc {
   bool valid;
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
   bool custom_border_color;
   bool custom_bc_formatless;
   bool custom_bc_is_int;
   VkClearColorValue raw_border_color;
};

struct tu_a5xx_tex_desc {
   bool valid;
   bool is_depth;
   uint64_t iova;
   uint32_t layer_stride;
   VkFormat format;
   VkFormat img_format;
   VkImageAspectFlags aspect_mask;
   uint32_t sfmt;
   uint32_t tex_type;
   uint32_t w, h, tex_depth;
   uint32_t spitch, arr_pitch, min_layersz;
   uint32_t cnt, spa, samples;
   uint32_t cr, cg, cb, ca;
   bool sis_depth;
};

struct tu_a5xx_storage_img_desc {
   bool valid;
   uint32_t format;
   uint32_t w, h, depth;
   uint32_t pitch, arr_pitch, cpp;
   uint64_t iova;
   bool is_3d;
};

struct tu_a5xx_layout_snap {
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
};

struct tu_a5xx_descriptor_set_layout {
   struct vk_object_base base;
   uint32_t refcnt;
   bool has_alloc;
   VkAllocationCallbacks alloc;
   uint32_t binding_count;
   struct {
      uint32_t binding;
      VkDescriptorType type;
      uint32_t count;
      uint32_t ssbo_offset;
      uint32_t ubo_offset;
      uint32_t inline_offset;
      uint32_t image_offset;
      uint32_t tex_offset;
      uint32_t samp_offset;
   } bindings[TU_A5XX_MAX_SSBOS + TU_A5XX_MAX_UBOS + TU_A5XX_MAX_IMAGES + TU_A5XX_MAX_TEXTURES];
   uint32_t total_ssbos;
   uint32_t total_ubos;
   uint32_t total_inline_bytes;
   uint32_t total_images;
   uint32_t total_tex;
   uint32_t total_samp;
   bool has_immutable_samplers;
   bool has_uab;
   uint32_t input_att_tex_mask;
   struct tu_a5xx_sampler_desc immutable_samplers[TU_A5XX_MAX_TEXTURES];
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
      uint32_t count;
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
   bool custom_border_color;
   bool custom_bc_formatless;
   bool custom_bc_is_int;
   VkClearColorValue raw_border_color;
   uint32_t border_color_index;
};
VK_DEFINE_NONDISP_HANDLE_CASTS(tu_a5xx_sampler, base,
                               VkSampler,
                               VK_OBJECT_TYPE_SAMPLER)

struct tu_a5xx_descriptor_set {
   struct vk_object_base base;
   struct list_head link;
   struct tu_a5xx_descriptor_set_layout *layout;
   uint64_t ssbo_addrs[TU_A5XX_MAX_SSBOS];
   uint32_t ssbo_sizes[TU_A5XX_MAX_SSBOS];
   uint32_t ssbo_count;
   uint64_t ubo_addrs[TU_A5XX_MAX_UBOS];
   uint32_t ubo_sizes[TU_A5XX_MAX_UBOS];
   uint32_t ubo_count;
   struct tu_a5xx_storage_img_desc image_descs[TU_A5XX_MAX_IMAGES];
   uint32_t image_count;
   struct tu_a5xx_image_view *tex_views[TU_A5XX_MAX_TEXTURES];
   struct tu_a5xx_tex_desc tex_descs[TU_A5XX_MAX_TEXTURES];
   uint32_t tex_count;
   struct tu_a5xx_sampler_desc samp_descs[TU_A5XX_MAX_TEXTURES];
   uint32_t samp_count;
   struct tu_suballoc_bo inline_bo;
   bool has_inline_bo;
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
   uint32_t *att_view_masks;
   uint32_t subpass_count;
   bool has_input_att;
   bool has_self_dep;
   bool dyn_no_depth;
   bool dyn_no_stencil;
   uint32_t all_view_mask;
   struct {
      uint32_t color_count;
      int32_t color_att[8];
      int32_t resolve_att[8];
      int32_t depth_att;
      int32_t depth_resolve_att;
      VkResolveModeFlagBits depth_resolve_mode;
      VkResolveModeFlagBits stencil_resolve_mode;
      uint32_t view_mask;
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

enum tu_a5xx_dyn_state_bits : uint64_t {
   TU_A5XX_DYN_VIEWPORT               = 1ull << 0,
   TU_A5XX_DYN_SCISSOR                = 1ull << 1,
   TU_A5XX_DYN_LINE_WIDTH             = 1ull << 2,
   TU_A5XX_DYN_DEPTH_BIAS             = 1ull << 3,
   TU_A5XX_DYN_BLEND_CONSTANTS        = 1ull << 4,
   TU_A5XX_DYN_STENCIL_COMPARE_MASK   = 1ull << 5,
   TU_A5XX_DYN_STENCIL_WRITE_MASK     = 1ull << 6,
   TU_A5XX_DYN_STENCIL_REFERENCE      = 1ull << 7,
   TU_A5XX_DYN_CULL_MODE              = 1ull << 8,
   TU_A5XX_DYN_FRONT_FACE             = 1ull << 9,
   TU_A5XX_DYN_PRIMITIVE_TOPOLOGY     = 1ull << 10,
   TU_A5XX_DYN_VTX_STRIDE             = 1ull << 11,
   TU_A5XX_DYN_DEPTH_TEST_ENABLE      = 1ull << 12,
   TU_A5XX_DYN_DEPTH_WRITE_ENABLE     = 1ull << 13,
   TU_A5XX_DYN_DEPTH_COMPARE_OP       = 1ull << 14,
   TU_A5XX_DYN_STENCIL_TEST_ENABLE    = 1ull << 15,
   TU_A5XX_DYN_STENCIL_OP             = 1ull << 16,
   TU_A5XX_DYN_RAST_DISCARD           = 1ull << 17,
   TU_A5XX_DYN_DEPTH_BIAS_ENABLE      = 1ull << 18,
   TU_A5XX_DYN_PRIMITIVE_RESTART      = 1ull << 19,
   TU_A5XX_DYN_LOGIC_OP               = 1ull << 20,
   TU_A5XX_DYN_LOGIC_OP_ENABLE        = 1ull << 21,
   TU_A5XX_DYN_DEPTH_CLAMP_ENABLE     = 1ull << 22,
   TU_A5XX_DYN_DEPTH_CLIP_ENABLE      = 1ull << 23,
   TU_A5XX_DYN_POLYGON_MODE           = 1ull << 24,
   TU_A5XX_DYN_SAMPLE_MASK            = 1ull << 25,
   TU_A5XX_DYN_ALPHA_TO_COVERAGE      = 1ull << 26,
   TU_A5XX_DYN_ALPHA_TO_ONE           = 1ull << 27,
   TU_A5XX_DYN_COLOR_BLEND_ENABLE     = 1ull << 28,
   TU_A5XX_DYN_COLOR_BLEND_EQUATION   = 1ull << 29,
   TU_A5XX_DYN_COLOR_WRITE_MASK       = 1ull << 30,
};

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
   struct ir3_shader *hs_shader;
   struct ir3_shader_variant *hs_variant;
   struct tu_suballoc_bo hs_binary_bo;
   struct ir3_shader *ds_shader;
   struct ir3_shader_variant *ds_variant;
   struct tu_suballoc_bo ds_binary_bo;
   struct ir3_shader *gs_shader;
   struct ir3_shader_variant *gs_variant;
   struct tu_suballoc_bo gs_binary_bo;
   struct ir3_shader *fs_shader;
   struct ir3_shader_variant *fs_variant;
   struct tu_suballoc_bo fs_binary_bo;
   struct tu_bo *gfx_pvtmem_bo[5]; /* vs, hs, ds, gs, fs */
   struct tu_a5xx_gfx_prog gfx_hw_prog;
   uint32_t tess_patch_control_points;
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
   uint64_t dyn_mask;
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
   uint32_t samples;
   bool force_late_z;
   bool fs_writes_pos;
   uint32_t fs_posz_regid;
   bool fs_writes_smask;
   uint32_t fs_smask_regid;
   uint32_t blend_src_c, blend_dst_c, blend_op_c;
   uint32_t blend_src_a, blend_dst_a, blend_op_a;
   uint32_t color_write_mask;
   uint32_t mrt_write_masks;
   uint32_t mrt_blend_count;
   struct tu_a5xx_mrt_blend mrt_blends[8];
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
   bool depth_clamp_enable;
   bool depth_clip_enable;
   bool has_explicit_depth_clip;
   bool rast_discard;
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
   uint32_t cur_view_index;
   uint32_t mrt_count;
   uint32_t mrt_valid_mask;
   bool mrt0_no_logic_op;
   bool has_depth;
   bool has_stencil;
   bool cs_dirty;
   bool gfx_dirty;
   float vp_x, vp_y, vp_w, vp_h, vp_min_z, vp_max_z;
   uint32_t sc_x, sc_y, sc_w, sc_h;
   bool has_vp;
   bool has_sc;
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
   bool has_dyn_stencil_test;
   bool stencil_test_enable;
   bool has_dyn_stencil_op[2];
   uint32_t stencil_fail_op[2];
   uint32_t stencil_pass_op[2];
   uint32_t stencil_depth_fail_op[2];
   uint32_t stencil_compare_op[2];
   bool has_dyn_cull_mode;
   uint32_t cull_mode;
   bool has_dyn_front_face;
   bool front_cw;
   bool has_dyn_line_width;
   float line_width;
   bool has_dyn_topology;
   uint32_t topology;
   bool has_dyn_primitive_restart;
   bool primitive_restart_enable;
   bool has_dyn_depth_test;
   bool depth_test_enable;
   bool has_dyn_depth_write;
   bool depth_write_enable;
   bool has_dyn_depth_compare;
   uint32_t depth_compare_op;
   bool has_dyn_depth_bias_enable;
   bool depth_bias_enable;
   bool has_dyn_depth_clamp_enable;
   bool depth_clamp_enable;
   bool has_dyn_depth_clip_enable;
   bool depth_clip_enable;
   bool has_dyn_rast_discard;
   bool rast_discard;
   bool has_dyn_polygon_mode;
   uint32_t polygon_mode;
   bool has_dyn_sample_mask;
   uint32_t sample_mask;
   bool has_dyn_alpha_to_coverage;
   bool alpha_to_coverage;
   bool has_dyn_alpha_to_one;
   bool alpha_to_one;
   uint8_t dyn_blend_enable_mask;
   uint8_t dyn_blend_enable_val;
   uint8_t dyn_blend_eq_mask;
   struct tu_a5xx_mrt_blend dyn_mrt_blends[8];
   bool has_dyn_color_write_mask;
   uint32_t color_write_mask;
   uint32_t mrt_write_masks;
   bool has_dyn_logic_op_enable;
   bool logic_op_enable;
   bool has_dyn_logic_op;
   uint32_t logic_op;
   bool has_dyn_vtx_stride[TU_A5XX_MAX_VTX_BINDINGS];
   uint32_t vtx_buf_stride[TU_A5XX_MAX_VTX_BINDINGS];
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
   bool gmem_has_gs;
   bool gmem_has_xfb;
   bool xfb_active;
   uint32_t xfb_active_mask;
   uint64_t xfb_buf_iova[4];
   uint32_t xfb_buf_size[4];
   uint32_t xfb_buf_offset[4];
   uint64_t xfb_counter_iova[4];
   bool xfb_has_counter[4];
   uint32_t gmem_rb_fmt, gmem_swap;
   bool gmem_srgb;
   uint32_t gmem_depth_fmt, gmem_depth_cpp;
   bool gmem_clear_color, gmem_clear_depth;
   uint32_t gmem_clear_rgba, gmem_clear_zs, gmem_clear_zs_mask;
   /* Deferred CmdClearAttachments for secondary CBs without framebuffer */
   struct {
      uint32_t cs_dw_pos;
      uint32_t att_count;
      uint32_t rect_count;
      VkClearAttachment *atts;
      VkClearRect *rects;
   } *deferred_clears;
   uint32_t deferred_clear_count;
   /* Temporary render pass / framebuffer owned by CmdBeginRendering or imageless FB */
   struct tu_a5xx_render_pass *dyn_rp;
   struct tu_a5xx_framebuffer *dyn_fb;
   struct tu_a5xx_framebuffer *imageless_fb;
   /* Secondary CB multiview deferral (when framebuffer is not known at record time) */
   uint32_t inherited_view_mask;
   bool force_single_view;
   uint32_t *mv_view_patch_pos;
   uint32_t mv_view_patch_count;
   uint32_t mv_view_patch_cap;
   /* Deferred UpdateAfterBind descriptor patches resolved at QueueSubmit */
   struct tu_a5xx_uab_patch {
      uint32_t cs_entry_idx;
      uint32_t sec_dw_pos;
      bool is_compute;
      struct tu_a5xx_pipeline *pipe;
      struct tu_a5xx_layout_snap layout_snap;
      struct tu_a5xx_descriptor_set *sets[TU_A5XX_MAX_SETS];
      uint32_t set_dyn_counts[TU_A5XX_MAX_SETS];
      uint32_t set_dyn_offsets[TU_A5XX_MAX_SETS][TU_A5XX_MAX_SSBOS + TU_A5XX_MAX_UBOS];
      uint32_t cur_view_index;
      uint8_t push_constants[MAX_PUSH_CONSTANTS_SIZE];
   } *uab_patches;
   uint32_t uab_patch_count;
   uint32_t uab_patch_cap;
   struct tu_cs uab_cs;
   bool uab_cs_inited;
};


struct tu_a5xx_cs_cache_entry {
   struct tu_suballoc_bo bo;
   struct tu_a5xx_cs_prog prog;
   uint32_t pc_reg;
   uint32_t imm_base_reg;
   uint32_t imm_sz_dw;
   uint32_t imm_values[64];
   bool ready;
};

enum tu_a5xx_resolve_mode {
   TU_RESOLVE_UNORM8_4 = 0,
   TU_RESOLVE_UNORM8_2,
   TU_RESOLVE_UNORM8_1,
   TU_RESOLVE_SNORM8_4,
   TU_RESOLVE_SNORM8_2,
   TU_RESOLVE_SNORM8_1,
   TU_RESOLVE_SRGB8_4,
   TU_RESOLVE_SRGB8_2,
   TU_RESOLVE_SRGB8_1,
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
   TU_RESOLVE_4444,
   TU_RESOLVE_5551,
   TU_RESOLVE_1555,
   TU_RESOLVE_R11G11B10F,
   TU_RESOLVE_A2RGB10,
   TU_RESOLVE_MODE_COUNT,
};

struct tu_a5xx_device_state {
   struct tu_a5xx_cs_cache_entry memcpy_cs;
   struct tu_a5xx_cs_cache_entry fill_pat_cs;
   struct tu_a5xx_cs_cache_entry d24s8_mask_cs;
   struct tu_a5xx_cs_cache_entry s8_merge_cs;
   struct tu_a5xx_cs_cache_entry s8_cs;
   struct tu_a5xx_cs_cache_entry msaa_resolve_cs[TU_RESOLVE_MODE_COUNT][2];
   struct tu_a5xx_cs_cache_entry ds_resolve_cs[3];

   struct tu_suballoc_bo dummy_fs_bo;
   bool dummy_fs_ready;

   struct tu_bo *vsc_size_bo;
   struct tu_bo *vsc_pipe_bo;
   struct tu_bo *tess_factor_bo;
   struct tu_bo *tess_param_bo;

   struct tu_bo *staging_bo;
   uint64_t staging_size;

   struct tu_bo *cond_bo;
};

static inline struct tu_a5xx_device_state *
tu_a5xx_dev_state(struct tu_device *device)
{
   return (struct tu_a5xx_device_state *)device->a5xx_state;
}


/* Helpers provided by tu_a5xx.cc */
struct tu_a5xx_cmd_state *
tu_a5xx_get_cmd_state(VkCommandBuffer commandBuffer, bool create);

static inline void
tu_a5xx_mark_pipelines_dirty(struct tu_cmd_buffer *cmd)
{
   if (!cmd)
      return;
   struct tu_a5xx_cmd_state *st =
      tu_a5xx_get_cmd_state(tu_cmd_buffer_to_handle(cmd), false);
   if (st) {
      st->cs_dirty = true;
      st->gfx_dirty = true;
   }
}
bool
tu_a5xx_compile_internal_cs(struct tu_device *device,
                            nir_shader *nir,
                            uint32_t push_consts_vec4,
                            const uint32_t local_size[3],
                            uint32_t imm_align_dw,
                            struct tu_a5xx_cs_cache_entry *out);
bool
tu_a5xx_ensure_memcpy_cs(struct tu_device *device);

bool
tu_a5xx_emit_memcpy_2d_cs(struct tu_cmd_buffer *cmd,
                          uint64_t src_iova, uint32_t src_pitch,
                          uint64_t dst_iova, uint32_t dst_pitch,
                          uint32_t row_bytes, uint32_t y_cnt);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBuffer(VkCommandBuffer commandBuffer,
                      VkBuffer srcBuffer,
                      VkBuffer dstBuffer,
                      uint32_t regionCount,
                      const VkBufferCopy *pRegions);
static inline void
tu_a5xx_emit_dwords(struct tu_cs *cs, const uint32_t *dw, unsigned ndw)
{
   if (ndw == 0)
      return;
   tu_cs_reserve_space(cs, ndw);
   memcpy(cs->cur, dw, ndw * sizeof(uint32_t));
   cs->cur += ndw;
}
void
tu_a5xx_emit_gfx_immediates(struct tu_cs *cs,
                            const struct ir3_shader_variant *v, bool is_fs);
uint64_t
tu_a5xx_iv_iova(const struct tu_a5xx_image_view *iv);
bool
tu_a5xx_vk_fmt_is_srgb(VkFormat fmt);
uint32_t
tu_a5xx_pack_clear_rgba(const VkClearColorValue *c);
uint32_t
tu_a5xx_pack_clear_rgba_srgb(const VkClearColorValue *c);
uint32_t
tu_a5xx_pack_clear_depth_dword(VkFormat fmt, float depth, uint32_t stencil);
void
tu_a5xx_clear_image_fmt_rect(struct tu_cmd_buffer *cmd, struct tu_cs *cs,
                             struct tu_a5xx_image *img,
                             uint32_t rx, uint32_t ry,
                             uint32_t w, uint32_t h, const VkClearColorValue *c);
bool
tu_a5xx_clear_image_fmt_rect_cs(struct tu_cmd_buffer *cmd, struct tu_cs *cs,
                                struct tu_a5xx_image *img,
                                uint32_t w, uint32_t h, uint32_t slices,
                                uint64_t base_iova, uint64_t slice_stride,
                                uint32_t pitch, const VkClearColorValue *c);
void
tu_a5xx_clear_image_rect_cpu_dw(struct tu_cs *cs, struct tu_a5xx_image *img,
                                int32_t x, int32_t y, int32_t w, int32_t h,
                                uint32_t dword_val);
void
tu_a5xx_clear_image_rect_cpu_dw_cmd(struct tu_cmd_buffer *cmd,
                                    struct tu_cs *cs, struct tu_a5xx_image *img,
                                    int32_t x, int32_t y, int32_t w, int32_t h,
                                    uint32_t dword_val);
bool
tu_a5xx_clear_zs_rect_blit2d(struct tu_cmd_buffer *cmd,
                             struct tu_a5xx_image *dimg,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t dword_val, uint32_t zs_mask);
bool
tu_a5xx_clear_zs_rect_3d(struct tu_cmd_buffer *cmd,
                         VkFormat fmt, uint32_t samples,
                         uint64_t diova, uint32_t dpitch, uint32_t dsize,
                         uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         bool clr_d, bool clr_s,
                         float depth, uint32_t stencil);
void
tu_a5xx_copy_image_region(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_image *src,
                          struct tu_a5xx_image *dst,
                          const VkImageCopy2 *rg);

void
tu_a5xx_gmem_flush_to_sysmem(struct tu_cmd_buffer *cmd,
                             struct tu_a5xx_cmd_state *st);

/* Entry points and helpers provided by tu_a5xx_cmd_blit.cc */
uint64_t
tu_a5xx_get_staging_iova(struct tu_device *device, uint64_t need);
void
tu_a5xx_emit_byte_copy_row(struct tu_cmd_buffer *cmd,
                           uint64_t sa, uint64_t da, uint32_t row_bytes);
bool
tu_a5xx_emit_msaa_resolve_region(struct tu_cmd_buffer *cmd,
                                 const struct tu_a5xx_image *src,
                                 const struct tu_a5xx_image *dst,
                                 const VkImageResolve2 *rg);
void
tu_a5xx_copy_d24s8_masked(struct tu_cmd_buffer *cmd,
                          struct tu_a5xx_image *src,
                          struct tu_a5xx_image *dst,
                          const VkImageCopy2 *rg,
                          uint32_t mask);
void
tu_a5xx_emit_ds_blit_region(struct tu_cmd_buffer *cmd,
                            struct tu_a5xx_image *src,
                            struct tu_a5xx_image *dst,
                            const VkImageBlit2 *rg);
bool
tu_a5xx_clear_d24s8_rect_masked(struct tu_cmd_buffer *cmd,
                                struct tu_a5xx_image *dimg,
                                uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                uint32_t dword_val, uint32_t zs_mask);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImage(VkCommandBuffer commandBuffer,
                     VkImage srcImage, VkImageLayout srcLayout,
                     VkImage dstImage, VkImageLayout dstLayout,
                     uint32_t regionCount, const VkImageCopy *pRegions);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImage2(VkCommandBuffer commandBuffer,
                      const VkCopyImageInfo2 *pInfo);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBlitImage(VkCommandBuffer commandBuffer,
                     VkImage srcImage, VkImageLayout srcImageLayout,
                     VkImage dstImage, VkImageLayout dstImageLayout,
                     uint32_t regionCount, const VkImageBlit *pRegions,
                     VkFilter filter);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdBlitImage2(VkCommandBuffer commandBuffer,
                      const VkBlitImageInfo2 *pBlitImageInfo);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResolveImage(VkCommandBuffer commandBuffer,
                        VkImage srcImage, VkImageLayout srcImageLayout,
                        VkImage dstImage, VkImageLayout dstImageLayout,
                        uint32_t regionCount, const VkImageResolve *pRegions);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdResolveImage2(VkCommandBuffer commandBuffer,
                         const VkResolveImageInfo2 *pResolveImageInfo);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBufferToImage(VkCommandBuffer commandBuffer,
                             VkBuffer srcBuffer,
                             VkImage dstImage,
                             VkImageLayout dstImageLayout,
                             uint32_t regionCount,
                             const VkBufferImageCopy *pRegions);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBufferToImage2(VkCommandBuffer commandBuffer,
                              const VkCopyBufferToImageInfo2 *pInfo);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImageToBuffer(VkCommandBuffer commandBuffer,
                             VkImage srcImage,
                             VkImageLayout srcImageLayout,
                             VkBuffer dstBuffer,
                             uint32_t regionCount,
                             const VkBufferImageCopy *pRegions);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyImageToBuffer2(VkCommandBuffer commandBuffer,
                              const VkCopyImageToBufferInfo2 *pInfo);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBuffer2(VkCommandBuffer commandBuffer,
                       const VkCopyBufferInfo2 *pInfo);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearAttachments(VkCommandBuffer commandBuffer,
                            uint32_t attachmentCount,
                            const VkClearAttachment *pAttachments,
                            uint32_t rectCount,
                            const VkClearRect *pRects);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearColorImage(VkCommandBuffer commandBuffer,
                           VkImage image,
                           VkImageLayout imageLayout,
                           const VkClearColorValue *pColor,
                           uint32_t rangeCount,
                           const VkImageSubresourceRange *pRanges);
VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdClearDepthStencilImage(VkCommandBuffer commandBuffer,
                                  VkImage image,
                                  VkImageLayout imageLayout,
                                  const VkClearDepthStencilValue *pDepthStencil,
                                  uint32_t rangeCount,
                                  const VkImageSubresourceRange *pRanges);

bool tu_a5xx_emit_ds_resolve_region(struct tu_cmd_buffer *cmd,
                                    const struct tu_a5xx_image_view *src_iv,
                                    const struct tu_a5xx_image_view *dst_iv,
                                    const VkRect2D *area,
                                    uint32_t layers,
                                    VkResolveModeFlagBits depth_mode,
                                    VkResolveModeFlagBits stencil_mode);

#endif /* TU_A5XX_INTERNAL_H */

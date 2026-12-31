/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 *
 * Pure A5XX PM4/register emitters. Kept separate from tu_common.h so that
 * fd5_hw.h and fd6_hw.h XML enums never collide in the same translation unit.
 */

#ifndef TU_A5XX_HW_H
#define TU_A5XX_HW_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct tu_a5xx_cs_prog {
   uint64_t shader_iova;
   uint32_t instrlen;          /* in 16-instruction (128B) units */
   uint32_t constlen;          /* in vec4 units (multiple of 4) */
   uint32_t max_reg;
   uint32_t max_half_reg;
   uint32_t branchstack;
   uint32_t wgid_regid;
   uint32_t localid_regid;
   uint32_t local_size[3];
   uint64_t pvtmem_iova;
   uint32_t pvtmem_per_fiber;
   uint32_t pvtmem_per_sp;
   bool double_threadsize;
   bool has_ssbo;
};

struct tu_a5xx_gfx_stage {
   uint64_t shader_iova;
   uint32_t instrlen;          /* in 16-instruction (128B) units */
   uint32_t constlen;          /* in vec4 units (multiple of 4) */
   uint32_t max_reg;
   uint32_t max_half_reg;
   uint32_t branchstack;
   uint64_t pvtmem_iova;
   uint32_t pvtmem_per_fiber;
   uint32_t pvtmem_per_sp;
   bool double_threadsize;
   bool has_ssbo;
};

struct tu_a5xx_gfx_prog {
   struct tu_a5xx_gfx_stage vs;
   struct tu_a5xx_gfx_stage hs;
   struct tu_a5xx_gfx_stage ds;
   struct tu_a5xx_gfx_stage gs;
   struct tu_a5xx_gfx_stage fs;
   bool has_tess;
   bool has_gs;
   /* Tessellation shader state */
   uint32_t tess_patch_control_points;
   uint32_t tess_vertices_out;
   uint32_t tess_spacing;       /* enum a4xx_tess_spacing */
   uint32_t tess_mode;          /* IR3_TESS_* */
   uint32_t hs_local_size;      /* SP_HS_CTRL_REG0[23:16] */
   uint32_t hs_tcs_header_regid;
   uint32_t hs_rel_patch_id_regid;
   bool tess_cw;
   bool tess_connected;
   uint32_t ds_primid_regid;
   uint32_t ds_patchid_regid;
   uint32_t ds_tessx_regid;
   uint32_t ds_tessy_regid;
   uint32_t vs_tcs_header_regid;
   uint32_t vs_rel_patch_id_regid;
   uint32_t ds_pos_loc;
   uint32_t ds_psize_loc;
   bool ds_writes_psize;
   uint32_t ds_out_cnt;
   uint32_t ds_out_regid[32];
   uint32_t ds_out_compmask[32];
   uint32_t ds_out_loc[32];
   uint32_t ds_max_loc;
   uint8_t ds_clip_mask;
   uint8_t ds_cull_mask;
   uint8_t ds_clip0_loc;
   uint8_t ds_clip1_loc;
   uint64_t tess_factor_iova;

   uint32_t vertex_regid;
   uint32_t instance_regid;
   uint32_t primid_regid;
   uint32_t pos_regid;
   uint32_t pos_loc;
   uint32_t psize_loc;
   bool writes_psize;
   bool primitive_restart;
   /* Geometry shader state */
   uint32_t gs_max_vertices;  /* vertices - 1 */
   uint32_t gs_invocations;   /* invocations - 1 */
   uint32_t gs_primtype;      /* enum adreno_pa_su_sc_draw */
   uint32_t gs_local_size;    /* SP_GS_CTRL_REG0.LOCAL_SIZE */
   uint32_t gs_flags_regid;   /* VARYING_SLOT_GS_VERTEX_FLAGS_IR3 */
   uint32_t gs_pos_loc;
   uint32_t gs_psize_loc;
   bool gs_writes_psize;
   bool gs_writes_layer;
   bool gs_reads_primid;
   uint32_t fs_primid_loc; /* VPC loc for FS gl_PrimitiveID without GS, 0xff if unused */
   uint32_t gs_layer_loc;
   uint32_t gs_out_cnt;
   uint32_t gs_out_regid[32];
   uint32_t gs_out_compmask[32];
   uint32_t gs_out_loc[32];
   uint32_t gs_max_loc;
   uint32_t gs_clip_mask;
   uint8_t gs_cull_mask;
   uint8_t gs_clip0_loc;
   uint8_t gs_clip1_loc;
   uint32_t gs_header_regid;
   uint32_t color_regid[8];
   uint32_t ij_regid[6];
   uint32_t face_regid;
   uint32_t coord_regid;
   uint32_t zwcoord_regid;
   uint32_t samp_id_regid;
   uint32_t samp_mask_regid;
   uint32_t center_rhw_regid;
   uint32_t fs_total_in;
   uint32_t fragcoord_compmask;
   bool fs_need_pixlod;
   bool fs_need_full_quad;
   bool fs_sample_shading;
   uint32_t vs_out_cnt;
   uint32_t vs_out_regid[32];
   uint32_t vs_out_compmask[32];
   uint32_t vs_out_loc[32];
   uint32_t max_loc;
   uint32_t varmask[4];
   uint32_t vinterp[8];
   uint32_t vpsrepl[8];
   uint8_t clip_mask;
   uint8_t cull_mask;
   uint8_t clip0_loc;
   uint8_t clip1_loc;
   /* Transform feedback (stream out) state */
   bool so_enable;
   uint32_t so_buf_cntl;
   uint32_t so_stride[4];
   uint32_t so_prog[32];
   uint32_t so_prog_cnt;
};

/* Returns number of dwords written into out. Max 64 dwords. */
unsigned tu_a5xx_hw_emit_preamble(uint32_t *out, uint32_t gpu_id,
                                  uint32_t highest_bank_bit);

/* Returns number of dwords written into out for a CP_MEM_WRITE chunk.
 * count_dwords must be in [1, 64].
 */
unsigned tu_a5xx_hw_emit_mem_write(uint32_t *out, uint64_t dst_addr,
                                   uint32_t value, uint32_t count_dwords);

/* Emit CP_WAIT_REG_MEM polling *(uint32_t*)iova == ref. */
unsigned tu_a5xx_hw_emit_wait_mem_eq(uint32_t *out, uint64_t iova, uint32_t ref);

/* Emit CP_MEM_WRITE repeating a multi-dword pattern (up to 64 dwords total). */
unsigned tu_a5xx_hw_emit_mem_write_pattern(uint32_t *out, uint64_t dst_addr,
                                           const uint32_t *pat,
                                           uint32_t pat_dwords,
                                           uint32_t repeat_count);

/* Returns number of dwords written into out for CP_MEM_TO_MEM (single dword). */
unsigned tu_a5xx_hw_emit_mem_to_mem(uint32_t *out, uint64_t dst_addr,
                                    uint64_t src_addr);

/* Returns number of dwords written into out for CP_WAIT_FOR_IDLE. */
unsigned tu_a5xx_hw_emit_wfi(uint32_t *out);
unsigned tu_a5xx_hw_emit_cond_write_lt(uint32_t *out, uint64_t poll_addr,
                                       uint32_t ref, uint64_t write_addr,
                                       uint32_t write_data);

/* Returns number of dwords written into out for CACHE_FLUSH_TS + WFI. */
unsigned tu_a5xx_hw_emit_cache_flush_ts(uint32_t *out, uint64_t ts_addr,
                                        uint32_t ts_val);

/* Invalidate CCU color & depth caches (after CP_MEM_WRITE clears). */
unsigned tu_a5xx_hw_emit_ccu_invalidate(uint32_t *out);

/* Emit compute shader program state. Max 64 dwords. */
unsigned tu_a5xx_hw_emit_cs_program(uint32_t *out,
                                    const struct tu_a5xx_cs_prog *prog);

/* Emit SSBO descriptors (is_compute ? SB4_CS_SSBO : SB4_SSBO). */
unsigned tu_a5xx_hw_emit_ssbos(uint32_t *out, bool is_compute, unsigned count,
                               const uint64_t *addrs,
                               const uint32_t *sizes_bytes);

/* Emit compute SSBO descriptors (lengths + 64-bit base addrs). */
unsigned tu_a5xx_hw_emit_cs_ssbos(uint32_t *out, unsigned count,
                                  const uint64_t *addrs,
                                  const uint32_t *sizes_bytes);

/* Emit UBO descriptors (stage: 0=VS, 1=FS, 2=CS). */
unsigned tu_a5xx_hw_emit_ubos(uint32_t *out, int stage, unsigned count,
                              const uint64_t *addrs,
                              const uint32_t *sizes_bytes);

/* Emit indirect constant load from a buffer (stage: 0=VS, 1=FS, 2=CS). */
unsigned tu_a5xx_hw_emit_const_bo(uint32_t *out, int stage,
                                  uint32_t dst_vec4_off, uint32_t num_vec4,
                                  uint64_t iova);

/* Emit compute constants directly via CP_LOAD_STATE4. */
unsigned tu_a5xx_hw_emit_cs_consts(uint32_t *out, uint32_t regid,
                                   uint32_t sizedwords,
                                   const uint32_t *dwords);

/* Emit compute NDRANGE + CP_EXEC_CS + WFI. */
unsigned tu_a5xx_hw_emit_cs_dispatch(uint32_t *out,
                                     const uint32_t local_size[3],
                                     uint32_t x, uint32_t y, uint32_t z);

/* Emit compute NDRANGE + CP_EXEC_CS_INDIRECT + WFI. */
unsigned tu_a5xx_hw_emit_cs_dispatch_indirect(uint32_t *out,
                                              const uint32_t local_size[3],
                                              uint64_t indirect_iova);

/* Map VkFormat to (a5xx_color_fmt, swap). Returns false if unsupported. */
bool tu_a5xx_hw_vk_to_rb_fmt(uint32_t vk_format, uint32_t *out_fmt,
                             uint32_t *out_swap);

/* Map VkFormat to a5xx_depth_format (0 = DEPTH5_NONE). */
uint32_t tu_a5xx_hw_vk_to_depth_fmt(uint32_t vk_format);

/* Emit color MRT0 buffer info (rb_fmt == 0xff disables MRT0). */
unsigned tu_a5xx_hw_emit_color_rt0(uint32_t *out, uint32_t rb_fmt,
                                   uint32_t swap, bool srgb, uint64_t color_iova,
                                   uint32_t color_pitch, uint32_t color_size);

/* Emit color MRT slot (idx >= 1) buffer info. */
unsigned tu_a5xx_hw_emit_mrt_slot(uint32_t *out, uint32_t idx, uint32_t rb_fmt,
                                  uint32_t swap, bool srgb, uint64_t color_iova,
                                  uint32_t color_pitch, uint32_t color_size);

/* Update MRT count and render component enable masks. */
unsigned tu_a5xx_hw_emit_mrt_count(uint32_t *out, uint32_t count);

/* Emit depth buffer info (depth_fmt == 0 disables depth). */
unsigned tu_a5xx_hw_emit_depth_buf(uint32_t *out, uint32_t depth_fmt,
                                   uint64_t depth_iova, uint32_t depth_pitch,
                                   uint32_t depth_size);

/* Emit separate S8 stencil buffer (RB_STENCIL_INFO/BASE/PITCH/ARRAY_PITCH). */
unsigned tu_a5xx_hw_emit_stencil_buf(uint32_t *out, uint64_t stencil_iova,
                                     uint32_t stencil_pitch,
                                     uint32_t stencil_size);

/* Emit RB_DEPTH_CNTL from VkPipelineDepthStencilStateCreateInfo. */
unsigned tu_a5xx_hw_emit_depth_state(uint32_t *out, bool test_enable,
                                     bool write_enable, uint32_t compare_op,
                                     bool depth_clamp_enable);
unsigned tu_a5xx_hw_emit_depth_clip(uint32_t *out, bool depth_clamp,
                                    bool depth_clip_enable);

struct tu_a5xx_stencil_op_state {
   uint32_t fail_op;
   uint32_t pass_op;
   uint32_t depth_fail_op;
   uint32_t compare_op;
   uint32_t compare_mask;
   uint32_t write_mask;
   uint32_t reference;
};

/* Emit RB_STENCIL_CONTROL, RB_STENCILREFMASK, RB_STENCILREFMASK_BF. */
unsigned tu_a5xx_hw_emit_stencil_state(uint32_t *out, bool enable,
                                       const struct tu_a5xx_stencil_op_state *front,
                                       const struct tu_a5xx_stencil_op_state *back);

/* Emit sysmem (bypass) renderpass begin state for a single linear RGBA8 RT. */
unsigned tu_a5xx_hw_emit_sysmem_prep(uint32_t *out, uint32_t num_sp_cores,
                                     uint32_t width, uint32_t height,
                                     uint64_t color_iova, uint32_t color_pitch,
                                     uint32_t color_size, bool is_bgra);

/* Emit hardware fast-clear of MRT0 color attachment. */
unsigned tu_a5xx_hw_emit_clear_mrt0(uint32_t *out, uint32_t width,
                                    uint32_t height, uint32_t rgba_packed,
                                    uint64_t ts_addr);

/* Emit hardware fast-clear of a sub-rectangle of MRT0 color attachment. */
unsigned tu_a5xx_hw_emit_clear_mrt0_rect(uint32_t *out, uint32_t x, uint32_t y,
                                         uint32_t w, uint32_t h,
                                         uint32_t rgba_packed, uint64_t ts_addr);

/* Emit hardware fast-clear of a sub-rectangle of depth/stencil attachment. */
unsigned tu_a5xx_hw_emit_clear_zs_rect(uint32_t *out, uint32_t x, uint32_t y,
                                       uint32_t w, uint32_t h,
                                       uint32_t zs_packed, uint32_t zs_mask,
                                       uint64_t ts_addr);

/* Emit GRAS_SU_CNTL culling / winding / line width / poly offset enable and
 * PC_RASTER_CNTL polygon mode. */
unsigned tu_a5xx_hw_emit_raster(uint32_t *out, uint32_t cull_mode,
                                bool front_cw, float line_width,
                                bool depth_bias_enable,
                                uint32_t polygon_mode);

/* Emit GRAS_SU_POLY_OFFSET_SCALE / OFFSET / CLAMP. */
unsigned tu_a5xx_hw_emit_depth_bias(uint32_t *out, float constant_factor,
                                    float clamp, float slope_factor);

struct tu_a5xx_mrt_blend {
   bool enable;
   uint32_t src_c, dst_c, op_c;
   uint32_t src_a, dst_a, op_a;
};

/* Emit MRT color blend / logicOp state and write mask with per-MRT blend states. */
unsigned tu_a5xx_hw_emit_blend_mrt(uint32_t *out, bool enable,
                                   uint32_t src_c, uint32_t dst_c, uint32_t op_c,
                                   uint32_t src_a, uint32_t dst_a, uint32_t op_a,
                                   uint32_t write_mask, const float bc[4],
                                   bool logic_op_enable, uint32_t logic_op,
                                   uint32_t mrt_count,
                                   uint32_t mrt_write_masks,
                                   const struct tu_a5xx_mrt_blend *mrt_blends,
                                   uint32_t mrt_blend_count,
                                   bool alpha_to_coverage, bool alpha_to_one,
                                   uint32_t sample_mask, uint32_t late_z_mode);

/* Emit MRT0 color blend / logicOp state and write mask (preserving RT1..mrt_count-1). */
unsigned tu_a5xx_hw_emit_blend_mrt0(uint32_t *out, bool enable,
                                    uint32_t src_c, uint32_t dst_c, uint32_t op_c,
                                    uint32_t src_a, uint32_t dst_a, uint32_t op_a,
                                    uint32_t write_mask, const float bc[4],
                                    bool logic_op_enable, uint32_t logic_op,
                                    uint32_t mrt_count,
                                    uint32_t mrt_write_masks,
                                    bool alpha_to_coverage, bool alpha_to_one,
                                    uint32_t sample_mask, uint32_t late_z_mode);

/* Emit sysmem (bypass) renderpass end flush. */
unsigned tu_a5xx_hw_emit_sysmem_fini(uint32_t *out, uint64_t ts_addr);

/* Emit MSAA sample count control registers (TPL1, RB, GRAS). */
unsigned tu_a5xx_hw_emit_msaa(uint32_t *out, uint32_t samples);

/* Emit RB_FS_OUTPUT_CNTL + SP_FS_OUTPUT_CNTL (including FragDepth / SampleMask). */
unsigned tu_a5xx_hw_emit_fs_output_cntl(uint32_t *out, uint32_t mrt_count,
                                        bool writes_pos, uint32_t posz_regid,
                                        bool writes_smask, uint32_t smask_regid,
                                        bool dual_src_blend);

/* Emit graphics VS+FS program & linkage state. Max 256 dwords. */
unsigned tu_a5xx_hw_emit_gfx_program(uint32_t *out,
                                     const struct tu_a5xx_gfx_prog *prog);

/* Emit VS or FS constants directly via CP_LOAD_STATE4. */
unsigned tu_a5xx_hw_emit_gfx_consts(uint32_t *out, bool is_fs, uint32_t regid,
                                    uint32_t sizedwords,
                                    const uint32_t *dwords);

/* Emit viewport transform and scissor rect. */
unsigned tu_a5xx_hw_emit_viewport_scissor(uint32_t *out,
                                          float x, float y, float w, float h,
                                          float min_z, float max_z,
                                          uint32_t sc_x, uint32_t sc_y,
                                          uint32_t sc_w, uint32_t sc_h);

struct tu_a5xx_vfd_attr {
   uint64_t iova;
   uint32_t size;
   uint32_t stride;
   uint32_t fmt;        /* enum a5xx_vtx_fmt */
   uint32_t swap;       /* enum a3xx_color_swap */
   bool is_int;
   bool instanced;
   uint32_t compmask;
   uint32_t regid;
};

/* Map VkFormat to (a5xx_vtx_fmt, swap, is_int). Returns false if unsupported. */
bool tu_a5xx_hw_vk_to_vtx_fmt(uint32_t vk_format, uint32_t *out_fmt,
                              uint32_t *out_swap, bool *out_is_int);

/* Emit VFD fetch/decode/dest state + VFD_CONTROL_0. */
unsigned tu_a5xx_hw_emit_vfd(uint32_t *out, unsigned count,
                             const struct tu_a5xx_vfd_attr *attrs);

/* Emit non-indexed draw. */
unsigned tu_a5xx_hw_emit_draw(uint32_t *out, uint32_t prim_type,
                              uint32_t vertex_count, uint32_t instance_count,
                              uint32_t first_vertex, uint32_t first_instance);

/* Emit indexed draw. */
unsigned tu_a5xx_hw_emit_draw_indexed(uint32_t *out, uint32_t prim_type,
                                      uint32_t index_count,
                                      uint32_t instance_count,
                                      int32_t vertex_offset,
                                      uint32_t first_instance,
                                      uint64_t idx_iova,
                                      uint32_t max_indices,
                                      bool is_u16,
                                      bool primitive_restart);

/* Emit indirect non-indexed draw. */
unsigned tu_a5xx_hw_emit_draw_indirect(uint32_t *out, uint32_t prim_type,
                                       uint64_t indirect_iova);

/* Emit indirect indexed draw. */
unsigned tu_a5xx_hw_emit_draw_indexed_indirect(uint32_t *out, uint32_t prim_type,
                                               uint64_t idx_iova,
                                               uint32_t max_indices,
                                               bool is_u16,
                                               bool primitive_restart,
                                               uint64_t indirect_iova);

/* Emit CP_LOAD_STATE4 direct constants for VS (stage=0), FS (stage=1), or GS (stage=3). */
unsigned tu_a5xx_hw_emit_xs_consts(uint32_t *out, int stage,
                                   uint32_t dst_off_dwords,
                                   uint32_t count_dwords,
                                   const uint32_t *dwords);

/* Patch GS_ENABLE on draw packets previously emitted by tu_a5xx_hw_emit_draw*. */
void tu_a5xx_hw_set_draw_gs_enable(uint32_t *dw, unsigned ndw);
void tu_a5xx_hw_set_draw_tess_enable(uint32_t *dw, unsigned ndw, bool has_gs,
                                     uint32_t patch_type, uint32_t patch_cp);

/* Map VkFormat to A5XX texture format, swap, srgb, and default swizzle. */
bool tu_a5xx_hw_vk_to_tex_fmt(uint32_t vk_format, uint32_t *out_fmt,
                              uint32_t *out_swap, bool *out_srgb,
                              uint32_t *out_swiz);

/* Emit storage image descriptor (TEX_CONST for loads + SSBO for stores/size).
 * Returns number of dwords written (at most 32). */
unsigned tu_a5xx_hw_emit_storage_image(uint32_t *out,
                                       uint32_t ssbo_slot,
                                       uint32_t tex_slot,
                                       uint32_t stage,
                                       uint32_t vk_format,
                                       uint32_t width,
                                       uint32_t height,
                                       uint32_t depth,
                                       uint32_t pitch,
                                       uint32_t array_pitch,
                                       uint32_t cpp,
                                       uint64_t iova,
                                       bool is_3d);

/* Emit an all-zero null sampled-image or storage-image descriptor. */
unsigned tu_a5xx_hw_emit_null_sampled_image(uint32_t *out, uint32_t stage,
                                            uint32_t slot);
unsigned tu_a5xx_hw_emit_null_storage_image(uint32_t *out, uint32_t ssbo_slot,
                                            uint32_t tex_slot, uint32_t stage);

/* Emit a 2D hardware blit (used to untile/tile A5xx depth buffers between
 * TILE5_3/TILE5_2 and TILE5_LINEAR). Restores preamble mode regs afterward.
 * Returns number of dwords written (at most 100). */
unsigned tu_a5xx_hw_emit_blit_2d(uint32_t *out,
                                uint32_t highest_bank_bit,
                                uint32_t num_sp_cores,
                                uint32_t cpp,
                                uint32_t src_tile,
                                uint32_t dst_tile,
                                uint64_t src_iova,
                                uint32_t src_pitch,
                                uint32_t src_size,
                                uint32_t src_w,
                                uint32_t src_h,
                                uint32_t sx, uint32_t sy,
                                uint64_t dst_iova,
                                uint32_t dst_pitch,
                                uint32_t dst_size,
                                uint32_t dx, uint32_t dy,
                                uint32_t w, uint32_t h);

/* Emit a sampler state descriptor (stage: 0=VS, 1=FS, 2=CS). */
unsigned tu_a5xx_hw_emit_sampler(uint32_t *out, uint32_t stage, uint32_t slot,
                                 uint32_t mag_filter, uint32_t min_filter,
                                 uint32_t mipmap_mode,
                                 uint32_t addr_u, uint32_t addr_v, uint32_t addr_w,
                                 float mip_lod_bias, float min_lod, float max_lod,
                                 bool compare_enable, uint32_t compare_op,
                                 bool unnorm_coords,
                                 bool aniso_enable, float max_aniso,
                                 uint32_t bcolor_offset);

/* Emit TPL1_{GFX,CS}_BORDER_COLOR_BASE address. */
unsigned tu_a5xx_hw_emit_border_color_base(uint32_t *out, bool is_cs,
                                           uint64_t base_iova);

/* Emit A5xx GPU timestamp write (GPMU_ALWAYS_ON_COUNTER) + availability=1. */
unsigned tu_a5xx_hw_emit_write_timestamp(uint32_t *out, uint64_t result_iova,
                                         uint64_t avail_iova, uint64_t ts_addr);

/* Emit A5xx ZPASS_DONE occlusion query begin/end. */
unsigned tu_a5xx_hw_emit_occlusion_begin(uint32_t *out, uint64_t begin_iova);
unsigned tu_a5xx_hw_emit_occlusion_end(uint32_t *out, uint64_t begin_iova,
                                       uint64_t end_iova, uint64_t result_iova,
                                       uint64_t avail_iova);

/* Emit a sampled texture descriptor (stage: 0=VS, 1=FS, 2=CS). */
unsigned tu_a5xx_hw_emit_sampled_image(uint32_t *out, uint32_t stage, uint32_t slot,
                                       uint32_t vk_format,
                                       uint32_t tex_type,
                                       uint32_t width, uint32_t height, uint32_t depth,
                                       uint32_t pitch, uint32_t array_pitch,
                                       uint32_t min_layersz,
                                       uint32_t mip_levels, uint32_t pitch_align,
                                       uint32_t samples,
                                       uint32_t comp_r, uint32_t comp_g,
                                       uint32_t comp_b, uint32_t comp_a,
                                       uint64_t iova, bool is_depth);

/* Set TPL1_{VS,FS,CS}_TEX_COUNT (stage: 0=VS, 1=FS, 2=CS). */
unsigned tu_a5xx_hw_emit_tex_count(uint32_t *out, uint32_t stage, uint32_t count);
unsigned tu_a5xx_hw_emit_tex_table_ptrs(uint32_t *out, uint32_t stage,
                                        uint64_t const_iova, uint64_t samp_iova);

/* GMEM (tile-based rendering) helpers for single-color + optional depth. */
struct tu_a5xx_vsc_pipe {
   uint32_t x, y, w, h;
};

unsigned tu_a5xx_hw_emit_gmem_init(uint32_t *out, uint32_t num_sp_cores,
                                   bool hw_binning);
unsigned tu_a5xx_hw_emit_gmem_binning_init(uint32_t *out,
                                           uint32_t width, uint32_t height,
                                           uint32_t bin_w, uint32_t bin_h,
                                           uint64_t vsc_size_iova,
                                           const struct tu_a5xx_vsc_pipe pipes[16],
                                           uint64_t vsc_pipe_base_iova,
                                           uint32_t vsc_pipe_stride);
unsigned tu_a5xx_hw_emit_gmem_binning_fini(uint32_t *out, uint64_t ts_addr);
void tu_a5xx_hw_gmem_patch_vis(uint32_t *dw, uint32_t ndw, bool use_vis);
unsigned tu_a5xx_hw_emit_gmem_tile_prep(uint32_t *out,
                                        uint32_t x1, uint32_t y1,
                                        uint32_t x2, uint32_t y2);
unsigned tu_a5xx_hw_emit_gmem_tile_prep_vsc(uint32_t *out,
                                            uint32_t x1, uint32_t y1,
                                            uint32_t x2, uint32_t y2,
                                            uint32_t pipe_idx, uint32_t pipe_size,
                                            uint32_t tile_n,
                                            uint64_t pipe_bo_iova,
                                            uint64_t vsc_size_iova);
unsigned tu_a5xx_hw_emit_gmem_tile_renderprep(uint32_t *out,
                                              uint32_t bin_w, uint32_t bin_h,
                                              uint32_t rb_fmt, uint32_t swap,
                                              bool srgb,
                                              uint32_t depth_fmt, uint32_t depth_cpp,
                                              uint32_t color_gmem_base,
                                              uint32_t depth_gmem_base);
unsigned tu_a5xx_hw_emit_gmem_tile_clear(uint32_t *out,
                                         bool clear_color, uint32_t rgba_packed,
                                         bool clear_depth, uint32_t zs_packed,
                                         uint32_t zs_mask,
                                         uint64_t ts_addr);
unsigned tu_a5xx_hw_emit_gmem_resolve_dst(uint32_t *out,
                                         uint64_t color_iova,
                                         uint32_t color_pitch,
                                         uint32_t color_size,
                                         bool tiled);
unsigned tu_a5xx_hw_emit_gmem_tile_resolve(uint32_t *out, bool is_depth,
                                           uint64_t ts_addr);
unsigned tu_a5xx_hw_emit_gmem_fini(uint32_t *out, uint32_t num_sp_cores,
                                  uint64_t ts_addr);

/* Transform feedback (stream out) helpers. */
unsigned tu_a5xx_hw_emit_so_override(uint32_t *out, bool disable);
unsigned tu_a5xx_hw_emit_so_buf_cntl(uint32_t *out, uint32_t buf_cntl);
unsigned tu_a5xx_hw_emit_so_buffer(uint32_t *out, uint32_t idx,
                                   uint64_t base_iova, uint32_t size,
                                   uint32_t offset, uint64_t flush_iova,
                                   uint64_t counter_in_iova,
                                   bool has_counter_in);
unsigned tu_a5xx_hw_emit_so_end(uint32_t *out, uint32_t active_mask,
                                const uint64_t flush_iova[4],
                                const uint64_t counter_out_iova[4]);
unsigned tu_a5xx_hw_emit_draw_auto(uint32_t *out, uint32_t prim_type,
                                   uint32_t instance_count,
                                   uint32_t first_instance,
                                   uint64_t counter_iova,
                                   uint32_t counter_offset,
                                   uint32_t vertex_stride);
unsigned tu_a5xx_hw_emit_xfb_query_begin(uint32_t *out, uint64_t begin_iova);
unsigned tu_a5xx_hw_emit_xfb_query_end(uint32_t *out, uint64_t end_iova,
                                       uint64_t begin_written_iova,
                                       uint64_t begin_generated_iova,
                                       uint64_t end_written_iova,
                                       uint64_t end_generated_iova,
                                       uint64_t result_written_iova,
                                       uint64_t result_generated_iova,
                                       uint64_t avail_iova);

#ifdef __cplusplus
}
#endif

#endif /* TU_A5XX_HW_H */

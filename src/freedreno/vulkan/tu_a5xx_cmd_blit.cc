/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#include "tu_a5xx_internal.h"
#include "compiler/nir/nir_format_convert.h"

VKAPI_ATTR void VKAPI_CALL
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

VKAPI_ATTR void VKAPI_CALL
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
         gp->fs_primid_loc = 0xffu;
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
         gp->center_rhw_regid = (63u << 2);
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

struct tu_a5xx_clear_zs_prog_state {
   struct tu_device *dev;
   bool ready;
   struct tu_suballoc_bo vs_bo;
   struct tu_suballoc_bo fs_bo;
   struct ir3_shader *vs_sh;
   struct ir3_shader_variant *vs_v;
   struct ir3_shader *fs_sh;
   struct ir3_shader_variant *fs_v;
   uint32_t vs_pc_reg;
   struct tu_a5xx_gfx_prog prog;
};

static struct tu_a5xx_clear_zs_prog_state tu_a5xx_clear_zs_prog;

static bool
tu_a5xx_ensure_clear_zs_prog(struct tu_device *device)
{
   struct tu_a5xx_clear_zs_prog_state *cp = &tu_a5xx_clear_zs_prog;
   if (cp->ready && cp->dev == device)
      return true;
   cp->ready = false;
   cp->dev = device;

   const nir_shader_compiler_options *nir_opts =
      ir3_get_compiler_options(device->compiler);

   nir_builder vb = nir_builder_init_simple_shader(MESA_SHADER_VERTEX, nir_opts,
                                                   "a5xx_clear_zs_vs");
   vb.shader->info.num_ubos = 0;
   nir_variable *pos_var =
      nir_variable_create(vb.shader, nir_var_shader_out, glsl_vec4_type(), "gl_Position");
   pos_var->data.location = VARYING_SLOT_POS;
   nir_def *vid = nir_load_vertex_id_zero_base(&vb);
   nir_def *x = nir_bcsel(&vb, nir_ieq_imm(&vb, vid, 1),
                          nir_imm_float(&vb, 3.0f), nir_imm_float(&vb, -1.0f));
   nir_def *y = nir_bcsel(&vb, nir_ieq_imm(&vb, vid, 2),
                          nir_imm_float(&vb, 3.0f), nir_imm_float(&vb, -1.0f));
   nir_def *z = nir_load_const_ir3(&vb, 1, 32, nir_imm_int(&vb, 0), .base = 0);
   nir_store_var(&vb, pos_var, nir_vec4(&vb, x, y, z, nir_imm_float(&vb, 1.0f)), 0xf);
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
   if (tu_suballoc_bo_alloc(&cp->vs_bo, &device->pipeline_suballoc,
                            MAX2(vs_bin_bytes, vs_v->info.size), 128) != VK_SUCCESS) {
      ir3_shader_destroy(vs_sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&cp->vs_bo), vs_v->bin, vs_bin_bytes);

   nir_builder fb = nir_builder_init_simple_shader(MESA_SHADER_FRAGMENT, nir_opts,
                                                   "a5xx_clear_zs_fs");
   nir_shader_gather_info(fb.shader, nir_shader_get_entrypoint(fb.shader));
   struct ir3_shader_options fs_opts = {};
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
   if (tu_suballoc_bo_alloc(&cp->fs_bo, &device->pipeline_suballoc,
                            MAX2(fs_bin_bytes, fs_v->info.size), 128) != VK_SUCCESS) {
      ir3_shader_destroy(fs_sh);
      return false;
   }
   memcpy(tu_suballoc_bo_map(&cp->fs_bo), fs_v->bin, fs_bin_bytes);

   cp->vs_sh = vs_sh;
   cp->vs_v = vs_v;
   cp->fs_sh = fs_sh;
   cp->fs_v = fs_v;
   cp->vs_pc_reg =
      ir3_const_state(vs_v)->allocs.consts[IR3_CONST_ALLOC_PUSH_CONSTS].offset_vec4 * 4;

   struct tu_a5xx_gfx_prog *gp = &cp->prog;
   memset(gp, 0, sizeof(*gp));
   gp->fs_primid_loc = 0xffu;
   gp->vs.shader_iova = cp->vs_bo.iova;
   gp->vs.instrlen = vs_v->instrlen;
   gp->vs.constlen = ALIGN_POT(vs_v->constlen, 4);
   gp->vs.max_reg = vs_v->info.max_reg;
   gp->vs.max_half_reg = vs_v->info.max_half_reg;
   gp->vs.branchstack = ir3_shader_branchstack_hw(vs_v);
   gp->fs.shader_iova = cp->fs_bo.iova;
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
   gp->center_rhw_regid = (63u << 2);
   gp->coord_regid = (63u << 2);
   gp->zwcoord_regid = (63u << 2);
   for (int k = 0; k < 6; k++)
      gp->ij_regid[k] = (63u << 2);
   for (int k = 0; k < 8; k++)
      gp->color_regid[k] = (63u << 2);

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

   cp->ready = true;
   return true;
}

bool
tu_a5xx_clear_zs_rect_3d(struct tu_cmd_buffer *cmd,
                         VkFormat fmt, uint32_t samples,
                         uint64_t diova, uint32_t dpitch, uint32_t dsize,
                         uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         bool clr_d, bool clr_s,
                         float depth, uint32_t stencil)
{
   if (w == 0 || h == 0 || (!clr_d && !clr_s))
      return true;
   if (!tu_a5xx_ensure_clear_zs_prog(cmd->device))
      return false;

   struct tu_a5xx_clear_zs_prog_state *cp = &tu_a5xx_clear_zs_prog;
   uint32_t tmp[256];
   uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)fmt);
   unsigned ndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, diova, dpitch, dsize);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_msaa(tmp, samples ? samples : 1u);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_raster(tmp, VK_CULL_MODE_NONE, false, 1.0f, false,
                                VK_POLYGON_MODE_FILL);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_depth_bias(tmp, 0.0f, 0.0f, 0.0f);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_depth_clip(tmp, true, false);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_depth_state(tmp, clr_d, clr_d, VK_COMPARE_OP_ALWAYS, true);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   struct tu_a5xx_stencil_op_state sop = {
      .fail_op = VK_STENCIL_OP_REPLACE,
      .pass_op = VK_STENCIL_OP_REPLACE,
      .depth_fail_op = VK_STENCIL_OP_REPLACE,
      .compare_op = VK_COMPARE_OP_ALWAYS,
      .compare_mask = 0xffu,
      .write_mask = clr_s ? 0xffu : 0u,
      .reference = stencil & 0xffu,
   };
   ndw = tu_a5xx_hw_emit_stencil_state(tmp, clr_s, &sop, &sop);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   float zero_bc[4] = {};
   ndw = tu_a5xx_hw_emit_blend_mrt0(tmp, false, 0, 0, 0, 0, 0, 0, 0,
                                    zero_bc, false, 0, 0, 0,
                                    false, false, 0xffffu, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_fs_output_cntl(tmp, 0, false, 63u << 2, false, 63u << 2, false);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_viewport_scissor(
      tmp, (float)x, (float)y, (float)w, (float)h, 0.0f, 1.0f, x, y, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_gfx_program(tmp, &cp->prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   tu_a5xx_emit_gfx_immediates(&cmd->cs, cp->vs_v, false);
   float pc[4] = { depth, 0.0f, 0.0f, 0.0f };
   ndw = tu_a5xx_hw_emit_gfx_consts(tmp, false, cp->vs_pc_reg, 4, (const uint32_t *)pc);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_vfd(tmp, 0, NULL);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_draw(tmp, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 3, 1, 0, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   return true;
}

VKAPI_ATTR void VKAPI_CALL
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
         for (uint32_t r = 0; r < pBlitImageInfo->regionCount; r++) {
            tu_a5xx_emit_ds_blit_region(cmd, src, dst, &pBlitImageInfo->pRegions[r]);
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

            ndw = tu_a5xx_hw_emit_depth_state(tmp, false, false, VK_COMPARE_OP_ALWAYS, false);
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

VKAPI_ATTR void VKAPI_CALL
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
   case VK_FORMAT_R8G8_SRGB:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_SRGB8_2;
   case VK_FORMAT_R8_SRGB:
      *out_px_per_wg = 4u;
      return TU_RESOLVE_SRGB8_1;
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
   case VK_FORMAT_B5G6R5_UNORM_PACK16:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_RGB565;
   case VK_FORMAT_R4G4B4A4_UNORM_PACK16:
   case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
   case VK_FORMAT_A4R4G4B4_UNORM_PACK16:
   case VK_FORMAT_A4B4G4R4_UNORM_PACK16:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_4444;
   case VK_FORMAT_R5G5B5A1_UNORM_PACK16:
   case VK_FORMAT_B5G5R5A1_UNORM_PACK16:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_5551;
   case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
      *out_px_per_wg = 2u;
      return TU_RESOLVE_1555;
   case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
      return TU_RESOLVE_R11G11B10F;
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

   case TU_RESOLVE_SRGB8_4:
   case TU_RESOLVE_SRGB8_2:
   case TU_RESOLVE_SRGB8_1: {
      uint32_t nc = (mode == TU_RESOLVE_SRGB8_4) ? 3u : (mode == TU_RESOLVE_SRGB8_2 ? 2u : 1u);
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < nc; c++) {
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
      if (mode == TU_RESOLVE_SRGB8_4) {
         nir_def *asum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            asum = nir_iadd(b, asum, nir_iand_imm(b, nir_ushr_imm(b, s[i], 24), 0xffu));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, asum, samp_shift), 24));
      }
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

   case TU_RESOLVE_4444: {
      static const uint32_t shifts[4] = { 0, 4, 8, 12 };
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < 4; c++) {
         nir_def *sum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            sum = nir_iadd(b, sum, nir_iand_imm(b, nir_ushr_imm(b, s[i], shifts[c]), 0xfu));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, sum, samp_shift), shifts[c]));
      }
      return out;
   }

   case TU_RESOLVE_5551:
   case TU_RESOLVE_1555: {
      static const uint32_t shifts_5551[4] = { 0, 1, 6, 11 };
      static const uint32_t masks_5551[4]  = { 0x1u, 0x1fu, 0x1fu, 0x1fu };
      static const uint32_t shifts_1555[4] = { 0, 5, 10, 15 };
      static const uint32_t masks_1555[4]  = { 0x1fu, 0x1fu, 0x1fu, 0x1u };
      const uint32_t *shifts = (mode == TU_RESOLVE_5551) ? shifts_5551 : shifts_1555;
      const uint32_t *masks = (mode == TU_RESOLVE_5551) ? masks_5551 : masks_1555;
      nir_def *out = nir_imm_int(b, 0);
      for (uint32_t c = 0; c < 4; c++) {
         nir_def *sum = nir_imm_int(b, round_bias);
         for (uint32_t i = 0; i < nsamp; i++)
            sum = nir_iadd(b, sum, nir_iand_imm(b, nir_ushr_imm(b, s[i], shifts[c]), masks[c]));
         out = nir_ior(b, out, nir_ishl_imm(b, nir_ushr_imm(b, sum, samp_shift), shifts[c]));
      }
      return out;
   }

   case TU_RESOLVE_R11G11B10F: {
      nir_def *sum = nir_imm_vec3(b, 0.0f, 0.0f, 0.0f);
      for (uint32_t i = 0; i < nsamp; i++)
         sum = nir_fadd(b, sum, nir_format_unpack_11f11f10f(b, s[i]));
      nir_def *avg = nir_fmul_imm(b, sum, inv_n);
      return nir_format_pack_11f11f10f(b, avg);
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
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   struct tu_a5xx_cs_cache_entry *e = &ds->msaa_resolve_cs[mode][v_idx];
   if (e->ready)
      return true;

   uint32_t nsamp = (v_idx == 0) ? 2u : 4u;
   uint32_t samp_shift = (v_idx == 0) ? 1u : 2u;

   bool is_cpp1 = (mode == TU_RESOLVE_UNORM8_1 || mode == TU_RESOLVE_SNORM8_1 ||
                   mode == TU_RESOLVE_SRGB8_1 || mode == TU_RESOLVE_SAMPLE0_8);
   bool is_cpp2 = (mode == TU_RESOLVE_UNORM8_2 || mode == TU_RESOLVE_SNORM8_2 ||
                   mode == TU_RESOLVE_SRGB8_2 ||
                   mode == TU_RESOLVE_UNORM16_1 || mode == TU_RESOLVE_SNORM16_1 ||
                   mode == TU_RESOLVE_F16_1 || mode == TU_RESOLVE_SAMPLE0_16 ||
                   mode == TU_RESOLVE_RGB565 || mode == TU_RESOLVE_4444 ||
                   mode == TU_RESOLVE_5551 || mode == TU_RESOLVE_1555);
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

   const uint32_t local_size[3] = { 1, 1, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 2, local_size, 4, e);
}

bool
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
   struct tu_a5xx_cs_cache_entry *e = &tu_a5xx_dev_state(cmd->device)->msaa_resolve_cs[mode][v_idx];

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
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   tu_a5xx_mark_pipelines_dirty(cmd);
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

static bool
tu_a5xx_ensure_ds_resolve_cs(struct tu_device *device, unsigned cpp_idx)
{
   if (cpp_idx >= 3u)
      return false;
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   struct tu_a5xx_cs_cache_entry *e = &ds->ds_resolve_cs[cpp_idx];
   if (e->ready)
      return true;

   uint32_t cpp = (cpp_idx == 0u) ? 1u : (cpp_idx == 1u ? 2u : 4u);
   uint32_t px_per_dw = 4u / cpp;
   uint32_t elem_mask = (cpp == 1u) ? 0xffu : (cpp == 2u ? 0xffffu : 0xffffffffu);

   nir_builder b = nir_builder_init_simple_shader(
      MESA_SHADER_COMPUTE, ir3_get_compiler_options(device->compiler),
      "a5xx_ds_resolve_cpp%u", cpp);
   b.shader->info.workgroup_size[0] = 8;
   b.shader->info.workgroup_size[1] = 8;
   b.shader->info.workgroup_size[2] = 1;
   b.shader->info.num_ssbos = 1;
   b.shader->info.num_textures = 1;

   /* pc0: (rx, ry, w, h); pc1: (dst_pitch_dw, mask, src_w, src_h) */
   nir_def *pc0 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 0);
   nir_def *pc1 = nir_load_const_ir3(&b, 4, 32, nir_imm_int(&b, 0), .base = 4);
   nir_def *rx = nir_channel(&b, pc0, 0);
   nir_def *ry = nir_channel(&b, pc0, 1);
   nir_def *w = nir_channel(&b, pc0, 2);
   nir_def *h = nir_channel(&b, pc0, 3);
   nir_def *dpitch_dw = nir_channel(&b, pc1, 0);
   nir_def *mask = nir_channel(&b, pc1, 1);
   nir_def *src_w = nir_channel(&b, pc1, 2);
   nir_def *src_h = nir_channel(&b, pc1, 3);

   nir_def *wgid = nir_load_workgroup_id(&b);
   nir_def *lid = nir_load_local_invocation_id(&b);
   nir_def *gx = nir_iadd(&b, nir_ishl_imm(&b, nir_channel(&b, wgid, 0), 3),
                          nir_channel(&b, lid, 0));
   nir_def *gy = nir_iadd(&b, nir_ishl_imm(&b, nir_channel(&b, wgid, 1), 3),
                          nir_channel(&b, lid, 1));

   nir_def *n_dw_row = nir_udiv_imm(&b, nir_iadd_imm(&b, w, px_per_dw - 1u), px_per_dw);
   nir_push_if(&b, nir_iand(&b, nir_ult(&b, gx, n_dw_row), nir_ult(&b, gy, h)));
   {
      nir_def *sy = nir_umin(&b, nir_iadd(&b, ry, gy), nir_iadd_imm(&b, src_h, -1));
      nir_def *out = nir_imm_int(&b, 0);
      for (uint32_t k = 0; k < px_per_dw; k++) {
         nir_def *px = nir_iadd_imm(&b, nir_imul_imm(&b, gx, px_per_dw), k);
         nir_def *sx = nir_umin(&b, nir_iadd(&b, rx, px), nir_iadd_imm(&b, src_w, -1));
         nir_tex_instr *tex = nir_tex_instr_create(b.shader, 2);
         tex->op = nir_texop_txf_ms;
         tex->sampler_dim = GLSL_SAMPLER_DIM_MS;
         tex->dest_type = nir_type_uint32;
         tex->coord_components = 2;
         tex->texture_index = 0;
         tex->sampler_index = 0;
         tex->src[0] = nir_tex_src_for_ssa(nir_tex_src_coord, nir_vec2(&b, sx, sy));
         tex->src[1] = nir_tex_src_for_ssa(nir_tex_src_ms_index, nir_imm_int(&b, 0));
         nir_def_init(&tex->instr, &tex->def, 4, 32);
         nir_builder_instr_insert(&b, &tex->instr);
         nir_def *v = nir_channel(&b, &tex->def, 0);
         if (cpp == 1u)
            v = nir_ushr(&b, v, nir_bcsel(&b, nir_ieq_imm(&b, mask, 0xff000000u),
                                          nir_imm_int(&b, 24), nir_imm_int(&b, 0)));
         if (px_per_dw == 1u)
            out = v;
         else
            out = nir_ior(&b, out, nir_ishl_imm(&b, nir_iand_imm(&b, v, elem_mask), k * cpp * 8u));
      }
      nir_def *doff = nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, gy, dpitch_dw), gx), 2);
      if (cpp == 4u) {
         nir_def *old = nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 0), doff, .align_mul = 4);
         out = nir_ior(&b, nir_iand(&b, out, mask), nir_iand(&b, old, nir_inot(&b, mask)));
      }
      nir_store_ssbo(&b, out, nir_imm_int(&b, 0), doff, .write_mask = 1, .align_mul = 4);
   }
   nir_pop_if(&b, NULL);

   const uint32_t local_size[3] = { 8, 8, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 2, local_size, 4, e);
}

bool
tu_a5xx_emit_ds_resolve_region(struct tu_cmd_buffer *cmd,
                               const struct tu_a5xx_image_view *src_iv,
                               const struct tu_a5xx_image_view *dst_iv,
                               const VkRect2D *area,
                               uint32_t layers,
                               VkResolveModeFlagBits depth_mode,
                               VkResolveModeFlagBits stencil_mode)
{
   if (!src_iv || !dst_iv || !src_iv->image || !dst_iv->image)
      return false;
   const struct tu_a5xx_image *src = src_iv->image;
   const struct tu_a5xx_image *dst = dst_iv->image;
   if ((src->samples != 2u && src->samples != 4u) || dst->samples != 1u)
      return false;

   uint32_t rx = area->offset.x > 0 ? (uint32_t)area->offset.x : 0u;
   uint32_t ry = area->offset.y > 0 ? (uint32_t)area->offset.y : 0u;
   uint32_t w = area->extent.width;
   uint32_t h = area->extent.height;
   if (w == 0 || h == 0 || layers == 0)
      return true;

   uint32_t smip = src_iv->base_mip_level < src->mip_levels ? src_iv->base_mip_level : 0u;
   uint32_t dmip = dst_iv->base_mip_level < dst->mip_levels ? dst_iv->base_mip_level : 0u;
   uint32_t sw = MAX2(1u, src->width >> smip);
   uint32_t sh = MAX2(1u, src->height >> smip);
   uint32_t dw = MAX2(1u, dst->width >> dmip);
   uint32_t dh = MAX2(1u, dst->height >> dmip);
   if (rx >= sw || ry >= sh || rx >= dw || ry >= dh)
      return true;
   w = MIN2(w, MIN2(sw - rx, dw - rx));
   h = MIN2(h, MIN2(sh - ry, dh - ry));

   uint32_t hbb = cmd->device->physical_device->info->highest_bank_bit;
   uint32_t nsp = cmd->device->physical_device->info->num_sp_cores;
   uint32_t tmp[128];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   auto resolve_plane = [&](VkFormat tex_fmt, uint32_t cpp,
                            uint64_t src_base, uint32_t src_pitch, uint32_t src_stride,
                            uint32_t src_pa, bool src_tiled,
                            uint64_t dst_base, uint32_t dst_pitch, uint32_t dst_stride,
                            bool dst_tiled, uint32_t mask) -> bool {
      unsigned cpp_idx = (cpp == 1u) ? 0u : (cpp == 2u ? 1u : 2u);
      if (!tu_a5xx_ensure_ds_resolve_cs(cmd->device, cpp_idx))
         return false;
      struct tu_a5xx_cs_cache_entry *e = &tu_a5xx_dev_state(cmd->device)->ds_resolve_cs[cpp_idx];
      uint32_t st_pitch = ALIGN_POT(w * cpp, 64u);
      uint32_t st_size = st_pitch * ALIGN_POT(h, 4u);
      uint64_t st_iova = tu_a5xx_get_staging_iova(cmd->device, st_size);
      if (!st_iova)
         return false;
      uint32_t px_per_dw = 4u / cpp;
      uint32_t n_dw_row = DIV_ROUND_UP(w, px_per_dw);
      uint32_t pc[8] = { rx, ry, w, h, st_pitch / 4u, mask, sw, sh };

      for (uint32_t l = 0; l < layers; l++) {
         uint32_t sal = src_iv->base_array_layer + l;
         uint32_t dal = dst_iv->base_array_layer + l;
         if (sal >= src->array_layers || dal >= dst->array_layers)
            break;
         uint64_t siova = src_base + (uint64_t)sal * src_stride;
         uint64_t diova = dst_base + (uint64_t)dal * dst_stride;

         if (cpp == 4u && mask != 0xffffffffu) {
            ndw = tu_a5xx_hw_emit_blit_2d(
               tmp, hbb, nsp, cpp, dst_tiled ? 3u : 0u, 0u,
               diova, dst_pitch, dst_stride, dw, dh, rx, ry,
               st_iova, st_pitch, st_size, 0, 0, w, h);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
            ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         }

         tu_a5xx_mark_pipelines_dirty(cmd);
         ndw = tu_a5xx_hw_emit_cs_program(tmp, &e->prog);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_sampled_image(
            tmp, 2, 0, (uint32_t)tex_fmt, 1 /* A5XX_TEX_2D */,
            sw, sh, 1, src_pitch, src_stride, 0, 1, src_pa, src->samples,
            0, 0, 0, 0, siova, src_tiled);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_tex_count(tmp, 2, 1);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_cs_consts(tmp, e->pc_reg, 8, pc);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         if (e->imm_sz_dw > 0) {
            uint32_t const_buf[3 + 64];
            unsigned cndw = tu_a5xx_hw_emit_cs_consts(
               const_buf, e->imm_base_reg, e->imm_sz_dw, e->imm_values);
            tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
         }
         uint64_t saddrs[1] = { st_iova };
         uint32_t ssizes[1] = { st_size };
         ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 1, saddrs, ssizes);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_cs_dispatch(
            tmp, e->prog.local_size, DIV_ROUND_UP(n_dw_row, 8u), DIV_ROUND_UP(h, 8u), 1u);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

         ndw = tu_a5xx_hw_emit_blit_2d(
            tmp, hbb, nsp, cpp, 0u, dst_tiled ? 3u : 0u,
            st_iova, st_pitch, st_size, w, h, 0, 0,
            diova, dst_pitch, dst_stride, rx, ry, w, h);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      return true;
   };

   bool resolve_d = (depth_mode != VK_RESOLVE_MODE_NONE);
   bool resolve_s = (stencil_mode != VK_RESOLVE_MODE_NONE);
   uint32_t spitch = src->mip_pitch[smip] ? src->mip_pitch[smip] : src->pitch;
   uint32_t dpitch = dst->mip_pitch[dmip] ? dst->mip_pitch[dmip] : dst->pitch;
   uint32_t sstride = src->layer_size ? src->layer_size : src->size;
   uint32_t dstride = dst->layer_size ? dst->layer_size : dst->size;
   uint64_t sbase = src->iova + src->mip_offset[smip];
   uint64_t dbase = dst->iova + dst->mip_offset[dmip];

   if (src->format == VK_FORMAT_D16_UNORM && resolve_d &&
       dst->format != VK_FORMAT_S8_UINT) {
      resolve_plane(VK_FORMAT_R16_UINT, 2u, sbase, spitch, sstride, src->pitch_align,
                    !src->depth_linear, dbase, dpitch, dstride, !dst->depth_linear, 0xffffffffu);
   } else if ((src->format == VK_FORMAT_D32_SFLOAT ||
               src->format == VK_FORMAT_D32_SFLOAT_S8_UINT) && resolve_d &&
              dst->format != VK_FORMAT_S8_UINT) {
      uint32_t d_sstride = src->layer_size ? src->layer_size
         : ((src->format == VK_FORMAT_D32_SFLOAT_S8_UINT && src->stencil_offset)
               ? src->stencil_offset : sstride);
      uint32_t d_dstride = dst->layer_size ? dst->layer_size
         : ((dst->format == VK_FORMAT_D32_SFLOAT_S8_UINT && dst->stencil_offset)
               ? dst->stencil_offset : dstride);
      resolve_plane(VK_FORMAT_R32_UINT, 4u, sbase, spitch, d_sstride, src->pitch_align,
                    !src->depth_linear, dbase, dpitch, d_dstride, !dst->depth_linear, 0xffffffffu);
   } else if ((src->format == VK_FORMAT_X8_D24_UNORM_PACK32 ||
               src->format == VK_FORMAT_D24_UNORM_S8_UINT) &&
              (resolve_d || resolve_s)) {
      if (dst->format == VK_FORMAT_S8_UINT) {
         if (resolve_s && src->format == VK_FORMAT_D24_UNORM_S8_UINT && dst->has_separate_stencil) {
            uint32_t d_spitch = dst->stencil_mip_pitch[dmip] ? dst->stencil_mip_pitch[dmip] : dst->stencil_pitch;
            uint32_t d_sstride = dst->stencil_layer_size ? dst->stencil_layer_size : dst->stencil_size;
            uint64_t d_sbase = dst->stencil_iova + dst->stencil_mip_offset[dmip];
            resolve_plane(VK_FORMAT_R32_UINT, 1u, sbase, spitch, sstride, src->pitch_align,
                          !src->depth_linear, d_sbase, d_spitch, d_sstride, !dst->depth_linear, 0xff000000u);
         }
      } else {
         uint32_t mask = 0;
         if (resolve_d) mask |= 0x00ffffffu;
         if (resolve_s && src->format == VK_FORMAT_D24_UNORM_S8_UINT &&
             dst->format == VK_FORMAT_D24_UNORM_S8_UINT)
            mask |= 0xff000000u;
         if (src->format == VK_FORMAT_X8_D24_UNORM_PACK32 ||
             dst->format == VK_FORMAT_X8_D24_UNORM_PACK32)
            mask = resolve_d ? 0xffffffffu : 0u;
         if (mask) {
            resolve_plane(VK_FORMAT_R32_UINT, 4u, sbase, spitch, sstride, src->pitch_align,
                          !src->depth_linear, dbase, dpitch, dstride, !dst->depth_linear, mask);
         }
      }
   }
   if (resolve_s && src->has_separate_stencil && dst->has_separate_stencil) {
      uint32_t s_spitch = src->stencil_mip_pitch[smip] ? src->stencil_mip_pitch[smip] : src->stencil_pitch;
      uint32_t d_spitch = dst->stencil_mip_pitch[dmip] ? dst->stencil_mip_pitch[dmip] : dst->stencil_pitch;
      uint32_t s_sstride = src->stencil_layer_size ? src->stencil_layer_size : src->stencil_size;
      uint32_t d_sstride = dst->stencil_layer_size ? dst->stencil_layer_size : dst->stencil_size;
      uint64_t s_sbase = src->stencil_iova + src->stencil_mip_offset[smip];
      uint64_t d_sbase = dst->stencil_iova + dst->stencil_mip_offset[dmip];
      resolve_plane(VK_FORMAT_R8_UINT, 1u, s_sbase, s_spitch, s_sstride, src->stencil_pitch_align,
                    !src->depth_linear, d_sbase, d_spitch, d_sstride, !dst->depth_linear, 0xffffffffu);
   }
   return true;
}

VKAPI_ATTR void VKAPI_CALL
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

VKAPI_ATTR void VKAPI_CALL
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
                           uint32_t sw_full, uint32_t sh_full, bool src_tiled,
                           uint64_t diova, uint32_t dpitch, uint32_t dsize,
                           uint32_t dw_full, uint32_t dh_full, bool dst_tiled,
                           uint32_t cpp, uint32_t samples, uint32_t write_mask,
                           int32_t sx0, int32_t sy0, int32_t sx1, int32_t sy1,
                           int32_t dx0, int32_t dy0, uint32_t dw, uint32_t dh);

void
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
                              sx0 + row_bytes, 1u, false,
                              dbase, dpitch, dpitch,
                              dx0 + row_bytes, 1u, false,
                              1u, 1u, 0xffffffffu,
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

VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBufferToImage(VkCommandBuffer commandBuffer,
                             VkBuffer srcBuffer,
                             VkImage dstImage,
                             VkImageLayout dstImageLayout,
                             uint32_t regionCount,
                             const VkBufferImageCopy *pRegions)
{
   if (regionCount == 0)
      return;
   VkBufferImageCopy2 stack_rgs[8];
   VkBufferImageCopy2 *rgs = regionCount <= 8u
      ? stack_rgs
      : (VkBufferImageCopy2 *)malloc(regionCount * sizeof(*rgs));
   if (!rgs)
      return;
   for (uint32_t r = 0; r < regionCount; r++) {
      rgs[r] = (VkBufferImageCopy2){
         .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
         .bufferOffset = pRegions[r].bufferOffset,
         .bufferRowLength = pRegions[r].bufferRowLength,
         .bufferImageHeight = pRegions[r].bufferImageHeight,
         .imageSubresource = pRegions[r].imageSubresource,
         .imageOffset = pRegions[r].imageOffset,
         .imageExtent = pRegions[r].imageExtent,
      };
   }
   VkCopyBufferToImageInfo2 info = {
      .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2,
      .srcBuffer = srcBuffer,
      .dstImage = dstImage,
      .dstImageLayout = dstImageLayout,
      .regionCount = regionCount,
      .pRegions = rgs,
   };
   tu_a5xx_CmdCopyBufferToImage2(commandBuffer, &info);
   if (rgs != stack_rgs)
      free(rgs);
}


uint64_t
tu_a5xx_get_staging_iova(struct tu_device *device, uint64_t need)
{
   struct tu_a5xx_device_state *ds = tu_a5xx_dev_state(device);
   if (!ds->staging_bo || ds->staging_size < need) {
      if (ds->staging_bo)
         tu_bo_finish(device, ds->staging_bo);
      uint64_t alloc_sz = ALIGN_POT(MAX2(need, 1024u * 1024u), 4096u);
      VkResult res = tu_bo_init_new(
         device, NULL, &ds->staging_bo, alloc_sz,
         (enum tu_bo_alloc_flags)(TU_BO_ALLOC_INTERNAL_RESOURCE),
         "a5xx_depth_staging");
      if (res != VK_SUCCESS) {
         ds->staging_bo = NULL;
         ds->staging_size = 0;
         return 0;
      }
      ds->staging_size = alloc_sz;
   }
   return ds->staging_bo->iova;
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
}


static bool
tu_a5xx_ensure_d24s8_mask_cs(struct tu_device *device)
{
   if (tu_a5xx_dev_state(device)->d24s8_mask_cs.ready)
      return true;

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

   const uint32_t local_size[3] = { 1, 1, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 4, local_size, 4,
                                      &tu_a5xx_dev_state(device)->d24s8_mask_cs);
}

void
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
   tu_a5xx_mark_pipelines_dirty(cmd);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   uint32_t pc[4] = { mask, 0, 0, 0 };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.pc_reg, 4, pc);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   for (uint32_t y = 0; y < rg->extent.height; y++) {
      uint64_t saddrs[2] = {
         src->iova + (uint64_t)(rg->srcOffset.y + y) * src->pitch + (uint64_t)rg->srcOffset.x * 4u,
         dst->iova + (uint64_t)(rg->dstOffset.y + y) * dst->pitch + (uint64_t)rg->dstOffset.x * 4u,
      };
      uint32_t ssizes[2] = { rg->extent.width * 4u, rg->extent.width * 4u };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.prog.local_size,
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

      /* pc0: (u0, v0, du, dv) float; pc1: (spitch_dw, dpitch_dw, sw_m1, sh_m1) int; pc2: (dx0, dy0, dw, write_mask) int */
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
      nir_def *wmask = nir_channel(&b, pc2, 3);

      nir_def *wgid = nir_load_workgroup_id(&b);
      nir_def *wx = nir_channel(&b, wgid, 0);
      nir_def *y = nir_channel(&b, wgid, 1);
      nir_def *dy = nir_iadd(&b, dy0, y);

      nir_def *sy_f = nir_fadd(&b, v0, nir_fmul(&b, nir_fadd_imm(&b, nir_i2f32(&b, y), 0.5f), dv));
      nir_def *sy = nir_imin(&b, nir_imax(&b, nir_f2i32(&b, nir_ffloor(&b, sy_f)), nir_imm_int(&b, 0)), sh_m1);
      nir_def *dst_word_x = nir_iadd(&b, nir_ushr_imm(&b, dx0, lane_shift), wx);
      nir_def *dst_off = nir_ishl_imm(&b, nir_iadd(&b, nir_imul(&b, dy, dpitch_dw), dst_word_x), 2);

      nir_def *dst_old =
         nir_load_ssbo(&b, 1, 32, nir_imm_int(&b, 1), dst_off, .align_mul = 4);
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
            dst_val = nir_ior(&b, nir_iand(&b, sw, wmask),
                              nir_iand(&b, dst_old, nir_inot(&b, wmask)));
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
                           uint32_t sw_full, uint32_t sh_full, bool src_tiled,
                           uint64_t diova, uint32_t dpitch, uint32_t dsize,
                           uint32_t dw_full, uint32_t dh_full, bool dst_tiled,
                           uint32_t cpp, uint32_t samples, uint32_t write_mask,
                           int32_t sx0, int32_t sy0, int32_t sx1, int32_t sy1,
                           int32_t dx0, int32_t dy0, uint32_t dw, uint32_t dh)
{
   int v_idx = (cpp == 1) ? 0 : (cpp == 2 ? 1 : 2);
   uint32_t lanes = 4u / cpp;
   uint32_t samp = samples > 1u ? samples : 1u;
   uint32_t tile_cpp = cpp * samp;
   if (!tu_a5xx_ensure_ds_blit_cs(cmd->device))
      return;
   struct tu_a5xx_ds_blit_cs_set *cs = &tu_a5xx_ds_blit_cs;
   uint32_t tmp[128];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint64_t lin_siova = siova;
   uint32_t lin_spitch = spitch;
   uint32_t lin_ssize = ssize;
   uint64_t lin_diova = diova;
   uint32_t lin_dpitch = dpitch;
   uint32_t lin_dsize = dsize;

   bool need_src_stg = src_tiled || (siova == diova && (siova & 63u) == 0 && (spitch & 63u) == 0);
   uint32_t st_spitch = ALIGN_POT(sw_full * tile_cpp, 64u);
   uint32_t st_ssize = need_src_stg ? ALIGN_POT(st_spitch * sh_full, 4096u) : 0u;
   uint32_t st_dpitch = ALIGN_POT(dw_full * tile_cpp, 64u);
   uint32_t st_dsize = dst_tiled ? ALIGN_POT(st_dpitch * dh_full, 4096u) : 0u;
   if (st_ssize + st_dsize > 0u) {
      uint64_t stg = tu_a5xx_get_staging_iova(cmd->device, st_ssize + st_dsize);
      if (!stg)
         return;
      uint32_t hbb = cmd->device->physical_device->info->highest_bank_bit;
      uint32_t nsp = cmd->device->physical_device->info->num_sp_cores;
      if (need_src_stg) {
         lin_siova = stg;
         lin_spitch = st_spitch;
         lin_ssize = st_ssize;
         ndw = tu_a5xx_hw_emit_blit_2d(
            tmp, hbb, nsp, tile_cpp,
            src_tiled ? 3u /* TILE5_3 */ : 0u /* TILE5_LINEAR */,
            0u /* TILE5_LINEAR */,
            siova, spitch, ssize, sw_full, sh_full, 0, 0,
            lin_siova, lin_spitch, lin_ssize, 0, 0, sw_full, sh_full);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
      if (dst_tiled) {
         lin_diova = stg + st_ssize;
         lin_dpitch = st_dpitch;
         lin_dsize = st_dsize;
         ndw = tu_a5xx_hw_emit_blit_2d(
            tmp, hbb, nsp, tile_cpp,
            3u /* TILE5_3 */, 0u /* TILE5_LINEAR */,
            diova, dpitch, dsize, dw_full, dh_full, 0, 0,
            lin_diova, lin_dpitch, lin_dsize, 0, 0, dw_full, dh_full);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
         ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
         tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      }
   }

   uint32_t sw_eff = sw_full * samp;
   int32_t sx0_eff = sx0 * (int32_t)samp;
   int32_t sx1_eff = sx1 * (int32_t)samp;
   int32_t dx0_eff = dx0 * (int32_t)samp;
   uint32_t dw_eff = dw * samp;

   tu_a5xx_mark_pipelines_dirty(cmd);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &cs->prog[v_idx]);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   float pc_f[4] = {
      (float)sx0_eff, (float)sy0,
      (float)(sx1_eff - sx0_eff) / (float)dw_eff,
      (float)(sy1 - sy0) / (float)dh,
   };
   uint32_t pc_all[12] = {
      0, 0, 0, 0,
      lin_spitch / 4u, lin_dpitch / 4u, sw_eff - 1u, sh_full - 1u,
      (uint32_t)dx0_eff, (uint32_t)dy0, dw_eff, write_mask,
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

   uint64_t saddrs[2] = { lin_siova, lin_diova };
   uint32_t ssizes[2] = { lin_ssize, lin_dsize };
   ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint32_t w_words = ((uint32_t)dx0_eff + dw_eff + lanes - 1u) / lanes - ((uint32_t)dx0_eff / lanes);
   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, cs->prog[v_idx].local_size, w_words, dh, 1);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (dst_tiled) {
      ndw = tu_a5xx_hw_emit_blit_2d(
         tmp, cmd->device->physical_device->info->highest_bank_bit,
         cmd->device->physical_device->info->num_sp_cores, tile_cpp,
         0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
         lin_diova, lin_dpitch, lin_dsize, dw_full, dh_full, 0, 0,
         diova, dpitch, dsize, 0, 0, dw_full, dh_full);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
}

void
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

   uint32_t smip = rg->srcSubresource.mipLevel;
   uint32_t dmip = rg->dstSubresource.mipLevel;
   if (smip >= src->mip_levels || dmip >= dst->mip_levels)
      return;
   uint32_t sw_full = MAX2(1u, src->width >> smip);
   uint32_t sh_full = MAX2(1u, src->height >> smip);
   uint32_t dw_full = MAX2(1u, dst->width >> dmip);
   uint32_t dh_full = MAX2(1u, dst->height >> dmip);

   bool do_depth = (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
   bool do_stencil = (rg->srcSubresource.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
   if (src->format == VK_FORMAT_S8_UINT) {
      do_depth = false;
      do_stencil = true;
   }

   bool src_tiled = !src->depth_linear;
   bool dst_tiled = !dst->depth_linear;
   uint32_t samples = src->samples > 1u ? src->samples : 1u;

   uint32_t layers = rg->dstSubresource.layerCount ? rg->dstSubresource.layerCount : 1u;
   for (uint32_t l = 0; l < layers; l++) {
      uint32_t slayer = rg->srcSubresource.baseArrayLayer + l;
      uint32_t dlayer = rg->dstSubresource.baseArrayLayer + l;
      if (slayer >= src->array_layers || dlayer >= dst->array_layers)
         break;

      if (do_depth || (do_stencil && !src->has_separate_stencil)) {
         uint32_t spitch = src->mip_pitch[smip] ? src->mip_pitch[smip] : src->pitch;
         uint32_t dpitch = dst->mip_pitch[dmip] ? dst->mip_pitch[dmip] : dst->pitch;
         uint32_t ssize = src->mip_slice_size[smip] ? src->mip_slice_size[smip] : src->size;
         uint32_t dsize = dst->mip_slice_size[dmip] ? dst->mip_slice_size[dmip] : dst->size;
         uint64_t siova = src->iova + src->mip_offset[smip] + (uint64_t)slayer * src->layer_size;
         uint64_t diova = dst->iova + dst->mip_offset[dmip] + (uint64_t)dlayer * dst->layer_size;
         uint32_t wmask = 0xffffffffu;
         if (src->format == VK_FORMAT_D24_UNORM_S8_UINT) {
            wmask = (do_depth ? 0x00ffffffu : 0u) | (do_stencil ? 0xff000000u : 0u);
         }
         tu_a5xx_emit_ds_blit_plane(cmd,
                                    siova, spitch, ssize, sw_full, sh_full, src_tiled,
                                    diova, dpitch, dsize, dw_full, dh_full, dst_tiled,
                                    src->cpp, samples, wmask,
                                    sx0, sy0, sx1, sy1, dx0, dy0, dw, dh);
      }
      if (do_stencil && src->has_separate_stencil && dst->has_separate_stencil) {
         uint32_t spitch = src->stencil_mip_pitch[smip] ? src->stencil_mip_pitch[smip] : src->stencil_pitch;
         uint32_t dpitch = dst->stencil_mip_pitch[dmip] ? dst->stencil_mip_pitch[dmip] : dst->stencil_pitch;
         uint32_t ssize = src->stencil_layer_size ? src->stencil_layer_size : src->stencil_size;
         uint32_t dsize = dst->stencil_layer_size ? dst->stencil_layer_size : dst->stencil_size;
         uint64_t siova = src->stencil_iova + src->stencil_mip_offset[smip] + (uint64_t)slayer * src->stencil_layer_size;
         uint64_t diova = dst->stencil_iova + dst->stencil_mip_offset[dmip] + (uint64_t)dlayer * dst->stencil_layer_size;
         tu_a5xx_emit_ds_blit_plane(cmd,
                                    siova, spitch, ssize, sw_full, sh_full, src_tiled,
                                    diova, dpitch, dsize, dw_full, dh_full, dst_tiled,
                                    1u, samples, 0xffffffffu,
                                    sx0, sy0, sx1, sy1, dx0, dy0, dw, dh);
      }
   }
}


static bool
tu_a5xx_ensure_s8_merge_cs(struct tu_device *device)
{
   if (tu_a5xx_dev_state(device)->s8_merge_cs.ready)
      return true;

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

   const uint32_t local_size[3] = { 1, 1, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 0, local_size, 16,
                                      &tu_a5xx_dev_state(device)->s8_merge_cs);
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

   uint32_t tmp[128];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint64_t dst_base = dst->iova + dst->mip_offset[lvl] +
                       (uint64_t)layer * dst->layer_size;
   uint32_t dst_pitch = dst->mip_pitch[lvl];
   uint32_t mw = MAX2(1u, dst->width >> lvl);
   uint32_t mh = MAX2(1u, dst->height >> lvl);
   uint32_t dst_slice_sz = dst->mip_slice_size[lvl] ? dst->mip_slice_size[lvl] : dst->size;

   uint64_t work_base = dst_base;
   uint32_t work_pitch = dst_pitch;
   uint32_t st_size = 0;
   bool tiled = !dst->depth_linear;
   if (tiled) {
      work_pitch = ALIGN_POT(mw * 4u, 64u);
      st_size = work_pitch * mh;
      work_base = tu_a5xx_get_staging_iova(cmd->device, st_size);
      if (!work_base)
         return;
      ndw = tu_a5xx_hw_emit_blit_2d(
         tmp, cmd->device->physical_device->info->highest_bank_bit,
         cmd->device->physical_device->info->num_sp_cores,
         4u, 3u /* TILE5_3 */, 0u /* TILE5_LINEAR */,
         dst_base, dst_pitch, dst_slice_sz, mw, mh, 0, 0,
         work_base, work_pitch, st_size, 0, 0, mw, mh);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }

   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(cmd->device)->s8_merge_cs.prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (tu_a5xx_dev_state(cmd->device)->s8_merge_cs.imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, tu_a5xx_dev_state(cmd->device)->s8_merge_cs.imm_base_reg,
         tu_a5xx_dev_state(cmd->device)->s8_merge_cs.imm_sz_dw, tu_a5xx_dev_state(cmd->device)->s8_merge_cs.imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }

   uint32_t num_dw = w / 4u;
   for (uint32_t y = 0; y < h; y++) {
      uint64_t saddrs[2] = {
         src_iova + (uint64_t)y * src_pitch,
         work_base + (uint64_t)(dy + y) * work_pitch + (uint64_t)dx * 4u,
      };
      uint32_t ssizes[2] = { w, w * 4u };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cmd->device)->s8_merge_cs.prog.local_size,
                                        num_dw, 1, 1);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (tiled) {
      ndw = tu_a5xx_hw_emit_blit_2d(
         tmp, cmd->device->physical_device->info->highest_bank_bit,
         cmd->device->physical_device->info->num_sp_cores,
         4u, 0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
         work_base, work_pitch, st_size, mw, mh, 0, 0,
         dst_base, dst_pitch, dst_slice_sz, 0, 0, mw, mh);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   struct tu_a5xx_cmd_state *st =
      tu_a5xx_get_cmd_state(tu_cmd_buffer_to_handle(cmd), false);
   if (st) {
      st->cs_dirty = true;
      st->gfx_dirty = true;
   }
}

static void
tu_a5xx_copy_buf_to_d24s8_depth(struct tu_cmd_buffer *cmd,
                                struct tu_buffer *src_buf,
                                uint64_t src_off, uint32_t src_pitch,
                                const struct tu_a5xx_image *dst,
                                uint32_t lvl, uint32_t layer,
                                int32_t dx, int32_t dy, uint32_t w, uint32_t h)
{
   if (w == 0 || h == 0)
      return;
   if (!tu_a5xx_ensure_d24s8_mask_cs(cmd->device))
      return;

   uint32_t tmp[128];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint64_t dst_base = dst->iova + dst->mip_offset[lvl] +
                       (uint64_t)layer * dst->layer_size;
   uint32_t dst_pitch = dst->mip_pitch[lvl];
   uint32_t mw = MAX2(1u, dst->width >> lvl);
   uint32_t mh = MAX2(1u, dst->height >> lvl);
   uint32_t dst_slice_sz = dst->mip_slice_size[lvl] ? dst->mip_slice_size[lvl] : dst->size;

   uint64_t work_base = dst_base;
   uint32_t work_pitch = dst_pitch;
   uint32_t st_size = 0;
   bool tiled = !dst->depth_linear;
   if (tiled) {
      work_pitch = ALIGN_POT(mw * 4u, 64u);
      st_size = work_pitch * mh;
      work_base = tu_a5xx_get_staging_iova(cmd->device, st_size);
      if (!work_base)
         return;
      ndw = tu_a5xx_hw_emit_blit_2d(
         tmp, cmd->device->physical_device->info->highest_bank_bit,
         cmd->device->physical_device->info->num_sp_cores,
         4u, 3u /* TILE5_3 */, 0u /* TILE5_LINEAR */,
         dst_base, dst_pitch, dst_slice_sz, mw, mh, 0, 0,
         work_base, work_pitch, st_size, 0, 0, mw, mh);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }

   uint64_t src_iova = src_buf->vk.device_address + src_off;
   uint32_t s_pitch = src_pitch;
   if ((src_iova & 3u) != 0 || (s_pitch & 3u) != 0) {
      uint32_t row_bytes = w * 4u;
      uint32_t aligned_pitch = ALIGN_POT(row_bytes, 64u);
      uint64_t src_stg = tu_a5xx_get_staging_iova(cmd->device, aligned_pitch * h);
      if (!src_stg)
         return;
      for (uint32_t y = 0; y < h; y++) {
         tu_a5xx_emit_copy_row(cmd, src_buf, src_off + (uint64_t)y * src_pitch,
                               src_stg + (uint64_t)y * aligned_pitch, row_bytes);
      }
      ndw = tu_a5xx_hw_emit_wfi(tmp);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      src_iova = src_stg;
      s_pitch = aligned_pitch;
   }

   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   uint32_t pc[4] = { 0x00ffffffu, 0, 0, 0 };
   ndw = tu_a5xx_hw_emit_cs_consts(tmp, tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.pc_reg, 4, pc);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   if (tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.imm_base_reg,
         tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.imm_sz_dw,
         tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }

   for (uint32_t y = 0; y < h; y++) {
      uint64_t saddrs[2] = {
         src_iova + (uint64_t)y * s_pitch,
         work_base + (uint64_t)(dy + y) * work_pitch + (uint64_t)dx * 4u,
      };
      uint32_t ssizes[2] = { w * 4u, w * 4u };
      ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cmd->device)->d24s8_mask_cs.prog.local_size,
                                        w, 1, 1);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_cache_flush_ts(tmp, cmd->device->global_bo->iova, 0);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (tiled) {
      ndw = tu_a5xx_hw_emit_blit_2d(
         tmp, cmd->device->physical_device->info->highest_bank_bit,
         cmd->device->physical_device->info->num_sp_cores,
         4u, 0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
         work_base, work_pitch, st_size, mw, mh, 0, 0,
         dst_base, dst_pitch, dst_slice_sz, 0, 0, mw, mh);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
      ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
      tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   }
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   struct tu_a5xx_cmd_state *st =
      tu_a5xx_get_cmd_state(tu_cmd_buffer_to_handle(cmd), false);
   if (st) {
      st->cs_dirty = true;
      st->gfx_dirty = true;
   }
}


static bool
tu_a5xx_ensure_s8_extract_cs(struct tu_device *device)
{
   if (tu_a5xx_dev_state(device)->s8_cs.ready)
      return true;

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

   const uint32_t local_size[3] = { 1, 1, 1 };
   return tu_a5xx_compile_internal_cs(device, b.shader, 0, local_size, 16,
                                      &tu_a5xx_dev_state(device)->s8_cs);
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

bool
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
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint32_t hbb = cmd->device->physical_device->info->highest_bank_bit;
   uint32_t nsp = cmd->device->physical_device->info->num_sp_cores;
   uint32_t d_tile = dimg->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
   ndw = tu_a5xx_hw_emit_blit_2d(tmp, hbb, nsp, 4u, d_tile, 0u /* TILE5_LINEAR */,
      dimg->iova, dimg->pitch, dimg->size, dimg->width, dimg->height,
      x, y,
      stage_iova, pitch, sz, 0u, 0u, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_ccu_invalidate(tmp);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   uint32_t num_dw = sz / 4u;
   tu_a5xx_mark_pipelines_dirty(cmd);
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

   ndw = tu_a5xx_hw_emit_blit_2d(tmp, hbb, nsp, 4u, 0u /* TILE5_LINEAR */, d_tile,
      out_iova, pitch, sz, w, h,
      0u, 0u,
      dimg->iova, dimg->pitch, dimg->size, x, y, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);
   return true;
}

static void
tu_a5xx_copy_stencil_to_buf(struct tu_cmd_buffer *cmd,
                            const struct tu_a5xx_image *src,
                            uint32_t lvl, uint32_t layer,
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
   uint64_t src_iova = src->iova + src->mip_offset[lvl] +
                       (uint64_t)layer * src->layer_size;
   uint32_t src_pitch = src->mip_pitch[lvl] ? src->mip_pitch[lvl] : src->pitch;
   uint32_t src_size = src->mip_slice_size[lvl] ? src->mip_slice_size[lvl] : src->size;
   uint32_t src_w = MAX2(1u, src->width >> lvl);
   uint32_t src_h = MAX2(1u, src->height >> lvl);
   /* Untile D24S8 from TILE5_3 (or copy if linear) into linear staging buffer */
   uint32_t btmp[128];
   unsigned bndw = tu_a5xx_hw_emit_blit_2d(
      btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
      4u, src_tile, 0u /* TILE5_LINEAR */,
      src_iova, src_pitch, src_size, src_w, src_h,
      (uint32_t)sx, (uint32_t)sy,
      stg_iova, lin_pitch, lin_size,
      0, 0, w, h);
   tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);

   uint32_t num_dw = out_size / 4u;
   uint32_t tmp[64];
   unsigned ndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   tu_a5xx_mark_pipelines_dirty(cmd);
   ndw = tu_a5xx_hw_emit_cs_program(tmp, &tu_a5xx_dev_state(cmd->device)->s8_cs.prog);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   if (tu_a5xx_dev_state(cmd->device)->s8_cs.imm_sz_dw > 0) {
      uint32_t const_buf[3 + 64];
      unsigned cndw = tu_a5xx_hw_emit_cs_consts(
         const_buf, tu_a5xx_dev_state(cmd->device)->s8_cs.imm_base_reg,
         tu_a5xx_dev_state(cmd->device)->s8_cs.imm_sz_dw, tu_a5xx_dev_state(cmd->device)->s8_cs.imm_values);
      tu_a5xx_emit_dwords(&cmd->cs, const_buf, cndw);
   }

   uint64_t saddrs[2] = { stg_iova, out_iova };
   uint32_t ssizes[2] = { lin_size, num_dw * 4u };
   ndw = tu_a5xx_hw_emit_cs_ssbos(tmp, 2, saddrs, ssizes);
   tu_a5xx_emit_dwords(&cmd->cs, tmp, ndw);

   ndw = tu_a5xx_hw_emit_cs_dispatch(tmp, tu_a5xx_dev_state(cmd->device)->s8_cs.prog.local_size,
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
      uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
      uint32_t dst_slice = row_len * img_h;
      uint64_t dst_base = dst->vk.device_address + rg->bufferOffset;
      uint32_t mw = MAX2(1u, src->width >> lvl);
      uint32_t mh = MAX2(1u, src->height >> lvl);
      if (src->has_separate_stencil) {
         uint32_t w = rg->imageExtent.width;
         uint32_t h = rg->imageExtent.height;
         uint32_t lin_pitch = ALIGN_POT(row_len, 64u);
         uint32_t st_tile = src->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
         uint32_t s_pitch = src->stencil_mip_pitch[lvl] ? src->stencil_mip_pitch[lvl] : src->stencil_pitch;
         uint32_t s_size = src->stencil_layer_size ? src->stencil_layer_size : src->stencil_size;
         for (uint32_t layer = 0; layer < layers; layer++) {
            uint32_t al = rg->imageSubresource.baseArrayLayer + layer;
            uint64_t s_iova = src->stencil_iova + src->stencil_mip_offset[lvl] +
                              (uint64_t)al * src->stencil_layer_size;
            uint64_t d_base = dst_base + (uint64_t)layer * dst_slice;
            if (lin_pitch == row_len && (d_base & 63u) == 0) {
               uint32_t btmp[128];
               unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                  btmp, cmd->device->physical_device->info->highest_bank_bit, cmd->device->physical_device->info->num_sp_cores,
                  1u, st_tile, 0u /* TILE5_LINEAR */,
                  s_iova, s_pitch, s_size,
                  mw, mh,
                  (uint32_t)rg->imageOffset.x, (uint32_t)rg->imageOffset.y,
                  d_base, lin_pitch, lin_pitch * h,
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
                     s_iova, s_pitch, s_size,
                     mw, mh,
                     (uint32_t)rg->imageOffset.x, (uint32_t)rg->imageOffset.y,
                     stg_iova, lin_pitch, lin_size,
                     0, 0, w, h);
                  tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
                  unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(tmp, cmd->device->global_bo->iova);
                  tu_a5xx_emit_dwords(&cmd->cs, tmp, fndw);
                  for (uint32_t y = 0; y < h; y++) {
                     uint64_t sa = stg_iova + (uint64_t)y * lin_pitch;
                     uint64_t da = d_base + (uint64_t)y * row_len;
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
         }
      } else if (src->format == VK_FORMAT_D24_UNORM_S8_UINT) {
         for (uint32_t layer = 0; layer < layers; layer++) {
            tu_a5xx_copy_stencil_to_buf(cmd, src, lvl,
                                        rg->imageSubresource.baseArrayLayer + layer,
                                        dst_base + (uint64_t)layer * dst_slice,
                                        row_len, rg->imageOffset.x, rg->imageOffset.y,
                                        rg->imageExtent.width, rg->imageExtent.height);
         }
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
         if (tu_a5xx_emit_memcpy_2d_cs(cmd,
                                       sa_base + (uint64_t)y_off_blks * spitch + x_off_bytes, spitch,
                                       da_base, dst_pitch,
                                       row_bytes, y_cnt))
            continue;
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

VKAPI_ATTR void VKAPI_CALL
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

VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBuffer2(VkCommandBuffer commandBuffer,
                       const VkCopyBufferInfo2 *pInfo)
{
   for (uint32_t r = 0; r < pInfo->regionCount; r++) {
      VkBufferCopy rg = {
         .srcOffset = pInfo->pRegions[r].srcOffset,
         .dstOffset = pInfo->pRegions[r].dstOffset,
         .size = pInfo->pRegions[r].size,
      };
      tu_a5xx_CmdCopyBuffer(commandBuffer, pInfo->srcBuffer, pInfo->dstBuffer,
                            1, &rg);
   }
}

VKAPI_ATTR void VKAPI_CALL
tu_a5xx_CmdCopyBufferToImage2(VkCommandBuffer commandBuffer,
                              const VkCopyBufferToImageInfo2 *pInfo)
{
   VK_FROM_HANDLE(tu_cmd_buffer, cmd, commandBuffer);
   VK_FROM_HANDLE(tu_buffer, src, pInfo->srcBuffer);
   VK_FROM_HANDLE(tu_a5xx_image, dst, pInfo->dstImage);
   uint32_t tmp[8];
   bool keep_depth_tiled = dst->is_depth && !dst->depth_linear &&
                           dst->samples <= 1u &&
                           (dst->cpp == 1u || dst->cpp == 2u || dst->cpp == 4u);
   if (dst->is_depth && !dst->depth_linear && !keep_depth_tiled) {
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
      if (dst->format == VK_FORMAT_D24_UNORM_S8_UINT &&
          rg->imageSubresource.aspectMask == VK_IMAGE_ASPECT_DEPTH_BIT) {
         uint32_t row_len = rg->bufferRowLength ? rg->bufferRowLength : rg->imageExtent.width;
         uint32_t img_h = rg->bufferImageHeight ? rg->bufferImageHeight : rg->imageExtent.height;
         uint32_t src_pitch_d = row_len * 4u;
         uint32_t src_slice = src_pitch_d * img_h;
         uint32_t max_layers = (dst->array_layers > rg->imageSubresource.baseArrayLayer)
            ? dst->array_layers - rg->imageSubresource.baseArrayLayer : 0u;
         uint32_t layers = rg->imageSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS
            ? max_layers
            : MIN2(rg->imageSubresource.layerCount ? rg->imageSubresource.layerCount : 1u, max_layers);
         for (uint32_t layer = 0; layer < layers; layer++) {
            tu_a5xx_copy_buf_to_d24s8_depth(
               cmd, src, rg->bufferOffset + (uint64_t)layer * src_slice,
               src_pitch_d, dst, lvl, rg->imageSubresource.baseArrayLayer + layer,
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
            if (keep_depth_tiled && dst->block_w == 1 && dst->block_h == 1 &&
                w > 0 && y_cnt > 0 && (da_base & 63u) == 0 && (dpitch & 63u) == 0) {
               uint32_t dst_slice_sz = copy_stencil
                  ? (dst->stencil_layer_size ? dst->stencil_layer_size : dst->stencil_size)
                  : (dst->mip_slice_size[lvl] ? dst->mip_slice_size[lvl] : dst->size);
               uint32_t btmp[128];
               if ((sa_base & 63u) == 0 && (src_pitch & 63u) == 0) {
                  unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                     btmp, cmd->device->physical_device->info->highest_bank_bit,
                     cmd->device->physical_device->info->num_sp_cores,
                     dcpp, 0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
                     sa_base, src_pitch, src_pitch * y_cnt,
                     w, y_cnt, 0, 0,
                     da_base, dpitch, dst_slice_sz,
                     x_off, y_off, w, y_cnt);
                  tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
               } else {
                  uint32_t st_pitch = ALIGN_POT(row_bytes, 64u);
                  uint32_t st_size = st_pitch * y_cnt;
                  uint64_t stg = tu_a5xx_get_staging_iova(cmd->device, st_size);
                  if (stg) {
                     for (uint32_t y = 0; y < y_cnt; y++) {
                        uint64_t soff = rg->bufferOffset +
                                        (uint64_t)(dst->is_3d ? z : layer) * src_slice +
                                        (uint64_t)y * src_pitch;
                        tu_a5xx_emit_copy_row(cmd, src, soff, stg + (uint64_t)y * st_pitch, row_bytes);
                     }
                     unsigned wndw = tu_a5xx_hw_emit_wfi(btmp);
                     tu_a5xx_emit_dwords(&cmd->cs, btmp, wndw);
                     wndw = tu_a5xx_hw_emit_cache_flush_ts(btmp, cmd->device->global_bo->iova, 0);
                     tu_a5xx_emit_dwords(&cmd->cs, btmp, wndw);
                     unsigned bndw = tu_a5xx_hw_emit_blit_2d(
                        btmp, cmd->device->physical_device->info->highest_bank_bit,
                        cmd->device->physical_device->info->num_sp_cores,
                        dcpp, 0u /* TILE5_LINEAR */, 3u /* TILE5_3 */,
                        stg, st_pitch, st_size,
                        w, y_cnt, 0, 0,
                        da_base, dpitch, dst_slice_sz,
                        x_off, y_off, w, y_cnt);
                     tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
                  }
               }
               unsigned fndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
               fndw = tu_a5xx_hw_emit_ccu_invalidate(btmp);
               tu_a5xx_emit_dwords(&cmd->cs, btmp, fndw);
               continue;
            }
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
            if (tu_a5xx_emit_memcpy_2d_cs(cmd,
                                          sa_base, src_pitch,
                                          da_base + (uint64_t)y_off * dpitch + (uint64_t)x_off * dcpp, dpitch,
                                          row_bytes, y_cnt))
               continue;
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

VKAPI_ATTR void VKAPI_CALL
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

VKAPI_ATTR void VKAPI_CALL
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
         uint32_t dw_pos = 0;
         for (uint32_t e = 0; e < cmd->cs.entry_count; e++)
            dw_pos += cmd->cs.entries[e].size / 4u;
         if (cmd->cs.cur && cmd->cs.start && cmd->cs.cur > cmd->cs.start)
            dw_pos += (uint32_t)(cmd->cs.cur - cmd->cs.start);
         dc->cs_dw_pos = dw_pos;
         dc->att_count = attachmentCount;
         dc->rect_count = rectCount;
         dc->atts = (VkClearAttachment *)malloc(attachmentCount * sizeof(*dc->atts));
         dc->rects = (VkClearRect *)malloc(rectCount * sizeof(*dc->rects));
         if (dc->atts && dc->rects) {
            memcpy(dc->atts, pAttachments, attachmentCount * sizeof(*dc->atts));
            memcpy(dc->rects, pRects, rectCount * sizeof(*dc->rects));
            st->deferred_clear_count++;
            st->gfx_dirty = true;
            st->cs_dirty = true;
            st->vtx_dirty = true;
         } else {
            free(dc->atts);
            free(dc->rects);
         }
      }
      return;
   }
   if (!st || !st->fb || st->fb->attachment_count == 0)
      return;
   if (st->gmem_active)
      tu_a5xx_gmem_flush_to_sysmem(cmd, st);
   const struct tu_a5xx_image_view *div = NULL;
   struct tu_a5xx_image *dimg = NULL;
   if (st->rp && st->cur_subpass < st->rp->subpass_count) {
      int32_t da = st->rp->subpasses[st->cur_subpass].depth_att;
      if (da >= 0 && (uint32_t)da < st->fb->attachment_count &&
          st->fb->attachments[da] && st->fb->attachments[da]->image &&
          st->fb->attachments[da]->image->is_depth) {
         div = st->fb->attachments[da];
         dimg = div->image;
      }
   } else {
      for (uint32_t i = 0; i < st->fb->attachment_count; i++) {
         if (!st->fb->attachments[i] || !st->fb->attachments[i]->image)
            continue;
         if (st->fb->attachments[i]->image->is_depth) {
            if (!dimg) {
               div = st->fb->attachments[i];
               dimg = div->image;
            }
         }
      }
   }
   uint32_t mv_mask = st->force_single_view
      ? (1u << st->cur_view_index)
      : ((st->rp && st->cur_subpass < st->rp->subpass_count)
         ? st->rp->subpasses[st->cur_subpass].view_mask : 0u);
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
               if (mv_mask) {
                  u_foreach_bit(vl, mv_mask) {
                     uint32_t al = civ->base_array_layer + vl;
                     if (al >= acimg->array_layers)
                        break;
                     acimg->iova = base_iova + (uint64_t)vl * lstride;
                     tu_a5xx_clear_image_fmt_rect(cmd, &cmd->cs, acimg,
                        (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh,
                        &pAttachments[a].clearValue.color);
                  }
               } else {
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
            }
            acimg->iova = saved_iova;
            acimg->pitch = saved_pitch;
            acimg->width = saved_w;
            acimg->height = saved_h;
         }
      }
      VkImageAspectFlags ds_mask =
         pAttachments[a].aspectMask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);
      if (st->rp && st->rp->dyn_no_depth)
         ds_mask &= ~VK_IMAGE_ASPECT_DEPTH_BIT;
      if (st->rp && st->rp->dyn_no_stencil)
         ds_mask &= ~VK_IMAGE_ASPECT_STENCIL_BIT;
      if (ds_mask && dimg) {
         const VkClearDepthStencilValue *ds = &pAttachments[a].clearValue.depthStencil;
         uint32_t dlvl = (div && div->base_mip_level < dimg->mip_levels) ? div->base_mip_level : 0u;
         uint32_t dbase_layer = div ? div->base_array_layer : 0u;
         uint32_t dw = MAX2(1u, dimg->width >> dlvl);
         uint32_t dh = MAX2(1u, dimg->height >> dlvl);
         if ((ds_mask & VK_IMAGE_ASPECT_STENCIL_BIT) &&
             dimg->has_separate_stencil) {
            uint32_t sb = ds->stencil & 0xffu;
            uint32_t sval = sb | (sb << 8) | (sb << 16) | (sb << 24);
            uint32_t spitch = dimg->stencil_mip_pitch[dlvl] ? dimg->stencil_mip_pitch[dlvl] : dimg->stencil_pitch;
            uint32_t ssize = (dimg->mip_levels > 1u)
               ? (spitch * ALIGN_POT(dh, 32u))
               : (dimg->stencil_layer_size ? dimg->stencil_layer_size : dimg->stencil_size);
            for (uint32_t r = 0; r < rectCount; r++) {
               int32_t rx = pRects[r].rect.offset.x;
               int32_t ry = pRects[r].rect.offset.y;
               int32_t rw = (int32_t)pRects[r].rect.extent.width;
               int32_t rh = (int32_t)pRects[r].rect.extent.height;
               if (rx < 0) { rw += rx; rx = 0; }
               if (ry < 0) { rh += ry; ry = 0; }
               if (rx + rw > (int32_t)dw) rw = (int32_t)dw - rx;
               if (ry + rh > (int32_t)dh) rh = (int32_t)dh - ry;
               if (rw <= 0 || rh <= 0)
                  continue;
               uint32_t layers = mv_mask ? 32u : (pRects[r].layerCount ? pRects[r].layerCount : 1u);
               bool full_st = (rx == 0 && ry == 0 &&
                               (uint32_t)rw == dw && (uint32_t)rh == dh);
               uint32_t st_tile = dimg->depth_linear ? 0u /* TILE5_LINEAR */ : 3u /* TILE5_3 */;
               uint32_t st_cpp = dimg->samples > 1u ? dimg->samples : 1u;
               uint64_t fill_iova = 0;
               uint32_t fill_pitch = 0, fill_size = 0;
               if (!full_st && st_tile != 0u) {
                  fill_pitch = ALIGN_POT((uint32_t)rw * st_cpp, 64u);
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
                     unsigned cfndw = tu_a5xx_hw_emit_sysmem_fini(ctmp, cmd->device->global_bo->iova);
                     tu_a5xx_emit_dwords(&cmd->cs, ctmp, cfndw);
                     unsigned cindw = tu_a5xx_hw_emit_ccu_invalidate(ctmp);
                     tu_a5xx_emit_dwords(&cmd->cs, ctmp, cindw);
                  }
               }
               for (uint32_t l = 0; l < layers; l++) {
                  if (mv_mask && !(mv_mask & (1u << l)))
                     continue;
                  uint32_t al = dbase_layer + (mv_mask ? l : (pRects[r].baseArrayLayer + l));
                  if (al >= dimg->array_layers)
                     break;
                  uint64_t sbase = dimg->stencil_iova + dimg->stencil_mip_offset[dlvl] +
                                   (uint64_t)al * dimg->stencil_layer_size;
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
                        fill_iova, fill_pitch, fill_size,
                        (uint32_t)rw, (uint32_t)rh,
                        0u, 0u,
                        sbase, spitch, ssize,
                        (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh);
                     tu_a5xx_emit_dwords(&cmd->cs, btmp, bndw);
                     unsigned bfndw = tu_a5xx_hw_emit_sysmem_fini(btmp, cmd->device->global_bo->iova);
                     tu_a5xx_emit_dwords(&cmd->cs, btmp, bfndw);
                  } else {
                     for (int32_t y = ry; y < ry + rh; y++) {
                        uint64_t row_addr = sbase + (uint64_t)y * spitch + (uint32_t)rx;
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
            if (!(ds_mask & VK_IMAGE_ASPECT_DEPTH_BIT) ||
                dimg->format == VK_FORMAT_S8_UINT)
               continue;
         }
         uint32_t val = tu_a5xx_pack_clear_depth_dword(dimg->format, ds->depth, ds->stencil);
         uint32_t zs_mask = 0;
         if (ds_mask & VK_IMAGE_ASPECT_DEPTH_BIT)
            zs_mask |= 0x1u;
         if ((ds_mask & VK_IMAGE_ASPECT_STENCIL_BIT) &&
             dimg->format == VK_FORMAT_D24_UNORM_S8_UINT)
            zs_mask |= 0x2u;
         if (zs_mask == 0)
            continue;
         uint32_t dfmt = tu_a5xx_hw_vk_to_depth_fmt((uint32_t)dimg->format);
         uint32_t lpitch = dimg->mip_pitch[dlvl] ? dimg->mip_pitch[dlvl] : dimg->pitch;
         uint32_t lsize = dimg->mip_slice_size[dlvl] ? dimg->mip_slice_size[dlvl]
            : ((dimg->format == VK_FORMAT_D32_SFLOAT_S8_UINT) ? dimg->stencil_offset : dimg->size);
         uint64_t saved_iova = dimg->iova;
         uint32_t saved_pitch = dimg->pitch;
         uint32_t saved_w = dimg->width;
         uint32_t saved_h = dimg->height;
         uint32_t saved_size = dimg->size;
         dimg->pitch = lpitch;
         dimg->width = dw;
         dimg->height = dh;
         dimg->size = lsize;
         bool depth_buf_dirty = false;
         for (uint32_t r = 0; r < rectCount; r++) {
            int32_t rx = pRects[r].rect.offset.x;
            int32_t ry = pRects[r].rect.offset.y;
            int32_t rw = (int32_t)pRects[r].rect.extent.width;
            int32_t rh = (int32_t)pRects[r].rect.extent.height;
            if (rx < 0) { rw += rx; rx = 0; }
            if (ry < 0) { rh += ry; ry = 0; }
            if (rx + rw > (int32_t)dw) rw = (int32_t)dw - rx;
            if (ry + rh > (int32_t)dh) rh = (int32_t)dh - ry;
            if (rw <= 0 || rh <= 0)
               continue;
            uint32_t layers = mv_mask ? 32u : (pRects[r].layerCount ? pRects[r].layerCount : 1u);
            for (uint32_t l = 0; l < layers; l++) {
               if (mv_mask && !(mv_mask & (1u << l)))
                  continue;
               uint32_t al = dbase_layer + (mv_mask ? l : (pRects[r].baseArrayLayer + l));
               if (al >= dimg->array_layers)
                  break;
               uint64_t liova = saved_iova + dimg->mip_offset[dlvl] +
                                (uint64_t)al * dimg->layer_size;
               dimg->iova = liova;
               if (!dimg->depth_linear && zs_mask) {
                  bool need_3d_zs = ((uint32_t)rx & 15u) || ((uint32_t)ry & 3u) ||
                                    ((uint32_t)rw & 15u) || ((uint32_t)rh & 3u) ||
                                    (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT &&
                                     dimg->samples > 1u && zs_mask != 0x3u);
                  if (need_3d_zs &&
                      tu_a5xx_clear_zs_rect_3d(
                         cmd, dimg->format, dimg->samples, liova, lpitch, lsize,
                         (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh,
                         (zs_mask & 0x1u) != 0, (zs_mask & 0x2u) != 0,
                         ds->depth, ds->stencil)) {
                     depth_buf_dirty = true;
                     st->vtx_dirty = true;
                  } else {
                     if (al != dbase_layer || dlvl != 0 || depth_buf_dirty) {
                        unsigned dndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, liova, lpitch, lsize);
                        tu_a5xx_emit_dwords(&cmd->cs, tmp, dndw);
                        depth_buf_dirty = true;
                     }
                     unsigned mndw = tu_a5xx_hw_emit_msaa(tmp, dimg->samples);
                     tu_a5xx_emit_dwords(&cmd->cs, tmp, mndw);
                     unsigned zndw = tu_a5xx_hw_emit_clear_zs_rect(
                        tmp, (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh,
                        val, zs_mask, cmd->device->global_bo->iova);
                     tu_a5xx_emit_dwords(&cmd->cs, tmp, zndw);
                  }
               } else if (dimg->format == VK_FORMAT_D24_UNORM_S8_UINT && zs_mask && zs_mask != 0x3u) {
                  tu_a5xx_clear_d24s8_rect_masked(cmd, dimg,
                     (uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh, val, zs_mask);
               } else {
                  tu_a5xx_clear_image_rect_cpu_dw_cmd(cmd, &cmd->cs, dimg,
                     rx, ry, rw, rh, val);
               }
            }
         }
         dimg->iova = saved_iova;
         dimg->pitch = saved_pitch;
         dimg->width = saved_w;
         dimg->height = saved_h;
         dimg->size = saved_size;
         if (depth_buf_dirty) {
            uint64_t orig_iova = saved_iova + dimg->mip_offset[dlvl] +
                                 (uint64_t)dbase_layer * dimg->layer_size;
            unsigned dndw = tu_a5xx_hw_emit_depth_buf(tmp, dfmt, orig_iova, lpitch, lsize);
            tu_a5xx_emit_dwords(&cmd->cs, tmp, dndw);
            if (dimg->has_separate_stencil) {
               unsigned sndw = tu_a5xx_hw_emit_stencil_buf(
                  tmp,
                  dimg->stencil_iova + dimg->stencil_mip_offset[dlvl] +
                     (uint64_t)dbase_layer * dimg->stencil_layer_size,
                  dimg->stencil_mip_pitch[dlvl] ? dimg->stencil_mip_pitch[dlvl] : dimg->stencil_pitch,
                  dimg->stencil_layer_size ? dimg->stencil_layer_size : dimg->stencil_size);
               tu_a5xx_emit_dwords(&cmd->cs, tmp, sndw);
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

VKAPI_ATTR void VKAPI_CALL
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

VKAPI_ATTR void VKAPI_CALL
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
               if (img->format == VK_FORMAT_D24_UNORM_S8_UINT && (clr_d != clr_s)) {
                  if (img->samples > 1u) {
                     uint32_t stmp[128];
                     unsigned sndw = tu_a5xx_hw_emit_sysmem_prep(
                        stmp, cmd->device->physical_device->info->num_sp_cores,
                        mw, mh, 0, 0, 0, false);
                     tu_a5xx_emit_dwords(&cmd->cs, stmp, sndw);
                     sndw = tu_a5xx_hw_emit_color_rt0(stmp, 0xff, 0, false, 0, 0, 0);
                     tu_a5xx_emit_dwords(&cmd->cs, stmp, sndw);
                     tu_a5xx_clear_zs_rect_3d(
                        cmd, img->format, img->samples, dst, mp, msz,
                        0, 0, mw, mh, clr_d, clr_s,
                        pDepthStencil->depth, pDepthStencil->stencil);
                     sndw = tu_a5xx_hw_emit_sysmem_fini(stmp, cmd->device->global_bo->iova);
                     tu_a5xx_emit_dwords(&cmd->cs, stmp, sndw);
                     struct tu_a5xx_cmd_state *st =
                        tu_a5xx_get_cmd_state(commandBuffer, false);
                     if (st) {
                        st->gfx_dirty = true;
                        st->vtx_dirty = true;
                     }
                  } else {
                     uint32_t zs_mask = (clr_d ? 0x1u : 0u) | (clr_s ? 0x2u : 0u);
                     uint64_t saved_iova = img->iova;
                     uint32_t saved_pitch = img->pitch;
                     uint32_t saved_w = img->width;
                     uint32_t saved_h = img->height;
                     uint32_t saved_size = img->size;
                     img->iova = dst;
                     img->pitch = mp;
                     img->width = mw;
                     img->height = mh;
                     img->size = msz;
                     tu_a5xx_clear_d24s8_rect_masked(cmd, img, 0, 0, mw, mh, val, zs_mask);
                     img->iova = saved_iova;
                     img->pitch = saved_pitch;
                     img->width = saved_w;
                     img->height = saved_h;
                     img->size = saved_size;
                  }
               } else if (lvl == 0 && layers == img->array_layers && img->array_layers == 1 &&
                          img->format != VK_FORMAT_D32_SFLOAT_S8_UINT) {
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


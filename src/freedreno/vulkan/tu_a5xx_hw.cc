/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#include "tu_a5xx_hw.h"

#include "fd5_hw.h"
#include "common/freedreno_pm4.h"
#include "util/format/u_format.h"
#include "vk_format.h"

#include <string.h>

static inline void
emit_pkt4(uint32_t **out, uint32_t reg, uint32_t cnt)
{
   *(*out)++ = pm4_pkt4_hdr(reg, cnt);
}

static inline void
emit_pkt7(uint32_t **out, uint32_t opcode, uint32_t cnt)
{
   *(*out)++ = pm4_pkt7_hdr(opcode, cnt);
}

static inline uint32_t
f2u(float f)
{
   uint32_t u;
   memcpy(&u, &f, sizeof(u));
   return u;
}

extern "C" unsigned
tu_a5xx_hw_emit_preamble(uint32_t *out, uint32_t gpu_id,
                         uint32_t highest_bank_bit)
{
   uint32_t *p = out;
   uint32_t hbb = highest_bank_bit > 13 ? highest_bank_bit - 13 : 0;
   bool disable_rb_dp2_cg =
      (gpu_id == 505 || gpu_id == 506 || gpu_id == 508 ||
       gpu_id == 509 || gpu_id == 512);
   bool disable_lm_load_kill = (disable_rb_dp2_cg || gpu_id == 540);
   uint32_t sp_dbg_eco = (gpu_id == 510 || gpu_id == 530) ? 0x40000800u : 0x00000800u;

   emit_pkt4(&p, REG_A5XX_HLSQ_UPDATE_CNTL, 1);
   *p++ = 0xfffff;

   emit_pkt4(&p, REG_A5XX_PC_RESTART_INDEX, 1);
   *p++ = 0xffffffff;

   emit_pkt4(&p, REG_A5XX_PC_RASTER_CNTL, 1);
   *p++ = 0x00000012;

   emit_pkt4(&p, REG_A5XX_GRAS_SU_POINT_MINMAX, 2);
   *p++ = A5XX_GRAS_SU_POINT_MINMAX_MIN(1.0f) |
          A5XX_GRAS_SU_POINT_MINMAX_MAX(4092.0f);
   *p++ = A5XX_GRAS_SU_POINT_SIZE(0.5f);

   emit_pkt4(&p, REG_A5XX_GRAS_SU_CONSERVATIVE_RAS_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_GRAS_SC_SCREEN_SCISSOR_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_RB_MODE_CNTL, 1);
   *p++ = 0x00000040 | A5XX_RB_MODE_CNTL_HIGHESTBANKBIT(hbb);

   emit_pkt4(&p, REG_A5XX_RB_DBG_ECO_CNTL, 1);
   *p++ = 0x00100000 | (disable_rb_dp2_cg ? (1u << 9) : 0u);

   emit_pkt4(&p, REG_A5XX_VFD_MODE_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_PC_MODE_CNTL, 1);
   *p++ = 0x0000001f;

   emit_pkt4(&p, REG_A5XX_SP_MODE_CNTL, 1);
   *p++ = A5XX_SP_MODE_CNTL_SSBO_CONSTS_ENABLE |
          A5XX_SP_MODE_CNTL_CONSTANT_DEMOTION_ENABLE | 0x8;

   emit_pkt4(&p, REG_A5XX_SP_DBG_ECO_CNTL, 1);
   *p++ = sp_dbg_eco;

   if (gpu_id == 540) {
      emit_pkt4(&p, REG_A5XX_HLSQ_DBG_ECO_CNTL, 1);
      *p++ = 0x00000000;
   }

   emit_pkt4(&p, REG_A5XX_TPL1_MODE_CNTL, 1);
   /* Bit 4 (0x10): round float array layer coordinate to nearest int per Vulkan. */
   *p++ = 0x00000454 | A5XX_TPL1_MODE_CNTL_HIGHESTBANKBIT(hbb);

   emit_pkt4(&p, REG_A5XX_HLSQ_TIMEOUT_THRESHOLD_0, 2);
   *p++ = 0x00000080;
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_VPC_DBG_ECO_CNTL, 1);
   *p++ = A5XX_VPC_DBG_ECO_CNTL_ALLFLATOPTDIS |
          (disable_lm_load_kill ? (1u << 23) : 0u);

   emit_pkt4(&p, REG_A5XX_HLSQ_MODE_CNTL, 1);
   *p++ = A5XX_HLSQ_MODE_CNTL_SSBO_CONSTS_ENABLE;

   emit_pkt4(&p, REG_A5XX_VPC_MODE_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt7(&p, CP_SET_DRAW_STATE, 3);
   *p++ = CP_SET_DRAW_STATE__0_COUNT(0) |
          CP_SET_DRAW_STATE__0_DISABLE_ALL_GROUPS |
          CP_SET_DRAW_STATE__0_GROUP_ID(0);
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_SC_BIN_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_VPC_SO_OVERRIDE, 1);
   *p++ = A5XX_VPC_SO_OVERRIDE_SO_DISABLE;
   emit_pkt4(&p, REG_A5XX_PC_GS_PARAM, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_PC_HS_PARAM, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_TPL1_TP_FS_ROTATION_CNTL, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_GRAS_CL_ARRAY_SIZE, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_GRAS_SU_LAYERED, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_VPC_SO_BUF_CNTL, 1);
   *p++ = 0x00000000;
   for (unsigned i = 0; i < 4; i++) {
      emit_pkt4(&p, REG_A5XX_VPC_SO_BUFFER_BASE(i), 7);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
   }
   emit_pkt4(&p, REG_A5XX_VPC_SO_MAPPING_WPTR, 1);
   *p++ = A5XX_VPC_SO_MAPPING_WPTR_RESET;
   emit_pkt4(&p, REG_A5XX_PC_GS_LAYERED, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_SP_HS_CTRL_REG0, 1);
   *p++ = 0x00000000;
   emit_pkt4(&p, REG_A5XX_SP_GS_CTRL_REG0, 1);
   *p++ = 0x00000000;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_mem_write(uint32_t *out, uint64_t dst_addr,
                          uint32_t value, uint32_t count_dwords)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_MEM_WRITE, 2 + count_dwords);
   *p++ = (uint32_t)(dst_addr & 0xffffffffu);
   *p++ = (uint32_t)(dst_addr >> 32);
   for (uint32_t i = 0; i < count_dwords; i++)
      *p++ = value;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_wait_mem_eq(uint32_t *out, uint64_t iova, uint32_t ref)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_REG_MEM, 6);
   *p++ = CP_WAIT_REG_MEM_0_FUNCTION(WRITE_EQ) |
          CP_WAIT_REG_MEM_0_POLL(POLL_MEMORY);
   *p++ = (uint32_t)(iova & 0xffffffffu);
   *p++ = (uint32_t)(iova >> 32);
   *p++ = CP_WAIT_REG_MEM_3_REF(ref);
   *p++ = CP_WAIT_REG_MEM_4_MASK(~0u);
   *p++ = CP_WAIT_REG_MEM_5_DELAY_LOOP_CYCLES(20u);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_mem_write_pattern(uint32_t *out, uint64_t dst_addr,
                                  const uint32_t *pat, uint32_t pat_dwords,
                                  uint32_t repeat_count)
{
   uint32_t *p = out;
   uint32_t total = pat_dwords * repeat_count;
   emit_pkt7(&p, CP_MEM_WRITE, 2 + total);
   *p++ = (uint32_t)(dst_addr & 0xffffffffu);
   *p++ = (uint32_t)(dst_addr >> 32);
   for (uint32_t r = 0; r < repeat_count; r++)
      for (uint32_t k = 0; k < pat_dwords; k++)
         *p++ = pat[k];
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_mem_to_mem(uint32_t *out, uint64_t dst_addr,
                           uint64_t src_addr)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_MEM_TO_MEM, 5);
   *p++ = 0x00000000;
   *p++ = (uint32_t)(dst_addr & 0xffffffffu);
   *p++ = (uint32_t)(dst_addr >> 32);
   *p++ = (uint32_t)(src_addr & 0xffffffffu);
   *p++ = (uint32_t)(src_addr >> 32);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_wfi(uint32_t *out)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cond_write_lt(uint32_t *out, uint64_t poll_addr,
                              uint32_t ref, uint64_t write_addr,
                              uint32_t write_data)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_COND_WRITE5, 8);
   *p++ = CP_COND_WRITE5_0_FUNCTION(WRITE_LT) |
          CP_COND_WRITE5_0_POLL(POLL_MEMORY) |
          CP_COND_WRITE5_0_WRITE_MEMORY;
   *p++ = (uint32_t)(poll_addr & 0xffffffffu);
   *p++ = (uint32_t)(poll_addr >> 32);
   *p++ = ref;
   *p++ = 0xffffffffu;
   *p++ = (uint32_t)(write_addr & 0xffffffffu);
   *p++ = (uint32_t)(write_addr >> 32);
   *p++ = write_data;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_ccu_invalidate(uint32_t *out)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_COLOR;
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_DEPTH;
   emit_pkt4(&p, REG_A5XX_UCHE_CACHE_INVALIDATE_MIN, 5);
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000012;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cache_flush_ts(uint32_t *out, uint64_t ts_addr,
                               uint32_t ts_val)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CACHE_FLUSH_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = ts_val;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cs_program(uint32_t *out, const struct tu_a5xx_cs_prog *prog)
{
   uint32_t *p = out;
   enum a3xx_threadsize thrsz = prog->double_threadsize ? FOUR_QUADS : TWO_QUADS;
   uint32_t instrlen = prog->instrlen > 32 ? 0 : prog->instrlen;
   uint32_t constlen = prog->constlen / 4;

   emit_pkt4(&p, REG_A5XX_SP_SP_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_UCHE_CACHE_INVALIDATE_MIN, 5);
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000012;

   emit_pkt4(&p, REG_A5XX_HLSQ_CONTROL_0_REG, 1);
   *p++ = A5XX_HLSQ_CONTROL_0_REG_FSTHREADSIZE(TWO_QUADS) |
          A5XX_HLSQ_CONTROL_0_REG_CSTHREADSIZE(thrsz) |
          0x00000880;

   emit_pkt4(&p, REG_A5XX_SP_CS_CTRL_REG0, 1);
   *p++ = A5XX_SP_CS_CTRL_REG0_THREADSIZE(thrsz) |
          A5XX_SP_CS_CTRL_REG0_HALFREGFOOTPRINT(prog->max_half_reg + 1) |
          A5XX_SP_CS_CTRL_REG0_FULLREGFOOTPRINT(prog->max_reg + 1) |
          A5XX_SP_CS_CTRL_REG0_BRANCHSTACK(prog->branchstack) |
          (instrlen != 0 ? A5XX_SP_CS_CTRL_REG0_BUFFER : 0) |
          0x2;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_CONFIG, 1);
   *p++ = A5XX_HLSQ_CS_CONFIG_CONSTOBJECTOFFSET(0) |
          A5XX_HLSQ_CS_CONFIG_SHADEROBJOFFSET(0) |
          A5XX_HLSQ_CS_CONFIG_ENABLED;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_CNTL, 1);
   *p++ = A5XX_HLSQ_CS_CNTL_INSTRLEN(instrlen) |
          (prog->has_ssbo ? A5XX_HLSQ_CS_CNTL_SSBO_ENABLE : 0);

   emit_pkt4(&p, REG_A5XX_SP_CS_CONFIG, 1);
   *p++ = A5XX_SP_CS_CONFIG_CONSTOBJECTOFFSET(0) |
          A5XX_SP_CS_CONFIG_SHADEROBJOFFSET(0) |
          A5XX_SP_CS_CONFIG_ENABLED;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_CONSTLEN, 2);
   *p++ = constlen;
   *p++ = instrlen;

   emit_pkt4(&p, REG_A5XX_SP_CS_OBJ_START, 6);
   *p++ = (uint32_t)(prog->shader_iova & 0xffffffffu);
   *p++ = (uint32_t)(prog->shader_iova >> 32);
   *p++ = A5XX_SP_VS_PVT_MEM_PARAM_MEMSIZEPERITEM(prog->pvtmem_per_fiber) |
          A5XX_SP_VS_PVT_MEM_PARAM_HWSTACKOFFSET(prog->pvtmem_per_sp);
   *p++ = (uint32_t)(prog->pvtmem_iova & 0xffffffffu);
   *p++ = (uint32_t)(prog->pvtmem_iova >> 32);
   *p++ = A5XX_SP_VS_PVT_MEM_SIZE_TOTALPVTMEMSIZE(prog->pvtmem_per_sp);

   emit_pkt4(&p, REG_A5XX_HLSQ_UPDATE_CNTL, 1);
   *p++ = 0x1f00000;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_CNTL_0, 2);
   *p++ = A5XX_HLSQ_CS_CNTL_0_WGIDCONSTID(prog->wgid_regid) |
          A5XX_HLSQ_CS_CNTL_0_UNK0((63u << 2)) |
          A5XX_HLSQ_CS_CNTL_0_UNK1((63u << 2)) |
          A5XX_HLSQ_CS_CNTL_0_LOCALIDREGID(prog->localid_regid);
   *p++ = A5XX_HLSQ_CS_CNTL_1_WORKITEMRASTORDER(WORKITEMRASTORDER_LINEAR);

   if (instrlen > 0) {
      emit_pkt7(&p, CP_LOAD_STATE4, 3);
      *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
             CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
             CP_LOAD_STATE4_0_STATE_BLOCK(SB4_CS_SHADER) |
             CP_LOAD_STATE4_0_NUM_UNIT(instrlen);
      *p++ = (uint32_t)(prog->shader_iova & 0xffffffffu) |
             CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER);
      *p++ = (uint32_t)(prog->shader_iova >> 32);
   }

   emit_pkt4(&p, REG_A5XX_TPL1_CS_TEX_COUNT, 1);
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_ssbos(uint32_t *out, bool is_compute, unsigned count,
                      const uint64_t *addrs,
                      const uint32_t *sizes_bytes)
{
   if (count == 0)
      return 0;

   uint32_t *p = out;
   enum a4xx_state_block sb = is_compute ? SB4_CS_SSBO : SB4_SSBO;

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2 * count);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(count);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (unsigned i = 0; i < count; i++) {
      uint32_t sz_dw = (sizes_bytes[i] + 3u) / 4u;
      *p++ = A5XX_SSBO_1_0_WIDTH(sz_dw & 0xffffu);
      *p++ = A5XX_SSBO_1_1_HEIGHT(sz_dw >> 16);
   }

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2 * count);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(count);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_UBO) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (unsigned i = 0; i < count; i++) {
      *p++ = (uint32_t)(addrs[i] & 0xffffffffu);
      *p++ = (uint32_t)(addrs[i] >> 32);
   }

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cs_ssbos(uint32_t *out, unsigned count,
                         const uint64_t *addrs,
                         const uint32_t *sizes_bytes)
{
   return tu_a5xx_hw_emit_ssbos(out, true, count, addrs, sizes_bytes);
}

extern "C" unsigned
tu_a5xx_hw_emit_ubos(uint32_t *out, int stage, unsigned count,
                     const uint64_t *addrs, const uint32_t *sizes_bytes)
{
   if (count == 0)
      return 0;

   uint32_t *p = out;
   enum a4xx_state_block sb;
   uint32_t addr_dst_off, size_dst_off;
   if (stage == 2) {
      sb = SB4_CS_UBO;
      addr_dst_off = 0;
      size_dst_off = 0;
   } else if (stage == 1) {
      sb = SB4_UBO;
      addr_dst_off = 80;
      size_dst_off = 16;
   } else if (stage == 3) {
      sb = SB4_UBO;
      addr_dst_off = 60;
      size_dst_off = 12;
   } else if (stage == 4) {
      sb = SB4_UBO;
      addr_dst_off = 20;
      size_dst_off = 4;
   } else if (stage == 5) {
      sb = SB4_UBO;
      addr_dst_off = 40;
      size_dst_off = 8;
   } else {
      sb = SB4_UBO;
      addr_dst_off = 0;
      size_dst_off = 0;
   }

   /* Base addresses */
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2 * count);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(addr_dst_off) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(count);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_UBO) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (unsigned i = 0; i < count; i++) {
      *p++ = (uint32_t)(addrs[i] & 0xffffffffu);
      *p++ = (uint32_t)(addrs[i] >> 32);
   }

   /* Sizes in 16-bit vec4 counts, 4 UBOs per unit */
   unsigned size_units = (count + 3u) / 4u;
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2 * size_units);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(size_dst_off) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(size_units);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (unsigned i = 0; i < size_units * 2; i++) {
      uint32_t dw = 0;
      for (unsigned j = 0; j < 2; j++) {
         unsigned idx = i * 2 + j;
         if (idx < count && addrs[idx] != 0) {
            uint32_t vec4s = (sizes_bytes[idx] + 15u) / 16u;
            if (vec4s > 0xffffu) vec4s = 0xffffu;
            dw |= vec4s << (j * 16);
         }
      }
      *p++ = dw;
   }

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_const_bo(uint32_t *out, int stage,
                         uint32_t dst_vec4_off, uint32_t num_vec4,
                         uint64_t iova)
{
   uint32_t *p = out;
   enum a4xx_state_block sb = stage == 5 ? SB4_DS_SHADER
                            : stage == 4 ? SB4_HS_SHADER
                            : stage == 3 ? SB4_GS_SHADER
                            : stage == 2 ? SB4_CS_SHADER
                            : stage == 1 ? SB4_FS_SHADER
                            : SB4_VS_SHADER;
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_LOAD_STATE4, 3);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(dst_vec4_off) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(num_vec4);
   *p++ = (uint32_t)(iova & 0xffffffffu) |
          CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS);
   *p++ = (uint32_t)(iova >> 32);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cs_consts(uint32_t *out, uint32_t regid,
                          uint32_t sizedwords, const uint32_t *dwords)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + sizedwords);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(regid / 4) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(SB4_CS_SHADER) |
          CP_LOAD_STATE4_0_NUM_UNIT(sizedwords / 4);
   *p++ = CP_LOAD_STATE4_1_EXT_SRC_ADDR(0) |
          CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (uint32_t i = 0; i < sizedwords; i++)
      *p++ = dwords[i];
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cs_dispatch(uint32_t *out, const uint32_t local_size[3],
                            uint32_t x, uint32_t y, uint32_t z)
{
   uint32_t *p = out;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_NDRANGE_0, 7);
   *p++ = A5XX_HLSQ_CS_NDRANGE_0_KERNELDIM(3) |
          A5XX_HLSQ_CS_NDRANGE_0_LOCALSIZEX(local_size[0] - 1) |
          A5XX_HLSQ_CS_NDRANGE_0_LOCALSIZEY(local_size[1] - 1) |
          A5XX_HLSQ_CS_NDRANGE_0_LOCALSIZEZ(local_size[2] - 1);
   *p++ = A5XX_HLSQ_CS_NDRANGE_1_GLOBALSIZE_X(local_size[0] * x);
   *p++ = 0;
   *p++ = A5XX_HLSQ_CS_NDRANGE_3_GLOBALSIZE_Y(local_size[1] * y);
   *p++ = 0;
   *p++ = A5XX_HLSQ_CS_NDRANGE_5_GLOBALSIZE_Z(local_size[2] * z);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_KERNEL_GROUP_X, 3);
   *p++ = 1;
   *p++ = 1;
   *p++ = 1;

   emit_pkt7(&p, CP_EXEC_CS, 4);
   *p++ = 0x00000000;
   *p++ = CP_EXEC_CS_1_NGROUPS_X(x);
   *p++ = CP_EXEC_CS_2_NGROUPS_Y(y);
   *p++ = CP_EXEC_CS_3_NGROUPS_Z(z);

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cs_dispatch_indirect(uint32_t *out,
                                     const uint32_t local_size[3],
                                     uint64_t indirect_iova)
{
   uint32_t *p = out;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_NDRANGE_0, 7);
   *p++ = A5XX_HLSQ_CS_NDRANGE_0_KERNELDIM(3) |
          A5XX_HLSQ_CS_NDRANGE_0_LOCALSIZEX(local_size[0] - 1) |
          A5XX_HLSQ_CS_NDRANGE_0_LOCALSIZEY(local_size[1] - 1) |
          A5XX_HLSQ_CS_NDRANGE_0_LOCALSIZEZ(local_size[2] - 1);
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_KERNEL_GROUP_X, 3);
   *p++ = 1;
   *p++ = 1;
   *p++ = 1;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt7(&p, CP_EXEC_CS_INDIRECT, 4);
   *p++ = 0x00000000;
   *p++ = (uint32_t)(indirect_iova & 0xffffffffu);
   *p++ = (uint32_t)(indirect_iova >> 32);
   *p++ = A5XX_CP_EXEC_CS_INDIRECT_3_LOCALSIZEX(local_size[0] - 1) |
          A5XX_CP_EXEC_CS_INDIRECT_3_LOCALSIZEY(local_size[1] - 1) |
          A5XX_CP_EXEC_CS_INDIRECT_3_LOCALSIZEZ(local_size[2] - 1);

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   return (unsigned)(p - out);
}

struct tu_a5xx_fmt_info {
   enum a5xx_color_fmt rb;
   enum a3xx_color_swap rb_swap;
   enum a5xx_depth_format depth;
   enum a5xx_tex_fmt tex;
   enum a3xx_color_swap tex_swap;
   uint32_t tex_swiz;
   enum a5xx_vtx_fmt vtx;
   enum a3xx_color_swap vtx_swap;
   bool has_rb : 1;
   bool has_tex : 1;
   bool has_vtx : 1;
};

#define A5_SWIZ(x, y, z, w)                                                    \
   (A5XX_TEX_CONST_0_SWIZ_X(A5XX_TEX_##x) |                                    \
    A5XX_TEX_CONST_0_SWIZ_Y(A5XX_TEX_##y) |                                    \
    A5XX_TEX_CONST_0_SWIZ_Z(A5XX_TEX_##z) |                                    \
    A5XX_TEX_CONST_0_SWIZ_W(A5XX_TEX_##w))

#define SWIZ_XYZW A5_SWIZ(X, Y, Z, W)
#define SWIZ_X001 A5_SWIZ(X, ZERO, ZERO, ONE)
#define SWIZ_XY01 A5_SWIZ(X, Y, ZERO, ONE)
#define SWIZ_ZYXW A5_SWIZ(Z, Y, X, W)
#define SWIZ_XYZ1 A5_SWIZ(X, Y, Z, ONE)
#define SWIZ_WZYX A5_SWIZ(W, Z, Y, X)
#define SWIZ_YZWX A5_SWIZ(Y, Z, W, X)
#define SWIZ_ZYX1 A5_SWIZ(Z, Y, X, ONE)

static bool
tu_a5xx_lookup_fmt(enum pipe_format pfmt, struct tu_a5xx_fmt_info *out)
{
   switch (pfmt) {
#define FMT(pipe, rb_f, rb_sw, dep_f, tex_f, tex_sw, tswiz, vtx_f, vtx_sw, hr, ht, hv) \
   case PIPE_FORMAT_##pipe:                                                     \
      *out = {rb_f, rb_sw, dep_f, tex_f, tex_sw, tswiz, vtx_f, vtx_sw, hr, ht, hv};    \
      return true;
   FMT(A1B5G5R5_UNORM, RB5_R5G5B5A1_UNORM, XYZW, DEPTH5_NONE, TFMT5_1_5_5_5_UNORM, WZYX, SWIZ_ZYXW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(A1R5G5B5_UNORM, RB5_R5G5B5A1_UNORM, ZYXW, DEPTH5_NONE, TFMT5_1_5_5_5_UNORM, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(A4B4G4R4_UNORM, RB5_R4G4B4A4_UNORM, XYZW, DEPTH5_NONE, TFMT5_4_4_4_4_UNORM, WZYX, SWIZ_WZYX, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(A4R4G4B4_UNORM, RB5_R4G4B4A4_UNORM, ZYXW, DEPTH5_NONE, TFMT5_4_4_4_4_UNORM, WZYX, SWIZ_YZWX, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(ASTC_10x10, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x10, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x10_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x10, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x5, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x5_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x6, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x6, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x6_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x6, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x8, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x8, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_10x8_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_10x8, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_12x10, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_12x10, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_12x10_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_12x10, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_12x12, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_12x12, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_12x12_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_12x12, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_4x4, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_4x4, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_4x4_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_4x4, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_5x4, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_5x4, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_5x4_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_5x4, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_5x5, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_5x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_5x5_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_5x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_6x5, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_6x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_6x5_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_6x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_6x6, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_6x6, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_6x6_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_6x6, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_8x5, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_8x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_8x5_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_8x5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_8x6, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_8x6, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_8x6_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_8x6, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_8x8, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_8x8, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ASTC_8x8_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ASTC_8x8, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(B10G10R10A2_SINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_SINT, WXYZ, 0, 0, 1)
   FMT(B10G10R10A2_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_SNORM, WXYZ, 0, 0, 1)
   FMT(B10G10R10A2_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_SINT, WXYZ, 0, 0, 1)
   FMT(B10G10R10A2_UINT, RB5_R10G10B10A2_UINT, WXYZ, DEPTH5_NONE, TFMT5_10_10_10_2_UINT, WZYX, SWIZ_ZYXW, VFMT5_10_10_10_2_UINT, WXYZ, 1, 1, 1)
   FMT(B10G10R10A2_UNORM, RB5_R10G10B10A2_UNORM, WXYZ, DEPTH5_NONE, TFMT5_10_10_10_2_UNORM, WZYX, SWIZ_ZYXW, VFMT5_10_10_10_2_UNORM, WXYZ, 1, 1, 1)
   FMT(B10G10R10A2_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_UINT, WXYZ, 0, 0, 1)
   FMT(B4G4R4A4_UNORM, RB5_R4G4B4A4_UNORM, WXYZ, DEPTH5_NONE, TFMT5_4_4_4_4_UNORM, WZYX, SWIZ_ZYXW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(B5G5R5A1_UNORM, RB5_R5G5B5A1_UNORM, WXYZ, DEPTH5_NONE, TFMT5_5_5_5_1_UNORM, WZYX, SWIZ_ZYXW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(B5G6R5_UNORM, RB5_R5G6B5_UNORM, WXYZ, DEPTH5_NONE, TFMT5_5_6_5_UNORM, WZYX, SWIZ_ZYX1, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(B8G8R8A8_SINT, RB5_R8G8B8A8_SINT, WXYZ, DEPTH5_NONE, TFMT5_8_8_8_8_SINT, WXYZ, SWIZ_ZYXW, VFMT5_8_8_8_8_SINT, WXYZ, 1, 1, 1)
   FMT(B8G8R8A8_SNORM, RB5_R8G8B8A8_SNORM, WXYZ, DEPTH5_NONE, TFMT5_8_8_8_8_SNORM, WXYZ, SWIZ_ZYXW, VFMT5_8_8_8_8_SNORM, WXYZ, 1, 1, 1)
   FMT(B8G8R8A8_SRGB, RB5_R8G8B8A8_UNORM, WXYZ, DEPTH5_NONE, TFMT5_8_8_8_8_UNORM, WXYZ, SWIZ_ZYXW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(B8G8R8A8_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_SINT, WXYZ, 0, 0, 1)
   FMT(B8G8R8A8_UINT, RB5_R8G8B8A8_UINT, WXYZ, DEPTH5_NONE, TFMT5_8_8_8_8_UINT, WXYZ, SWIZ_ZYXW, VFMT5_8_8_8_8_UINT, WXYZ, 1, 1, 1)
   FMT(B8G8R8A8_UNORM, RB5_R8G8B8A8_UNORM, WXYZ, DEPTH5_NONE, TFMT5_8_8_8_8_UNORM, WXYZ, SWIZ_ZYXW, VFMT5_8_8_8_8_UNORM, WXYZ, 1, 1, 1)
   FMT(B8G8R8A8_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_UINT, WXYZ, 0, 0, 1)
   FMT(B8G8R8_SINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_SINT, WXYZ, 0, 0, 1)
   FMT(B8G8R8_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_SNORM, WXYZ, 0, 0, 1)
   FMT(B8G8R8_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_SINT, WXYZ, 0, 0, 1)
   FMT(B8G8R8_UINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_UINT, WXYZ, 0, 0, 1)
   FMT(B8G8R8_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_UNORM, WXYZ, 0, 0, 1)
   FMT(B8G8R8_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_UINT, WXYZ, 0, 0, 1)
   FMT(BPTC_RGBA_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_BPTC, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(BPTC_RGB_FLOAT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_BPTC_FLOAT, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(BPTC_RGB_UFLOAT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_BPTC_UFLOAT, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(BPTC_SRGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_BPTC, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT1_RGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT1, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT1_RGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT1, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT1_SRGB, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT1, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT1_SRGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT1, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT3_RGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT3, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT3_SRGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT3, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT5_RGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(DXT5_SRGBA, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_DXT5, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_R11_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_R11_SNORM, WZYX, SWIZ_X001, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_R11_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_R11_UNORM, WZYX, SWIZ_X001, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_RG11_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RG11_SNORM, WZYX, SWIZ_XY01, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_RG11_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RG11_UNORM, WZYX, SWIZ_XY01, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_RGB8, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RGB8, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_RGB8A1, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RGB8A1, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_RGBA8, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RGBA8, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_SRGB8, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RGB8, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_SRGB8A1, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RGB8A1, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(ETC2_SRGBA8, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_ETC2_RGBA8, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(R10G10B10A2_SINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_SINT, WZYX, 0, 0, 1)
   FMT(R10G10B10A2_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_SNORM, WZYX, 0, 0, 1)
   FMT(R10G10B10A2_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_SINT, WZYX, 0, 0, 1)
   FMT(R10G10B10A2_UINT, RB5_R10G10B10A2_UINT, WZYX, DEPTH5_NONE, TFMT5_10_10_10_2_UINT, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_UINT, WZYX, 1, 1, 1)
   FMT(R10G10B10A2_UNORM, RB5_R10G10B10A2_UNORM, WZYX, DEPTH5_NONE, TFMT5_10_10_10_2_UNORM, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_UNORM, WZYX, 1, 1, 1)
   FMT(R10G10B10A2_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_10_10_10_2_UINT, WZYX, 0, 0, 1)
   FMT(R11G11B10_FLOAT, RB5_R11G11B10_FLOAT, WZYX, DEPTH5_NONE, TFMT5_11_11_10_FLOAT, WZYX, SWIZ_XYZ1, VFMT5_11_11_10_FLOAT, WZYX, 1, 1, 1)
   FMT(R16G16B16A16_FLOAT, RB5_R16G16B16A16_FLOAT, WZYX, DEPTH5_NONE, TFMT5_16_16_16_16_FLOAT, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_FLOAT, WZYX, 1, 1, 1)
   FMT(R16G16B16A16_SINT, RB5_R16G16B16A16_SINT, WZYX, DEPTH5_NONE, TFMT5_16_16_16_16_SINT, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_SINT, WZYX, 1, 1, 1)
   FMT(R16G16B16A16_SNORM, RB5_R16G16B16A16_SNORM, WZYX, DEPTH5_NONE, TFMT5_16_16_16_16_SNORM, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_SNORM, WZYX, 1, 1, 1)
   FMT(R16G16B16A16_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_SINT, WZYX, 0, 0, 1)
   FMT(R16G16B16A16_UINT, RB5_R16G16B16A16_UINT, WZYX, DEPTH5_NONE, TFMT5_16_16_16_16_UINT, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_UINT, WZYX, 1, 1, 1)
   FMT(R16G16B16A16_UNORM, RB5_R16G16B16A16_UNORM, WZYX, DEPTH5_NONE, TFMT5_16_16_16_16_UNORM, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_UNORM, WZYX, 1, 1, 1)
   FMT(R16G16B16A16_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_16_UINT, WZYX, 0, 0, 1)
   FMT(R16G16B16_FLOAT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_FLOAT, WZYX, 0, 0, 1)
   FMT(R16G16B16_SINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_SINT, WZYX, 0, 0, 1)
   FMT(R16G16B16_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_SNORM, WZYX, 0, 0, 1)
   FMT(R16G16B16_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_SINT, WZYX, 0, 0, 1)
   FMT(R16G16B16_UINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_UINT, WZYX, 0, 0, 1)
   FMT(R16G16B16_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_UNORM, WZYX, 0, 0, 1)
   FMT(R16G16B16_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_16_UINT, WZYX, 0, 0, 1)
   FMT(R16G16_FLOAT, RB5_R16G16_FLOAT, WZYX, DEPTH5_NONE, TFMT5_16_16_FLOAT, WZYX, SWIZ_XY01, VFMT5_16_16_FLOAT, WZYX, 1, 1, 1)
   FMT(R16G16_SINT, RB5_R16G16_SINT, WZYX, DEPTH5_NONE, TFMT5_16_16_SINT, WZYX, SWIZ_XY01, VFMT5_16_16_SINT, WZYX, 1, 1, 1)
   FMT(R16G16_SNORM, RB5_R16G16_SNORM, WZYX, DEPTH5_NONE, TFMT5_16_16_SNORM, WZYX, SWIZ_XY01, VFMT5_16_16_SNORM, WZYX, 1, 1, 1)
   FMT(R16G16_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_SINT, WZYX, 0, 0, 1)
   FMT(R16G16_UINT, RB5_R16G16_UINT, WZYX, DEPTH5_NONE, TFMT5_16_16_UINT, WZYX, SWIZ_XY01, VFMT5_16_16_UINT, WZYX, 1, 1, 1)
   FMT(R16G16_UNORM, RB5_R16G16_UNORM, WZYX, DEPTH5_NONE, TFMT5_16_16_UNORM, WZYX, SWIZ_XY01, VFMT5_16_16_UNORM, WZYX, 1, 1, 1)
   FMT(R16G16_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_16_UINT, WZYX, 0, 0, 1)
   FMT(R16_FLOAT, RB5_R16_FLOAT, WZYX, DEPTH5_NONE, TFMT5_16_FLOAT, WZYX, SWIZ_X001, VFMT5_16_FLOAT, WZYX, 1, 1, 1)
   FMT(R16_SINT, RB5_R16_SINT, WZYX, DEPTH5_NONE, TFMT5_16_SINT, WZYX, SWIZ_X001, VFMT5_16_SINT, WZYX, 1, 1, 1)
   FMT(R16_SNORM, RB5_R16_SNORM, WZYX, DEPTH5_NONE, TFMT5_16_SNORM, WZYX, SWIZ_X001, VFMT5_16_SNORM, WZYX, 1, 1, 1)
   FMT(R16_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_SINT, WZYX, 0, 0, 1)
   FMT(R16_UINT, RB5_R16_UINT, WZYX, DEPTH5_NONE, TFMT5_16_UINT, WZYX, SWIZ_X001, VFMT5_16_UINT, WZYX, 1, 1, 1)
   FMT(R16_UNORM, RB5_R16_UNORM, WZYX, DEPTH5_NONE, TFMT5_16_UNORM, WZYX, SWIZ_X001, VFMT5_16_UNORM, WZYX, 1, 1, 1)
   FMT(R16_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_16_UINT, WZYX, 0, 0, 1)
   FMT(R32G32B32A32_FLOAT, RB5_R32G32B32A32_FLOAT, WZYX, DEPTH5_NONE, TFMT5_32_32_32_32_FLOAT, WZYX, SWIZ_XYZW, VFMT5_32_32_32_32_FLOAT, WZYX, 1, 1, 1)
   FMT(R32G32B32A32_SINT, RB5_R32G32B32A32_SINT, WZYX, DEPTH5_NONE, TFMT5_32_32_32_32_SINT, WZYX, SWIZ_XYZW, VFMT5_32_32_32_32_SINT, WZYX, 1, 1, 1)
   FMT(R32G32B32A32_UINT, RB5_R32G32B32A32_UINT, WZYX, DEPTH5_NONE, TFMT5_32_32_32_32_UINT, WZYX, SWIZ_XYZW, VFMT5_32_32_32_32_UINT, WZYX, 1, 1, 1)
   FMT(R32G32B32_FLOAT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_32_32_32_FLOAT, WZYX, 0, 0, 1)
   FMT(R32G32B32_SINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_32_32_32_SINT, WZYX, 0, 0, 1)
   FMT(R32G32B32_UINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_32_32_32_UINT, WZYX, 0, 0, 1)
   FMT(R32G32_FLOAT, RB5_R32G32_FLOAT, WZYX, DEPTH5_NONE, TFMT5_32_32_FLOAT, WZYX, SWIZ_XY01, VFMT5_32_32_FLOAT, WZYX, 1, 1, 1)
   FMT(R32G32_SINT, RB5_R32G32_SINT, WZYX, DEPTH5_NONE, TFMT5_32_32_SINT, WZYX, SWIZ_XY01, VFMT5_32_32_SINT, WZYX, 1, 1, 1)
   FMT(R32G32_UINT, RB5_R32G32_UINT, WZYX, DEPTH5_NONE, TFMT5_32_32_UINT, WZYX, SWIZ_XY01, VFMT5_32_32_UINT, WZYX, 1, 1, 1)
   FMT(R32_FLOAT, RB5_R32_FLOAT, WZYX, DEPTH5_NONE, TFMT5_32_FLOAT, WZYX, SWIZ_X001, VFMT5_32_FLOAT, WZYX, 1, 1, 1)
   FMT(R32_SINT, RB5_R32_SINT, WZYX, DEPTH5_NONE, TFMT5_32_SINT, WZYX, SWIZ_X001, VFMT5_32_SINT, WZYX, 1, 1, 1)
   FMT(R32_UINT, RB5_R32_UINT, WZYX, DEPTH5_NONE, TFMT5_32_UINT, WZYX, SWIZ_X001, VFMT5_32_UINT, WZYX, 1, 1, 1)
   FMT(R4G4B4A4_UNORM, RB5_R4G4B4A4_UNORM, WZYX, DEPTH5_NONE, TFMT5_4_4_4_4_UNORM, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(R5G6B5_UNORM, RB5_R5G6B5_UNORM, WZYX, DEPTH5_NONE, TFMT5_5_6_5_UNORM, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(R8G8B8A8_SINT, RB5_R8G8B8A8_SINT, WZYX, DEPTH5_NONE, TFMT5_8_8_8_8_SINT, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_SINT, WZYX, 1, 1, 1)
   FMT(R8G8B8A8_SNORM, RB5_R8G8B8A8_SNORM, WZYX, DEPTH5_NONE, TFMT5_8_8_8_8_SNORM, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_SNORM, WZYX, 1, 1, 1)
   FMT(R8G8B8A8_SRGB, RB5_R8G8B8A8_UNORM, WZYX, DEPTH5_NONE, TFMT5_8_8_8_8_UNORM, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(R8G8B8A8_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_SINT, WZYX, 0, 0, 1)
   FMT(R8G8B8A8_UINT, RB5_R8G8B8A8_UINT, WZYX, DEPTH5_NONE, TFMT5_8_8_8_8_UINT, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_UINT, WZYX, 1, 1, 1)
   FMT(R8G8B8A8_UNORM, RB5_R8G8B8A8_UNORM, WZYX, DEPTH5_NONE, TFMT5_8_8_8_8_UNORM, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_UNORM, WZYX, 1, 1, 1)
   FMT(R8G8B8A8_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_8_UINT, WZYX, 0, 0, 1)
   FMT(R8G8B8_SINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_SINT, WZYX, 0, 0, 1)
   FMT(R8G8B8_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_SNORM, WZYX, 0, 0, 1)
   FMT(R8G8B8_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_SINT, WZYX, 0, 0, 1)
   FMT(R8G8B8_UINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_UINT, WZYX, 0, 0, 1)
   FMT(R8G8B8_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_UNORM, WZYX, 0, 0, 1)
   FMT(R8G8B8_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_8_UINT, WZYX, 0, 0, 1)
   FMT(R8G8_SINT, RB5_R8G8_SINT, WZYX, DEPTH5_NONE, TFMT5_8_8_SINT, WZYX, SWIZ_XY01, VFMT5_8_8_SINT, WZYX, 1, 1, 1)
   FMT(R8G8_SNORM, RB5_R8G8_SNORM, WZYX, DEPTH5_NONE, TFMT5_8_8_SNORM, WZYX, SWIZ_XY01, VFMT5_8_8_SNORM, WZYX, 1, 1, 1)
   FMT(R8G8_SRGB, RB5_R8G8_UNORM, WZYX, DEPTH5_NONE, TFMT5_8_8_UNORM, WZYX, SWIZ_XY01, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(R8G8_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_SINT, WZYX, 0, 0, 1)
   FMT(R8G8_UINT, RB5_R8G8_UINT, WZYX, DEPTH5_NONE, TFMT5_8_8_UINT, WZYX, SWIZ_XY01, VFMT5_8_8_UINT, WZYX, 1, 1, 1)
   FMT(R8G8_UNORM, RB5_R8G8_UNORM, WZYX, DEPTH5_NONE, TFMT5_8_8_UNORM, WZYX, SWIZ_XY01, VFMT5_8_8_UNORM, WZYX, 1, 1, 1)
   FMT(R8G8_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_8_UINT, WZYX, 0, 0, 1)
   FMT(R8_SINT, RB5_R8_SINT, WZYX, DEPTH5_NONE, TFMT5_8_SINT, WZYX, SWIZ_X001, VFMT5_8_SINT, WZYX, 1, 1, 1)
   FMT(R8_SNORM, RB5_R8_SNORM, WZYX, DEPTH5_NONE, TFMT5_8_SNORM, WZYX, SWIZ_X001, VFMT5_8_SNORM, WZYX, 1, 1, 1)
   FMT(R8_SRGB, RB5_R8_UNORM, WZYX, DEPTH5_NONE, TFMT5_8_UNORM, WZYX, SWIZ_X001, VFMT5_NONE, WZYX, 1, 1, 0)
   FMT(R8_SSCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_SINT, WZYX, 0, 0, 1)
   FMT(R8_UINT, RB5_R8_UINT, WZYX, DEPTH5_NONE, TFMT5_8_UINT, WZYX, SWIZ_X001, VFMT5_8_UINT, WZYX, 1, 1, 1)
   FMT(R8_UNORM, RB5_R8_UNORM, WZYX, DEPTH5_NONE, TFMT5_8_UNORM, WZYX, SWIZ_X001, VFMT5_8_UNORM, WZYX, 1, 1, 1)
   FMT(R8_USCALED, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_8_UINT, WZYX, 0, 0, 1)
   FMT(R9G9B9E5_FLOAT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_9_9_9_E5_FLOAT, WZYX, SWIZ_XYZ1, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(RGTC1_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_RGTC1_SNORM, WZYX, SWIZ_X001, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(RGTC1_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_RGTC1_UNORM, WZYX, SWIZ_X001, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(RGTC2_SNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_RGTC2_SNORM, WZYX, SWIZ_XY01, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(RGTC2_UNORM, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_RGTC2_UNORM, WZYX, SWIZ_XY01, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(S8_UINT, RB5_NONE, WZYX, DEPTH5_NONE, TFMT5_8_UINT, WZYX, SWIZ_X001, VFMT5_NONE, WZYX, 0, 1, 0)
   FMT(Z16_UNORM, RB5_NONE, WZYX, DEPTH5_16, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 0, 0)
   FMT(Z24X8_UNORM, RB5_NONE, WZYX, DEPTH5_24_8, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 0, 0)
   FMT(Z24_UNORM_S8_UINT, RB5_NONE, WZYX, DEPTH5_24_8, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 0, 0)
   FMT(Z32_FLOAT, RB5_NONE, WZYX, DEPTH5_32, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 0, 0)
   FMT(Z32_FLOAT_S8X24_UINT, RB5_NONE, WZYX, DEPTH5_32, TFMT5_NONE, WZYX, SWIZ_XYZW, VFMT5_NONE, WZYX, 0, 0, 0)
#undef FMT
   default:
      return false;
   }
}

extern "C" bool
tu_a5xx_hw_vk_to_rb_fmt(uint32_t vk_format, uint32_t *out_fmt,
                        uint32_t *out_swap)
{
   struct tu_a5xx_fmt_info info;
   *out_swap = WZYX;
   if (tu_a5xx_lookup_fmt(vk_format_to_pipe_format((VkFormat)vk_format), &info) &&
       info.has_rb) {
      *out_fmt = info.rb;
      *out_swap = info.rb_swap;
      return true;
   }
   *out_fmt = RB5_R8G8B8A8_UNORM;
   return false;
}

extern "C" uint32_t
tu_a5xx_hw_vk_to_depth_fmt(uint32_t vk_format)
{
   struct tu_a5xx_fmt_info info;
   if (tu_a5xx_lookup_fmt(vk_format_to_pipe_format((VkFormat)vk_format), &info))
      return info.depth;
   return DEPTH5_NONE;
}

static uint32_t
a5xx_sp_fs_mrt_reg(uint32_t rb_fmt, bool srgb)
{
   uint32_t reg = A5XX_SP_FS_MRT_REG_COLOR_FORMAT((enum a5xx_color_fmt)rb_fmt);
   if (srgb)
      reg |= A5XX_SP_FS_MRT_REG_COLOR_SRGB;
   switch ((enum a5xx_color_fmt)rb_fmt) {
   case RB5_R8_UINT:
   case RB5_R8G8_UINT:
   case RB5_R8G8B8A8_UINT:
   case RB5_R10G10B10A2_UINT:
   case RB5_R16_UINT:
   case RB5_R16G16_UINT:
   case RB5_R16G16B16A16_UINT:
   case RB5_R32_UINT:
   case RB5_R32G32_UINT:
   case RB5_R32G32B32A32_UINT:
      reg |= A5XX_SP_FS_MRT_REG_COLOR_UINT;
      break;
   case RB5_R8_SINT:
   case RB5_R8G8_SINT:
   case RB5_R8G8B8A8_SINT:
   case RB5_R16_SINT:
   case RB5_R16G16_SINT:
   case RB5_R16G16B16A16_SINT:
   case RB5_R32_SINT:
   case RB5_R32G32_SINT:
   case RB5_R32G32B32A32_SINT:
      reg |= A5XX_SP_FS_MRT_REG_COLOR_SINT;
      break;
   default:
      break;
   }
   return reg;
}

extern "C" unsigned
tu_a5xx_hw_emit_color_rt0(uint32_t *out, uint32_t rb_fmt,
                          uint32_t swap, bool srgb, uint64_t color_iova,
                          uint32_t color_pitch, uint32_t color_size)
{
   uint32_t *p = out;
   if (rb_fmt == RB5_NONE) {
      emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(0), 5);
      *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT(RB5_R8G8B8A8_UNORM) |
             A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_LINEAR) |
             A5XX_RB_MRT_BUF_INFO_COLOR_SWAP(WZYX);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
      emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(0), 1);
      *p++ = A5XX_SP_FS_MRT_REG_COLOR_FORMAT(RB5_R8G8B8A8_UNORM);
      emit_pkt4(&p, REG_A5XX_RB_MRT_CONTROL(0), 1);
      *p++ = 0;
      emit_pkt4(&p, REG_A5XX_RB_FS_OUTPUT_CNTL, 1);
      *p++ = A5XX_RB_FS_OUTPUT_CNTL_MRT(0);
      emit_pkt4(&p, REG_A5XX_RB_RENDER_COMPONENTS, 1);
      *p++ = 0;
      emit_pkt4(&p, REG_A5XX_SP_FS_OUTPUT_CNTL, 1);
      *p++ = A5XX_SP_FS_OUTPUT_CNTL_MRT(0) |
             A5XX_SP_FS_OUTPUT_CNTL_DEPTH_REGID((63u << 2)) |
             A5XX_SP_FS_OUTPUT_CNTL_SAMPLEMASK_REGID((63u << 2));
   } else {
      emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(0), 5);
      *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT((enum a5xx_color_fmt)rb_fmt) |
             A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_LINEAR) |
             A5XX_RB_MRT_BUF_INFO_COLOR_SWAP((enum a3xx_color_swap)swap) |
             (srgb ? A5XX_RB_MRT_BUF_INFO_COLOR_SRGB : 0);
      *p++ = A5XX_RB_MRT_PITCH(color_pitch);
      *p++ = A5XX_RB_MRT_ARRAY_PITCH(color_size);
      *p++ = (uint32_t)(color_iova & 0xffffffffu);
      *p++ = (uint32_t)(color_iova >> 32);
      emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(0), 1);
      *p++ = a5xx_sp_fs_mrt_reg(rb_fmt, srgb);
   }
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_mrt_slot(uint32_t *out, uint32_t idx, uint32_t rb_fmt,
                         uint32_t swap, bool srgb, uint64_t color_iova,
                         uint32_t color_pitch, uint32_t color_size)
{
   uint32_t *p = out;
   if (rb_fmt == RB5_NONE) {
      emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(idx), 5);
      *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT(RB5_R8G8B8A8_UNORM) |
             A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_LINEAR) |
             A5XX_RB_MRT_BUF_INFO_COLOR_SWAP(WZYX);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
      emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(idx), 1);
      *p++ = A5XX_SP_FS_MRT_REG_COLOR_FORMAT(RB5_R8G8B8A8_UNORM);
      emit_pkt4(&p, REG_A5XX_RB_MRT_FLAG_BUFFER(idx), 4);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
      emit_pkt4(&p, REG_A5XX_RB_MRT_CONTROL(idx), 1);
      *p++ = 0;
      return (unsigned)(p - out);
   }
   emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(idx), 5);
   *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT((enum a5xx_color_fmt)rb_fmt) |
          A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_LINEAR) |
          A5XX_RB_MRT_BUF_INFO_COLOR_SWAP((enum a3xx_color_swap)swap) |
          (srgb ? A5XX_RB_MRT_BUF_INFO_COLOR_SRGB : 0);
   *p++ = A5XX_RB_MRT_PITCH(color_pitch);
   *p++ = A5XX_RB_MRT_ARRAY_PITCH(color_size);
   *p++ = (uint32_t)(color_iova & 0xffffffffu);
   *p++ = (uint32_t)(color_iova >> 32);

   emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(idx), 1);
   *p++ = a5xx_sp_fs_mrt_reg(rb_fmt, srgb);

   emit_pkt4(&p, REG_A5XX_RB_MRT_FLAG_BUFFER(idx), 4);
   *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_MRT_CONTROL(idx), 1);
   *p++ = A5XX_RB_MRT_CONTROL_COMPONENT_ENABLE(0xf) |
          A5XX_RB_MRT_CONTROL_ROP_CODE(ROP_COPY);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_mrt_count(uint32_t *out, uint32_t count)
{
   uint32_t *p = out;
   uint32_t rcomp = 0;
   for (uint32_t i = 0; i < count && i < 8u; i++)
      rcomp |= (0xfu << (i * 4u));
   emit_pkt4(&p, REG_A5XX_RB_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_RB_FS_OUTPUT_CNTL_MRT(count);

   emit_pkt4(&p, REG_A5XX_RB_RENDER_COMPONENTS, 1);
   *p++ = rcomp;

   emit_pkt4(&p, REG_A5XX_SP_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_SP_FS_OUTPUT_CNTL_MRT(count) |
          A5XX_SP_FS_OUTPUT_CNTL_DEPTH_REGID((63u << 2)) |
          A5XX_SP_FS_OUTPUT_CNTL_SAMPLEMASK_REGID((63u << 2));
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_depth_buf(uint32_t *out, uint32_t depth_fmt,
                          uint64_t depth_iova, uint32_t depth_pitch,
                          uint32_t depth_size)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_RB_DEPTH_BUFFER_INFO, 5);
   *p++ = A5XX_RB_DEPTH_BUFFER_INFO_DEPTH_FORMAT((enum a5xx_depth_format)depth_fmt);
   if (depth_fmt == DEPTH5_NONE) {
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
   } else {
      *p++ = (uint32_t)(depth_iova & 0xffffffffu);
      *p++ = (uint32_t)(depth_iova >> 32);
      *p++ = A5XX_RB_DEPTH_BUFFER_PITCH(depth_pitch);
      *p++ = A5XX_RB_DEPTH_BUFFER_ARRAY_PITCH(depth_size);
   }
   emit_pkt4(&p, REG_A5XX_GRAS_SU_DEPTH_BUFFER_INFO, 1);
   *p++ = A5XX_GRAS_SU_DEPTH_BUFFER_INFO_DEPTH_FORMAT((enum a5xx_depth_format)depth_fmt);
   emit_pkt4(&p, REG_A5XX_RB_DEPTH_FLAG_BUFFER_BASE, 3);
   *p++ = 0; *p++ = 0; *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_STENCIL_INFO, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_GRAS_LRZ_BUFFER_BASE, 3);
   *p++ = 0; *p++ = 0; *p++ = 0;
   emit_pkt4(&p, REG_A5XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE, 2);
   *p++ = 0; *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_STENCIL_INFO, 1);
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_stencil_buf(uint32_t *out, uint64_t stencil_iova,
                            uint32_t stencil_pitch, uint32_t stencil_size)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_RB_STENCIL_INFO, 5);
   *p++ = A5XX_RB_STENCIL_INFO_SEPARATE_STENCIL;
   *p++ = (uint32_t)(stencil_iova & 0xffffffffu);
   *p++ = (uint32_t)(stencil_iova >> 32);
   *p++ = A5XX_RB_STENCIL_PITCH(stencil_pitch);
   *p++ = A5XX_RB_STENCIL_ARRAY_PITCH(stencil_size);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_depth_state(uint32_t *out, bool test_enable,
                            bool write_enable, uint32_t compare_op,
                            bool depth_clamp_enable)
{
   uint32_t *p = out;
   uint32_t val = A5XX_RB_DEPTH_CNTL_ZFUNC((enum adreno_compare_func)compare_op);
   if (test_enable) {
      val |= A5XX_RB_DEPTH_CNTL_Z_TEST_ENABLE;
      if (compare_op != 0 && compare_op != 7) /* NEVER / ALWAYS */
         val |= A5XX_RB_DEPTH_CNTL_Z_READ_ENABLE;
   }
   if (write_enable)
      val |= A5XX_RB_DEPTH_CNTL_Z_WRITE_ENABLE;
   if (depth_clamp_enable)
      val |= A5XX_RB_DEPTH_CNTL_Z_CLAMP_ENABLE;
   emit_pkt4(&p, REG_A5XX_RB_DEPTH_CNTL, 1);
   *p++ = val;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_depth_clip(uint32_t *out, bool depth_clamp,
                           bool depth_clip_enable)
{
   uint32_t *p = out;
   uint32_t val = A5XX_GRAS_CL_CNTL_ZERO_GB_SCALE_Z;
   if (depth_clamp)
      val |= A5XX_GRAS_CL_CNTL_Z_CLAMP_ENABLE;
   if (!depth_clip_enable)
      val |= A5XX_GRAS_CL_CNTL_ZNEAR_CLIP_DISABLE |
             A5XX_GRAS_CL_CNTL_ZFAR_CLIP_DISABLE;
   emit_pkt4(&p, REG_A5XX_GRAS_CL_CNTL, 1);
   *p++ = val;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_stencil_state(uint32_t *out, bool enable,
                              const struct tu_a5xx_stencil_op_state *front,
                              const struct tu_a5xx_stencil_op_state *back)
{
   uint32_t *p = out;
   if (!enable) {
      emit_pkt4(&p, REG_A5XX_RB_STENCIL_CONTROL, 1);
      *p++ = 0;
      emit_pkt4(&p, REG_A5XX_RB_STENCILREFMASK, 2);
      *p++ = 0;
      *p++ = 0;
      return (unsigned)(p - out);
   }
   uint32_t ctrl =
      A5XX_RB_STENCIL_CONTROL_STENCIL_ENABLE |
      A5XX_RB_STENCIL_CONTROL_STENCIL_ENABLE_BF |
      A5XX_RB_STENCIL_CONTROL_STENCIL_READ |
      A5XX_RB_STENCIL_CONTROL_FUNC((enum adreno_compare_func)front->compare_op) |
      A5XX_RB_STENCIL_CONTROL_FAIL((enum adreno_stencil_op)front->fail_op) |
      A5XX_RB_STENCIL_CONTROL_ZPASS((enum adreno_stencil_op)front->pass_op) |
      A5XX_RB_STENCIL_CONTROL_ZFAIL((enum adreno_stencil_op)front->depth_fail_op) |
      A5XX_RB_STENCIL_CONTROL_FUNC_BF((enum adreno_compare_func)back->compare_op) |
      A5XX_RB_STENCIL_CONTROL_FAIL_BF((enum adreno_stencil_op)back->fail_op) |
      A5XX_RB_STENCIL_CONTROL_ZPASS_BF((enum adreno_stencil_op)back->pass_op) |
      A5XX_RB_STENCIL_CONTROL_ZFAIL_BF((enum adreno_stencil_op)back->depth_fail_op);
   emit_pkt4(&p, REG_A5XX_RB_STENCIL_CONTROL, 1);
   *p++ = ctrl;
   emit_pkt4(&p, REG_A5XX_RB_STENCILREFMASK, 2);
   *p++ = A5XX_RB_STENCILREFMASK_STENCILREF(front->reference & 0xffu) |
          A5XX_RB_STENCILREFMASK_STENCILMASK(front->compare_mask & 0xffu) |
          A5XX_RB_STENCILREFMASK_STENCILWRITEMASK(front->write_mask & 0xffu);
   *p++ = A5XX_RB_STENCILREFMASK_BF_STENCILREF(back->reference & 0xffu) |
          A5XX_RB_STENCILREFMASK_BF_STENCILMASK(back->compare_mask & 0xffu) |
          A5XX_RB_STENCILREFMASK_BF_STENCILWRITEMASK(back->write_mask & 0xffu);
   return (unsigned)(p - out);
}

/* -------------------------------------------------------------------------
 * Graphics (sysmem / bypass mode, linear RGBA8 / BGRA8 render target)
 * ------------------------------------------------------------------------- */

extern "C" unsigned
tu_a5xx_hw_emit_sysmem_prep(uint32_t *out, uint32_t num_sp_cores,
                            uint32_t width, uint32_t height,
                            uint64_t color_iova, uint32_t color_pitch,
                            uint32_t color_size, bool is_bgra)
{
   uint32_t *p = out;
   enum a3xx_color_swap swap = is_bgra ? WXYZ : WZYX;

   emit_pkt7(&p, CP_SKIP_IB2_ENABLE_GLOBAL, 1);
   *p++ = 0x0;

   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_COLOR;

   emit_pkt4(&p, REG_A5XX_UCHE_CACHE_INVALIDATE_MIN, 5);
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000012;

   emit_pkt4(&p, REG_A5XX_PC_POWER_CNTL, 1);
   *p++ = num_sp_cores - 1;

   emit_pkt4(&p, REG_A5XX_VFD_POWER_CNTL, 1);
   *p++ = num_sp_cores - 1;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt4(&p, REG_A5XX_RB_CCU_CNTL, 1);
   *p++ = A5XX_RB_CCU_CNTL_COLOR_OFFSET(32 * num_sp_cores);

   emit_pkt4(&p, REG_A5XX_RB_CNTL, 1);
   *p++ = A5XX_RB_CNTL_WIDTH(0) | A5XX_RB_CNTL_HEIGHT(0) |
          A5XX_RB_CNTL_BYPASS;

   emit_pkt4(&p, REG_A5XX_GRAS_SC_WINDOW_SCISSOR_TL, 2);
   if (width > 0 && height > 0) {
      *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_TL_X(0) |
             A5XX_GRAS_SC_WINDOW_SCISSOR_TL_Y(0);
      *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_BR_X(width - 1) |
             A5XX_GRAS_SC_WINDOW_SCISSOR_BR_Y(height - 1);
   } else {
      *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_TL_X(1) |
             A5XX_GRAS_SC_WINDOW_SCISSOR_TL_Y(1);
      *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_BR_X(0) |
             A5XX_GRAS_SC_WINDOW_SCISSOR_BR_Y(0);
   }

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_1, 2);
   *p++ = A5XX_RB_RESOLVE_CNTL_1_X(0) | A5XX_RB_RESOLVE_CNTL_1_Y(0);
   *p++ = A5XX_RB_RESOLVE_CNTL_2_X(width - 1) |
          A5XX_RB_RESOLVE_CNTL_2_Y(height - 1);

   emit_pkt4(&p, REG_A5XX_RB_WINDOW_OFFSET, 1);
   *p++ = A5XX_RB_WINDOW_OFFSET_X(0) | A5XX_RB_WINDOW_OFFSET_Y(0);

   emit_pkt4(&p, REG_A5XX_VPC_SO_OVERRIDE, 1);
   *p++ = 0;

   emit_pkt7(&p, CP_SET_VISIBILITY_OVERRIDE, 1);
   *p++ = 0x1;

   /* Single linear R8G8B8A8/B8G8R8A8 UNORM color attachment */
   emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(0), 5);
   if (color_iova != 0) {
      *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT(RB5_R8G8B8A8_UNORM) |
             A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_LINEAR) |
             A5XX_RB_MRT_BUF_INFO_COLOR_SWAP(swap);
      *p++ = A5XX_RB_MRT_PITCH(color_pitch);
      *p++ = A5XX_RB_MRT_ARRAY_PITCH(color_size);
      *p++ = (uint32_t)(color_iova & 0xffffffffu);
      *p++ = (uint32_t)(color_iova >> 32);
   } else {
      *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT(RB5_NONE);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
   }

   emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(0), 1);
   *p++ = (color_iova != 0) ? A5XX_SP_FS_MRT_REG_COLOR_FORMAT(RB5_R8G8B8A8_UNORM) : 0;

   emit_pkt4(&p, REG_A5XX_RB_MRT_FLAG_BUFFER(0), 4);
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;

   /* Disable depth/stencil */
   emit_pkt4(&p, REG_A5XX_RB_DEPTH_BUFFER_INFO, 1);
   *p++ = A5XX_RB_DEPTH_BUFFER_INFO_DEPTH_FORMAT(DEPTH5_NONE);

   emit_pkt4(&p, REG_A5XX_RB_DEPTH_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_STENCIL_CONTROL, 1);
   *p++ = 0;

   /* 1x MSAA */
   emit_pkt4(&p, REG_A5XX_TPL1_TP_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_TPL1_TP_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_TPL1_TP_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_TPL1_TP_DEST_MSAA_CNTL_MSAA_DISABLE;

   emit_pkt4(&p, REG_A5XX_GRAS_SC_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_GRAS_SC_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_GRAS_SC_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_GRAS_SC_DEST_MSAA_CNTL_MSAA_DISABLE;

   emit_pkt4(&p, REG_A5XX_RB_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_RB_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_RB_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_RB_DEST_MSAA_CNTL_MSAA_DISABLE;

   emit_pkt4(&p, REG_A5XX_RB_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_RB_FS_OUTPUT_CNTL_MRT(1);

   emit_pkt4(&p, REG_A5XX_RB_RENDER_COMPONENTS, 1);
   *p++ = A5XX_RB_RENDER_COMPONENTS_RT0(0xf);

   emit_pkt4(&p, REG_A5XX_SP_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_SP_FS_OUTPUT_CNTL_MRT(1) |
          A5XX_SP_FS_OUTPUT_CNTL_DEPTH_REGID((63u << 2)) |
          A5XX_SP_FS_OUTPUT_CNTL_SAMPLEMASK_REGID((63u << 2));

   emit_pkt4(&p, REG_A5XX_SP_BLEND_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_BLEND_CNTL, 1);
   *p++ = A5XX_RB_BLEND_CNTL_ENABLE_BLEND(0) |
          A5XX_RB_BLEND_CNTL_SAMPLE_MASK(0xffff);

   emit_pkt4(&p, REG_A5XX_RB_MRT_BLEND_CONTROL(0), 1);
   *p++ = A5XX_RB_MRT_BLEND_CONTROL_RGB_SRC_FACTOR(FACTOR_ONE) |
          A5XX_RB_MRT_BLEND_CONTROL_RGB_BLEND_OPCODE(BLEND_DST_PLUS_SRC) |
          A5XX_RB_MRT_BLEND_CONTROL_RGB_DEST_FACTOR(FACTOR_ZERO) |
          A5XX_RB_MRT_BLEND_CONTROL_ALPHA_SRC_FACTOR(FACTOR_ONE) |
          A5XX_RB_MRT_BLEND_CONTROL_ALPHA_BLEND_OPCODE(BLEND_DST_PLUS_SRC) |
          A5XX_RB_MRT_BLEND_CONTROL_ALPHA_DEST_FACTOR(FACTOR_ZERO);

   emit_pkt4(&p, REG_A5XX_RB_MRT_CONTROL(0), 1);
   *p++ = A5XX_RB_MRT_CONTROL_COMPONENT_ENABLE(0xf);

   emit_pkt4(&p, REG_A5XX_GRAS_SU_CNTL, 1);
   *p++ = A5XX_GRAS_SU_CNTL_LINEHALFWIDTH(0.5f);

   emit_pkt4(&p, REG_A5XX_GRAS_SU_POINT_MINMAX, 2);
   *p++ = A5XX_GRAS_SU_POINT_MINMAX_MIN(1.0f) |
          A5XX_GRAS_SU_POINT_MINMAX_MAX(4092.0f);
   *p++ = A5XX_GRAS_SU_POINT_SIZE(0.5f);

   emit_pkt4(&p, REG_A5XX_GRAS_SU_POLY_OFFSET_SCALE, 3);
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_STENCILREFMASK, 2);
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_BLEND_RED, 8);
   for (unsigned i = 0; i < 8; i++)
      *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_CL_CNTL, 1);
   *p++ = A5XX_GRAS_CL_CNTL_ZERO_GB_SCALE_Z;

   emit_pkt4(&p, REG_A5XX_GRAS_CL_GUARDBAND_CLIP_ADJ, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_DEPTH_PLANE_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_SU_DEPTH_PLANE_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_CL_VIEWPORT_ZCLAMP_NEAR_0, 2);
   *p++ = f2u(0.0f);
   *p++ = f2u(1.0f);

   emit_pkt4(&p, REG_A5XX_RB_VIEWPORT_ZCLAMP_NEAR, 2);
   *p++ = f2u(0.0f);
   *p++ = f2u(1.0f);

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000008;

   emit_pkt4(&p, REG_A5XX_RB_ALPHA_CONTROL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_LRZ_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_SU_DEPTH_BUFFER_INFO, 1);
   *p++ = A5XX_GRAS_SU_DEPTH_BUFFER_INFO_DEPTH_FORMAT(DEPTH5_NONE);

   emit_pkt4(&p, REG_A5XX_GRAS_SC_CNTL, 1);
   *p++ = 0x00000008;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_clear_mrt0_rect(uint32_t *out, uint32_t x, uint32_t y,
                                uint32_t w, uint32_t h,
                                uint32_t rgba_packed, uint64_t ts_addr)
{
   uint32_t *p = out;
   if (w == 0 || h == 0)
      return 0;

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_1, 2);
   *p++ = A5XX_RB_RESOLVE_CNTL_1_X(x) | A5XX_RB_RESOLVE_CNTL_1_Y(y);
   *p++ = A5XX_RB_RESOLVE_CNTL_2_X(x + w - 1) |
          A5XX_RB_RESOLVE_CNTL_2_Y(y + h - 1);

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = A5XX_RB_BLIT_CNTL_BUF(BLIT_MRT0);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = A5XX_RB_CLEAR_CNTL_FAST_CLEAR | A5XX_RB_CLEAR_CNTL_MASK(0xf);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_COLOR_DW0, 4);
   *p++ = rgba_packed;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_VSC_RESOLVE_CNTL, 2);
   *p++ = A5XX_VSC_RESOLVE_CNTL_X(w) | A5XX_VSC_RESOLVE_CNTL_Y(h);
   *p++ = 0x00000000;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CCU_RESOLVE;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000008;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_clear_zs_rect(uint32_t *out, uint32_t x, uint32_t y,
                              uint32_t w, uint32_t h,
                              uint32_t zs_packed, uint32_t zs_mask,
                              uint64_t ts_addr)
{
   uint32_t *p = out;
   if (w == 0 || h == 0 || zs_mask == 0)
      return 0;

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_1, 2);
   *p++ = A5XX_RB_RESOLVE_CNTL_1_X(x) | A5XX_RB_RESOLVE_CNTL_1_Y(y);
   *p++ = A5XX_RB_RESOLVE_CNTL_2_X(x + w - 1) |
          A5XX_RB_RESOLVE_CNTL_2_Y(y + h - 1);

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = A5XX_RB_BLIT_CNTL_BUF(BLIT_ZS);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = A5XX_RB_CLEAR_CNTL_FAST_CLEAR | A5XX_RB_CLEAR_CNTL_MASK(zs_mask);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_COLOR_DW0, 1);
   *p++ = zs_packed;

   emit_pkt4(&p, REG_A5XX_VSC_RESOLVE_CNTL, 2);
   *p++ = A5XX_VSC_RESOLVE_CNTL_X(w) | A5XX_VSC_RESOLVE_CNTL_Y(h);
   *p++ = 0x00000000;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CCU_RESOLVE;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000008;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_clear_mrt0(uint32_t *out, uint32_t width, uint32_t height,
                           uint32_t rgba_packed, uint64_t ts_addr)
{
   uint32_t *p = out;

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = A5XX_RB_BLIT_CNTL_BUF(BLIT_MRT0);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = A5XX_RB_CLEAR_CNTL_FAST_CLEAR | A5XX_RB_CLEAR_CNTL_MASK(0xf);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_COLOR_DW0, 4);
   *p++ = rgba_packed;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_VSC_RESOLVE_CNTL, 2);
   *p++ = A5XX_VSC_RESOLVE_CNTL_X(width) | A5XX_VSC_RESOLVE_CNTL_Y(height);
   *p++ = 0x00000000;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CCU_RESOLVE;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   /* Restore draw mode state */
   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000008;

   return (unsigned)(p - out);
}

static enum adreno_rb_blend_factor
vk_blend_factor(uint32_t f)
{
   switch (f) {
   case 0: return FACTOR_ZERO;
   case 1: return FACTOR_ONE;
   case 2: return FACTOR_SRC_COLOR;
   case 3: return FACTOR_ONE_MINUS_SRC_COLOR;
   case 4: return FACTOR_DST_COLOR;
   case 5: return FACTOR_ONE_MINUS_DST_COLOR;
   case 6: return FACTOR_SRC_ALPHA;
   case 7: return FACTOR_ONE_MINUS_SRC_ALPHA;
   case 8: return FACTOR_DST_ALPHA;
   case 9: return FACTOR_ONE_MINUS_DST_ALPHA;
   case 10: return FACTOR_CONSTANT_COLOR;
   case 11: return FACTOR_ONE_MINUS_CONSTANT_COLOR;
   case 12: return FACTOR_CONSTANT_ALPHA;
   case 13: return FACTOR_ONE_MINUS_CONSTANT_ALPHA;
   case 14: return FACTOR_SRC_ALPHA_SATURATE;
   case 15: return FACTOR_SRC1_COLOR;
   case 16: return FACTOR_ONE_MINUS_SRC1_COLOR;
   case 17: return FACTOR_SRC1_ALPHA;
   case 18: return FACTOR_ONE_MINUS_SRC1_ALPHA;
   default: return FACTOR_ONE;
   }
}

static enum a3xx_rb_blend_opcode
vk_blend_op(uint32_t op)
{
   switch (op) {
   case 0: return BLEND_DST_PLUS_SRC;
   case 1: return BLEND_SRC_MINUS_DST;
   case 2: return BLEND_DST_MINUS_SRC;
   case 3: return BLEND_MIN_DST_SRC;
   case 4: return BLEND_MAX_DST_SRC;
   default: return BLEND_DST_PLUS_SRC;
   }
}

extern "C" unsigned
tu_a5xx_hw_emit_raster(uint32_t *out, uint32_t cull_mode,
                       bool front_cw, float line_width,
                       bool depth_bias_enable,
                       uint32_t polygon_mode)
{
   uint32_t *p = out;
   float lhw_f = line_width * 2.0f + 0.5f;
   uint32_t lhw = (lhw_f <= 0.0f) ? 0u : (lhw_f >= 255.0f ? 255u : (uint32_t)lhw_f);
   uint32_t val =
      ((lhw << A5XX_GRAS_SU_CNTL_LINEHALFWIDTH__SHIFT) &
       A5XX_GRAS_SU_CNTL_LINEHALFWIDTH__MASK) |
      A5XX_GRAS_SU_CNTL_LINE_MODE(BRESENHAM);
   if (cull_mode & 1u) /* VK_CULL_MODE_FRONT_BIT */
      val |= A5XX_GRAS_SU_CNTL_CULL_FRONT;
   if (cull_mode & 2u) /* VK_CULL_MODE_BACK_BIT */
      val |= A5XX_GRAS_SU_CNTL_CULL_BACK;
   if (front_cw)
      val |= A5XX_GRAS_SU_CNTL_FRONT_CW;
   if (depth_bias_enable)
      val |= A5XX_GRAS_SU_CNTL_POLY_OFFSET;
   emit_pkt4(&p, REG_A5XX_GRAS_SU_CNTL, 1);
   *p++ = val;

   enum adreno_pa_su_sc_draw pmode = PC_DRAW_TRIANGLES;
   if (polygon_mode == 1u) /* VK_POLYGON_MODE_LINE */
      pmode = PC_DRAW_LINES;
   else if (polygon_mode == 2u) /* VK_POLYGON_MODE_POINT */
      pmode = PC_DRAW_POINTS;
   uint32_t rcntl = A5XX_PC_RASTER_CNTL_POLYMODE_FRONT_PTYPE(pmode) |
                    A5XX_PC_RASTER_CNTL_POLYMODE_BACK_PTYPE(pmode);
   if (pmode != PC_DRAW_TRIANGLES)
      rcntl |= A5XX_PC_RASTER_CNTL_POLYMODE_ENABLE;
   emit_pkt4(&p, REG_A5XX_PC_RASTER_CNTL, 1);
   *p++ = rcntl;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_depth_bias(uint32_t *out, float constant_factor,
                           float clamp, float slope_factor)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_GRAS_SU_POLY_OFFSET_SCALE, 3);
   *p++ = A5XX_GRAS_SU_POLY_OFFSET_SCALE(slope_factor);
   *p++ = A5XX_GRAS_SU_POLY_OFFSET_OFFSET(constant_factor);
   *p++ = A5XX_GRAS_SU_POLY_OFFSET_OFFSET_CLAMP(clamp);
   return (unsigned)(p - out);
}

static enum a3xx_rop_code
vk_logic_op(uint32_t op)
{
   switch (op) {
   case 0:  return ROP_CLEAR;         /* VK_LOGIC_OP_CLEAR */
   case 1:  return ROP_AND;           /* VK_LOGIC_OP_AND */
   case 2:  return ROP_AND_REVERSE;   /* VK_LOGIC_OP_AND_REVERSE */
   case 3:  return ROP_COPY;          /* VK_LOGIC_OP_COPY */
   case 4:  return ROP_AND_INVERTED;  /* VK_LOGIC_OP_AND_INVERTED */
   case 5:  return ROP_NOOP;          /* VK_LOGIC_OP_NO_OP */
   case 6:  return ROP_XOR;           /* VK_LOGIC_OP_XOR */
   case 7:  return ROP_OR;            /* VK_LOGIC_OP_OR */
   case 8:  return ROP_NOR;           /* VK_LOGIC_OP_NOR */
   case 9:  return ROP_EQUIV;         /* VK_LOGIC_OP_EQUIVALENT */
   case 10: return ROP_INVERT;        /* VK_LOGIC_OP_INVERT */
   case 11: return ROP_OR_REVERSE;    /* VK_LOGIC_OP_OR_REVERSE */
   case 12: return ROP_COPY_INVERTED; /* VK_LOGIC_OP_COPY_INVERTED */
   case 13: return ROP_OR_INVERTED;   /* VK_LOGIC_OP_OR_INVERTED */
   case 14: return ROP_NAND;          /* VK_LOGIC_OP_NAND */
   case 15: return ROP_SET;           /* VK_LOGIC_OP_SET */
   default: return ROP_COPY;
   }
}

extern "C" unsigned
tu_a5xx_hw_emit_blend_mrt(uint32_t *out, bool enable,
                          uint32_t src_c, uint32_t dst_c, uint32_t op_c,
                          uint32_t src_a, uint32_t dst_a, uint32_t op_a,
                          uint32_t write_mask, const float bc[4],
                          bool logic_op_enable, uint32_t logic_op,
                          uint32_t mrt_count,
                          uint32_t mrt_write_masks,
                          const struct tu_a5xx_mrt_blend *mrt_blends,
                          uint32_t mrt_blend_count,
                          bool alpha_to_coverage, bool alpha_to_one,
                          uint32_t sample_mask, uint32_t late_z_mode)
{
   uint32_t *p = out;
   auto is_dual = [](uint32_t f) { return f >= 15u && f <= 18u; };
   uint32_t n_mrts = mrt_count > 0 ? (mrt_count > 8u ? 8u : mrt_count) : 1u;
   uint32_t mrt_blend_mask = 0;
   bool dual_src = false;
   for (uint32_t i = 0; i < n_mrts; i++) {
      bool b_en = (mrt_blends && i < mrt_blend_count) ? (mrt_blends[i].enable && !logic_op_enable)
                                                      : (enable && !logic_op_enable);
      if (i < mrt_count && b_en) {
         mrt_blend_mask |= (1u << i);
         uint32_t sc = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].src_c : src_c;
         uint32_t dc = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].dst_c : dst_c;
         uint32_t sa = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].src_a : src_a;
         uint32_t da = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].dst_a : dst_a;
         if (i == 0 && (is_dual(sc) || is_dual(dc) || is_dual(sa) || is_dual(da)))
            dual_src = true;
      }
   }
   enum a3xx_rop_code rop = logic_op_enable ? vk_logic_op(logic_op) : ROP_COPY;
   /* Every ROP except CLEAR, COPY, COPY_INVERTED, SET reads the destination. */
   bool rop_reads_dst = logic_op_enable &&
                        rop != ROP_CLEAR && rop != ROP_COPY &&
                        rop != ROP_COPY_INVERTED && rop != ROP_SET;
   if (rop_reads_dst)
      mrt_blend_mask |= (mrt_count > 0 ? ((1u << n_mrts) - 1u) : 1u);
   emit_pkt4(&p, REG_A5XX_RB_BLEND_CNTL, 1);
   *p++ = A5XX_RB_BLEND_CNTL_ENABLE_BLEND(mrt_blend_mask) |
          (mrt_count > 1u ? A5XX_RB_BLEND_CNTL_INDEPENDENT_BLEND : 0u) |
          (dual_src ? A5XX_RB_BLEND_CNTL_DUAL_COLOR_IN_ENABLE : 0u) |
          (alpha_to_coverage ? A5XX_RB_BLEND_CNTL_ALPHA_TO_COVERAGE : 0u) |
          (alpha_to_one ? A5XX_RB_BLEND_CNTL_ALPHA_TO_ONE : 0u) |
          A5XX_RB_BLEND_CNTL_SAMPLE_MASK(sample_mask & 0xffffu);

   uint32_t rcomp = 0;
   for (uint32_t i = 0; i < n_mrts; i++) {
      bool b_en = (mrt_blends && i < mrt_blend_count) ? (mrt_blends[i].enable && !logic_op_enable)
                                                      : (enable && !logic_op_enable);
      uint32_t sc = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].src_c : src_c;
      uint32_t dc = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].dst_c : dst_c;
      uint32_t oc = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].op_c  : op_c;
      uint32_t sa = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].src_a : src_a;
      uint32_t da = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].dst_a : dst_a;
      uint32_t oa = (mrt_blends && i < mrt_blend_count) ? mrt_blends[i].op_a  : op_a;
      uint32_t blend_ctrl = A5XX_RB_MRT_BLEND_CONTROL_RGB_SRC_FACTOR(vk_blend_factor(sc)) |
                            A5XX_RB_MRT_BLEND_CONTROL_RGB_BLEND_OPCODE(vk_blend_op(oc)) |
                            A5XX_RB_MRT_BLEND_CONTROL_RGB_DEST_FACTOR(vk_blend_factor(dc)) |
                            A5XX_RB_MRT_BLEND_CONTROL_ALPHA_SRC_FACTOR(vk_blend_factor(sa)) |
                            A5XX_RB_MRT_BLEND_CONTROL_ALPHA_BLEND_OPCODE(vk_blend_op(oa)) |
                            A5XX_RB_MRT_BLEND_CONTROL_ALPHA_DEST_FACTOR(vk_blend_factor(da));
      uint32_t wm = (i < mrt_count) ? ((mrt_write_masks >> (i * 4u)) & 0xfu) : 0u;
      uint32_t mrt_ctrl = (i < mrt_count && wm != 0)
                             ? (A5XX_RB_MRT_CONTROL_COMPONENT_ENABLE(wm) |
                                (b_en ? (A5XX_RB_MRT_CONTROL_BLEND | A5XX_RB_MRT_CONTROL_BLEND2) : 0) |
                                A5XX_RB_MRT_CONTROL_ROP_CODE(rop) |
                                (logic_op_enable ? A5XX_RB_MRT_CONTROL_ROP_ENABLE : 0))
                             : 0;
      emit_pkt4(&p, REG_A5XX_RB_MRT_BLEND_CONTROL(i), 1);
      *p++ = blend_ctrl;
      emit_pkt4(&p, REG_A5XX_RB_MRT_CONTROL(i), 1);
      *p++ = mrt_ctrl;
      if (i < mrt_count)
         rcomp |= (wm << (i * 4u));
   }
   /* dual source blending has an extra fs output in the 2nd slot */
   if (dual_src)
      rcomp |= A5XX_RB_RENDER_COMPONENTS_RT1(0xf);
   /* alpha-to-coverage with no color attachment still needs SP to export RT0 alpha */
   if (alpha_to_coverage && mrt_count == 0) {
      emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(0), 5);
      *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT(RB5_R8G8B8A8_UNORM) |
             A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_LINEAR) |
             A5XX_RB_MRT_BUF_INFO_COLOR_SWAP(WZYX);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
      emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(0), 1);
      *p++ = A5XX_SP_FS_MRT_REG_COLOR_FORMAT(RB5_R8G8B8A8_UNORM);
      rcomp |= A5XX_RB_RENDER_COMPONENTS_RT0(0xf);
   }
   emit_pkt4(&p, REG_A5XX_RB_RENDER_COMPONENTS, 1);
   *p++ = rcomp;

   emit_pkt4(&p, REG_A5XX_RB_BLEND_RED, 8);
   float c0 = bc[0], c1 = bc[1], c2 = bc[2], c3 = bc[3];
   float cl0 = c0 < 0.0f ? 0.0f : (c0 > 1.0f ? 1.0f : c0);
   float cl1 = c1 < 0.0f ? 0.0f : (c1 > 1.0f ? 1.0f : c1);
   float cl2 = c2 < 0.0f ? 0.0f : (c2 > 1.0f ? 1.0f : c2);
   float cl3 = c3 < 0.0f ? 0.0f : (c3 > 1.0f ? 1.0f : c3);
   float s0 = c0 < -1.0f ? -1.0f : (c0 > 1.0f ? 1.0f : c0);
   float s1 = c1 < -1.0f ? -1.0f : (c1 > 1.0f ? 1.0f : c1);
   float s2 = c2 < -1.0f ? -1.0f : (c2 > 1.0f ? 1.0f : c2);
   float s3 = c3 < -1.0f ? -1.0f : (c3 > 1.0f ? 1.0f : c3);
   *p++ = A5XX_RB_BLEND_RED_FLOAT(c0) |
          A5XX_RB_BLEND_RED_UINT((uint32_t)(cl0 * 255.0f)) |
          A5XX_RB_BLEND_RED_SINT((int32_t)(s0 * 127.0f));
   *p++ = A5XX_RB_BLEND_RED_F32(c0);
   *p++ = A5XX_RB_BLEND_GREEN_FLOAT(c1) |
          A5XX_RB_BLEND_GREEN_UINT((uint32_t)(cl1 * 255.0f)) |
          A5XX_RB_BLEND_GREEN_SINT((int32_t)(s1 * 127.0f));
   *p++ = A5XX_RB_BLEND_GREEN_F32(c1);
   *p++ = A5XX_RB_BLEND_BLUE_FLOAT(c2) |
          A5XX_RB_BLEND_BLUE_UINT((uint32_t)(cl2 * 255.0f)) |
          A5XX_RB_BLEND_BLUE_SINT((int32_t)(s2 * 127.0f));
   *p++ = A5XX_RB_BLEND_BLUE_F32(c2);
   *p++ = A5XX_RB_BLEND_ALPHA_FLOAT(c3) |
          A5XX_RB_BLEND_ALPHA_UINT((uint32_t)(cl3 * 255.0f)) |
          A5XX_RB_BLEND_ALPHA_SINT((int32_t)(s3 * 127.0f));
   *p++ = A5XX_RB_BLEND_ALPHA_F32(c3);

   emit_pkt4(&p, REG_A5XX_SP_BLEND_CNTL, 1);
   *p++ = A5XX_SP_BLEND_CNTL_ENABLE_BLEND(mrt_blend_mask) |
          (dual_src ? A5XX_SP_BLEND_CNTL_DUAL_COLOR_IN_ENABLE : 0u) |
          (alpha_to_coverage ? A5XX_SP_BLEND_CNTL_ALPHA_TO_COVERAGE : 0u) |
          A5XX_SP_BLEND_CNTL_UNK8;

   enum a5xx_ztest_mode zmode = (alpha_to_coverage || late_z_mode)
                                   ? (late_z_mode == 3u ? A5XX_LATE_Z_FRAGCOORD : A5XX_LATE_Z)
                                   : A5XX_EARLY_Z;
   emit_pkt4(&p, REG_A5XX_RB_DEPTH_PLANE_CNTL, 1);
   *p++ = A5XX_RB_DEPTH_PLANE_CNTL_Z_MODE(zmode);
   emit_pkt4(&p, REG_A5XX_GRAS_SU_DEPTH_PLANE_CNTL, 1);
   *p++ = A5XX_GRAS_SU_DEPTH_PLANE_CNTL_Z_MODE(zmode);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_blend_mrt0(uint32_t *out, bool enable,
                           uint32_t src_c, uint32_t dst_c, uint32_t op_c,
                           uint32_t src_a, uint32_t dst_a, uint32_t op_a,
                           uint32_t write_mask, const float bc[4],
                           bool logic_op_enable, uint32_t logic_op,
                           uint32_t mrt_count,
                           uint32_t mrt_write_masks,
                           bool alpha_to_coverage, bool alpha_to_one,
                           uint32_t sample_mask, uint32_t late_z_mode)
{
   return tu_a5xx_hw_emit_blend_mrt(
      out, enable, src_c, dst_c, op_c, src_a, dst_a, op_a, write_mask, bc,
      logic_op_enable, logic_op, mrt_count, mrt_write_masks, NULL, 0,
      alpha_to_coverage, alpha_to_one, sample_mask, late_z_mode);
}

extern "C" unsigned
tu_a5xx_hw_emit_fs_output_cntl(uint32_t *out, uint32_t mrt_count,
                               bool writes_pos, uint32_t posz_regid,
                               bool writes_smask, uint32_t smask_regid,
                               bool dual_src_blend)
{
   uint32_t *p = out;
   uint32_t nr = dual_src_blend ? 2u : mrt_count;
   emit_pkt4(&p, REG_A5XX_RB_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_RB_FS_OUTPUT_CNTL_MRT(nr) |
          (dual_src_blend ? A5XX_RB_FS_OUTPUT_CNTL_DUAL_COLOR_IN_ENABLE : 0u) |
          (writes_pos ? A5XX_RB_FS_OUTPUT_CNTL_FRAG_WRITES_Z : 0u) |
          (writes_smask ? A5XX_RB_FS_OUTPUT_CNTL_FRAG_WRITES_SAMPMASK : 0u);

   emit_pkt4(&p, REG_A5XX_SP_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_SP_FS_OUTPUT_CNTL_MRT(nr) |
          (dual_src_blend ? A5XX_SP_FS_OUTPUT_CNTL_DUAL_COLOR_IN_ENABLE : 0u) |
          A5XX_SP_FS_OUTPUT_CNTL_DEPTH_REGID(writes_pos ? posz_regid : (63u << 2)) |
          A5XX_SP_FS_OUTPUT_CNTL_SAMPLEMASK_REGID(writes_smask ? smask_regid : (63u << 2));
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_msaa(uint32_t *out, uint32_t samples)
{
   uint32_t *p = out;
   enum a3xx_msaa_samples msaa = MSAA_ONE;
   if (samples >= 8) msaa = MSAA_EIGHT;
   else if (samples >= 4) msaa = MSAA_FOUR;
   else if (samples >= 2) msaa = MSAA_TWO;

   emit_pkt4(&p, REG_A5XX_TPL1_TP_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_TPL1_TP_RAS_MSAA_CNTL_SAMPLES(msaa);
   *p++ = A5XX_TPL1_TP_DEST_MSAA_CNTL_SAMPLES(msaa) |
          (msaa == MSAA_ONE ? A5XX_TPL1_TP_DEST_MSAA_CNTL_MSAA_DISABLE : 0u);

   emit_pkt4(&p, REG_A5XX_RB_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_RB_RAS_MSAA_CNTL_SAMPLES(msaa);
   *p++ = A5XX_RB_DEST_MSAA_CNTL_SAMPLES(msaa) |
          (msaa == MSAA_ONE ? A5XX_RB_DEST_MSAA_CNTL_MSAA_DISABLE : 0u);

   emit_pkt4(&p, REG_A5XX_GRAS_SC_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_GRAS_SC_RAS_MSAA_CNTL_SAMPLES(msaa);
   *p++ = A5XX_GRAS_SC_DEST_MSAA_CNTL_SAMPLES(msaa) |
          (msaa == MSAA_ONE ? A5XX_GRAS_SC_DEST_MSAA_CNTL_MSAA_DISABLE : 0u);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_sysmem_fini(uint32_t *out, uint64_t ts_addr)
{
   uint32_t *p = out;

   emit_pkt7(&p, CP_SKIP_IB2_ENABLE_GLOBAL, 1);
   *p++ = 0x0;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = PC_CCU_FLUSH_COLOR_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = PC_CCU_FLUSH_DEPTH_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CACHE_FLUSH_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gfx_program(uint32_t *out, const struct tu_a5xx_gfx_prog *prog)
{
   uint32_t *p = out;
   bool gs_buf = prog->has_gs && (prog->vs.instrlen + prog->gs.instrlen) <= 48u;
   uint32_t vs_instrlen = gs_buf ? prog->vs.instrlen : 0;
   uint32_t hs_instrlen = 0;
   uint32_t ds_instrlen = 0;
   uint32_t gs_instrlen = gs_buf ? prog->gs.instrlen : 0;
   uint32_t fs_instrlen = 0;
   uint32_t vs_constlen = MAX2(prog->vs.constlen / 4, 2u);
   uint32_t hs_constlen = prog->has_tess ? MAX2(prog->hs.constlen / 4, 2u) : 0;
   uint32_t ds_constlen = prog->has_tess ? MAX2(prog->ds.constlen / 4, 2u) : 0;
   uint32_t gs_constlen = prog->has_gs ? MAX2(prog->gs.constlen / 4, 2u) : 0;
   uint32_t fs_constlen = MAX2(prog->fs.constlen / 4, 2u);
   enum a3xx_threadsize fssz = prog->fs.double_threadsize ? FOUR_QUADS : TWO_QUADS;

   uint32_t hs_constoff = vs_constlen;
   uint32_t ds_constoff = vs_constlen + hs_constlen;
   uint32_t gs_constoff = vs_constlen + hs_constlen + ds_constlen;
   uint32_t fs_constoff = vs_constlen + hs_constlen + ds_constlen + gs_constlen;
   uint32_t hs_instroff = 0;
   uint32_t ds_instroff = prog->has_tess ? hs_instrlen : 0;
   uint32_t gs_instroff = prog->has_gs ? (gs_buf ? vs_instrlen : 30u) : 0;
   uint32_t fs_instroff = prog->has_gs ? (gs_buf ? (vs_instrlen + gs_instrlen) : 38u) : 0;
   /* Emit WFI before FS shader preload */
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   /* VS/FS/HS/DS/GS HLSQ config & const/instr lengths */
   emit_pkt4(&p, REG_A5XX_HLSQ_VS_CONFIG, 5);
   *p++ = A5XX_HLSQ_VS_CONFIG_CONSTOBJECTOFFSET(0) |
          A5XX_HLSQ_VS_CONFIG_SHADEROBJOFFSET(0) |
          A5XX_HLSQ_VS_CONFIG_ENABLED;
   *p++ = A5XX_HLSQ_FS_CONFIG_CONSTOBJECTOFFSET(fs_constoff) |
          A5XX_HLSQ_FS_CONFIG_SHADEROBJOFFSET(fs_instroff) |
          A5XX_HLSQ_FS_CONFIG_ENABLED;
   *p++ = prog->has_tess
             ? (A5XX_HLSQ_HS_CONFIG_CONSTOBJECTOFFSET(hs_constoff) |
                A5XX_HLSQ_HS_CONFIG_SHADEROBJOFFSET(hs_instroff) |
                A5XX_HLSQ_HS_CONFIG_ENABLED)
             : 0; /* HS */
   *p++ = prog->has_tess
             ? (A5XX_HLSQ_DS_CONFIG_CONSTOBJECTOFFSET(ds_constoff) |
                A5XX_HLSQ_DS_CONFIG_SHADEROBJOFFSET(ds_instroff) |
                A5XX_HLSQ_DS_CONFIG_ENABLED)
             : 0; /* DS */
   *p++ = prog->has_gs
             ? (A5XX_HLSQ_GS_CONFIG_CONSTOBJECTOFFSET(gs_constoff) |
                A5XX_HLSQ_GS_CONFIG_SHADEROBJOFFSET(gs_instroff) |
                A5XX_HLSQ_GS_CONFIG_ENABLED)
             : 0; /* GS */

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_CONFIG, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_HLSQ_VS_CNTL, 5);
   *p++ = A5XX_HLSQ_VS_CNTL_INSTRLEN(vs_instrlen) |
          (prog->vs.has_ssbo ? A5XX_HLSQ_VS_CNTL_SSBO_ENABLE : 0);
   *p++ = A5XX_HLSQ_FS_CNTL_INSTRLEN(fs_instrlen) |
          (prog->fs.has_ssbo ? A5XX_HLSQ_FS_CNTL_SSBO_ENABLE : 0);
   *p++ = prog->has_tess
             ? (A5XX_HLSQ_HS_CNTL_INSTRLEN(hs_instrlen) |
                A5XX_HLSQ_HS_CNTL_SSBO_ENABLE)
             : 0; /* HS */
   *p++ = prog->has_tess
             ? (A5XX_HLSQ_DS_CNTL_INSTRLEN(ds_instrlen) |
                A5XX_HLSQ_DS_CNTL_SSBO_ENABLE)
             : 0; /* DS */
   *p++ = prog->has_gs
             ? (A5XX_HLSQ_GS_CNTL_INSTRLEN(gs_instrlen) |
                (prog->gs.has_ssbo ? A5XX_HLSQ_GS_CNTL_SSBO_ENABLE : 0))
             : 0; /* GS */

   emit_pkt4(&p, REG_A5XX_SP_VS_CONFIG, 5);
   *p++ = A5XX_SP_VS_CONFIG_CONSTOBJECTOFFSET(0) |
          A5XX_SP_VS_CONFIG_SHADEROBJOFFSET(0) |
          (prog->vs.shader_iova ? A5XX_SP_VS_CONFIG_ENABLED : 0);
   *p++ = A5XX_SP_FS_CONFIG_CONSTOBJECTOFFSET(fs_constoff) |
          A5XX_SP_FS_CONFIG_SHADEROBJOFFSET(fs_instroff) |
          (prog->fs.shader_iova ? A5XX_SP_FS_CONFIG_ENABLED : 0);
   *p++ = (prog->has_tess && prog->hs.shader_iova)
             ? (A5XX_SP_HS_CONFIG_CONSTOBJECTOFFSET(hs_constoff) |
                A5XX_SP_HS_CONFIG_SHADEROBJOFFSET(hs_instroff) |
                A5XX_SP_HS_CONFIG_ENABLED)
             : 0; /* HS */
   *p++ = (prog->has_tess && prog->ds.shader_iova)
             ? (A5XX_SP_DS_CONFIG_CONSTOBJECTOFFSET(ds_constoff) |
                A5XX_SP_DS_CONFIG_SHADEROBJOFFSET(ds_instroff) |
                A5XX_SP_DS_CONFIG_ENABLED)
             : 0; /* DS */
   *p++ = (prog->has_gs && prog->gs.shader_iova)
             ? (A5XX_SP_GS_CONFIG_CONSTOBJECTOFFSET(gs_constoff) |
                A5XX_SP_GS_CONFIG_SHADEROBJOFFSET(gs_instroff) |
                A5XX_SP_GS_CONFIG_ENABLED)
             : 0; /* GS */

   emit_pkt4(&p, REG_A5XX_SP_CS_CONFIG, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_HLSQ_VS_CONSTLEN, 2);
   *p++ = vs_constlen;
   *p++ = vs_instrlen;

   emit_pkt4(&p, REG_A5XX_HLSQ_FS_CONSTLEN, 2);
   *p++ = fs_constlen;
   *p++ = fs_instrlen;

   emit_pkt4(&p, REG_A5XX_HLSQ_HS_CONSTLEN, 2);
   *p++ = hs_constlen;
   *p++ = hs_instrlen;

   emit_pkt4(&p, REG_A5XX_HLSQ_DS_CONSTLEN, 2);
   *p++ = ds_constlen;
   *p++ = ds_instrlen;

   emit_pkt4(&p, REG_A5XX_HLSQ_GS_CONSTLEN, 2);
   *p++ = gs_constlen;
   *p++ = gs_instrlen;

   emit_pkt4(&p, REG_A5XX_HLSQ_CS_CONSTLEN, 2);
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_SP_VS_CTRL_REG0, 1);
   *p++ = A5XX_SP_VS_CTRL_REG0_HALFREGFOOTPRINT(prog->vs.max_half_reg + 1) |
          A5XX_SP_VS_CTRL_REG0_FULLREGFOOTPRINT(prog->vs.max_reg + 1) |
          (vs_instrlen != 0 ? A5XX_SP_VS_CTRL_REG0_BUFFER : 0) |
          0x2 |
          A5XX_SP_VS_CTRL_REG0_BRANCHSTACK(prog->vs.branchstack);

   emit_pkt4(&p, REG_A5XX_VFD_CONTROL_0, 6);
   *p++ = A5XX_VFD_CONTROL_0_VTXCNT(0);
   *p++ = A5XX_VFD_CONTROL_1_REGID4VTX(prog->vertex_regid) |
          A5XX_VFD_CONTROL_1_REGID4INST(prog->instance_regid) |
          A5XX_VFD_CONTROL_1_REGID4PRIMID(prog->primid_regid);
   if (prog->has_tess) {
      uint32_t hs_rel_patchid = prog->hs_rel_patch_id_regid & 0xffu;
      uint32_t hs_header = prog->hs_tcs_header_regid & 0xffu;
      uint32_t ds_primid = prog->ds_primid_regid & 0xffu;
      uint32_t ds_rel_patchid = prog->ds_patchid_regid & 0xffu;
      uint32_t tessx = prog->ds_tessx_regid & 0xffu;
      uint32_t tessy = prog->ds_tessy_regid & 0xffu;
      *p++ = (hs_rel_patchid) | (hs_header << 8); /* VFD_CONTROL_2 */
      *p++ = (ds_rel_patchid) |
             A5XX_VFD_CONTROL_3_REGID_PATCHID(ds_primid) |
             A5XX_VFD_CONTROL_3_REGID_TESSX(tessx) |
             A5XX_VFD_CONTROL_3_REGID_TESSY(tessy); /* VFD_CONTROL_3 */
   } else {
      *p++ = 0x0000fcfc; /* VFD_CONTROL_2 */
      *p++ = 0x0000fcfc; /* VFD_CONTROL_3 */
   }
   *p++ = prog->has_gs ? (prog->gs_header_regid & 0xffu) : 0x000000fc; /* VFD_CONTROL_4 */
   *p++ = (!prog->has_gs && prog->fs_primid_loc != 0xffu)
             ? A5XX_VFD_CONTROL_5_PRIMID4PSEN : 0x00000000; /* VFD_CONTROL_5 */

   emit_pkt4(&p, REG_A5XX_VPC_VAR_DISABLE(0), 4);
   *p++ = ~prog->varmask[0];
   *p++ = ~prog->varmask[1];
   *p++ = ~prog->varmask[2];
   *p++ = ~prog->varmask[3];

   for (unsigned i = 0, j = 0; i < 16 && j < prog->vs_out_cnt; i++) {
      uint32_t reg = 0;
      emit_pkt4(&p, REG_A5XX_SP_VS_OUT_REG(i), 1);
      reg |= A5XX_SP_VS_OUT_REG_A_REGID(prog->vs_out_regid[j]);
      reg |= A5XX_SP_VS_OUT_REG_A_COMPMASK(prog->vs_out_compmask[j]);
      j++;
      if (j < prog->vs_out_cnt) {
         reg |= A5XX_SP_VS_OUT_REG_B_REGID(prog->vs_out_regid[j]);
         reg |= A5XX_SP_VS_OUT_REG_B_COMPMASK(prog->vs_out_compmask[j]);
      } else {
         reg |= A5XX_SP_VS_OUT_REG_B_REGID((63u << 2));
      }
      j++;
      *p++ = reg;
   }

   for (unsigned i = 0, j = 0; i < 8 && j < prog->vs_out_cnt; i++) {
      uint32_t reg = 0;
      emit_pkt4(&p, REG_A5XX_SP_VS_VPC_DST_REG(i), 1);
      reg |= A5XX_SP_VS_VPC_DST_REG_OUTLOC0(prog->vs_out_loc[j]);
      j++;
      reg |= A5XX_SP_VS_VPC_DST_REG_OUTLOC1(j < prog->vs_out_cnt ? prog->vs_out_loc[j] : 0);
      j++;
      reg |= A5XX_SP_VS_VPC_DST_REG_OUTLOC2(j < prog->vs_out_cnt ? prog->vs_out_loc[j] : 0);
      j++;
      reg |= A5XX_SP_VS_VPC_DST_REG_OUTLOC3(j < prog->vs_out_cnt ? prog->vs_out_loc[j] : 0);
      j++;
      *p++ = reg;
   }

   emit_pkt4(&p, REG_A5XX_SP_VS_OBJ_START, 6);
   *p++ = (uint32_t)(prog->vs.shader_iova & 0xffffffffu);
   *p++ = (uint32_t)(prog->vs.shader_iova >> 32);
   *p++ = A5XX_SP_VS_PVT_MEM_PARAM_MEMSIZEPERITEM(prog->vs.pvtmem_per_fiber) |
          A5XX_SP_VS_PVT_MEM_PARAM_HWSTACKOFFSET(prog->vs.pvtmem_per_sp);
   *p++ = (uint32_t)(prog->vs.pvtmem_iova & 0xffffffffu);
   *p++ = (uint32_t)(prog->vs.pvtmem_iova >> 32);
   *p++ = A5XX_SP_VS_PVT_MEM_SIZE_TOTALPVTMEMSIZE(prog->vs.pvtmem_per_sp);

   emit_pkt4(&p, REG_A5XX_PC_PRIM_VTX_CNTL, 1);
   *p++ = prog->writes_psize ? A5XX_PC_PRIM_VTX_CNTL_PSIZE : 0;

   emit_pkt4(&p, REG_A5XX_PC_PRIMITIVE_CNTL, 1);
   *p++ = A5XX_PC_PRIMITIVE_CNTL_STRIDE_IN_VPC(prog->max_loc) |
          (prog->primitive_restart ? A5XX_PC_PRIMITIVE_CNTL_PRIMITIVE_RESTART : 0u) |
          (!prog->has_gs && prog->fs_primid_loc != 0xffu ? A5XX_PC_PRIMITIVE_CNTL_COUNT_PRIMITIVES : 0u);

   emit_pkt4(&p, REG_A5XX_SP_PRIMITIVE_CNTL, 1);
   *p++ = A5XX_SP_PRIMITIVE_CNTL_VSOUT(prog->vs_out_cnt);

   emit_pkt4(&p, REG_A5XX_VPC_CNTL_0, 1);
   *p++ = A5XX_VPC_CNTL_0_STRIDE_IN_VPC(prog->max_loc) |
          (prog->fs_total_in > 0 ? A5XX_VPC_CNTL_0_VARYING : 0) |
          0x10000;

   emit_pkt4(&p, REG_A5XX_SP_FS_OBJ_START, 6);
   *p++ = (uint32_t)(prog->fs.shader_iova & 0xffffffffu);
   *p++ = (uint32_t)(prog->fs.shader_iova >> 32);
   *p++ = A5XX_SP_VS_PVT_MEM_PARAM_MEMSIZEPERITEM(prog->fs.pvtmem_per_fiber) |
          A5XX_SP_VS_PVT_MEM_PARAM_HWSTACKOFFSET(prog->fs.pvtmem_per_sp);
   *p++ = (uint32_t)(prog->fs.pvtmem_iova & 0xffffffffu);
   *p++ = (uint32_t)(prog->fs.pvtmem_iova >> 32);
   *p++ = A5XX_SP_VS_PVT_MEM_SIZE_TOTALPVTMEMSIZE(prog->fs.pvtmem_per_sp);

   /* Pass r0.x (0) as IJ_PERSP_PIXEL when FS reads varyings with bary.f (ei)r63.x */
   bool any_ij = false;
   for (unsigned i = 0; i < 6; i++)
      if (prog->ij_regid[i] != (63u << 2))
         any_ij = true;
   uint32_t ij0 = prog->ij_regid[0];
   if (!any_ij && prog->fs_total_in > 0)
      ij0 = 0;

   uint32_t prim_alloc = 63u;
   if (prog->max_loc > 0) {
      uint32_t t = (1024u / prog->max_loc);
      prim_alloc = t > 1u ? MIN2(t - 1u, 63u) : 1u;
   }
   emit_pkt4(&p, REG_A5XX_HLSQ_CONTROL_0_REG, 5);
   *p++ = A5XX_HLSQ_CONTROL_0_REG_FSTHREADSIZE(fssz) |
          A5XX_HLSQ_CONTROL_0_REG_CSTHREADSIZE(TWO_QUADS) |
          0x00000880;
   *p++ = A5XX_HLSQ_CONTROL_1_REG_PRIMALLOCTHRESHOLD(prim_alloc);
   *p++ = A5XX_HLSQ_CONTROL_2_REG_FACEREGID(prog->face_regid) |
          A5XX_HLSQ_CONTROL_2_REG_SAMPLEID(prog->samp_id_regid) |
          A5XX_HLSQ_CONTROL_2_REG_SAMPLEMASK(prog->samp_mask_regid) |
          A5XX_HLSQ_CONTROL_2_REG_CENTERRHW(prog->center_rhw_regid);
   *p++ = A5XX_HLSQ_CONTROL_3_REG_IJ_PERSP_PIXEL(ij0) |
          A5XX_HLSQ_CONTROL_3_REG_IJ_LINEAR_PIXEL(prog->ij_regid[1]) |
          A5XX_HLSQ_CONTROL_3_REG_IJ_PERSP_CENTROID(prog->ij_regid[2]) |
          A5XX_HLSQ_CONTROL_3_REG_IJ_LINEAR_CENTROID(prog->ij_regid[3]);
   *p++ = A5XX_HLSQ_CONTROL_4_REG_XYCOORDREGID(prog->coord_regid) |
          A5XX_HLSQ_CONTROL_4_REG_ZWCOORDREGID(prog->zwcoord_regid) |
          A5XX_HLSQ_CONTROL_4_REG_IJ_PERSP_SAMPLE(prog->ij_regid[4]) |
          A5XX_HLSQ_CONTROL_4_REG_IJ_LINEAR_SAMPLE(prog->ij_regid[5]);

   emit_pkt4(&p, REG_A5XX_SP_FS_CTRL_REG0, 1);
   *p++ = prog->fs.shader_iova
             ? ((prog->fs_total_in > 0 ? A5XX_SP_FS_CTRL_REG0_VARYING : 0) |
                0x40002 |
                (fs_instrlen != 0 ? A5XX_SP_FS_CTRL_REG0_BUFFER : 0) |
                A5XX_SP_FS_CTRL_REG0_THREADSIZE(fssz) |
                A5XX_SP_FS_CTRL_REG0_HALFREGFOOTPRINT(prog->fs.max_half_reg + 1) |
                A5XX_SP_FS_CTRL_REG0_FULLREGFOOTPRINT(prog->fs.max_reg + 1) |
                A5XX_SP_FS_CTRL_REG0_BRANCHSTACK(prog->fs.branchstack) |
                (prog->fs_need_full_quad ? A5XX_SP_FS_CTRL_REG0_LODPIXMASK : 0) |
                (prog->fs_need_pixlod ? A5XX_SP_FS_CTRL_REG0_PIXLODENABLE : 0))
             : 0;

   if (prog->has_tess) {
      /* SP_HS_CTRL_REG0 / SP_HS_OBJ_START (confirmed from A5xHwTessControlShader::Write) */
      uint32_t hs_local = prog->hs_local_size ? prog->hs_local_size : 1u;
      if (hs_local > 64u)
         hs_local = 64u;
      emit_pkt4(&p, REG_A5XX_SP_HS_CTRL_REG0, 1);
      *p++ = A5XX_SP_HS_CTRL_REG0_HALFREGFOOTPRINT(prog->hs.max_half_reg + 1) |
             A5XX_SP_HS_CTRL_REG0_FULLREGFOOTPRINT(prog->hs.max_reg + 1) |
             (hs_instrlen != 0 ? A5XX_SP_HS_CTRL_REG0_BUFFER : 0) |
             (hs_local << 16) |
             0x2 |
             A5XX_SP_HS_CTRL_REG0_BRANCHSTACK(prog->hs.branchstack);

      emit_pkt4(&p, 0xe602 /* SP_HS_OBJ_FIRST_EXEC_OFFSET */, 7);
      *p++ = 0;
      *p++ = (uint32_t)(prog->hs.shader_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->hs.shader_iova >> 32);
      *p++ = A5XX_SP_VS_PVT_MEM_PARAM_MEMSIZEPERITEM(prog->hs.pvtmem_per_fiber) |
             A5XX_SP_VS_PVT_MEM_PARAM_HWSTACKOFFSET(prog->hs.pvtmem_per_sp);
      *p++ = (uint32_t)(prog->hs.pvtmem_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->hs.pvtmem_iova >> 32);
      *p++ = A5XX_SP_VS_PVT_MEM_SIZE_TOTALPVTMEMSIZE(prog->hs.pvtmem_per_sp);

      /* SP_DS_CTRL_REG0 / PRIMITIVE_CNTL / OUT_REG / VPC_DST / OBJ_START
       * (confirmed from A5xHwTessEvalShader::Write) */
      emit_pkt4(&p, REG_A5XX_SP_DS_CTRL_REG0, 1);
      *p++ = A5XX_SP_DS_CTRL_REG0_HALFREGFOOTPRINT(prog->ds.max_half_reg + 1) |
             A5XX_SP_DS_CTRL_REG0_FULLREGFOOTPRINT(prog->ds.max_reg + 1) |
             (ds_instrlen != 0 ? A5XX_SP_DS_CTRL_REG0_BUFFER : 0) |
             0x2 |
             A5XX_SP_DS_CTRL_REG0_BRANCHSTACK(prog->ds.branchstack);

      uint32_t ds_out_cnt = prog->ds_out_cnt ? prog->ds_out_cnt : 1u;
      emit_pkt4(&p, 0xe612 /* SP_DS_PRIMITIVE_CNTL */, 1);
      *p++ = ds_out_cnt & 0x1fu;

      for (unsigned i = 0, j = 0; i < 16 && j < prog->ds_out_cnt; i++) {
         uint32_t reg = 0;
         emit_pkt4(&p, 0xe613 + i /* SP_DS_OUT_REG(i) */, 1);
         reg |= A5XX_SP_GS_OUT_REG_A_REGID(prog->ds_out_regid[j]);
         reg |= A5XX_SP_GS_OUT_REG_A_COMPMASK(prog->ds_out_compmask[j]);
         j++;
         if (j < prog->ds_out_cnt) {
            reg |= A5XX_SP_GS_OUT_REG_B_REGID(prog->ds_out_regid[j]);
            reg |= A5XX_SP_GS_OUT_REG_B_COMPMASK(prog->ds_out_compmask[j]);
            j++;
         } else {
            reg |= A5XX_SP_GS_OUT_REG_B_REGID((63u << 2));
         }
         *p++ = reg;
      }

      for (unsigned i = 0, j = 0; i < 8 && j < prog->ds_out_cnt; i++) {
         uint32_t reg = 0;
         emit_pkt4(&p, 0xe623 + i /* SP_DS_VPC_DST_REG(i) */, 1);
         reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC0(prog->ds_out_loc[j]);
         j++;
         reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC1(j < prog->ds_out_cnt ? prog->ds_out_loc[j] : 0);
         j++;
         reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC2(j < prog->ds_out_cnt ? prog->ds_out_loc[j] : 0);
         j++;
         reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC3(j < prog->ds_out_cnt ? prog->ds_out_loc[j] : 0);
         j++;
         *p++ = reg;
      }

      emit_pkt4(&p, 0xe62b /* SP_DS_OBJ_FIRST_EXEC_OFFSET */, 7);
      *p++ = 0;
      *p++ = (uint32_t)(prog->ds.shader_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->ds.shader_iova >> 32);
      *p++ = A5XX_SP_VS_PVT_MEM_PARAM_MEMSIZEPERITEM(prog->ds.pvtmem_per_fiber) |
             A5XX_SP_VS_PVT_MEM_PARAM_HWSTACKOFFSET(prog->ds.pvtmem_per_sp);
      *p++ = (uint32_t)(prog->ds.pvtmem_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->ds.pvtmem_iova >> 32);
      *p++ = A5XX_SP_VS_PVT_MEM_SIZE_TOTALPVTMEMSIZE(prog->ds.pvtmem_per_sp);

      uint8_t ds_cc_mask = prog->ds_clip_mask | prog->ds_cull_mask;
      emit_pkt4(&p, 0xe38b /* PC_DS_CLIP_CNTL */, 1);
      *p++ = A5XX_PC_CLIP_CNTL_CLIP_MASK(ds_cc_mask);

      emit_pkt4(&p, 0xe29c /* VPC_DS_CLIP_CNTL */, 1);
      *p++ = A5XX_VPC_CLIP_CNTL_CLIP_MASK(ds_cc_mask) |
             A5XX_VPC_CLIP_CNTL_CLIP_DIST_03_LOC(prog->ds_clip0_loc) |
             A5XX_VPC_CLIP_CNTL_CLIP_DIST_47_LOC(prog->ds_clip1_loc);

      emit_pkt4(&p, 0xe29f /* VPC_DS_PACK */, 1);
      *p++ = A5XX_VPC_PACK_NUMNONPOSVAR(prog->ds_pos_loc) |
             A5XX_VPC_PACK_PSIZELOC(prog->ds_writes_psize ? prog->ds_psize_loc : 0xff);

      emit_pkt4(&p, 0xe002 /* GRAS_DS_CL_CNTL */, 1);
      *p++ = A5XX_GRAS_VS_CL_CNTL_CLIP_MASK(prog->ds_clip_mask) |
             A5XX_GRAS_VS_CL_CNTL_CULL_MASK(prog->ds_cull_mask);

      emit_pkt4(&p, 0xe387 /* PC_DS_PRIM_VTX_CNTL */, 1);
      *p++ = prog->ds_writes_psize ? A5XX_PC_PRIM_VTX_CNTL_PSIZE : 0;

      emit_pkt4(&p, REG_A5XX_PC_HS_PARAM, 1);
      *p++ = A5XX_PC_HS_PARAM_VERTICES_OUT(prog->tess_vertices_out) |
             A5XX_PC_HS_PARAM_SPACING((enum a4xx_tess_spacing)prog->tess_spacing) |
             (prog->tess_cw ? A5XX_PC_HS_PARAM_CW : 0u) |
             (prog->tess_connected ? A5XX_PC_HS_PARAM_CONNECTED : 0u);

      emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
      emit_pkt4(&p, REG_A5XX_PC_TESSFACTOR_ADDR, 2);
      *p++ = (uint32_t)(prog->tess_factor_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->tess_factor_iova >> 32);

      /* CP_SET_SUBDRAW_SIZE (0x35): required on A505 when IsTessEnabled()
       * (from A5xContext::WriteShaderControlRegs -> WriteSetSubDrawSize). */
      uint32_t cp = prog->tess_patch_control_points ? prog->tess_patch_control_points : 1u;
      uint32_t subdraw_patches = 64u;
      emit_pkt7(&p, CP_SET_SUBDRAW_SIZE, 1);
      *p++ = cp * subdraw_patches;

      if (hs_instrlen > 0) {
         emit_pkt7(&p, CP_LOAD_STATE4, 3);
         *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
                CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
                CP_LOAD_STATE4_0_STATE_BLOCK(SB4_HS_SHADER) |
                CP_LOAD_STATE4_0_NUM_UNIT(hs_instrlen);
         *p++ = (uint32_t)(prog->hs.shader_iova & 0xffffffffu) |
                CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER);
         *p++ = (uint32_t)(prog->hs.shader_iova >> 32);
      }

      if (ds_instrlen > 0) {
         emit_pkt7(&p, CP_LOAD_STATE4, 3);
         *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
                CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
                CP_LOAD_STATE4_0_STATE_BLOCK(SB4_DS_SHADER) |
                CP_LOAD_STATE4_0_NUM_UNIT(ds_instrlen);
         *p++ = (uint32_t)(prog->ds.shader_iova & 0xffffffffu) |
                CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER);
         *p++ = (uint32_t)(prog->ds.shader_iova >> 32);
      }

      if (!prog->has_gs) {
         uint32_t ds_stride = prog->ds_max_loc ? prog->ds_max_loc : 1u;
         emit_pkt4(&p, REG_A5XX_PC_PRIMITIVE_CNTL, 1);
         *p++ = A5XX_PC_PRIMITIVE_CNTL_STRIDE_IN_VPC(ds_stride) |
                (prog->primitive_restart ? A5XX_PC_PRIMITIVE_CNTL_PRIMITIVE_RESTART : 0u) |
                ((prog->ds_primid_regid != (63u << 2) || prog->fs_primid_loc != 0xffu)
                    ? A5XX_PC_PRIMITIVE_CNTL_COUNT_PRIMITIVES : 0u);
         emit_pkt4(&p, REG_A5XX_VPC_CNTL_0, 1);
         *p++ = A5XX_VPC_CNTL_0_STRIDE_IN_VPC(ds_stride) |
                ((prog->fs_total_in > 0 || prog->so_enable) ? A5XX_VPC_CNTL_0_VARYING : 0) |
                0x10000;
      }
   }

   if (prog->has_gs) {
      uint32_t gs_local = prog->gs_local_size ? prog->gs_local_size : 1u;
      if (gs_local > 255u)
         gs_local = 255u;

      emit_pkt4(&p, REG_A5XX_SP_GS_CTRL_REG0, 1);
      *p++ = A5XX_SP_GS_CTRL_REG0_HALFREGFOOTPRINT(prog->gs.max_half_reg + 1) |
             A5XX_SP_GS_CTRL_REG0_FULLREGFOOTPRINT(prog->gs.max_reg + 1) |
             (gs_instrlen != 0 ? A5XX_SP_GS_CTRL_REG0_BUFFER : 0) |
             A5XX_SP_GS_CTRL_REG0_LOCAL_SIZE(gs_local) |
             0x2 |
             A5XX_SP_GS_CTRL_REG0_BRANCHSTACK(prog->gs.branchstack);

      uint32_t gs_out_cnt = prog->gs_out_cnt ? prog->gs_out_cnt : 1u;
      uint32_t gs_flags = (prog->gs_flags_regid != (63u << 2)) ? prog->gs_flags_regid : 0xffu;
      emit_pkt4(&p, REG_A5XX_SP_GS_PRIMITIVE_CNTL, 1);
      *p++ = A5XX_SP_GS_PRIMITIVE_CNTL_GSOUT(gs_out_cnt) |
             A5XX_SP_GS_PRIMITIVE_CNTL_FLAGS_REGID(gs_flags);

      if (prog->gs_out_cnt == 0) {
         emit_pkt4(&p, REG_A5XX_SP_GS_OUT_REG(0), 1);
         *p++ = A5XX_SP_GS_OUT_REG_A_REGID(0) |
                A5XX_SP_GS_OUT_REG_A_COMPMASK(1) |
                A5XX_SP_GS_OUT_REG_B_REGID((63u << 2));
         emit_pkt4(&p, REG_A5XX_SP_GS_VPC_DST_REG(0), 1);
         *p++ = 0;
      } else {
         for (unsigned i = 0, j = 0; i < 16 && j < prog->gs_out_cnt; i++) {
            uint32_t reg = 0;
            emit_pkt4(&p, REG_A5XX_SP_GS_OUT_REG(i), 1);
            reg |= A5XX_SP_GS_OUT_REG_A_REGID(prog->gs_out_regid[j]);
            reg |= A5XX_SP_GS_OUT_REG_A_COMPMASK(prog->gs_out_compmask[j]);
            j++;
            if (j < prog->gs_out_cnt) {
               reg |= A5XX_SP_GS_OUT_REG_B_REGID(prog->gs_out_regid[j]);
               reg |= A5XX_SP_GS_OUT_REG_B_COMPMASK(prog->gs_out_compmask[j]);
               j++;
            } else {
               reg |= A5XX_SP_GS_OUT_REG_B_REGID((63u << 2));
            }
            *p++ = reg;
         }

         for (unsigned i = 0, j = 0; i < 8 && j < prog->gs_out_cnt; i++) {
            uint32_t reg = 0;
            emit_pkt4(&p, REG_A5XX_SP_GS_VPC_DST_REG(i), 1);
            reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC0(prog->gs_out_loc[j]);
            j++;
            reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC1(j < prog->gs_out_cnt ? prog->gs_out_loc[j] : 0);
            j++;
            reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC2(j < prog->gs_out_cnt ? prog->gs_out_loc[j] : 0);
            j++;
            reg |= A5XX_SP_GS_VPC_DST_REG_OUTLOC3(j < prog->gs_out_cnt ? prog->gs_out_loc[j] : 0);
            j++;
            *p++ = reg;
         }
      }

      /* 0xe65b = SP_GS_OBJ_FIRST_EXEC_OFFSET (always 0), then SP_GS_OBJ_START_LO/HI */
      emit_pkt4(&p, REG_A5XX_UNKNOWN_E65B, 1);
      *p++ = 0;

      emit_pkt4(&p, REG_A5XX_SP_GS_OBJ_START, 6);
      *p++ = (uint32_t)(prog->gs.shader_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->gs.shader_iova >> 32);
      *p++ = A5XX_SP_VS_PVT_MEM_PARAM_MEMSIZEPERITEM(prog->gs.pvtmem_per_fiber) |
             A5XX_SP_VS_PVT_MEM_PARAM_HWSTACKOFFSET(prog->gs.pvtmem_per_sp);
      *p++ = (uint32_t)(prog->gs.pvtmem_iova & 0xffffffffu);
      *p++ = (uint32_t)(prog->gs.pvtmem_iova >> 32);
      *p++ = A5XX_SP_VS_PVT_MEM_SIZE_TOTALPVTMEMSIZE(prog->gs.pvtmem_per_sp);
   }

   emit_pkt4(&p, REG_A5XX_HLSQ_UPDATE_CNTL, 1);
   *p++ = 0x020fffff;

   emit_pkt4(&p, REG_A5XX_VPC_GS_SIV_CNTL, 1);
   *p++ = 0x0000ffff;

   emit_pkt4(&p, REG_A5XX_SP_SP_CNTL, 1);
   *p++ = 0x00000010;

   uint32_t ij_cntl = 0;
   if (prog->ij_regid[0] != (63u << 2) || (!any_ij && prog->fs_total_in > 0))
      ij_cntl |= A5XX_GRAS_CNTL_IJ_PERSP_PIXEL;
   if (prog->ij_regid[1] != (63u << 2))
      ij_cntl |= A5XX_GRAS_CNTL_IJ_LINEAR_PIXEL;
   if (prog->ij_regid[2] != (63u << 2))
      ij_cntl |= A5XX_GRAS_CNTL_IJ_PERSP_CENTROID;
   if (prog->ij_regid[3] != (63u << 2))
      ij_cntl |= A5XX_GRAS_CNTL_IJ_LINEAR_CENTROID;
   if (prog->ij_regid[4] != (63u << 2))
      ij_cntl |= A5XX_GRAS_CNTL_IJ_PERSP_SAMPLE;
   if (prog->ij_regid[5] != (63u << 2))
      ij_cntl |= A5XX_GRAS_CNTL_IJ_LINEAR_SAMPLE;
   if (prog->fragcoord_compmask)
      ij_cntl |= A5XX_GRAS_CNTL_COORD_MASK(prog->fragcoord_compmask) |
                 A5XX_GRAS_CNTL_IJ_LINEAR_PIXEL;
   uint32_t rc1 = 0;
   if (prog->samp_mask_regid != (63u << 2))
      rc1 |= A5XX_RB_RENDER_CONTROL1_SAMPLEMASK;
   if (prog->face_regid != (63u << 2)) {
      ij_cntl |= A5XX_GRAS_CNTL_IJ_LINEAR_PIXEL;
      rc1 |= A5XX_RB_RENDER_CONTROL1_FACENESS;
   }
   if (prog->samp_id_regid != (63u << 2))
      rc1 |= A5XX_RB_RENDER_CONTROL1_SAMPLEID;
   if (prog->center_rhw_regid != (63u << 2)) {
      ij_cntl |= A5XX_GRAS_CNTL_IJ_LINEAR_PIXEL;
      rc1 |= A5XX_RB_RENDER_CONTROL1_CENTERRHW;
   }
   if (prog->fs_sample_shading)
      rc1 |= A5XX_RB_RENDER_CONTROL1_SAMPLEMODE(3);

   emit_pkt4(&p, REG_A5XX_GRAS_CNTL, 1);
   *p++ = ij_cntl;

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CONTROL0, 2);
   *p++ = ij_cntl;
   *p++ = rc1;

   emit_pkt4(&p, REG_A5XX_SP_FS_OUTPUT_REG(0), 8);
   for (unsigned i = 0; i < 8; i++) {
      *p++ = A5XX_SP_FS_OUTPUT_REG_REGID(prog->color_regid[i]);
   }

   emit_pkt4(&p, REG_A5XX_VPC_PACK, 1);
   *p++ = A5XX_VPC_PACK_NUMNONPOSVAR(prog->pos_loc) |
          A5XX_VPC_PACK_PSIZELOC(prog->writes_psize ? prog->psize_loc : 0xff);

   emit_pkt4(&p, REG_A5XX_VPC_VARYING_INTERP_MODE(0), 8);
   for (unsigned i = 0; i < 8; i++)
      *p++ = prog->vinterp[i];

   emit_pkt4(&p, REG_A5XX_VPC_VARYING_PS_REPL_MODE(0), 8);
   for (unsigned i = 0; i < 8; i++)
      *p++ = prog->vpsrepl[i];

   emit_pkt4(&p, REG_A5XX_VPC_FS_PRIMITIVEID_CNTL, 1);
   *p++ = A5XX_VPC_FS_PRIMITIVEID_CNTL_PRIMIDLOC(
      (!prog->has_gs) ? prog->fs_primid_loc : 0xffu);

   emit_pkt4(&p, REG_A5XX_GRAS_VS_CL_CNTL, 1);
   *p++ = A5XX_GRAS_VS_CL_CNTL_CLIP_MASK(prog->clip_mask) |
          A5XX_GRAS_VS_CL_CNTL_CULL_MASK(prog->cull_mask);

   uint8_t clip_cull_mask = prog->clip_mask | prog->cull_mask;
   emit_pkt4(&p, REG_A5XX_VPC_CLIP_CNTL, 1);
   *p++ = A5XX_VPC_CLIP_CNTL_CLIP_MASK(clip_cull_mask) |
          A5XX_VPC_CLIP_CNTL_CLIP_DIST_03_LOC(prog->clip0_loc) |
          A5XX_VPC_CLIP_CNTL_CLIP_DIST_47_LOC(prog->clip1_loc);

   emit_pkt4(&p, REG_A5XX_SP_VS_CONFIG_MAX_CONST, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_SP_FS_CONFIG_MAX_CONST, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_VFD_INDEX_OFFSET, 2);
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_PC_CLIP_CNTL, 1);
   *p++ = A5XX_PC_CLIP_CNTL_CLIP_MASK(clip_cull_mask);

   if (prog->has_gs) {
      uint32_t gs_max_vtx = prog->gs_max_vertices;
      uint32_t gs_inv = prog->gs_invocations;

      if (vs_instrlen > 0) {
         emit_pkt7(&p, CP_LOAD_STATE4, 3);
         *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
                CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
                CP_LOAD_STATE4_0_STATE_BLOCK(SB4_VS_SHADER) |
                CP_LOAD_STATE4_0_NUM_UNIT(vs_instrlen);
         *p++ = (uint32_t)(prog->vs.shader_iova & 0xffffffffu) |
                CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER);
         *p++ = (uint32_t)(prog->vs.shader_iova >> 32);
      }

      if (gs_instrlen > 0) {
         emit_pkt7(&p, CP_LOAD_STATE4, 3);
         *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
                CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
                CP_LOAD_STATE4_0_STATE_BLOCK(SB4_GS_SHADER) |
                CP_LOAD_STATE4_0_NUM_UNIT(gs_instrlen);
         *p++ = (uint32_t)(prog->gs.shader_iova & 0xffffffffu) |
                CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER);
         *p++ = (uint32_t)(prog->gs.shader_iova >> 32);
      }

      uint8_t gs_cc_mask = prog->gs_clip_mask | prog->gs_cull_mask;
      emit_pkt4(&p, REG_A5XX_VPC_GS_SIV_CNTL, 1);
      *p++ = prog->gs_writes_layer
                ? (A5XX_VPC_GS_SIV_CNTL_LAYERLOC(prog->gs_layer_loc) | 0xff00u)
                : 0x0000ffffu;

      emit_pkt4(&p, REG_A5XX_VPC_GS_PARAM, 1);
      *p++ = A5XX_VPC_GS_PARAM_MAX_VERTICES(gs_max_vtx) | (0xffu << 11);

      emit_pkt4(&p, REG_A5XX_VPC_GS_CLIP_CNTL, 1);
      *p++ = A5XX_VPC_GS_CLIP_CNTL_CLIP_MASK(gs_cc_mask) |
             A5XX_VPC_GS_CLIP_CNTL_CLIP_DIST_03_LOC(prog->gs_clip0_loc) |
             A5XX_VPC_GS_CLIP_CNTL_CLIP_DIST_47_LOC(prog->gs_clip1_loc);

      emit_pkt4(&p, REG_A5XX_VPC_GS_PACK, 1);
      *p++ = A5XX_VPC_GS_PACK_NUMNONPOSVAR(prog->gs_pos_loc) |
             A5XX_VPC_GS_PACK_PSIZELOC(prog->gs_writes_psize ? prog->gs_psize_loc : 0xff);

      emit_pkt4(&p, REG_A5XX_PC_GS_PRIM_VTX_CNTL, 1);
      *p++ = prog->gs_writes_psize ? A5XX_PC_GS_PRIM_VTX_CNTL_PSIZE : 0;

      emit_pkt4(&p, REG_A5XX_PC_GS_CLIP_CNTL, 1);
      *p++ = A5XX_PC_GS_CLIP_CNTL_CLIP_MASK(gs_cc_mask);

      emit_pkt4(&p, REG_A5XX_PC_GS_LAYERED, 1);
      *p++ = prog->gs_writes_layer ? A5XX_PC_GS_LAYERED_WRITES_LAYER : 0;

      emit_pkt4(&p, REG_A5XX_GRAS_SU_LAYERED, 1);
      *p++ = prog->gs_writes_layer ? A5XX_GRAS_SU_LAYERED_WRITES_LAYER : 0;

      emit_pkt4(&p, REG_A5XX_PC_GS_PARAM, 1);
      *p++ = A5XX_PC_GS_PARAM_MAX_VERTICES(gs_max_vtx) |
             A5XX_PC_GS_PARAM_INVOCATIONS(gs_inv) |
             A5XX_PC_GS_PARAM_PRIMTYPE((enum adreno_pa_su_sc_draw)prog->gs_primtype);

      emit_pkt4(&p, REG_A5XX_GRAS_GS_CL_CNTL, 1);
      *p++ = A5XX_GRAS_GS_CL_CNTL_CLIP_MASK(prog->gs_clip_mask) |
             A5XX_GRAS_GS_CL_CNTL_CULL_MASK(prog->gs_cull_mask);

      uint32_t gs_stride = prog->gs_max_loc ? prog->gs_max_loc : 1u;
      emit_pkt4(&p, REG_A5XX_PC_PRIMITIVE_CNTL, 1);
      *p++ = A5XX_PC_PRIMITIVE_CNTL_STRIDE_IN_VPC(gs_stride) |
             (prog->gs_reads_primid ? A5XX_PC_PRIMITIVE_CNTL_COUNT_PRIMITIVES : 0u) |
             (prog->primitive_restart ? A5XX_PC_PRIMITIVE_CNTL_PRIMITIVE_RESTART : 0u);

      emit_pkt4(&p, REG_A5XX_VPC_CNTL_0, 1);
      *p++ = A5XX_VPC_CNTL_0_STRIDE_IN_VPC(gs_stride) |
             (prog->fs_total_in > 0 ? A5XX_VPC_CNTL_0_VARYING : 0) |
             0x10000;
   } else {
      emit_pkt4(&p, REG_A5XX_VPC_GS_SIV_CNTL, 1);
      *p++ = 0x0000ffffu;
      emit_pkt4(&p, REG_A5XX_PC_GS_LAYERED, 1);
      *p++ = 0;
      emit_pkt4(&p, REG_A5XX_GRAS_SU_LAYERED, 1);
      *p++ = 0;
   }

   if (fs_instrlen > 0) {
      emit_pkt7(&p, CP_LOAD_STATE4, 3);
      *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
             CP_LOAD_STATE4_0_STATE_SRC(SS4_INDIRECT) |
             CP_LOAD_STATE4_0_STATE_BLOCK(SB4_FS_SHADER) |
             CP_LOAD_STATE4_0_NUM_UNIT(fs_instrlen);
      *p++ = (uint32_t)(prog->fs.shader_iova & 0xffffffffu) |
             CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER);
      *p++ = (uint32_t)(prog->fs.shader_iova >> 32);
   }

   if (prog->so_enable) {
      emit_pkt4(&p, REG_A5XX_VPC_SO_BUF_CNTL, 1);
      *p++ = prog->so_buf_cntl;
      for (unsigned i = 0; i < 4; i++) {
         emit_pkt4(&p, REG_A5XX_VPC_SO_BUFFER_STRIDE(i), 1);
         *p++ = prog->so_stride[i];
      }
      emit_pkt4(&p, REG_A5XX_VPC_SO_MAPPING_WPTR, 1);
      *p++ = A5XX_VPC_SO_MAPPING_WPTR_RESET;
      for (unsigned i = 0; i < prog->so_prog_cnt; i++) {
         emit_pkt4(&p, REG_A5XX_VPC_SO_PROG, 1);
         *p++ = prog->so_prog[i];
      }
   } else {
      emit_pkt4(&p, REG_A5XX_VPC_SO_BUF_CNTL, 1);
      *p++ = 0;
   }

   emit_pkt4(&p, REG_A5XX_TPL1_VS_TEX_COUNT, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_TPL1_HS_TEX_COUNT, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_TPL1_DS_TEX_COUNT, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_TPL1_GS_TEX_COUNT, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_TPL1_FS_TEX_COUNT, 1);
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gfx_consts(uint32_t *out, bool is_fs, uint32_t regid,
                           uint32_t sizedwords, const uint32_t *dwords)
{
   uint32_t *p = out;
   enum a4xx_state_block sb = is_fs ? SB4_FS_SHADER : SB4_VS_SHADER;
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + sizedwords);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(regid / 4) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(sizedwords / 4);
   *p++ = CP_LOAD_STATE4_1_EXT_SRC_ADDR(0) |
          CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (uint32_t i = 0; i < sizedwords; i++)
      *p++ = dwords[i];
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_viewport_scissor(uint32_t *out,
                                 float x, float y, float w, float h,
                                 float min_z, float max_z,
                                 uint32_t sc_x, uint32_t sc_y,
                                 uint32_t sc_w, uint32_t sc_h)
{
   uint32_t *p = out;
   float xscale = w * 0.5f;
   float xoffset = x + xscale;
   float yscale = h * 0.5f;
   float yoffset = y + yscale;
   float zscale = max_z - min_z;
   float zoffset = min_z;

   emit_pkt4(&p, REG_A5XX_GRAS_CL_VPORT_XOFFSET_0, 6);
   *p++ = f2u(xoffset);
   *p++ = f2u(xscale);
   *p++ = f2u(yoffset);
   *p++ = f2u(yscale);
   *p++ = f2u(zoffset);
   *p++ = f2u(zscale);

   float znear = min_z < max_z ? min_z : max_z;
   float zfar = min_z < max_z ? max_z : min_z;
   emit_pkt4(&p, REG_A5XX_GRAS_CL_VIEWPORT_ZCLAMP_NEAR_0, 2);
   *p++ = f2u(znear);
   *p++ = f2u(zfar);
   emit_pkt4(&p, REG_A5XX_RB_VIEWPORT_ZCLAMP_NEAR, 2);
   *p++ = f2u(znear);
   *p++ = f2u(zfar);

   uint32_t tl_x, tl_y, br_x, br_y;
   if (sc_w == 0 || sc_h == 0) {
      tl_x = 1; tl_y = 1; br_x = 0; br_y = 0;
   } else {
      tl_x = sc_x; tl_y = sc_y;
      br_x = sc_x + sc_w - 1;
      br_y = sc_y + sc_h - 1;
   }

   emit_pkt4(&p, REG_A5XX_GRAS_SC_SCREEN_SCISSOR_TL_0, 2);
   *p++ = A5XX_GRAS_SC_SCREEN_SCISSOR_TL_0_X(tl_x) |
          A5XX_GRAS_SC_SCREEN_SCISSOR_TL_0_Y(tl_y);
   *p++ = A5XX_GRAS_SC_SCREEN_SCISSOR_BR_0_X(br_x) |
          A5XX_GRAS_SC_SCREEN_SCISSOR_BR_0_Y(br_y);

   uint32_t vtl_x = tl_x, vtl_y = tl_y, vbr_x = br_x, vbr_y = br_y;
   if (sc_w > 0 && sc_h > 0 && w != 0.0f && h != 0.0f) {
      float vx0 = w >= 0.0f ? x : x + w;
      float vx1 = w >= 0.0f ? x + w : x;
      float vy0 = h >= 0.0f ? y : y + h;
      float vy1 = h >= 0.0f ? y + h : y;
      int ix0 = (int)(vx0 < 0.0f ? 0.0f : vx0);
      int iy0 = (int)(vy0 < 0.0f ? 0.0f : vy0);
      int ix1 = (int)(vx1) - 1;
      int iy1 = (int)(vy1) - 1;
      if (ix0 > (int)vtl_x) vtl_x = (uint32_t)ix0;
      if (iy0 > (int)vtl_y) vtl_y = (uint32_t)iy0;
      if (ix1 < (int)vbr_x) vbr_x = ix1 < 0 ? 0u : (uint32_t)ix1;
      if (iy1 < (int)vbr_y) vbr_y = iy1 < 0 ? 0u : (uint32_t)iy1;
      if (vtl_x > vbr_x || vtl_y > vbr_y) {
         vtl_x = 1; vtl_y = 1; vbr_x = 0; vbr_y = 0;
      }
   }

   emit_pkt4(&p, REG_A5XX_GRAS_SC_VIEWPORT_SCISSOR_TL_0, 2);
   *p++ = A5XX_GRAS_SC_VIEWPORT_SCISSOR_TL_0_X(vtl_x) |
          A5XX_GRAS_SC_VIEWPORT_SCISSOR_TL_0_Y(vtl_y);
   *p++ = A5XX_GRAS_SC_VIEWPORT_SCISSOR_BR_0_X(vbr_x) |
          A5XX_GRAS_SC_VIEWPORT_SCISSOR_BR_0_Y(vbr_y);

   return (unsigned)(p - out);
}

extern "C" bool
tu_a5xx_hw_vk_to_tex_fmt(uint32_t vk_format, uint32_t *out_fmt,
                         uint32_t *out_swap, bool *out_srgb,
                         uint32_t *out_swiz)
{
   enum pipe_format pfmt = vk_format_to_pipe_format((VkFormat)vk_format);
   struct tu_a5xx_fmt_info info;
   *out_swap = WZYX;
   *out_srgb = false;
   *out_swiz = SWIZ_XYZW;
   if (tu_a5xx_lookup_fmt(pfmt, &info) && info.has_tex) {
      *out_fmt = info.tex;
      *out_swap = info.tex_swap;
      *out_srgb = util_format_is_srgb(pfmt);
      *out_swiz = info.tex_swiz;
      return true;
   }
   *out_fmt = TFMT5_8_8_8_8_UNORM;
   return false;
}

static void
a5xx_buffer_iova_offset(uint32_t elem_size, uint64_t iova,
                        uint64_t *out_base_iova, uint32_t *out_texel_offset)
{
   uint64_t base_iova = iova;
   uint32_t texel_offset = 0;
   if (iova & 0x3full) {
      if (!elem_size)
         elem_size = 4u;
      base_iova = iova & ~0x3full;
      uint32_t align_off = (uint32_t)(iova & 0x3full);
      texel_offset = align_off / elem_size;
      if (texel_offset * elem_size != align_off) {
         for (unsigned iter = 0; iter < 2; iter++) {
            base_iova -= 0x40;
            align_off += 0x40;
            texel_offset = align_off / elem_size;
            if (texel_offset * elem_size == align_off)
               break;
         }
      }
   }
   *out_base_iova = base_iova;
   *out_texel_offset = texel_offset;
}

extern "C" unsigned
tu_a5xx_hw_emit_storage_image(uint32_t *out,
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
                              bool is_3d)
{
   uint32_t *p = out;
   uint32_t fmt = 0, swap = WZYX, swiz = 0;
   bool srgb = false;
   tu_a5xx_hw_vk_to_tex_fmt(vk_format, &fmt, &swap, &srgb, &swiz);
   uint32_t rb_fmt = 0, ibo_swap = swap;
   if (tu_a5xx_hw_vk_to_rb_fmt(vk_format, &rb_fmt, &ibo_swap))
      swap = ibo_swap;

   /* On Adreno 505, ldib.typed / stib.typed silently drop writes for 2-channel
    * (RG8/RG16/RG32) TFMT5 values in A5XX_SSBO_1_0_FMT, while mapping them to
    * 4-channel RGBA formats overflows past the texel width into adjacent
    * texels/rows.  Lower them in NIR to exact-byte-width raw unsigned integer
    * formats instead (and RGBA8_SNORM -> TFMT5_32_UINT):
    *   RG8  (2B) -> TFMT5_16_UINT
    *   RG16 (4B) -> TFMT5_32_UINT
    *   RG32 (8B) -> TFMT5_16_16_16_16_UINT
    */
   uint32_t ibo_fmt = fmt;
   switch (ibo_fmt) {
   case TFMT5_8_8_UNORM:
   case TFMT5_8_8_SNORM:
   case TFMT5_8_8_UINT:
   case TFMT5_8_8_SINT:
      ibo_fmt = TFMT5_16_UINT;
      break;
   case TFMT5_8_8_8_8_SNORM:
   case TFMT5_16_16_UNORM:
   case TFMT5_16_16_SNORM:
   case TFMT5_16_16_FLOAT:
   case TFMT5_16_16_SINT:
   case TFMT5_16_16_UINT:
      ibo_fmt = TFMT5_32_UINT;
      break;
   case TFMT5_32_32_FLOAT:
   case TFMT5_32_32_UINT:
   case TFMT5_32_32_SINT:
      ibo_fmt = TFMT5_16_16_16_16_UINT;
      break;
   default: break;
   }

   enum a4xx_state_block texsb = (stage == 0) ? SB4_VS_TEX :
                                 (stage == 1) ? SB4_FS_TEX :
                                 (stage == 3) ? SB4_GS_TEX :
                                 (stage == 4) ? SB4_HS_TEX :
                                 (stage == 5) ? SB4_DS_TEX : SB4_CS_TEX;
   enum a4xx_state_block imgsb = (stage == 2) ? SB4_CS_SSBO : SB4_SSBO;
   uint32_t aligned_array_pitch = (array_pitch + 4095u) & ~4095u;

   bool is_buf = (height == 0 && depth == 0 && !is_3d);
   uint32_t tw = is_buf ? (width & 0x7fffu) : width;
   uint32_t th = is_buf ? (width >> 15) : height;

   /* Texture descriptor for imageLoad() */
   if (tex_slot != 0xffu) {
      uint64_t tex_iova = iova;
      uint32_t tex_start_off = 0;
      if (is_buf)
         a5xx_buffer_iova_offset(cpp, iova, &tex_iova, &tex_start_off);
      emit_pkt7(&p, CP_LOAD_STATE4, 3 + 12);
      *p++ = CP_LOAD_STATE4_0_DST_OFF(tex_slot) |
             CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
             CP_LOAD_STATE4_0_STATE_BLOCK(texsb) |
             CP_LOAD_STATE4_0_NUM_UNIT(1);
      *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
             CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
      *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
      *p++ = A5XX_TEX_CONST_0_FMT((enum a5xx_tex_fmt)fmt) | swiz |
             (srgb ? A5XX_TEX_CONST_0_SRGB : 0);
      *p++ = A5XX_TEX_CONST_1_WIDTH(tw) |
             A5XX_TEX_CONST_1_HEIGHT(th);
      *p++ = A5XX_TEX_CONST_2_TYPE(is_3d ? A5XX_TEX_3D : (is_buf ? A5XX_TEX_BUFFER : A5XX_TEX_2D)) |
             (is_buf ? (A5XX_TEX_CONST_2_BUFFER | ((tex_start_off & 0x3fu) << 16)) : 0u) |
             A5XX_TEX_CONST_2_PITCHALIGN(0) |
             A5XX_TEX_CONST_2_PITCH(is_buf ? 0u : pitch);
      *p++ = A5XX_TEX_CONST_3_ARRAY_PITCH(is_buf ? 0u : aligned_array_pitch) |
             (is_3d ? A5XX_TEX_CONST_3_MIN_LAYERSZ(aligned_array_pitch) : 0);
      *p++ = (uint32_t)(tex_iova & 0xffffffffu);
      *p++ = (uint32_t)(tex_iova >> 32) | A5XX_TEX_CONST_5_DEPTH(depth);
      *p++ = 0;
      *p++ = 0;
      *p++ = 0;
      *p++ = 0;
      *p++ = 0;
      *p++ = 0;
   }

   /* SSBO descriptor for imageStore() / imageSize() */
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 4);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(ssbo_slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(imgsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   /* On a5xx, ST4_UBO supplies the 64-bit base address, leaving ST4_SHADER
    * dword 0 unused by hardware. Store a BGRA swap flag (swap == WXYZ) here
    * because ldib.typed ignores A5XX_SSBO_1_0_SWAP while stib.typed honors it.
    */
   *p++ = (swap == WXYZ) ? 1u : 0u;
   *p++ = A5XX_SSBO_0_1_PITCH(is_buf ? 0u : pitch);
   *p++ = A5XX_SSBO_0_2_ARRAY_PITCH(is_buf ? 0u : aligned_array_pitch);
   *p++ = A5XX_SSBO_0_3_CPP(cpp);

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(ssbo_slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(imgsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   uint32_t sw = is_buf ? (width & 0xffffu) : width;
   uint32_t sh = is_buf ? (width >> 16) : height;
   *p++ = A5XX_SSBO_1_0_FMT((enum a5xx_tex_fmt)ibo_fmt) |
          A5XX_SSBO_1_0_SWAP((enum a3xx_color_swap)swap) |
          A5XX_SSBO_1_0_WIDTH(sw);
   *p++ = A5XX_SSBO_1_1_HEIGHT(sh) |
          A5XX_SSBO_1_1_DEPTH(depth);

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(ssbo_slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(imgsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_UBO) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   *p++ = (uint32_t)(iova & 0xffffffffu);
   *p++ = (uint32_t)(iova >> 32);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_null_sampled_image(uint32_t *out, uint32_t stage, uint32_t slot)
{
   uint32_t *p = out;
   enum a4xx_state_block texsb = (stage == 0) ? SB4_VS_TEX :
                                 (stage == 1) ? SB4_FS_TEX :
                                 (stage == 3) ? SB4_GS_TEX :
                                 (stage == 4) ? SB4_HS_TEX :
                                 (stage == 5) ? SB4_DS_TEX : SB4_CS_TEX;
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 12);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(texsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (unsigned i = 0; i < 12; i++)
      *p++ = 0;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_null_storage_image(uint32_t *out, uint32_t ssbo_slot,
                                   uint32_t tex_slot, uint32_t stage)
{
   uint32_t *p = out;
   enum a4xx_state_block texsb = (stage == 0) ? SB4_VS_TEX :
                                 (stage == 1) ? SB4_FS_TEX :
                                 (stage == 3) ? SB4_GS_TEX :
                                 (stage == 4) ? SB4_HS_TEX :
                                 (stage == 5) ? SB4_DS_TEX : SB4_CS_TEX;
   enum a4xx_state_block imgsb = (stage == 2) ? SB4_CS_SSBO : SB4_SSBO;

   if (tex_slot != 0xffu) {
      emit_pkt7(&p, CP_LOAD_STATE4, 3 + 12);
      *p++ = CP_LOAD_STATE4_0_DST_OFF(tex_slot) |
             CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
             CP_LOAD_STATE4_0_STATE_BLOCK(texsb) |
             CP_LOAD_STATE4_0_NUM_UNIT(1);
      *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
             CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
      *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
      for (unsigned i = 0; i < 12; i++)
         *p++ = 0;
   }

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 4);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(ssbo_slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(imgsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (unsigned i = 0; i < 4; i++)
      *p++ = 0;

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(ssbo_slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(imgsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   *p++ = 0;
   *p++ = 0;

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(ssbo_slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(imgsb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_UBO) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   *p++ = 0;
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_blit_2d(uint32_t *out,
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
                        uint32_t w, uint32_t h)
{
   uint32_t *p = out;
   enum a5xx_color_fmt fmt = (cpp == 1) ? RB5_R8_UNORM
                           : (cpp == 2) ? RB5_R8G8_UNORM
                           : (cpp == 4) ? RB5_R8G8B8A8_UNORM
                           : (cpp == 8) ? RB5_R32G32_UINT
                                        : RB5_R32G32B32A32_UINT;
   uint32_t hbb = highest_bank_bit > 13 ? highest_bank_bit - 13 : 0;
   uint32_t blit_cntl = A5XX_RB_2D_BLIT_CNTL_ROP(ROP_COPY) |
                        A5XX_RB_2D_BLIT_CNTL_IFMT(cpp >= 8 ? R2D_INT32 : R2D_UNORM8) |
                        A5XX_RB_2D_BLIT_CNTL_UNK31;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   /* Match fd5_emit_sysmem_prep(): BLIT2D requires bypass CCU layout, otherwise
    * stale GMEM CCU offset/cache-size leaks uninitialized GMEM SRAM into dst.
    */
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_COLOR;
   emit_pkt4(&p, REG_A5XX_UCHE_CACHE_INVALIDATE_MIN, 5);
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000012;
   emit_pkt4(&p, REG_A5XX_RB_CCU_CNTL, 1);
   *p++ = A5XX_RB_CCU_CNTL_COLOR_OFFSET(32u * num_sp_cores);

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x00000008;
   emit_pkt4(&p, REG_A5XX_RB_2D_BLIT_CNTL, 1);
   *p++ = blit_cntl;
   emit_pkt4(&p, REG_A5XX_GRAS_2D_BLIT_CNTL, 1);
   *p++ = blit_cntl;
   emit_pkt4(&p, REG_A5XX_UNKNOWN_2184, 1);
   *p++ = 0x00000009;
   emit_pkt4(&p, REG_A5XX_RB_CNTL, 1);
   *p++ = A5XX_RB_CNTL_BYPASS;
   emit_pkt4(&p, REG_A5XX_RB_MODE_CNTL, 1);
   *p++ = A5XX_RB_MODE_CNTL_HIGHESTBANKBIT(hbb);
   emit_pkt4(&p, REG_A5XX_SP_MODE_CNTL, 1);
   *p++ = A5XX_SP_MODE_CNTL_CONSTANT_DEMOTION_ENABLE | 0x8;
   emit_pkt4(&p, REG_A5XX_TPL1_MODE_CNTL, 1);
   *p++ = 0x00000244 | A5XX_TPL1_MODE_CNTL_HIGHESTBANKBIT(hbb);
   emit_pkt4(&p, REG_A5XX_HLSQ_MODE_CNTL, 1);
   *p++ = 0x00000002;
   emit_pkt4(&p, REG_A5XX_GRAS_CL_CNTL, 1);
   *p++ = 0x00000181;

   emit_pkt4(&p, REG_A5XX_TPL1_TP_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_TPL1_TP_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_TPL1_TP_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_TPL1_TP_DEST_MSAA_CNTL_MSAA_DISABLE;
   emit_pkt4(&p, REG_A5XX_RB_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_RB_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_RB_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_RB_DEST_MSAA_CNTL_MSAA_DISABLE;
   emit_pkt4(&p, REG_A5XX_GRAS_SC_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_GRAS_SC_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_GRAS_SC_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_GRAS_SC_DEST_MSAA_CNTL_MSAA_DISABLE;
   emit_pkt4(&p, REG_A5XX_RB_WINDOW_OFFSET, 1);
   *p++ = 0;
   emit_pkt4(&p, REG_A5XX_GRAS_SC_WINDOW_SCISSOR_TL, 2);
   *p++ = 0;
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_BR_X(0x3fff) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_BR_Y(0x3fff);
   emit_pkt4(&p, REG_A5XX_GRAS_SC_SCREEN_SCISSOR_TL_0, 2);
   *p++ = 0;
   *p++ = A5XX_GRAS_SC_SCREEN_SCISSOR_BR_0_X(0x3fff) |
          A5XX_GRAS_SC_SCREEN_SCISSOR_BR_0_Y(0x3fff);

   emit_pkt7(&p, CP_SET_RENDER_MODE, 1);
   *p++ = CP_SET_RENDER_MODE_0_MODE(BLIT2D);

   emit_pkt4(&p, REG_A5XX_RB_2D_SRC_INFO, 9);
   *p++ = A5XX_RB_2D_SRC_INFO_COLOR_FORMAT(fmt) |
          A5XX_RB_2D_SRC_INFO_TILE_MODE((enum a5xx_tile_mode)src_tile) |
          A5XX_RB_2D_SRC_INFO_COLOR_SWAP(WZYX);
   *p++ = (uint32_t)(src_iova & 0xffffffffu);
   *p++ = (uint32_t)(src_iova >> 32);
   *p++ = A5XX_RB_2D_SRC_SIZE_PITCH(src_pitch) |
          A5XX_RB_2D_SRC_SIZE_ARRAY_PITCH(src_size);
   *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_2D_SRC_INFO, 1);
   *p++ = A5XX_GRAS_2D_SRC_INFO_COLOR_FORMAT(fmt) |
          A5XX_GRAS_2D_SRC_INFO_TILE_MODE((enum a5xx_tile_mode)src_tile) |
          A5XX_GRAS_2D_SRC_INFO_COLOR_SWAP(WZYX);

   emit_pkt4(&p, REG_A5XX_RB_2D_DST_INFO, 9);
   *p++ = A5XX_RB_2D_DST_INFO_COLOR_FORMAT(fmt) |
          A5XX_RB_2D_DST_INFO_TILE_MODE((enum a5xx_tile_mode)dst_tile) |
          A5XX_RB_2D_DST_INFO_COLOR_SWAP(WZYX);
   *p++ = (uint32_t)(dst_iova & 0xffffffffu);
   *p++ = (uint32_t)(dst_iova >> 32);
   *p++ = A5XX_RB_2D_DST_SIZE_PITCH(dst_pitch) |
          A5XX_RB_2D_DST_SIZE_ARRAY_PITCH(dst_size);
   *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;

   emit_pkt4(&p, REG_A5XX_GRAS_2D_DST_INFO, 1);
   *p++ = A5XX_GRAS_2D_DST_INFO_COLOR_FORMAT(fmt) |
          A5XX_GRAS_2D_DST_INFO_TILE_MODE((enum a5xx_tile_mode)dst_tile) |
          A5XX_GRAS_2D_DST_INFO_COLOR_SWAP(WZYX);

   emit_pkt4(&p, REG_A5XX_TPL1_A2D_SRC_TEXTURE_INFO, 5);
   *p++ = A5XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_FORMAT(fmt) |
          A5XX_TPL1_A2D_SRC_TEXTURE_INFO_TILE_MODE((enum a5xx_tile_mode)src_tile) |
          A5XX_TPL1_A2D_SRC_TEXTURE_INFO_COLOR_SWAP(WZYX);
   *p++ = A5XX_TPL1_A2D_SRC_TEXTURE_SIZE_WIDTH(src_w) |
          A5XX_TPL1_A2D_SRC_TEXTURE_SIZE_HEIGHT(src_h);
   *p++ = (uint32_t)(src_iova & 0xffffffffu);
   *p++ = (uint32_t)(src_iova >> 32);
   *p++ = A5XX_TPL1_A2D_SRC_TEXTURE_PITCH_PITCH(src_pitch);

   emit_pkt4(&p, REG_A5XX_SP_A2D_OUTPUT_INFO, 1);
   *p++ = A5XX_SP_A2D_OUTPUT_INFO_IFMT_TYPE(cpp >= 8 ? OUTPUT_IFMT_2D_UINT : OUTPUT_IFMT_2D_FLOAT) |
          A5XX_SP_A2D_OUTPUT_INFO_COLOR_FORMAT(fmt);

   emit_pkt7(&p, CP_BLIT, 5);
   *p++ = CP_BLIT_0_OP(BLIT_OP_SCALE);
   *p++ = CP_BLIT_1_SRC_X1(sx) | CP_BLIT_1_SRC_Y1(sy);
   *p++ = CP_BLIT_2_SRC_X2(sx + w - 1) | CP_BLIT_2_SRC_Y2(sy + h - 1);
   *p++ = CP_BLIT_3_DST_X1(dx) | CP_BLIT_3_DST_Y1(dy);
   *p++ = CP_BLIT_4_DST_X2(dx + w - 1) | CP_BLIT_4_DST_Y2(dy + h - 1);

   emit_pkt7(&p, CP_SET_RENDER_MODE, 1);
   *p++ = CP_SET_RENDER_MODE_0_MODE(END2D);

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   /* Restore preamble mode registers */
   emit_pkt4(&p, REG_A5XX_RB_MODE_CNTL, 1);
   *p++ = 0x00000040 | A5XX_RB_MODE_CNTL_HIGHESTBANKBIT(hbb);
   emit_pkt4(&p, REG_A5XX_SP_MODE_CNTL, 1);
   *p++ = A5XX_SP_MODE_CNTL_SSBO_CONSTS_ENABLE |
          A5XX_SP_MODE_CNTL_CONSTANT_DEMOTION_ENABLE | 0x8;
   emit_pkt4(&p, REG_A5XX_TPL1_MODE_CNTL, 1);
   /* Bit 4 (0x10): round float array layer coordinate to nearest int per Vulkan. */
   *p++ = 0x00000454 | A5XX_TPL1_MODE_CNTL_HIGHESTBANKBIT(hbb);
   emit_pkt4(&p, REG_A5XX_HLSQ_MODE_CNTL, 1);
   *p++ = A5XX_HLSQ_MODE_CNTL_SSBO_CONSTS_ENABLE;
   emit_pkt4(&p, REG_A5XX_GRAS_CL_CNTL, 1);
   *p++ = A5XX_GRAS_CL_CNTL_ZERO_GB_SCALE_Z;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   return (unsigned)(p - out);
}

static enum a4xx_state_block
stage_to_tex_sb(uint32_t stage)
{
   switch (stage) {
   case 0: return SB4_VS_TEX;
   case 1: return SB4_FS_TEX;
   case 3: return SB4_GS_TEX;
   case 4: return SB4_HS_TEX;
   case 5: return SB4_DS_TEX;
   default: return SB4_CS_TEX;
   }
}

static enum a5xx_tex_clamp
vk_addr_to_a5xx_clamp(uint32_t addr)
{
   switch (addr) {
   case 0: return A5XX_TEX_REPEAT;               /* VK_SAMPLER_ADDRESS_MODE_REPEAT */
   case 1: return A5XX_TEX_MIRROR_REPEAT;        /* VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT */
   case 2: return A5XX_TEX_CLAMP_TO_EDGE;        /* VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE */
   case 3: return A5XX_TEX_CLAMP_TO_BORDER;      /* VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER */
   case 4: return A5XX_TEX_MIRROR_CLAMP;         /* VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE */
   default: return A5XX_TEX_CLAMP_TO_EDGE;
   }
}

extern "C" unsigned
tu_a5xx_hw_emit_sampler(uint32_t *out, uint32_t stage, uint32_t slot,
                        uint32_t mag_filter, uint32_t min_filter,
                        uint32_t mipmap_mode,
                        uint32_t addr_u, uint32_t addr_v, uint32_t addr_w,
                        float mip_lod_bias, float min_lod, float max_lod,
                        bool compare_enable, uint32_t compare_op,
                        bool unnorm_coords,
                        bool aniso_enable, float max_aniso,
                        uint32_t bcolor_offset)
{
   uint32_t *p = out;
   enum a4xx_state_block sb = stage_to_tex_sb(stage);
   unsigned aniso = 0;
   if (aniso_enable && max_aniso > 1.0f) {
      unsigned a = (unsigned)max_aniso;
      if (a > 16u)
         a = 16u;
      /* Map [2,4,8,16] -> [1,2,3,4] matching fd5_sampler_state_create. */
      unsigned v = a >> 1;
      while (v) {
         aniso++;
         v >>= 1;
      }
      if (aniso > 4u)
         aniso = 4u;
   }
   enum a5xx_tex_filter mag = mag_filter ? (aniso ? A5XX_TEX_ANISO : A5XX_TEX_LINEAR) : A5XX_TEX_NEAREST;
   enum a5xx_tex_filter min = min_filter ? (aniso ? A5XX_TEX_ANISO : A5XX_TEX_LINEAR) : A5XX_TEX_NEAREST;
   uint32_t samp0 =
      (mipmap_mode ? A5XX_TEX_SAMP_0_MIPFILTER_LINEAR_NEAR : 0) |
      A5XX_TEX_SAMP_0_XY_MAG(mag) |
      A5XX_TEX_SAMP_0_XY_MIN(min) |
      A5XX_TEX_SAMP_0_ANISO((enum a5xx_tex_aniso)aniso) |
      A5XX_TEX_SAMP_0_WRAP_S(vk_addr_to_a5xx_clamp(addr_u)) |
      A5XX_TEX_SAMP_0_WRAP_T(vk_addr_to_a5xx_clamp(addr_v)) |
      A5XX_TEX_SAMP_0_WRAP_R(vk_addr_to_a5xx_clamp(addr_w)) |
      A5XX_TEX_SAMP_0_LOD_BIAS(mip_lod_bias);
   float cl_min_lod = min_lod < 0.0f ? 0.0f : (min_lod > (4095.0f / 256.0f) ? (4095.0f / 256.0f) : min_lod);
   float cl_max_lod = max_lod < 0.0f ? 0.0f : (max_lod > (4095.0f / 256.0f) ? (4095.0f / 256.0f) : max_lod);
   uint32_t samp1 =
      (unnorm_coords ? A5XX_TEX_SAMP_1_UNNORM_COORDS : 0) |
      A5XX_TEX_SAMP_1_MIN_LOD(cl_min_lod) |
      A5XX_TEX_SAMP_1_MAX_LOD(cl_max_lod);
   if (compare_enable)
      samp1 |= A5XX_TEX_SAMP_1_COMPARE_FUNC((enum adreno_compare_func)compare_op);

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 4);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_SHADER) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   *p++ = samp0;
   *p++ = samp1;
   *p++ = A5XX_TEX_SAMP_2_BCOLOR_OFFSET(bcolor_offset);
   *p++ = 0;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_border_color_base(uint32_t *out, bool is_cs,
                                  uint64_t base_iova)
{
   uint32_t *p = out;
   uint32_t reg = is_cs ? REG_A5XX_TPL1_CS_BORDER_COLOR_BASE
                        : REG_A5XX_TPL1_GFX_BORDER_COLOR_BASE;
   emit_pkt4(&p, reg, 2);
   *p++ = (uint32_t)(base_iova & 0xffffffffu);
   *p++ = (uint32_t)(base_iova >> 32);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_write_timestamp(uint32_t *out, uint64_t result_iova,
                                uint64_t avail_iova, uint64_t ts_addr)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CACHE_FLUSH_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt7(&p, CP_REG_TO_MEM, 3);
   *p++ = CP_REG_TO_MEM_0_REG(REG_A5XX_RBBM_ALWAYSON_COUNTER_LO) |
          CP_REG_TO_MEM_0_CNT(2) |
          CP_REG_TO_MEM_0_IS_64B;
   *p++ = (uint32_t)(result_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_iova >> 32);

   emit_pkt7(&p, CP_MEM_WRITE, 4);
   *p++ = (uint32_t)(avail_iova & 0xffffffffu);
   *p++ = (uint32_t)(avail_iova >> 32);
   *p++ = 1u;
   *p++ = 0u;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_occlusion_begin(uint32_t *out, uint64_t begin_iova)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_RB_SAMPLE_COUNT_CONTROL, 1);
   *p++ = A5XX_RB_SAMPLE_COUNT_CONTROL_COPY;
   emit_pkt4(&p, REG_A5XX_RB_SAMPLE_COUNT_ADDR, 2);
   *p++ = (uint32_t)(begin_iova & 0xffffffffu);
   *p++ = (uint32_t)(begin_iova >> 32);
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = ZPASS_DONE;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_occlusion_end(uint32_t *out, uint64_t begin_iova,
                              uint64_t end_iova, uint64_t result_iova,
                              uint64_t avail_iova)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_MEM_WRITE, 4);
   *p++ = (uint32_t)(end_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_iova >> 32);
   *p++ = 0xffffffffu;
   *p++ = 0xffffffffu;

   emit_pkt7(&p, CP_WAIT_MEM_WRITES, 0);

   emit_pkt4(&p, REG_A5XX_RB_SAMPLE_COUNT_CONTROL, 1);
   *p++ = A5XX_RB_SAMPLE_COUNT_CONTROL_COPY;
   emit_pkt4(&p, REG_A5XX_RB_SAMPLE_COUNT_ADDR, 2);
   *p++ = (uint32_t)(end_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_iova >> 32);
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = ZPASS_DONE;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt7(&p, CP_WAIT_REG_MEM, 6);
   *p++ = 0x00000014u;
   *p++ = (uint32_t)(end_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_iova >> 32);
   *p++ = 0xffffffffu;
   *p++ = 0xffffffffu;
   *p++ = 0x00000010u;

   /* result += end - begin */
   emit_pkt7(&p, CP_MEM_TO_MEM, 9);
   *p++ = CP_MEM_TO_MEM_0_DOUBLE | CP_MEM_TO_MEM_0_NEG_C;
   *p++ = (uint32_t)(result_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_iova >> 32);
   *p++ = (uint32_t)(result_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_iova >> 32);
   *p++ = (uint32_t)(end_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_iova >> 32);
   *p++ = (uint32_t)(begin_iova & 0xffffffffu);
   *p++ = (uint32_t)(begin_iova >> 32);

   emit_pkt7(&p, CP_MEM_WRITE, 4);
   *p++ = (uint32_t)(avail_iova & 0xffffffffu);
   *p++ = (uint32_t)(avail_iova >> 32);
   *p++ = 1u;
   *p++ = 0u;
   return (unsigned)(p - out);
}

static uint32_t
a5xx_compose_swiz(uint32_t base_swiz,
                  uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
   uint32_t base[4] = {
      (base_swiz & A5XX_TEX_CONST_0_SWIZ_X__MASK) >> A5XX_TEX_CONST_0_SWIZ_X__SHIFT,
      (base_swiz & A5XX_TEX_CONST_0_SWIZ_Y__MASK) >> A5XX_TEX_CONST_0_SWIZ_Y__SHIFT,
      (base_swiz & A5XX_TEX_CONST_0_SWIZ_Z__MASK) >> A5XX_TEX_CONST_0_SWIZ_Z__SHIFT,
      (base_swiz & A5XX_TEX_CONST_0_SWIZ_W__MASK) >> A5XX_TEX_CONST_0_SWIZ_W__SHIFT,
   };
   uint32_t req[4] = { r, g, b, a };
   uint32_t out[4];
   for (int i = 0; i < 4; i++) {
      switch (req[i]) {
      case 0: out[i] = base[i]; break;
      case 1: out[i] = A5XX_TEX_ZERO; break;
      case 2: out[i] = A5XX_TEX_ONE; break;
      case 3: out[i] = base[0]; break;
      case 4: out[i] = base[1]; break;
      case 5: out[i] = base[2]; break;
      case 6: out[i] = base[3]; break;
      default: out[i] = base[i]; break;
      }
   }
   return A5XX_TEX_CONST_0_SWIZ_X((enum a5xx_tex_swiz)out[0]) |
          A5XX_TEX_CONST_0_SWIZ_Y((enum a5xx_tex_swiz)out[1]) |
          A5XX_TEX_CONST_0_SWIZ_Z((enum a5xx_tex_swiz)out[2]) |
          A5XX_TEX_CONST_0_SWIZ_W((enum a5xx_tex_swiz)out[3]);
}

extern "C" unsigned
tu_a5xx_hw_emit_sampled_image(uint32_t *out, uint32_t stage, uint32_t slot,
                              uint32_t vk_format,
                              uint32_t tex_type,
                              uint32_t width, uint32_t height, uint32_t depth,
                              uint32_t pitch, uint32_t array_pitch,
                              uint32_t min_layersz,
                              uint32_t mip_levels, uint32_t pitch_align,
                              uint32_t samples,
                              uint32_t comp_r, uint32_t comp_g,
                              uint32_t comp_b, uint32_t comp_a,
                              uint64_t iova, bool is_depth)
{
   uint32_t *p = out;
   enum a4xx_state_block sb = stage_to_tex_sb(stage);
   uint32_t fmt = 0, swap = WZYX, swiz = 0;
   bool srgb = false;
   if (vk_format == 124 /* D16_UNORM */) {
      fmt = TFMT5_16_UNORM;
      swiz = A5XX_TEX_CONST_0_SWIZ_X(A5XX_TEX_X) |
             A5XX_TEX_CONST_0_SWIZ_Y(A5XX_TEX_ZERO) |
             A5XX_TEX_CONST_0_SWIZ_Z(A5XX_TEX_ZERO) |
             A5XX_TEX_CONST_0_SWIZ_W(A5XX_TEX_ONE);
   } else if (vk_format == 125 /* X8_D24_UNORM_PACK32 */ ||
              vk_format == 129 /* D24_UNORM_S8_UINT */) {
      fmt = TFMT5_X8Z24_UNORM;
      swiz = A5XX_TEX_CONST_0_SWIZ_X(A5XX_TEX_X) |
             A5XX_TEX_CONST_0_SWIZ_Y(A5XX_TEX_ZERO) |
             A5XX_TEX_CONST_0_SWIZ_Z(A5XX_TEX_ZERO) |
             A5XX_TEX_CONST_0_SWIZ_W(A5XX_TEX_ONE);
   } else if (vk_format == 126 /* D32_SFLOAT */ ||
              vk_format == 130 /* D32_SFLOAT_S8_UINT */) {
      fmt = TFMT5_32_FLOAT;
      swiz = A5XX_TEX_CONST_0_SWIZ_X(A5XX_TEX_X) |
             A5XX_TEX_CONST_0_SWIZ_Y(A5XX_TEX_ZERO) |
             A5XX_TEX_CONST_0_SWIZ_Z(A5XX_TEX_ZERO) |
             A5XX_TEX_CONST_0_SWIZ_W(A5XX_TEX_ONE);
   } else {
      tu_a5xx_hw_vk_to_tex_fmt(vk_format, &fmt, &swap, &srgb, &swiz);
   }
   swiz = a5xx_compose_swiz(swiz, comp_r, comp_g, comp_b, comp_a);
   uint32_t aligned_array_pitch = (array_pitch + 4095u) & ~4095u;
   enum a5xx_tile_mode tm = is_depth ? TILE5_3 : TILE5_LINEAR;

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 12);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(slot) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(1);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   enum a3xx_msaa_samples msaa = MSAA_ONE;
   if (samples >= 8) msaa = MSAA_EIGHT;
   else if (samples >= 4) msaa = MSAA_FOUR;
   else if (samples >= 2) msaa = MSAA_TWO;
   *p++ = A5XX_TEX_CONST_0_FMT((enum a5xx_tex_fmt)fmt) | swiz |
          A5XX_TEX_CONST_0_SAMPLES(msaa) |
          A5XX_TEX_CONST_0_MIPLVLS(mip_levels > 0 ? mip_levels - 1 : 0) |
          A5XX_TEX_CONST_0_TILE_MODE(tm) |
          (srgb ? A5XX_TEX_CONST_0_SRGB : 0);
   bool is_buf = (height == 0 && depth == 0 && tex_type != A5XX_TEX_3D);
   uint32_t tw = is_buf ? (width & 0x7fffu) : width;
   uint32_t th = is_buf ? (width >> 15) : height;
   uint64_t base_iova = iova;
   uint32_t texel_offset = 0;
   if (is_buf && (iova & 0x3full)) {
      enum pipe_format pf = vk_format_to_pipe_format((VkFormat)vk_format);
      uint32_t elem_size = pf != PIPE_FORMAT_NONE ? util_format_get_blocksize(pf) : 4u;
      a5xx_buffer_iova_offset(elem_size, iova, &base_iova, &texel_offset);
   }
   *p++ = A5XX_TEX_CONST_1_WIDTH(tw) |
          A5XX_TEX_CONST_1_HEIGHT(th);
   *p++ = A5XX_TEX_CONST_2_TYPE(is_buf ? A5XX_TEX_BUFFER : (enum a5xx_tex_type)tex_type) |
          (is_buf ? (A5XX_TEX_CONST_2_BUFFER | ((texel_offset & 0x3fu) << 16)) : 0u) |
          A5XX_TEX_CONST_2_PITCHALIGN(is_buf ? 0u : pitch_align) |
          A5XX_TEX_CONST_2_PITCH(is_buf ? 0u : pitch);
   *p++ = A5XX_TEX_CONST_3_ARRAY_PITCH(is_buf ? 0u : aligned_array_pitch) |
          ((tex_type == A5XX_TEX_3D) ? A5XX_TEX_CONST_3_MIN_LAYERSZ(min_layersz) : 0) |
          (is_depth ? A5XX_TEX_CONST_3_TILE_ALL : 0u);
   *p++ = (uint32_t)(base_iova & 0xffffffffu);
   *p++ = (uint32_t)(base_iova >> 32) | A5XX_TEX_CONST_5_DEPTH(depth);
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_tex_count(uint32_t *out, uint32_t stage, uint32_t count)
{
   uint32_t *p = out;
   uint32_t reg = (stage == 0) ? REG_A5XX_TPL1_VS_TEX_COUNT :
                  (stage == 1) ? REG_A5XX_TPL1_FS_TEX_COUNT :
                  (stage == 3) ? REG_A5XX_TPL1_GS_TEX_COUNT :
                  (stage == 4) ? REG_A5XX_TPL1_HS_TEX_COUNT :
                  (stage == 5) ? REG_A5XX_TPL1_DS_TEX_COUNT :
                                 REG_A5XX_TPL1_CS_TEX_COUNT;
   emit_pkt4(&p, reg, 1);
   *p++ = count;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_tex_table_ptrs(uint32_t *out, uint32_t stage,
                               uint64_t const_iova, uint64_t samp_iova)
{
   uint32_t *p = out;
   uint32_t con_reg = (stage == 0) ? REG_A5XX_TPL1_VS_TEX_CONST :
                      (stage == 1) ? REG_A5XX_TPL1_FS_TEX_CONST :
                      (stage == 3) ? REG_A5XX_TPL1_GS_TEX_CONST :
                      (stage == 4) ? REG_A5XX_TPL1_HS_TEX_CONST :
                      (stage == 5) ? REG_A5XX_TPL1_DS_TEX_CONST :
                                     REG_A5XX_TPL1_CS_TEX_CONST;
   uint32_t samp_reg = (stage == 0) ? REG_A5XX_TPL1_VS_TEX_SAMP :
                       (stage == 1) ? REG_A5XX_TPL1_FS_TEX_SAMP :
                       (stage == 3) ? REG_A5XX_TPL1_GS_TEX_SAMP :
                       (stage == 4) ? REG_A5XX_TPL1_HS_TEX_SAMP :
                       (stage == 5) ? REG_A5XX_TPL1_DS_TEX_SAMP :
                                      REG_A5XX_TPL1_CS_TEX_SAMP;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt4(&p, con_reg, 2);
   *p++ = (uint32_t)(const_iova & 0xffffffffu);
   *p++ = (uint32_t)(const_iova >> 32);
   emit_pkt4(&p, samp_reg, 2);
   *p++ = (uint32_t)(samp_iova & 0xffffffffu);
   *p++ = (uint32_t)(samp_iova >> 32);
   return (unsigned)(p - out);
}

extern "C" bool
tu_a5xx_hw_vk_to_vtx_fmt(uint32_t vk_format, uint32_t *out_fmt,
                         uint32_t *out_swap, bool *out_is_int)
{
   enum pipe_format pfmt = vk_format_to_pipe_format((VkFormat)vk_format);
   struct tu_a5xx_fmt_info info;
   *out_swap = WZYX;
   *out_is_int = false;
   if (tu_a5xx_lookup_fmt(pfmt, &info) && info.has_vtx) {
      *out_fmt = info.vtx;
      *out_swap = info.vtx_swap;
      *out_is_int = util_format_is_pure_integer(pfmt);
      return true;
   }
   return false;
}

extern "C" unsigned
tu_a5xx_hw_emit_vfd(uint32_t *out, unsigned count,
                    const struct tu_a5xx_vfd_attr *attrs)
{
   uint32_t *p = out;
   for (unsigned j = 0; j < count; j++) {
      const struct tu_a5xx_vfd_attr *a = &attrs[j];
      emit_pkt4(&p, REG_A5XX_VFD_FETCH(j), 4);
      *p++ = (uint32_t)(a->iova & 0xffffffffu);
      *p++ = (uint32_t)(a->iova >> 32);
      *p++ = a->size;
      *p++ = a->stride;

      emit_pkt4(&p, REG_A5XX_VFD_DECODE(j), 2);
      *p++ = A5XX_VFD_DECODE_INSTR_IDX(j) |
             A5XX_VFD_DECODE_INSTR_FORMAT((enum a5xx_vtx_fmt)a->fmt) |
             (a->instanced ? A5XX_VFD_DECODE_INSTR_INSTANCED : 0) |
             A5XX_VFD_DECODE_INSTR_SWAP((enum a3xx_color_swap)a->swap) |
             A5XX_VFD_DECODE_INSTR_UNK30 |
             (!a->is_int ? A5XX_VFD_DECODE_INSTR_FLOAT : 0);
      *p++ = 1; /* STEP_RATE */

      emit_pkt4(&p, REG_A5XX_VFD_DEST_CNTL(j), 1);
      *p++ = A5XX_VFD_DEST_CNTL_INSTR_WRITEMASK(a->compmask) |
             A5XX_VFD_DEST_CNTL_INSTR_REGID(a->regid);
   }
   emit_pkt4(&p, REG_A5XX_VFD_CONTROL_0, 1);
   *p++ = A5XX_VFD_CONTROL_0_VTXCNT(count);
   return (unsigned)(p - out);
}

static enum pc_di_primtype
vk_topo_to_primtype(uint32_t topo)
{
   switch (topo) {
   case 0: return DI_PT_POINTLIST;
   case 1: return DI_PT_LINELIST;
   case 2: return DI_PT_LINESTRIP;
   case 3: return DI_PT_TRILIST;
   case 4: return DI_PT_TRISTRIP;
   case 5: return DI_PT_TRIFAN;
   case 6: return DI_PT_LINE_ADJ;
   case 7: return DI_PT_LINESTRIP_ADJ;
   case 8: return DI_PT_TRI_ADJ;
   case 9: return DI_PT_TRISTRIP_ADJ;
   default: return DI_PT_TRILIST;
   }
}

extern "C" unsigned
tu_a5xx_hw_emit_draw(uint32_t *out, uint32_t prim_type,
                     uint32_t vertex_count, uint32_t instance_count,
                     uint32_t first_vertex, uint32_t first_instance)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_VFD_INDEX_OFFSET, 2);
   *p++ = first_vertex;
   *p++ = first_instance;
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt7(&p, CP_DRAW_INDX_OFFSET, 3);
   *p++ = CP_DRAW_INDX_OFFSET_0_PRIM_TYPE(vk_topo_to_primtype(prim_type)) |
          CP_DRAW_INDX_OFFSET_0_SOURCE_SELECT(DI_SRC_SEL_AUTO_INDEX) |
          CP_DRAW_INDX_OFFSET_0_INDEX_SIZE(INDEX4_SIZE_32_BIT) |
          CP_DRAW_INDX_OFFSET_0_VIS_CULL(IGNORE_VISIBILITY);
   *p++ = instance_count;
   *p++ = vertex_count;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_draw_indexed(uint32_t *out, uint32_t prim_type,
                             uint32_t index_count, uint32_t instance_count,
                             int32_t vertex_offset, uint32_t first_instance,
                             uint64_t idx_iova, uint32_t max_indices,
                             bool is_u16, bool primitive_restart)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_PC_RESTART_INDEX, 1);
   *p++ = (primitive_restart && is_u16) ? 0xffffu : 0xffffffffu;
   emit_pkt4(&p, REG_A5XX_VFD_INDEX_OFFSET, 2);
   *p++ = (uint32_t)vertex_offset;
   *p++ = first_instance;
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt7(&p, CP_DRAW_INDX_OFFSET, 7);
   *p++ = CP_DRAW_INDX_OFFSET_0_PRIM_TYPE(vk_topo_to_primtype(prim_type)) |
          CP_DRAW_INDX_OFFSET_0_SOURCE_SELECT(DI_SRC_SEL_DMA) |
          CP_DRAW_INDX_OFFSET_0_INDEX_SIZE(is_u16 ? INDEX4_SIZE_16_BIT : INDEX4_SIZE_32_BIT) |
          CP_DRAW_INDX_OFFSET_0_VIS_CULL(IGNORE_VISIBILITY);
   *p++ = instance_count;
   *p++ = index_count;
   *p++ = 0x0;
   *p++ = (uint32_t)(idx_iova & 0xffffffffu);
   *p++ = (uint32_t)(idx_iova >> 32);
   *p++ = max_indices;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_draw_indirect(uint32_t *out, uint32_t prim_type,
                              uint64_t indirect_iova)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt7(&p, CP_DRAW_INDIRECT, 3);
   *p++ = CP_DRAW_INDX_OFFSET_0_PRIM_TYPE(vk_topo_to_primtype(prim_type)) |
          CP_DRAW_INDX_OFFSET_0_SOURCE_SELECT(DI_SRC_SEL_AUTO_INDEX) |
          CP_DRAW_INDX_OFFSET_0_INDEX_SIZE(INDEX4_SIZE_32_BIT) |
          CP_DRAW_INDX_OFFSET_0_VIS_CULL(IGNORE_VISIBILITY);
   *p++ = (uint32_t)(indirect_iova & 0xffffffffu);
   *p++ = (uint32_t)(indirect_iova >> 32);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_draw_indexed_indirect(uint32_t *out, uint32_t prim_type,
                                      uint64_t idx_iova, uint32_t max_indices,
                                      bool is_u16, bool primitive_restart,
                                      uint64_t indirect_iova)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_PC_RESTART_INDEX, 1);
   *p++ = (primitive_restart && is_u16) ? 0xffffu : 0xffffffffu;
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt7(&p, CP_DRAW_INDX_INDIRECT, 6);
   *p++ = CP_DRAW_INDX_OFFSET_0_PRIM_TYPE(vk_topo_to_primtype(prim_type)) |
          CP_DRAW_INDX_OFFSET_0_SOURCE_SELECT(DI_SRC_SEL_DMA) |
          CP_DRAW_INDX_OFFSET_0_INDEX_SIZE(is_u16 ? INDEX4_SIZE_16_BIT : INDEX4_SIZE_32_BIT) |
          CP_DRAW_INDX_OFFSET_0_VIS_CULL(IGNORE_VISIBILITY);
   *p++ = (uint32_t)(idx_iova & 0xffffffffu);
   *p++ = (uint32_t)(idx_iova >> 32);
   *p++ = max_indices;
   *p++ = (uint32_t)(indirect_iova & 0xffffffffu);
   *p++ = (uint32_t)(indirect_iova >> 32);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_xs_consts(uint32_t *out, int stage,
                          uint32_t dst_off_dwords,
                          uint32_t count_dwords,
                          const uint32_t *dwords)
{
   if (count_dwords == 0)
      return 0;
   uint32_t *p = out;
   uint32_t aligned = (count_dwords + 3u) & ~3u;
   enum a4xx_state_block sb = (stage == 5) ? SB4_DS_SHADER :
                              (stage == 4) ? SB4_HS_SHADER :
                              (stage == 3) ? SB4_GS_SHADER :
                              (stage == 2) ? SB4_CS_SHADER :
                              (stage == 1) ? SB4_FS_SHADER : SB4_VS_SHADER;
   emit_pkt7(&p, CP_LOAD_STATE4, 3 + aligned);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(dst_off_dwords / 4u) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(sb) |
          CP_LOAD_STATE4_0_NUM_UNIT(aligned / 4u);
   *p++ = CP_LOAD_STATE4_1_STATE_TYPE(ST4_CONSTANTS) |
          CP_LOAD_STATE4_1_EXT_SRC_ADDR(0);
   *p++ = CP_LOAD_STATE4_2_EXT_SRC_ADDR_HI(0);
   for (uint32_t i = 0; i < count_dwords; i++)
      *p++ = dwords[i];
   for (uint32_t i = count_dwords; i < aligned; i++)
      *p++ = 0;
   return (unsigned)(p - out);
}

extern "C" void
tu_a5xx_hw_set_draw_tess_enable(uint32_t *dw, unsigned ndw, bool has_gs,
                                uint32_t patch_type, uint32_t patch_cp)
{
   for (unsigned i = 0; i < ndw; ) {
      uint32_t hdr = dw[i];
      uint32_t type = hdr >> 28;
      if (type == 7u) {
         uint32_t opc = (hdr >> 16) & 0x7fu;
         uint32_t cnt = hdr & 0x7fffu;
         if ((opc == CP_DRAW_INDX_OFFSET || opc == CP_DRAW_INDIRECT ||
              opc == CP_DRAW_INDX_INDIRECT) &&
             cnt >= 1u && i + 1u < ndw) {
            uint32_t w0 = dw[i + 1u];
            w0 &= ~(0x3fu << 0);
            w0 |= (DI_PT_PATCHES0 + MIN2(patch_cp, 32u)) & 0x3fu;
            w0 &= ~(0x3u << 20);
            w0 |= (patch_type & 0x3u) << 20;
            w0 &= ~(0x7u << 22);
            w0 |= (has_gs ? 4u : 3u) << 22;
            dw[i + 1u] = w0;
         }
         i += 1u + cnt;
      } else if (type == 4u) {
         uint32_t cnt = hdr & 0x7fu;
         i += 1u + cnt;
      } else {
         i++;
      }
   }
}

extern "C" void
tu_a5xx_hw_set_draw_gs_enable(uint32_t *dw, unsigned ndw)
{
   for (unsigned i = 0; i < ndw; ) {
      uint32_t hdr = dw[i];
      uint32_t type = hdr >> 28;
      if (type == 7u) {
         uint32_t opc = (hdr >> 16) & 0x7fu;
         uint32_t cnt = hdr & 0x7fffu;
         if ((opc == CP_DRAW_INDX_OFFSET || opc == CP_DRAW_INDIRECT ||
              opc == CP_DRAW_INDX_INDIRECT) &&
             cnt >= 1u && i + 1u < ndw) {
            /* A5xx PC_DRAWCALL_CNTL / CP_DRAW_* word 0 (from A5xContext::ValidatePcDrawcallCntl):
             *   [21:20] PATCH_TYPE = 2 (non-tess)
             *   [24:22] STATE_TYPE = 1 (VS+GS; 0=VS, 3=VS+HS+DS, 4=VS+HS+DS+GS)
             * Mesa's CP_DRAW_INDX_OFFSET_0_GS_ENABLE (bit 16) is A4xx-only. */
            dw[i + 1u] |= (2u << 20) | (1u << 22);
         }
         i += 1u + cnt;
      } else if (type == 4u) {
         uint32_t cnt = hdr & 0x7fu;
         i += 1u + cnt;
      } else {
         break;
      }
   }
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_init(uint32_t *out, uint32_t num_sp_cores, bool hw_binning)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_GRAS_CL_CNTL, 1);
   *p++ = 0x00000080;

   emit_pkt7(&p, CP_SKIP_IB2_ENABLE_GLOBAL, 1);
   *p++ = 0x0;

   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_COLOR;

   emit_pkt4(&p, REG_A5XX_UCHE_CACHE_INVALIDATE_MIN, 5);
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000000;
   *p++ = 0x00000012;

   emit_pkt4(&p, REG_A5XX_PC_POWER_CNTL, 1);
   *p++ = num_sp_cores - 1;
   emit_pkt4(&p, REG_A5XX_VFD_POWER_CNTL, 1);
   *p++ = num_sp_cores - 1;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   /* Adreno 505 uses CCU_CACHE_SIZE_FULL (from fd5_ccu_cntl_gmem). */
   emit_pkt4(&p, REG_A5XX_RB_CCU_CNTL, 1);
   *p++ = A5XX_RB_CCU_CNTL_DEPTH_CACHE_SIZE(CCU_CACHE_SIZE_FULL) |
          A5XX_RB_CCU_CNTL_DEPTH_OFFSET(1024 - 16 * num_sp_cores) |
          A5XX_RB_CCU_CNTL_COLOR_CACHE_SIZE(CCU_CACHE_SIZE_FULL) |
          A5XX_RB_CCU_CNTL_COLOR_OFFSET(1024 - 8 * num_sp_cores);

   emit_pkt4(&p, REG_A5XX_VPC_SO_OVERRIDE, 1);
   *p++ = 0;

   if (!hw_binning) {
      emit_pkt7(&p, CP_SET_RENDER_MODE, 5);
      *p++ = CP_SET_RENDER_MODE_0_MODE(GMEM);
      *p++ = 0;
      *p++ = 0;
      *p++ = CP_SET_RENDER_MODE_3_GMEM_ENABLE;
      *p++ = 0;
   }

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_binning_init(uint32_t *out,
                                  uint32_t width, uint32_t height,
                                  uint32_t bin_w, uint32_t bin_h,
                                  uint64_t vsc_size_iova,
                                  const struct tu_a5xx_vsc_pipe pipes[16],
                                  uint64_t vsc_pipe_base_iova,
                                  uint32_t vsc_pipe_stride)
{
   uint32_t *p = out;
   uint32_t x2 = width - 1u, y2 = height - 1u;

   emit_pkt7(&p, CP_SET_RENDER_MODE, 5);
   *p++ = CP_SET_RENDER_MODE_0_MODE(BINNING);
   *p++ = 0;
   *p++ = 0;
   *p++ = CP_SET_RENDER_MODE_3_VSC_ENABLE;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_CNTL, 1);
   *p++ = A5XX_RB_CNTL_WIDTH(bin_w) | A5XX_RB_CNTL_HEIGHT(bin_h);

   emit_pkt4(&p, REG_A5XX_GRAS_SC_WINDOW_SCISSOR_TL, 2);
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_TL_X(0) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_TL_Y(0);
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_BR_X(x2) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_BR_Y(y2);

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_1, 2);
   *p++ = A5XX_RB_RESOLVE_CNTL_1_X(0) | A5XX_RB_RESOLVE_CNTL_1_Y(0);
   *p++ = A5XX_RB_RESOLVE_CNTL_2_X(x2) | A5XX_RB_RESOLVE_CNTL_2_Y(y2);

   emit_pkt4(&p, REG_A5XX_VSC_BIN_SIZE, 3);
   *p++ = A5XX_VSC_BIN_SIZE_WIDTH(bin_w) | A5XX_VSC_BIN_SIZE_HEIGHT(bin_h);
   *p++ = (uint32_t)(vsc_size_iova & 0xffffffffu);
   *p++ = (uint32_t)(vsc_size_iova >> 32);

   emit_pkt4(&p, REG_A5XX_UNKNOWN_0BC5, 2);
   *p++ = 0;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_VSC_PIPE_CONFIG_REG(0), 16);
   for (unsigned i = 0; i < 16; i++) {
      *p++ = A5XX_VSC_PIPE_CONFIG_REG_X(pipes[i].x) |
             A5XX_VSC_PIPE_CONFIG_REG_Y(pipes[i].y) |
             A5XX_VSC_PIPE_CONFIG_REG_W(pipes[i].w) |
             A5XX_VSC_PIPE_CONFIG_REG_H(pipes[i].h);
   }

   emit_pkt4(&p, REG_A5XX_VSC_PIPE_DATA_ADDRESS_LO(0), 32);
   for (unsigned i = 0; i < 16; i++) {
      uint64_t addr = vsc_pipe_base_iova + (uint64_t)i * vsc_pipe_stride;
      *p++ = (uint32_t)(addr & 0xffffffffu);
      *p++ = (uint32_t)(addr >> 32);
   }

   emit_pkt4(&p, REG_A5XX_VSC_PIPE_DATA_LENGTH_REG(0), 16);
   for (unsigned i = 0; i < 16; i++)
      *p++ = vsc_pipe_stride - 32u;

   emit_pkt4(&p, REG_A5XX_TPL1_TP_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_TPL1_TP_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_TPL1_TP_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_TPL1_TP_DEST_MSAA_CNTL_MSAA_DISABLE;
   emit_pkt4(&p, REG_A5XX_RB_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_RB_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_RB_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_RB_DEST_MSAA_CNTL_MSAA_DISABLE;

   emit_pkt4(&p, REG_A5XX_VPC_MODE_CNTL, 1);
   *p++ = A5XX_VPC_MODE_CNTL_BINNING_PASS;

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = A5XX_RB_RENDER_CNTL_BINNING_PASS |
          A5XX_RB_RENDER_CNTL_DISABLE_COLOR_PIPE | 0x8;

   emit_pkt4(&p, REG_A5XX_GRAS_SC_CNTL, 1);
   *p++ = 0x8 | A5XX_GRAS_SC_CNTL_BINNING_PASS;

   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = VSC_BINNING_START;

   emit_pkt4(&p, REG_A5XX_RB_WINDOW_OFFSET, 1);
   *p++ = A5XX_RB_WINDOW_OFFSET_X(0) | A5XX_RB_WINDOW_OFFSET_Y(0);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_binning_fini(uint32_t *out, uint64_t ts_addr)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = VSC_BINNING_END;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CACHE_FLUSH_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt4(&p, REG_A5XX_VPC_MODE_CNTL, 1);
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_RENDER_CNTL, 1);
   *p++ = 0x8;

   emit_pkt4(&p, REG_A5XX_GRAS_SC_CNTL, 1);
   *p++ = 0x8;

   emit_pkt4(&p, REG_A5XX_VPC_SO_OVERRIDE, 1);
   *p++ = A5XX_VPC_SO_OVERRIDE_SO_DISABLE;

   emit_pkt7(&p, CP_SET_RENDER_MODE, 5);
   *p++ = CP_SET_RENDER_MODE_0_MODE(GMEM);
   *p++ = 0;
   *p++ = 0;
   *p++ = CP_SET_RENDER_MODE_3_GMEM_ENABLE;
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" void
tu_a5xx_hw_gmem_patch_vis(uint32_t *dw, uint32_t ndw, bool use_vis)
{
   uint32_t i = 0;
   while (i < ndw) {
      uint32_t hdr = dw[i];
      uint32_t type = hdr >> 28;
      if (type == 0x4u) {
         uint32_t cnt = hdr & 0x7fu;
         i += 1u + cnt;
      } else if (type == 0x7u) {
         uint32_t opc = (hdr >> 16) & 0x7fu;
         uint32_t cnt = hdr & 0x7fffu;
         if (opc == CP_DRAW_INDX_OFFSET && cnt >= 1u && i + 1u < ndw) {
            dw[i + 1u] &= ~CP_DRAW_INDX_OFFSET_0_VIS_CULL__MASK;
            dw[i + 1u] |= CP_DRAW_INDX_OFFSET_0_VIS_CULL(
               use_vis ? USE_VISIBILITY : IGNORE_VISIBILITY);
         }
         i += 1u + cnt;
      } else {
         break;
      }
   }
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_tile_prep(uint32_t *out,
                               uint32_t x1, uint32_t y1,
                               uint32_t x2, uint32_t y2)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_GRAS_SC_WINDOW_SCISSOR_TL, 2);
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_TL_X(x1) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_TL_Y(y1);
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_BR_X(x2) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_BR_Y(y2);

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_1, 2);
   *p++ = A5XX_RB_RESOLVE_CNTL_1_X(x1) | A5XX_RB_RESOLVE_CNTL_1_Y(y1);
   *p++ = A5XX_RB_RESOLVE_CNTL_2_X(x2) | A5XX_RB_RESOLVE_CNTL_2_Y(y2);

   emit_pkt7(&p, CP_SET_VISIBILITY_OVERRIDE, 1);
   *p++ = 0x1;

   emit_pkt4(&p, REG_A5XX_RB_WINDOW_OFFSET, 1);
   *p++ = A5XX_RB_WINDOW_OFFSET_X(x1) | A5XX_RB_WINDOW_OFFSET_Y(y1);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_tile_prep_vsc(uint32_t *out,
                                   uint32_t x1, uint32_t y1,
                                   uint32_t x2, uint32_t y2,
                                   uint32_t pipe_idx, uint32_t pipe_size,
                                   uint32_t tile_n,
                                   uint64_t pipe_bo_iova,
                                   uint64_t vsc_size_iova)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_GRAS_SC_WINDOW_SCISSOR_TL, 2);
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_TL_X(x1) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_TL_Y(y1);
   *p++ = A5XX_GRAS_SC_WINDOW_SCISSOR_BR_X(x2) |
          A5XX_GRAS_SC_WINDOW_SCISSOR_BR_Y(y2);

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_1, 2);
   *p++ = A5XX_RB_RESOLVE_CNTL_1_X(x1) | A5XX_RB_RESOLVE_CNTL_1_Y(y1);
   *p++ = A5XX_RB_RESOLVE_CNTL_2_X(x2) | A5XX_RB_RESOLVE_CNTL_2_Y(y2);

   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);

   emit_pkt7(&p, CP_SET_VISIBILITY_OVERRIDE, 1);
   *p++ = 0x0;

   uint64_t sz_addr = vsc_size_iova + (uint64_t)pipe_idx * 4u;
   emit_pkt7(&p, CP_SET_BIN_DATA5, 5);
   *p++ = CP_SET_BIN_DATA5_0_VSC_SIZE(pipe_size) |
          CP_SET_BIN_DATA5_0_VSC_N(tile_n);
   *p++ = (uint32_t)(pipe_bo_iova & 0xffffffffu);
   *p++ = (uint32_t)(pipe_bo_iova >> 32);
   *p++ = (uint32_t)(sz_addr & 0xffffffffu);
   *p++ = (uint32_t)(sz_addr >> 32);

   emit_pkt4(&p, REG_A5XX_RB_WINDOW_OFFSET, 1);
   *p++ = A5XX_RB_WINDOW_OFFSET_X(x1) | A5XX_RB_WINDOW_OFFSET_Y(y1);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_tile_renderprep(uint32_t *out,
                                     uint32_t bin_w, uint32_t bin_h,
                                     uint32_t rb_fmt, uint32_t swap,
                                     bool srgb,
                                     uint32_t depth_fmt, uint32_t depth_cpp,
                                     uint32_t color_gmem_base,
                                     uint32_t depth_gmem_base)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_RB_CNTL, 1);
   *p++ = A5XX_RB_CNTL_WIDTH(bin_w) | A5XX_RB_CNTL_HEIGHT(bin_h);

   if (depth_fmt != DEPTH5_NONE) {
      uint32_t dstride = depth_cpp * bin_w;
      uint32_t dsize = dstride * bin_h;
      emit_pkt4(&p, REG_A5XX_RB_DEPTH_BUFFER_INFO, 5);
      *p++ = A5XX_RB_DEPTH_BUFFER_INFO_DEPTH_FORMAT((enum a5xx_depth_format)depth_fmt);
      *p++ = depth_gmem_base;
      *p++ = 0;
      *p++ = A5XX_RB_DEPTH_BUFFER_PITCH(dstride);
      *p++ = A5XX_RB_DEPTH_BUFFER_ARRAY_PITCH(dsize);
   } else {
      emit_pkt4(&p, REG_A5XX_RB_DEPTH_BUFFER_INFO, 5);
      *p++ = A5XX_RB_DEPTH_BUFFER_INFO_DEPTH_FORMAT(DEPTH5_NONE);
      *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;
   }
   emit_pkt4(&p, REG_A5XX_GRAS_SU_DEPTH_BUFFER_INFO, 1);
   *p++ = A5XX_GRAS_SU_DEPTH_BUFFER_INFO_DEPTH_FORMAT((enum a5xx_depth_format)depth_fmt);
   emit_pkt4(&p, REG_A5XX_RB_DEPTH_FLAG_BUFFER_BASE, 3);
   *p++ = 0; *p++ = 0; *p++ = 0;
   emit_pkt4(&p, REG_A5XX_GRAS_LRZ_BUFFER_BASE, 3);
   *p++ = 0; *p++ = 0; *p++ = 0;
   emit_pkt4(&p, REG_A5XX_GRAS_LRZ_FAST_CLEAR_BUFFER_BASE, 2);
   *p++ = 0; *p++ = 0;
   emit_pkt4(&p, REG_A5XX_RB_STENCIL_INFO, 1);
   *p++ = 0;

   uint32_t cstride = bin_w * 4u;
   uint32_t csize = cstride * bin_h;
   emit_pkt4(&p, REG_A5XX_RB_MRT_BUF_INFO(0), 5);
   *p++ = A5XX_RB_MRT_BUF_INFO_COLOR_FORMAT((enum a5xx_color_fmt)rb_fmt) |
          A5XX_RB_MRT_BUF_INFO_COLOR_TILE_MODE(TILE5_3) |
          A5XX_RB_MRT_BUF_INFO_COLOR_SWAP((enum a3xx_color_swap)swap) |
          0x800 |
          (srgb ? A5XX_RB_MRT_BUF_INFO_COLOR_SRGB : 0);
   *p++ = A5XX_RB_MRT_PITCH(cstride);
   *p++ = A5XX_RB_MRT_ARRAY_PITCH(csize);
   *p++ = color_gmem_base;
   *p++ = 0;

   emit_pkt4(&p, REG_A5XX_SP_FS_MRT_REG(0), 1);
   *p++ = A5XX_SP_FS_MRT_REG_COLOR_FORMAT((enum a5xx_color_fmt)rb_fmt) |
          (srgb ? A5XX_SP_FS_MRT_REG_COLOR_SRGB : 0);

   emit_pkt4(&p, REG_A5XX_RB_MRT_FLAG_BUFFER(0), 4);
   *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_RB_FS_OUTPUT_CNTL_MRT(1);
   emit_pkt4(&p, REG_A5XX_RB_RENDER_COMPONENTS, 1);
   *p++ = 0xf;
   emit_pkt4(&p, REG_A5XX_SP_FS_OUTPUT_CNTL, 1);
   *p++ = A5XX_SP_FS_OUTPUT_CNTL_MRT(1) |
          A5XX_SP_FS_OUTPUT_CNTL_DEPTH_REGID((63u << 2)) |
          A5XX_SP_FS_OUTPUT_CNTL_SAMPLEMASK_REGID((63u << 2));

   emit_pkt4(&p, REG_A5XX_TPL1_TP_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_TPL1_TP_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_TPL1_TP_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_TPL1_TP_DEST_MSAA_CNTL_MSAA_DISABLE;
   emit_pkt4(&p, REG_A5XX_RB_RAS_MSAA_CNTL, 2);
   *p++ = A5XX_RB_RAS_MSAA_CNTL_SAMPLES(MSAA_ONE);
   *p++ = A5XX_RB_DEST_MSAA_CNTL_SAMPLES(MSAA_ONE) |
          A5XX_RB_DEST_MSAA_CNTL_MSAA_DISABLE;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_tile_clear(uint32_t *out,
                                bool clear_color, uint32_t rgba_packed,
                                bool clear_depth, uint32_t zs_packed,
                                uint32_t zs_mask,
                                uint64_t ts_addr)
{
   uint32_t *p = out;
   if (clear_color) {
      emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
      *p++ = A5XX_RB_BLIT_CNTL_BUF(BLIT_MRT0);
      emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
      *p++ = A5XX_RB_CLEAR_CNTL_FAST_CLEAR | A5XX_RB_CLEAR_CNTL_MASK(0xf);
      emit_pkt4(&p, REG_A5XX_RB_CLEAR_COLOR_DW0, 4);
      *p++ = rgba_packed;
      *p++ = 0;
      *p++ = 0;
      *p++ = 0;
      emit_pkt7(&p, CP_EVENT_WRITE, 4);
      *p++ = CCU_RESOLVE;
      *p++ = (uint32_t)(ts_addr & 0xffffffffu);
      *p++ = (uint32_t)(ts_addr >> 32);
      *p++ = 0;
   }
   if (clear_depth && zs_mask) {
      emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
      *p++ = A5XX_RB_BLIT_CNTL_BUF(BLIT_ZS);
      emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
      *p++ = A5XX_RB_CLEAR_CNTL_FAST_CLEAR | A5XX_RB_CLEAR_CNTL_MASK(zs_mask);
      emit_pkt4(&p, REG_A5XX_RB_CLEAR_COLOR_DW0, 1);
      *p++ = zs_packed;
      emit_pkt7(&p, CP_EVENT_WRITE, 4);
      *p++ = CCU_RESOLVE;
      *p++ = (uint32_t)(ts_addr & 0xffffffffu);
      *p++ = (uint32_t)(ts_addr >> 32);
      *p++ = 0;
   }
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_resolve_dst(uint32_t *out,
                                 uint64_t color_iova,
                                 uint32_t color_pitch,
                                 uint32_t color_size,
                                 bool tiled)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_RB_BLIT_FLAG_DST, 4);
   *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0;

   emit_pkt4(&p, REG_A5XX_RB_RESOLVE_CNTL_3, 5);
   *p++ = 0x00000004 | (tiled ? A5XX_RB_RESOLVE_CNTL_3_TILED : 0u);
   *p++ = (uint32_t)(color_iova & 0xffffffffu);
   *p++ = (uint32_t)(color_iova >> 32);
   *p++ = A5XX_RB_BLIT_DST_PITCH(color_pitch);
   *p++ = A5XX_RB_BLIT_DST_ARRAY_PITCH(color_size);

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_tile_resolve(uint32_t *out, bool is_depth,
                                  uint64_t ts_addr)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_RB_BLIT_CNTL, 1);
   *p++ = A5XX_RB_BLIT_CNTL_BUF(is_depth ? BLIT_ZS : BLIT_MRT0);

   emit_pkt4(&p, REG_A5XX_RB_CLEAR_CNTL, 1);
   *p++ = 0;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CCU_RESOLVE;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_gmem_fini(uint32_t *out, uint32_t num_sp_cores, uint64_t ts_addr)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_SKIP_IB2_ENABLE_GLOBAL, 1);
   *p++ = 0x0;

   emit_pkt7(&p, CP_EVENT_WRITE, 4);
   *p++ = CACHE_FLUSH_TS;
   *p++ = (uint32_t)(ts_addr & 0xffffffffu);
   *p++ = (uint32_t)(ts_addr >> 32);
   *p++ = 0;

   emit_pkt7(&p, CP_SET_RENDER_MODE, 5);
   *p++ = CP_SET_RENDER_MODE_0_MODE(BYPASS);
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;
   *p++ = 0;

   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_COLOR;
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = PC_CCU_INVALIDATE_DEPTH;
   emit_pkt4(&p, REG_A5XX_RB_CCU_CNTL, 1);
   *p++ = A5XX_RB_CCU_CNTL_COLOR_OFFSET(32u * num_sp_cores);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_so_override(uint32_t *out, bool disable)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_VPC_SO_OVERRIDE, 1);
   *p++ = disable ? A5XX_VPC_SO_OVERRIDE_SO_DISABLE : 0;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_so_buf_cntl(uint32_t *out, uint32_t buf_cntl)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_VPC_SO_BUF_CNTL, 1);
   *p++ = buf_cntl;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_so_buffer(uint32_t *out, uint32_t idx,
                          uint64_t base_iova, uint32_t size,
                          uint32_t offset, uint64_t flush_iova,
                          uint64_t counter_in_iova, bool has_counter_in)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_VPC_SO_BUFFER_BASE(idx), 3);
   *p++ = (uint32_t)(base_iova & 0xffffffffu);
   *p++ = (uint32_t)(base_iova >> 32);
   *p++ = size;

   if (has_counter_in) {
      emit_pkt7(&p, CP_MEM_TO_REG, 3);
      *p++ = CP_MEM_TO_REG_0_REG(REG_A5XX_VPC_SO_BUFFER_OFFSET(idx)) |
             CP_MEM_TO_REG_0_WAIT_CACHE_FLUSH |
             CP_MEM_TO_REG_0_CNT(0);
      *p++ = (uint32_t)(counter_in_iova & 0xffffffffu);
      *p++ = (uint32_t)(counter_in_iova >> 32);
   } else {
      emit_pkt4(&p, REG_A5XX_VPC_SO_BUFFER_OFFSET(idx), 1);
      *p++ = offset;
   }

   emit_pkt4(&p, REG_A5XX_VPC_SO_FLUSH_BASE(idx), 2);
   *p++ = (uint32_t)(flush_iova & 0xffffffffu);
   *p++ = (uint32_t)(flush_iova >> 32);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_so_end(uint32_t *out, uint32_t active_mask,
                       const uint64_t flush_iova[4],
                       const uint64_t counter_out_iova[4])
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   for (unsigned i = 0; i < 4; i++) {
      if (!(active_mask & (1u << i)))
         continue;
      emit_pkt7(&p, CP_EVENT_WRITE, 1);
      *p++ = FLUSH_SO_0 + i;
   }
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);

   for (unsigned i = 0; i < 4; i++) {
      if (!(active_mask & (1u << i)) || !counter_out_iova[i])
         continue;
      emit_pkt7(&p, CP_MEM_TO_REG, 3);
      *p++ = CP_MEM_TO_REG_0_REG(REG_A5XX_VPC_SO_BUFFER_OFFSET(i)) |
             CP_MEM_TO_REG_0_SHIFT_BY_2 |
             CP_MEM_TO_REG_0_WAIT_CACHE_FLUSH |
             CP_MEM_TO_REG_0_CNT(0);
      *p++ = (uint32_t)(flush_iova[i] & 0xffffffffu);
      *p++ = (uint32_t)(flush_iova[i] >> 32);

      emit_pkt7(&p, CP_REG_TO_MEM, 3);
      *p++ = CP_REG_TO_MEM_0_REG(REG_A5XX_VPC_SO_BUFFER_OFFSET(i)) |
             CP_REG_TO_MEM_0_CNT(1);
      *p++ = (uint32_t)(counter_out_iova[i] & 0xffffffffu);
      *p++ = (uint32_t)(counter_out_iova[i] >> 32);
   }

   emit_pkt4(&p, REG_A5XX_VPC_SO_BUF_CNTL, 1);
   *p++ = 0;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_draw_auto(uint32_t *out, uint32_t prim_type,
                          uint32_t instance_count,
                          uint32_t first_instance,
                          uint64_t counter_iova,
                          uint32_t counter_offset,
                          uint32_t vertex_stride)
{
   uint32_t *p = out;
   emit_pkt4(&p, REG_A5XX_VFD_INDEX_OFFSET, 2);
   *p++ = 0;
   *p++ = first_instance;
   emit_pkt7(&p, CP_WAIT_MEM_WRITES, 0);
   emit_pkt7(&p, CP_WAIT_FOR_ME, 0);
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt7(&p, CP_DRAW_AUTO, 6);
   *p++ = CP_DRAW_INDX_OFFSET_0_PRIM_TYPE(vk_topo_to_primtype(prim_type)) |
          CP_DRAW_INDX_OFFSET_0_SOURCE_SELECT(DI_SRC_SEL_AUTO_XFB) |
          CP_DRAW_INDX_OFFSET_0_VIS_CULL(IGNORE_VISIBILITY);
   *p++ = instance_count;
   *p++ = (uint32_t)(counter_iova & 0xffffffffu);
   *p++ = (uint32_t)(counter_iova >> 32);
   *p++ = counter_offset << 2;
   *p++ = vertex_stride;
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_xfb_query_begin(uint32_t *out, uint64_t begin_iova)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt4(&p, REG_A5XX_VPC_SO_QUERY_BASE, 2);
   *p++ = (uint32_t)(begin_iova & 0xffffffffu);
   *p++ = (uint32_t)(begin_iova >> 32);
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = WRITE_PRIMITIVE_COUNTS;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_xfb_query_end(uint32_t *out, uint64_t end_iova,
                              uint64_t begin_written_iova,
                              uint64_t begin_generated_iova,
                              uint64_t end_written_iova,
                              uint64_t end_generated_iova,
                              uint64_t result_written_iova,
                              uint64_t result_generated_iova,
                              uint64_t avail_iova)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt4(&p, REG_A5XX_VPC_SO_QUERY_BASE, 2);
   *p++ = (uint32_t)(end_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_iova >> 32);
   emit_pkt7(&p, CP_EVENT_WRITE, 1);
   *p++ = WRITE_PRIMITIVE_COUNTS;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   emit_pkt7(&p, CP_WAIT_MEM_WRITES, 0);

   /* result_written += end_written - begin_written */
   emit_pkt7(&p, CP_MEM_TO_MEM, 9);
   *p++ = CP_MEM_TO_MEM_0_DOUBLE | CP_MEM_TO_MEM_0_NEG_C;
   *p++ = (uint32_t)(result_written_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_written_iova >> 32);
   *p++ = (uint32_t)(result_written_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_written_iova >> 32);
   *p++ = (uint32_t)(end_written_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_written_iova >> 32);
   *p++ = (uint32_t)(begin_written_iova & 0xffffffffu);
   *p++ = (uint32_t)(begin_written_iova >> 32);

   /* result_generated += end_generated - begin_generated */
   emit_pkt7(&p, CP_MEM_TO_MEM, 9);
   *p++ = CP_MEM_TO_MEM_0_DOUBLE | CP_MEM_TO_MEM_0_NEG_C;
   *p++ = (uint32_t)(result_generated_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_generated_iova >> 32);
   *p++ = (uint32_t)(result_generated_iova & 0xffffffffu);
   *p++ = (uint32_t)(result_generated_iova >> 32);
   *p++ = (uint32_t)(end_generated_iova & 0xffffffffu);
   *p++ = (uint32_t)(end_generated_iova >> 32);
   *p++ = (uint32_t)(begin_generated_iova & 0xffffffffu);
   *p++ = (uint32_t)(begin_generated_iova >> 32);

   emit_pkt7(&p, CP_WAIT_MEM_WRITES, 0);
   emit_pkt7(&p, CP_MEM_WRITE, 4);
   *p++ = (uint32_t)(avail_iova & 0xffffffffu);
   *p++ = (uint32_t)(avail_iova >> 32);
   *p++ = 1;
   *p++ = 0;
   return (unsigned)(p - out);
}

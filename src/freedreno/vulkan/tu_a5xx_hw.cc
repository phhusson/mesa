/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#include "tu_a5xx_hw.h"

#include "fd5_hw.h"
#include "common/freedreno_pm4.h"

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

extern "C" unsigned
tu_a5xx_hw_emit_preamble(uint32_t *out, uint32_t highest_bank_bit)
{
   uint32_t *p = out;
   uint32_t hbb = highest_bank_bit > 13 ? highest_bank_bit - 13 : 0;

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

   /* a505 requires RB_DP2 clock gating disabled (BIT(9)) */
   emit_pkt4(&p, REG_A5XX_RB_DBG_ECO_CNTL, 1);
   *p++ = 0x00100000 | (1u << 9);

   emit_pkt4(&p, REG_A5XX_VFD_MODE_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_PC_MODE_CNTL, 1);
   *p++ = 0x0000001f;

   emit_pkt4(&p, REG_A5XX_SP_MODE_CNTL, 1);
   *p++ = A5XX_SP_MODE_CNTL_SSBO_CONSTS_ENABLE |
          A5XX_SP_MODE_CNTL_CONSTANT_DEMOTION_ENABLE | 0x8;

   emit_pkt4(&p, REG_A5XX_SP_DBG_ECO_CNTL, 1);
   *p++ = 0x00000800;

   emit_pkt4(&p, REG_A5XX_TPL1_MODE_CNTL, 1);
   *p++ = 0x00000444 | A5XX_TPL1_MODE_CNTL_HIGHESTBANKBIT(hbb);

   emit_pkt4(&p, REG_A5XX_HLSQ_TIMEOUT_THRESHOLD_0, 2);
   *p++ = 0x00000080;
   *p++ = 0x00000000;

   /* a505 requires lm_load_kill disabled (BIT(23)) */
   emit_pkt4(&p, REG_A5XX_VPC_DBG_ECO_CNTL, 1);
   *p++ = A5XX_VPC_DBG_ECO_CNTL_ALLFLATOPTDIS | (1u << 23);

   emit_pkt4(&p, REG_A5XX_HLSQ_MODE_CNTL, 1);
   *p++ = A5XX_HLSQ_MODE_CNTL_SSBO_CONSTS_ENABLE;

   emit_pkt4(&p, REG_A5XX_VPC_MODE_CNTL, 1);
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

   /* SP_CS_OBJ_START (6 dwords: OBJ_START_LO/HI, PVT_MEM_PARAM, PVT_MEM_ADDR_LO/HI, PVT_MEM_SIZE) */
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

   /* Always emit TPL1_CS_TEX_COUNT = 0 for SSBO-only compute shaders. */
   emit_pkt4(&p, REG_A5XX_TPL1_CS_TEX_COUNT, 1);
   *p++ = 0;

   return (unsigned)(p - out);
}

extern "C" unsigned
tu_a5xx_hw_emit_cs_ssbos(uint32_t *out, unsigned count,
                         const uint64_t *addrs,
                         const uint32_t *sizes_bytes)
{
   if (count == 0)
      return 0;

   uint32_t *p = out;

   emit_pkt7(&p, CP_LOAD_STATE4, 3 + 2 * count);
   *p++ = CP_LOAD_STATE4_0_DST_OFF(0) |
          CP_LOAD_STATE4_0_STATE_SRC(SS4_DIRECT) |
          CP_LOAD_STATE4_0_STATE_BLOCK(SB4_CS_SSBO) |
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
          CP_LOAD_STATE4_0_STATE_BLOCK(SB4_CS_SSBO) |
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

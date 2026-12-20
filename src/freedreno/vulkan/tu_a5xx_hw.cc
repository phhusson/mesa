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

   emit_pkt4(&p, REG_A5XX_VFD_MODE_CNTL, 1);
   *p++ = 0x00000000;

   emit_pkt4(&p, REG_A5XX_PC_MODE_CNTL, 1);
   *p++ = 0x0000001f;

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
tu_a5xx_hw_emit_wfi(uint32_t *out)
{
   uint32_t *p = out;
   emit_pkt7(&p, CP_WAIT_FOR_IDLE, 0);
   return (unsigned)(p - out);
}

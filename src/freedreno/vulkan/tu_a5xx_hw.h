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

/* Returns number of dwords written into out. Max 32 dwords. */
unsigned tu_a5xx_hw_emit_preamble(uint32_t *out, uint32_t highest_bank_bit);

/* Returns number of dwords written into out for a CP_MEM_WRITE chunk.
 * count_dwords must be in [1, 64].
 */
unsigned tu_a5xx_hw_emit_mem_write(uint32_t *out, uint64_t dst_addr,
                                   uint32_t value, uint32_t count_dwords);

/* Returns number of dwords written into out for CP_MEM_TO_MEM (single dword). */
unsigned tu_a5xx_hw_emit_mem_to_mem(uint32_t *out, uint64_t dst_addr,
                                    uint64_t src_addr);

/* Returns number of dwords written into out for CP_WAIT_FOR_IDLE. */
unsigned tu_a5xx_hw_emit_wfi(uint32_t *out);

/* Returns number of dwords written into out for CACHE_FLUSH_TS + WFI. */
unsigned tu_a5xx_hw_emit_cache_flush_ts(uint32_t *out, uint64_t ts_addr,
                                        uint32_t ts_val);

/* Emit compute shader program state. Max 64 dwords. */
unsigned tu_a5xx_hw_emit_cs_program(uint32_t *out,
                                    const struct tu_a5xx_cs_prog *prog);

/* Emit compute SSBO descriptors (lengths + 64-bit base addrs).
 * count must be in [1, 16]. Max 128 dwords.
 */
unsigned tu_a5xx_hw_emit_cs_ssbos(uint32_t *out, unsigned count,
                                  const uint64_t *addrs,
                                  const uint32_t *sizes_bytes);

/* Emit compute constants directly via CP_LOAD_STATE4.
 * sizedwords must be a multiple of 4.
 */
unsigned tu_a5xx_hw_emit_cs_consts(uint32_t *out, uint32_t regid,
                                   uint32_t sizedwords,
                                   const uint32_t *dwords);

/* Emit compute NDRANGE + CP_EXEC_CS + WFI. Max 32 dwords. */
unsigned tu_a5xx_hw_emit_cs_dispatch(uint32_t *out,
                                     const uint32_t local_size[3],
                                     uint32_t x, uint32_t y, uint32_t z);

#ifdef __cplusplus
}
#endif

#endif /* TU_A5XX_HW_H */

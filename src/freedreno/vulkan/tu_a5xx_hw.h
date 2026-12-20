/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 *
 * Pure A5XX PM4/register emitters. Kept separate from tu_common.h so that
 * fd5_hw.h and fd6_hw.h XML enums never collide in the same translation unit.
 */

#ifndef TU_A5XX_HW_H
#define TU_A5XX_HW_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns number of dwords written into out. Max 32 dwords. */
unsigned tu_a5xx_hw_emit_preamble(uint32_t *out, uint32_t highest_bank_bit);

/* Returns number of dwords written into out for a CP_MEM_WRITE chunk.
 * count_dwords must be in [1, 64].
 */
unsigned tu_a5xx_hw_emit_mem_write(uint32_t *out, uint64_t dst_addr,
                                   uint32_t value, uint32_t count_dwords);

/* Returns number of dwords written into out for CP_WAIT_FOR_IDLE. */
unsigned tu_a5xx_hw_emit_wfi(uint32_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TU_A5XX_HW_H */

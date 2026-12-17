/*
 * Copyright © 2026 Imagination Technologies Ltd.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef GE8100_H
#define GE8100_H

#include <stdbool.h>

#include "pvr_device_info.h"

#define PVR_DEVICE_IDENT_22_V_21_16 \
   .device_id = 0x22021016, .series_name = "Rogue", \
   .public_name = "GE8100", .arch = PVR_DEVICE_ARCH_ROGUE

/* 22.49.21.16 (K-Touch i9, MT6739). Features and values follow the
 * sibling GE8300 (22.54.30) with the i9 differences from its vendor
 * config (rgxconfig_km_22.V.21.16) and the NoBlobs firmware device
 * info: 2 ISP IPP pipes (isp_max_tiles_in_flight and
 * tpu_parallel_instances follow), 8 partitions, and the conservative
 * BXE-2-32 USC counts.
 */
static const struct pvr_device_features pvr_device_features_22_V_21_16 = {
   .has_astc = true,
   .has_common_store_size_in_dwords = true,
   .has_compute = true,
   .has_compute_overlap = true,
   .has_gs_rta_support = true,
   .has_ipf_creq_pf = true,
   .has_isp_max_tiles_in_flight = true,
   .has_isp_samples_per_pixel = true,
   .has_max_instances_per_pds_task = true,
   .has_max_multisample = true,
   .has_max_partitions = true,
   .has_max_usc_tasks = true,
   .has_num_clusters = true,
   .has_num_raster_pipes = true,
   .has_pbe2_in_xe = true,
   .has_pbe_filterable_f16 = true,
   .has_pbe_yuv = true,
   .has_roguexe = true,
   .has_simple_internal_parameter_format = true,
   .has_simple_internal_parameter_format_v1 = true,
   .has_simple_parameter_format_version = true,
   .has_slc_cache_line_size_bits = true,
   .has_tile_size_16x16 = true,
   .has_tile_size_x = true,
   .has_tile_size_y = true,
   .has_tpu_extended_integer_lookup = true,
   .has_tpu_image_state_v2 = true,
   .has_tpu_parallel_instances = true,
   .has_transform_feedback_query_bits = true,
   .has_unified_store_depth = true,
   .has_usc_f16sop_u8 = true,
   .has_usc_itrsmp = true,
   .has_usc_itrsmp_enhanced = true,
   .has_usc_itr_parallel_instances = true,
   .has_usc_min_output_registers_per_pix = true,
   .has_usc_slots = true,
   .has_uvs_banks = true,
   .has_uvs_pba_entries = true,
   .has_uvs_vtx_entries = true,
   .has_vdm_cam_size = true,

   .common_store_size_in_dwords = 384U * 4U * 4U,
   .isp_max_tiles_in_flight = 2U,
   .isp_samples_per_pixel = 1U,
   .max_instances_per_pds_task = 32U,
   .max_multisample = 4U,
   .max_partitions = 4U,
   .max_usc_tasks = 72U,
   .num_clusters = 1U,
   .num_raster_pipes = 1U,
   .simple_parameter_format_version = 1U,
   .slc_cache_line_size_bits = 512U,
   .tile_size_x = 16U,
   .tile_size_y = 16U,
   .tpu_parallel_instances = 2U,
   .transform_feedback_query_bits = 32U,
   .unified_store_depth = 128U,
   .usc_itr_parallel_instances = 8U,
   .usc_min_output_registers_per_pix = 2U,
   .usc_slots = 32U,
   .uvs_banks = 4U,
   .uvs_pba_entries = 320U,
   .uvs_vtx_entries = 288U,
   .vdm_cam_size = 64U,

   .has_s8xe = true,
};

/* The core enhancements (42606, 57596) and quirk (63553) have no fields
 * in the Mesa structs yet.
 */
static const struct pvr_device_enhancements
   pvr_device_enhancements_22_49_21_16 = {
};

static const struct pvr_device_quirks pvr_device_quirks_22_49_21_16 = {
};

static const struct pvr_device_info pvr_device_info_22_49_21_16 = {
   .ident = {
      PVR_DEVICE_IDENT_22_V_21_16,
      .b = 22,
      .v = 49,
      .n = 21,
      .c = 16,
   },
   .features = pvr_device_features_22_V_21_16,
   .enhancements = pvr_device_enhancements_22_49_21_16,
   .quirks = pvr_device_quirks_22_49_21_16,
};

#endif /* GE8100_H */

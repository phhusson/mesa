/*
 * Copyright © 2026 Antigravity / Turnip A5XX Bring-Up
 * SPDX-License-Identifier: MIT
 */

#ifndef TU_A5XX_H
#define TU_A5XX_H

#include "tu_common.h"

struct tu_physical_device;
struct tu_device;
struct tu_cmd_buffer;
struct vk_device_extension_table;
struct vk_features;
struct vk_properties;
struct vk_device_dispatch_table;

void tu_a5xx_get_device_extensions(const struct tu_physical_device *device,
                                   struct vk_device_extension_table *ext);

void tu_a5xx_get_features(struct tu_physical_device *pdevice,
                          struct vk_features *features);

void tu_a5xx_get_properties(struct tu_physical_device *pdevice,
                            struct vk_properties *props);

void tu_a5xx_create_device_dispatch(struct vk_device_dispatch_table *dispatch_table);

void tu_a5xx_emit_preamble(struct tu_device *device, struct tu_cs *cs);

VkResult tu_a5xx_device_init(struct tu_device *device);
void tu_a5xx_device_finish(struct tu_device *device);
void tu_a5xx_cmd_buffer_finish(struct tu_cmd_buffer *cmd);
void tu_a5xx_resolve_uab_patches(struct tu_cmd_buffer *cmd);

#endif /* TU_A5XX_H */

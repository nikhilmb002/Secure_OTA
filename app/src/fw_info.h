/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Read-only view of the MCUboot image state.
 */

#ifndef APP_FW_INFO_H_
#define APP_FW_INFO_H_

#include <stdbool.h>
#include <stdint.h>

#include "ota_policy.h"

struct fw_slot_info {
	bool valid;
	struct ota_version version;
	uint32_t image_size;
};

struct fw_info {
	uint8_t active_slot;
	bool confirmed;
	/** MCUboot will test-boot a staged image on the next reset. */
	bool update_pending;
	/** MCUboot will revert the running image on the next reset. */
	bool revert_pending;
	struct fw_slot_info slot[2];
	uint32_t slot_size;
};

/**
 * Read the running and staged image headers plus the MCUboot swap state.
 *
 * @retval 0 on success (individual slots may still be invalid)
 * @retval negative if the running image header cannot be read
 */
int fw_info_read(struct fw_info *info);

/** Human-readable name for a BOOT_SWAP_TYPE_* value. */
const char *fw_info_swap_type_str(int swap_type);

#endif /* APP_FW_INFO_H_ */

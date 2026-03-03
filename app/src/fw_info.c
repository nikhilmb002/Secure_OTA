/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>

#include "fw_info.h"

LOG_MODULE_REGISTER(fw_info, LOG_LEVEL_INF);

static const uint8_t slot_area_id[2] = {
	FIXED_PARTITION_ID(slot0_partition),
	FIXED_PARTITION_ID(slot1_partition),
};

static int read_slot(uint8_t slot, struct fw_slot_info *out)
{
	struct mcuboot_img_header hdr;
	int rc;

	out->valid = false;
	out->image_size = 0U;

	rc = boot_read_bank_header(slot_area_id[slot], &hdr, sizeof(hdr));
	if (rc != 0) {
		return rc;
	}

	if (hdr.mcuboot_version != 1U) {
		LOG_ERR("slot %u: unsupported header version %u", slot, hdr.mcuboot_version);
		return -ENOTSUP;
	}

	out->version.major = hdr.h.v1.sem_ver.major;
	out->version.minor = hdr.h.v1.sem_ver.minor;
	out->version.revision = hdr.h.v1.sem_ver.revision;
	out->version.build = hdr.h.v1.sem_ver.build_num;
	out->image_size = hdr.h.v1.image_size;
	out->valid = true;

	return 0;
}

int fw_info_read(struct fw_info *info)
{
	uint8_t active_area;
	int swap_type;

	if (info == NULL) {
		return -EINVAL;
	}

	info->active_slot = 0U;
	info->confirmed = boot_is_img_confirmed();
	info->update_pending = false;
	info->revert_pending = false;
	info->slot[0] = (struct fw_slot_info){0};
	info->slot[1] = (struct fw_slot_info){0};
	info->slot_size = DT_REG_SIZE(DT_NODELABEL(slot0_partition));

	for (uint8_t i = 0U; i < 2U; i++) {
		int rc = read_slot(i, &info->slot[i]);

		if (rc != 0) {
			LOG_DBG("slot %u: no readable image (%d)", i, rc);
		} else if (info->slot[i].image_size > info->slot_size) {
			LOG_WRN("slot %u: image size %u exceeds slot size %u", i,
				info->slot[i].image_size, info->slot_size);
		}
	}

	active_area = boot_fetch_active_slot();
	if (active_area == slot_area_id[0]) {
		info->active_slot = 0U;
	} else if (active_area == slot_area_id[1]) {
		info->active_slot = 1U;
	}

	swap_type = mcuboot_swap_type();
	switch (swap_type) {
	case BOOT_SWAP_TYPE_TEST:
	case BOOT_SWAP_TYPE_PERM:
		info->update_pending = true;
		break;
	case BOOT_SWAP_TYPE_REVERT:
		info->revert_pending = true;
		break;
	default:
		break;
	}

	if (!info->slot[info->active_slot].valid) {
		LOG_ERR("running image header is unreadable");
		return -ENOENT;
	}

	return 0;
}

const char *fw_info_swap_type_str(int swap_type)
{
	switch (swap_type) {
	case BOOT_SWAP_TYPE_NONE:
		return "none";
	case BOOT_SWAP_TYPE_TEST:
		return "test";
	case BOOT_SWAP_TYPE_PERM:
		return "permanent";
	case BOOT_SWAP_TYPE_REVERT:
		return "revert";
	case BOOT_SWAP_TYPE_FAIL:
		return "fail";
	default:
		return "unknown";
	}
}

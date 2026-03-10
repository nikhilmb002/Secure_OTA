/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * MCUmgr/SMP over Bluetooth LE.
 *
 * The SMP GATT service is registered by the MCUmgr Bluetooth transport
 * (CONFIG_MCUMGR_TRANSPORT_BT). This file only brings up the host stack and
 * keeps a connectable advertisement running.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "transports.h"

LOG_MODULE_REGISTER(ota_ble, LOG_LEVEL_INF);

#if defined(CONFIG_APP_TRANSPORT_BLE)

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>

static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static int start_advertising(void)
{
	int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), NULL, 0);

	if (err != 0 && err != -EALREADY) {
		LOG_ERR("advertising failed: %d", err);
		return err;
	}

	LOG_INF("advertising as \"%s\"", CONFIG_BT_DEVICE_NAME);
	return 0;
}

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err != 0) {
		LOG_WRN("connection failed: 0x%02x", err);
		return;
	}

	LOG_INF("SMP client connected");
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	LOG_INF("SMP client disconnected (0x%02x), advertising again", reason);
	(void)start_advertising();
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
	.connected = connected,
	.disconnected = disconnected,
};

int transports_start_ble(void)
{
	int err = bt_enable(NULL);

	if (err != 0) {
		LOG_ERR("Bluetooth init failed: %d", err);
		return err;
	}

	LOG_INF("Bluetooth ready");
	return start_advertising();
}

#else /* CONFIG_APP_TRANSPORT_BLE */

int transports_start_ble(void)
{
	return -ENOTSUP;
}

#endif /* CONFIG_APP_TRANSPORT_BLE */

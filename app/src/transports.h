/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Build-time selectable MCUmgr/SMP transports.
 */

#ifndef APP_TRANSPORTS_H_
#define APP_TRANSPORTS_H_

/**
 * Start the BLE SMP transport (advertising + connection handling).
 *
 * @retval 0 when the stack is up and advertising
 * @retval -ENOTSUP when the image was built without BLE support
 */
int transports_start_ble(void);

/**
 * Start the Wi-Fi station and the UDP SMP transport.
 *
 * @retval 0 when the connection procedure was started
 * @retval -ENOTSUP when the image was built without Wi-Fi support
 */
int transports_start_wifi(void);

#endif /* APP_TRANSPORTS_H_ */

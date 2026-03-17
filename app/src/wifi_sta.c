/*
 * Copyright (c) 2026 Secure OTA contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * MCUmgr/SMP over UDP on Wi-Fi.
 *
 * The UDP transport listens on CONFIG_MCUMGR_TRANSPORT_UDP_PORT (1337 by
 * default) once the network stack is up. This file brings up the station and
 * keeps it associated; it does not touch the SMP socket.
 *
 * SMP over UDP is plaintext. It is intended for lab networks and controlled
 * update VLANs; see docs/architecture.md for the production position.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "transports.h"

LOG_MODULE_REGISTER(ota_wifi, LOG_LEVEL_INF);

#if defined(CONFIG_APP_TRANSPORT_WIFI)

#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>

static K_SEM_DEFINE(link_sem, 0, 1);

static void wifi_event_handler(struct net_mgmt_event_callback *cb, uint64_t event,
			       struct net_if *iface)
{
	const struct wifi_status *status = (const struct wifi_status *)cb->info;

	switch (event) {
	case NET_EVENT_WIFI_CONNECT_RESULT:
		if (status != NULL && status->status == 0) {
			LOG_INF("associated with \"%s\"", CONFIG_APP_WIFI_SSID);
			net_dhcpv4_start(iface);
			k_sem_give(&link_sem);
		} else {
			LOG_ERR("association failed: %d", status != NULL ? status->status : -EIO);
			k_sem_give(&link_sem);
		}
		break;
	case NET_EVENT_WIFI_DISCONNECT_RESULT:
		LOG_WRN("link lost (reason %d)", status != NULL ? status->status : -EIO);
		k_sem_give(&link_sem);
		break;
	default:
		break;
	}
}

static void wifi_thread(void *a, void *b, void *c)
{
	struct net_if *iface = net_if_get_default();
	struct net_mgmt_event_callback cb;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	net_mgmt_init_event_callback(&cb, wifi_event_handler,
				     NET_EVENT_WIFI_CONNECT_RESULT |
					     NET_EVENT_WIFI_DISCONNECT_RESULT);
	net_mgmt_add_event_callback(&cb);

	while (!net_if_is_up(iface)) {
		k_sleep(K_SECONDS(1));
	}

	for (;;) {
		struct wifi_connect_req_params params = {
			.ssid = (const uint8_t *)CONFIG_APP_WIFI_SSID,
			.ssid_length = sizeof(CONFIG_APP_WIFI_SSID) - 1,
			.psk = (const uint8_t *)CONFIG_APP_WIFI_PSK,
			.psk_length = sizeof(CONFIG_APP_WIFI_PSK) - 1,
			.channel = WIFI_CHANNEL_ANY,
			.security = sizeof(CONFIG_APP_WIFI_PSK) > 1 ? WIFI_SECURITY_TYPE_PSK
								   : WIFI_SECURITY_TYPE_NONE,
			.timeout = CONFIG_APP_WIFI_CONNECT_TIMEOUT_S,
		};
		int rc;

		LOG_INF("connecting to \"%s\" (%s)", CONFIG_APP_WIFI_SSID,
			params.security == WIFI_SECURITY_TYPE_NONE ? "open" : "WPA2-PSK");

		rc = net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &params, sizeof(params));
		if (rc != 0) {
			LOG_ERR("cannot start association: %d", rc);
			k_sleep(K_SECONDS(5));
			continue;
		}

		if (k_sem_take(&link_sem, K_SECONDS(CONFIG_APP_WIFI_CONNECT_TIMEOUT_S)) != 0) {
			LOG_ERR("association timed out");
			k_sleep(K_SECONDS(5));
			continue;
		}

		/* Wait for the matching disconnect before retrying. */
		(void)k_sem_take(&link_sem, K_FOREVER);
		LOG_INF("reconnecting");
		k_sleep(K_SECONDS(2));
	}
}

K_THREAD_DEFINE(wifi_thread_id, 4096, wifi_thread, NULL, NULL, NULL, K_PRIO_PREEMPT(8), 0, 0);

int transports_start_wifi(void)
{
	LOG_INF("SMP/UDP transport on port %d", CONFIG_MCUMGR_TRANSPORT_UDP_PORT);
	return 0;
}

#else /* CONFIG_APP_TRANSPORT_WIFI */

int transports_start_wifi(void)
{
	return -ENOTSUP;
}

#endif /* CONFIG_APP_TRANSPORT_WIFI */

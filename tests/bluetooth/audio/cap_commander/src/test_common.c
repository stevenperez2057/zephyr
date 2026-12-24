/* test_common.c - common procedures for unit test of CAP commander */

/*
 * Copyright (c) 2024 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/hci_types.h>
#include <zephyr/sys/slist.h>
#include <zephyr/sys/util.h>
#include <zephyr/ztest_assert.h>

#include "cap_commander.h"
#include "conn.h"
#include "cap_mocks.h"
#include "test_common.h"

/* The queue is driven from the test thread, not from inside the mocked API.
 * This models asynchronous completion without sleeps or scheduling races.
 */
struct mock_event {
	sys_snode_t node;
	void (*handler)(void *);
	void *data;
};

static sys_slist_t pending_events = SYS_SLIST_STATIC_INIT(&pending_events);

void test_mock_event_submit(void (*handler)(void *), const void *data, size_t size)
{
	struct mock_event *event = malloc(sizeof(*event));

	zassert_not_null(event, "Failed to allocate mock event");
	event->data = malloc(size);
	zassert_not_null(event->data, "Failed to allocate mock event data");
	(void)memcpy(event->data, data, size);
	event->handler = handler;
	sys_slist_append(&pending_events, &event->node);
}

void test_mock_events_run(void)
{
	sys_snode_t *node;
	size_t count = 0U;

	while ((node = sys_slist_get(&pending_events)) != NULL) {
		struct mock_event *event = CONTAINER_OF(node, struct mock_event, node);

		zassert_true(++count <= 1024U, "Mock event queue did not drain");
		event->handler(event->data);
		free(event->data);
		free(event);
	}
}

static void test_mock_events_cleanup(void)
{
	const bool was_empty = sys_slist_is_empty(&pending_events);
	sys_snode_t *node;

	while ((node = sys_slist_get(&pending_events)) != NULL) {
		struct mock_event *event = CONTAINER_OF(node, struct mock_event, node);

		free(event->data);
		free(event);
	}

	zassert_true(was_empty, "Test left undelivered mock completion events");
}

void test_mocks_init(void)
{
	mock_cap_commander_init();
	mock_bt_aics_init();
	mock_bt_csip_init();
	mock_bt_micp_init();
	mock_bt_vcp_init();
	mock_bt_vocs_init();
}

void test_mocks_cleanup(void)
{
	test_mock_events_cleanup();
	mock_cap_commander_cleanup();
	mock_bt_aics_cleanup();
	mock_bt_csip_cleanup();
	mock_bt_micp_cleanup();
	mock_bt_vcp_cleanup();
	mock_bt_vocs_cleanup();
}

void test_conn_init(struct bt_conn *conn)
{
	conn->index = 0U;
	conn->info.type = BT_CONN_TYPE_LE;
	conn->info.role = BT_CONN_ROLE_PERIPHERAL;
	conn->info.state = BT_CONN_STATE_CONNECTED;
	conn->info.security.level = BT_SECURITY_L2;
	conn->info.security.enc_key_size = BT_ENC_KEY_SIZE_MAX;
	conn->info.security.flags = BT_SECURITY_FLAG_OOB | BT_SECURITY_FLAG_SC;
}

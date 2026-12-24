/* test_common.h */

/*
 * Copyright (c) 2024 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stddef.h>

#include <zephyr/bluetooth/conn.h>

#define BROADCAST_CODE "BroadcastCode"
#define RANDOM_SRC_ID  0x55U

void test_mocks_init(void);
void test_mocks_cleanup(void);

void test_conn_init(struct bt_conn *conn);

/* Mock completion events are delivered only when the test explicitly runs them. */
void test_mock_event_submit(void (*handler)(void *), const void *data, size_t size);
void test_mock_events_run(void);

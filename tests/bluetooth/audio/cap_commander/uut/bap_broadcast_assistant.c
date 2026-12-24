/*
 * Copyright (c) 2024 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/autoconf.h>
#include <zephyr/bluetooth/addr.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/audio/bap.h>
#include <zephyr/bluetooth/iso.h>
#include <zephyr/sys/slist.h>
#include <zephyr/ztest_assert.h>

#include "bap_broadcast_assistant.h"
#include "test_common.h"

static sys_slist_t broadcast_assistant_cbs = SYS_SLIST_STATIC_INIT(&broadcast_assistant_cbs);

/* when > 0 immediately return from the add_src callback the specified number of times
 * This allows us to test the CAP cancel command by not successfully sending all the
 * requests, so that we can cancel before the CAP commander implementation is done
 * with the procedure.
 * In the mock, skipping the response leaves the procedure pending until cancellation.
 */
static unsigned int add_src_skip;

void set_skip_add_src(unsigned int setting)
{
	add_src_skip = setting;
}

struct bap_broadcast_assistant_recv_state_info {
	uint8_t src_id;
	/** Cached PAST available */
	bool past_avail;
	uint8_t adv_sid;
	uint32_t broadcast_id;
	bt_addr_le_t addr;
};

struct bap_broadcast_assistant_instance {
	struct bt_conn *conn;
	struct bap_broadcast_assistant_recv_state_info recv_states;
	/*
	 * the following are not part of the broadcast_assistant instance, but adding them allow us
	 * to easily check pa_sync and bis_sync states
	 */
	enum bt_bap_pa_state pa_sync_state;
	uint8_t num_subgroups;
	struct bt_bap_bass_subgroup subgroups[CONFIG_BT_BAP_BASS_MAX_SUBGROUPS];
};

static struct bap_broadcast_assistant_instance broadcast_assistants[CONFIG_BT_MAX_CONN];
static uint8_t max_src_id;

static struct bap_broadcast_assistant_instance *inst_by_conn(struct bt_conn *conn)
{
	struct bap_broadcast_assistant_instance *inst;

	zassert_not_null(conn, "conn is NULL");

	inst = &broadcast_assistants[bt_conn_index(conn)];

	return inst;
}

int bt_bap_broadcast_assistant_register_cb(struct bt_bap_broadcast_assistant_cb *cb)
{
	struct bt_bap_broadcast_assistant_cb *tmp;

	if (cb == NULL) {
		return -EINVAL;
	}

	SYS_SLIST_FOR_EACH_CONTAINER(&broadcast_assistant_cbs, tmp, _node) {
		if (tmp == cb) {
			return -EALREADY;
		}
	}

	sys_slist_append(&broadcast_assistant_cbs, &cb->_node);

	return 0;
}

int bt_bap_broadcast_assistant_unregister_cb(struct bt_bap_broadcast_assistant_cb *cb)
{
	if (cb == NULL) {
		return -EINVAL;
	}

	if (!sys_slist_find_and_remove(&broadcast_assistant_cbs, &cb->_node)) {
		return -EALREADY;
	}

	return 0;
}

enum ba_event_type {
	BA_ADD,
	BA_MOD,
	BA_REM,
	BA_CODE,
};

struct mock_ba_event {
	enum ba_event_type type;
	struct bt_conn *conn;
	struct bt_bap_scan_delegator_recv_state state;
	uint8_t src_id;
};

static void dispatch_ba_event(void *data)
{
	const struct mock_ba_event *event = data;
	struct bt_bap_broadcast_assistant_cb *listener, *next;

	SYS_SLIST_FOR_EACH_CONTAINER_SAFE(&broadcast_assistant_cbs, listener, next, _node) {
		switch (event->type) {
		case BA_ADD:
			if (listener->add_src != NULL) {
				listener->add_src(event->conn, 0);
			}
			if (listener->recv_state != NULL) {
				listener->recv_state(event->conn, 0, &event->state);
			}
			break;
		case BA_MOD:
			if (listener->mod_src != NULL) {
				listener->mod_src(event->conn, 0);
			}
			if (listener->recv_state != NULL) {
				listener->recv_state(event->conn, 0, &event->state);
			}
			break;
		case BA_REM:
			if (listener->rem_src != NULL) {
				listener->rem_src(event->conn, 0);
			}
			if (listener->recv_state_removed != NULL) {
				listener->recv_state_removed(event->conn, event->src_id);
			}
			break;
		case BA_CODE:
			if (listener->broadcast_code != NULL) {
				listener->broadcast_code(event->conn, 0);
			}
			break;
		}
	}
}

static void queue_ba_event(enum ba_event_type type, struct bt_conn *conn,
			   const struct bt_bap_scan_delegator_recv_state *state, uint8_t src_id)
{
	struct mock_ba_event event = {
		.type = type,
		.conn = conn,
		.src_id = src_id,
	};

	if (state != NULL) {
		event.state = *state;
	}

	test_mock_event_submit(dispatch_ba_event, &event, sizeof(event));
}

int bt_bap_broadcast_assistant_add_src(struct bt_conn *conn,
				       const struct bt_bap_broadcast_assistant_add_src_param *param)
{
	struct bap_broadcast_assistant_instance *inst;
	struct bt_bap_scan_delegator_recv_state state = {0};

	if (add_src_skip != 0) {
		add_src_skip--;

		return 0;
	}

	/* Note that proper parameter checking is done in the caller */
	zassert_not_null(conn, "conn is NULL");
	zassert_not_null(param, "param is NULL");

	inst = inst_by_conn(conn);
	zassert_not_null(inst, "inst is NULL");

	max_src_id++;
	inst->recv_states.past_avail = false;

	state.src_id = inst->recv_states.src_id = max_src_id;
	state.adv_sid = inst->recv_states.adv_sid = param->adv_sid;
	state.broadcast_id = inst->recv_states.broadcast_id = param->broadcast_id;
	state.pa_sync_state = inst->pa_sync_state =
		param->pa_sync ? BT_BAP_PA_STATE_SYNCED : BT_BAP_PA_STATE_NOT_SYNCED;
	state.num_subgroups = inst->num_subgroups = param->num_subgroups;

	for (size_t i = 0U; i < param->num_subgroups; i++) {
		state.subgroups[i].bis_sync = inst->subgroups[i].bis_sync =
			param->subgroups[i].bis_sync;
	}

	bt_addr_le_copy(&inst->recv_states.addr, &param->addr);
	bt_addr_le_copy(&state.addr, &param->addr);

	queue_ba_event(BA_ADD, conn, &state, 0U);

	return 0;
}

int bt_bap_broadcast_assistant_mod_src(struct bt_conn *conn,
				       const struct bt_bap_broadcast_assistant_mod_src_param *param)
{
	struct bap_broadcast_assistant_instance *inst;
	struct bt_bap_scan_delegator_recv_state state = {0};

	zassert_not_null(conn, "conn is NULL");
	zassert_not_null(param, "param is NULL");

	inst = inst_by_conn(conn);
	zassert_not_null(inst, "inst is NULL");

	state.pa_sync_state = param->pa_sync ? BT_BAP_PA_STATE_SYNCED : BT_BAP_PA_STATE_NOT_SYNCED;
	state.src_id = param->src_id;
	inst->recv_states.src_id = param->src_id;
	inst->pa_sync_state = param->pa_sync;

	state.num_subgroups = param->num_subgroups;
	inst->num_subgroups = param->num_subgroups;
	for (size_t i = 0U; i < param->num_subgroups; i++) {
		state.subgroups[i].bis_sync = param->subgroups[i].bis_sync;
		inst->subgroups[i].bis_sync = param->subgroups[i].bis_sync;
	}
	queue_ba_event(BA_MOD, conn, &state, 0U);

	return 0;
}

int bt_bap_broadcast_assistant_rem_src(struct bt_conn *conn, uint8_t src_id)
{
	struct bap_broadcast_assistant_instance *inst;

	zassert_not_null(conn, "conn is NULL");

	inst = inst_by_conn(conn);
	zassert_equal(src_id, inst->recv_states.src_id, "Invalid src_id");
	zassert_equal(BT_BAP_PA_STATE_NOT_SYNCED, inst->pa_sync_state, "Invalid sync state");
	for (int i = 0; i < inst->num_subgroups; i++) {
		zassert_equal(0, inst->subgroups[i].bis_sync);
	}

	queue_ba_event(BA_REM, conn, NULL, src_id);

	return 0;
}

int bt_bap_broadcast_assistant_set_broadcast_code(
	struct bt_conn *conn, uint8_t src_id,
	const uint8_t broadcast_code[BT_ISO_BROADCAST_CODE_SIZE])
{
	int err;

	zassert_not_null(conn, "conn is NULL");

	zassert_equal(src_id, RANDOM_SRC_ID, "Invalid src_id");

	err = strncmp((const char *)broadcast_code, BROADCAST_CODE, sizeof(BROADCAST_CODE));
	zassert_equal(0, err, "Unexpected broadcast code");

	queue_ba_event(BA_CODE, conn, NULL, src_id);

	return 0;
}

/*
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/sys/slist.h>
#include <zephyr/sys/util.h>
#include <zephyr/ztest_assert.h>

#include "mock_completion_events.h"

struct mock_completion_event {
	sys_snode_t node;
	void (*handler)(const void *);
	void *data;
};

static sys_slist_t pending_events = SYS_SLIST_STATIC_INIT(&pending_events);

void mock_completion_submit(void (*handler)(const void *), const void *data, size_t size)
{
	struct mock_completion_event *event = malloc(sizeof(*event));

	zassert_not_null(event, "Failed to allocate completion event");
	event->data = malloc(size);
	zassert_not_null(event->data, "Failed to allocate completion data");
	(void)memcpy(event->data, data, size);
	event->handler = handler;
	sys_slist_append(&pending_events, &event->node);
}

void mock_completion_run(void)
{
	sys_snode_t *node;
	size_t count = 0U;

	/* Each handler returns before the next is run, including events enqueued
	 * by another handler. Mocked completion callbacks are never delivered recursively.
	 */
	while ((node = sys_slist_get(&pending_events)) != NULL) {
		struct mock_completion_event *event =
			CONTAINER_OF(node, struct mock_completion_event, node);

		zassert_true(++count <= 1024U, "Mock completion queue did not drain");
		event->handler(event->data);
		free(event->data);
		free(event);
	}
}

void mock_completion_cleanup(void)
{
	const bool was_empty = sys_slist_is_empty(&pending_events);
	sys_snode_t *node;

	while ((node = sys_slist_get(&pending_events)) != NULL) {
		struct mock_completion_event *event =
			CONTAINER_OF(node, struct mock_completion_event, node);

		free(event->data);
		free(event);
	}

	zassert_true(was_empty, "Test left undelivered completion events");
}

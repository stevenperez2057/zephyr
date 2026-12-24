/*
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_TESTS_BLUETOOTH_AUDIO_MOCK_COMPLETION_EVENTS_H_
#define ZEPHYR_TESTS_BLUETOOTH_AUDIO_MOCK_COMPLETION_EVENTS_H_

#include <stddef.h>

/*
 * CAP tests opt in to deferred completion. Other users of the shared mocks
 * retain their existing synchronous behavior.
 */
#if defined(BT_AUDIO_TEST_DEFER_CALLBACKS)
void mock_completion_submit(void (*handler)(const void *), const void *data, size_t size);
void mock_completion_run(void);
void mock_completion_cleanup(void);
#else
static inline void mock_completion_submit(void (*handler)(const void *), const void *data,
					  size_t size)
{
	(void)size;
	handler(data);
}
#endif

#endif /* ZEPHYR_TESTS_BLUETOOTH_AUDIO_MOCK_COMPLETION_EVENTS_H_ */

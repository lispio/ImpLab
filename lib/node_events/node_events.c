/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The node's queue of events (see include/implab/node_events.h).
 */

#include <string.h>

#include <zephyr/sys/util.h>

#include <implab/node_events.h>

struct entry {
	struct implab_imptalk_event ev;
	uint8_t priority;
	int64_t at_ms;
};

/* In the order they were added: the oldest first. */
static struct entry queue[IMPLAB_NODE_EVENTS_MAX];
static size_t count;
/* The places given by the last peek, to take out on commit. */
static size_t peeked[IMPLAB_IMPTALK_MAX_EVENTS];
static size_t peeked_n;

static void remove_at(size_t i)
{
	memmove(&queue[i], &queue[i + 1], (count - i - 1) * sizeof(queue[0]));
	count--;
}

void implab_node_events_clear(void)
{
	count = 0;
	peeked_n = 0;
}

bool implab_node_events_add(uint16_t code, uint8_t flags, int32_t arg, uint8_t priority, int64_t now_ms)
{
	if (priority > IMPLAB_IMPTALK_PRIORITY_CRITICAL) {
		priority = IMPLAB_IMPTALK_PRIORITY_CRITICAL;
	}
	if (count == ARRAY_SIZE(queue)) {
		/* The oldest of the lowest priority makes room, if it is not above the new one and not critical. */
		size_t low = 0;

		for (size_t i = 1; i < count; i++) {
			if (queue[i].priority < queue[low].priority) {
				low = i;
			}
		}
		if (queue[low].priority > priority || queue[low].priority == IMPLAB_IMPTALK_PRIORITY_CRITICAL) {
			return false;
		}
		remove_at(low);
	}
	peeked_n = 0; /* the places have moved: a commit now would take the wrong ones */
	queue[count++] = (struct entry){
		.ev = {.code = code, .flags = flags, .arg = arg}, .priority = priority, .at_ms = now_ms};
	return true;
}

size_t implab_node_events_peek(struct implab_imptalk_events *out, int64_t now_ms)
{
	uint8_t top = 0;

	peeked_n = 0;
	for (size_t i = 0; i < count; i++) {
		top = MAX(top, queue[i].priority);
	}
	*out = (struct implab_imptalk_events){.priority = top};
	for (size_t i = 0; i < count && peeked_n < IMPLAB_IMPTALK_MAX_EVENTS; i++) {
		if (queue[i].priority != top) {
			continue;
		}
		if (peeked_n == 0) {
			int64_t age = (now_ms - queue[i].at_ms) / 1000;

			out->age_s = (uint16_t)CLAMP(age, 0, UINT16_MAX);
		}
		out->events[peeked_n] = queue[i].ev;
		peeked[peeked_n++] = i;
	}
	out->count = (uint8_t)peeked_n;
	return peeked_n;
}

void implab_node_events_commit(void)
{
	/* From the last place back, so the earlier places stay where they are. */
	while (peeked_n > 0) {
		remove_at(peeked[--peeked_n]);
	}
}

size_t implab_node_events_count(void)
{
	return count;
}

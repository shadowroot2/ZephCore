/* SPDX-License-Identifier: MIT */
#pragma once

/*
 * The room server's post ring: `cap` slots, of which the first `limit` are in
 * use (`room.posts`). A slot with post_timestamp 0 is empty. No heap.
 */

/* Keeps the newest `limit` posts, oldest first in slots 0..k-1, and clears
 * every other slot. Returns the next slot to write: k % limit. */
template <typename Post>
static inline int room_posts_compact(Post *posts, int cap, int limit)
{
	int count = 0;

	for (int i = 0; i < cap; i++) {
		if (posts[i].post_timestamp != 0) {
			count++;
		}
	}
	/* Drop the oldest until `limit` remain. */
	for (; count > limit; count--) {
		int oldest = -1;

		for (int i = 0; i < cap; i++) {
			if (posts[i].post_timestamp != 0 &&
			    (oldest < 0 || posts[i].post_timestamp < posts[oldest].post_timestamp)) {
				oldest = i;
			}
		}
		posts[oldest].clear();
	}
	/* Selection sort by timestamp into slots 0..count-1. */
	for (int t = 0; t < count; t++) {
		int min = -1;

		for (int i = t; i < cap; i++) {
			if (posts[i].post_timestamp != 0 &&
			    (min < 0 || posts[i].post_timestamp < posts[min].post_timestamp)) {
				min = i;
			}
		}
		if (min != t) {
			Post tmp = posts[t];
			posts[t] = posts[min];
			posts[min] = tmp;
		}
	}
	return limit > 0 ? count % limit : 0;
}

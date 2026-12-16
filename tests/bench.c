#include "conntrack.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define RUNS 41

static double milliseconds(void)
{
	struct timespec t;
	assert(!clock_gettime(CLOCK_MONOTONIC, &t));
	return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static int compare(const void *a, const void *b)
{
	double diff = *(const double *)a - *(const double *)b;
	return (diff > 0) - (diff < 0);
}

int main(int argc, char **argv)
{
	assert(argc == 2);
	unsigned count = atoi(argv[1]);
	struct ct_sample *cache = NULL;
	struct ct_query query = { .rows = 50, .hide_local = true };
	struct ct_result result;
	double elapsed[RUNS];
	for (int i = 0; i < RUNS; i++) {
		/* Reset outside the timer so each measured read has a positive delta. */
		assert(ct_snapshot(&cache, "flows0", "leases", 2*i+1, &query, &result));
		double start = milliseconds();
		assert(ct_snapshot(&cache, "flows1", "leases", 2*i+2, &query, &result));
		elapsed[i] = milliseconds() - start;
		assert(result.count == count && result.matched == 2*count && result.length == 50);
		assert(result.interval == 1 && result.rows[0].flow->rate[1] == 30*1024);
		for (unsigned j = 1; j < result.length; j++) {
			const struct ct_row *a = &result.rows[j-1], *b = &result.rows[j];
			assert(a->flow->rate[a->dir] >= b->flow->rate[b->dir]);
		}
	}
	ct_free(cache);
	qsort(elapsed, RUNS, sizeof(*elapsed), compare);
	printf("C snapshot %u flows: p50 %.3f ms, p95 %.3f ms (%d samples)\n",
	       count, elapsed[RUNS/2], elapsed[RUNS*95/100], RUNS);
	return count == 711 && elapsed[RUNS*95/100] > 50.0;
}

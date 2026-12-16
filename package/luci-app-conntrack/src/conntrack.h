#ifndef LUCI_CONNTRACK_H
#define LUCI_CONNTRACK_H

#include <stdbool.h>
#include <stdint.h>

#define CT_MAX_FLOWS 8192
#define CT_MAX_ROWS 500
#define CT_MAX_FILTER 128
#define CT_MAX_AGE 30
#define CT_ADDR_LEN 46

struct ct_tuple {
	char src[CT_ADDR_LEN], dst[CT_ADDR_LEN];
	char sport[6], dport[6], type[4], code[4], id[6];
	char srckey[13], dstkey[13];
};

struct ct_key {
	char family[5], proto[16], number[4], zone[6], zone_orig[6], zone_reply[6];
	struct ct_tuple tuple[2];
};

struct ct_flow {
	struct ct_key key;
	char state[24];
	bool accounted[2];
	uint64_t bytes[2];
	double rate[2]; /* Negative means unavailable. */
};

struct ct_query {
	int rows;
	bool hide_local, by_bytes;
	char src[CT_MAX_FILTER + 1], dst[CT_MAX_FILTER + 1];
};

struct ct_row {
	const struct ct_flow *flow;
	const char *src_name, *dst_name;
	int dir;
};

struct ct_result {
	double interval;
	unsigned count, matched, missing, length;
	bool truncated;
	struct ct_row rows[CT_MAX_ROWS];
};

struct ct_sample;

/* Result pointers refer to the cached sample until the next collection. */
bool ct_snapshot(struct ct_sample **cache, const char *table, const char *leases,
                 double now, const struct ct_query *query, struct ct_result *result);
void ct_free(struct ct_sample *sample);

#endif

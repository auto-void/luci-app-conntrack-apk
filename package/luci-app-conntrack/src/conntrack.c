#include "conntrack.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define FLOW_BUCKETS 4096
#define HOST_BUCKETS 256
#define MAX_HOSTS 4096

struct host {
	char ip[CT_ADDR_LEN], name[256];
	uint16_t next;
};

struct ct_sample {
	double at, interval;
	unsigned count, missing, num_hosts;
	bool truncated;
	struct ct_flow *flows;
	struct host *hosts;
	uint16_t host_index[HOST_BUCKETS];
};

void ct_free(struct ct_sample *sample)
{
	if (sample) {
		free(sample->hosts);
		free(sample->flows);
		free(sample);
	}
}

/* /proc and dnsmasq both use whitespace-delimited fields. */
static char *token(char **cursor)
{
	char *start = *cursor;
	while (*start && isspace((unsigned char)*start))
		start++;
	if (!*start)
		return NULL;
	char *end = start;
	while (*end && !isspace((unsigned char)*end))
		end++;
	if (*end)
		*end++ = '\0';
	*cursor = end;
	return start;
}

static bool copy_field(char *dest, size_t size, const char *value)
{
	size_t n = strlen(value);
	if (!n || n >= size)
		return false;
	memcpy(dest, value, n + 1);
	return true;
}

static bool parse_counter(const char *value, uint64_t *counter)
{
	if (!isdigit((unsigned char)*value))
		return false;
	char *end;
	errno = 0;
	*counter = strtoull(value, &end, 10);
	return !errno && !*end;
}

static bool parse_flow(char *line, struct ct_flow *flow)
{
	char *family = token(&line);
	if (!family || (strcmp(family, "ipv4") && strcmp(family, "ipv6")))
		return false;
	if (!token(&line))
		return false;
	char *proto = token(&line);
	char *number = token(&line);
	struct ct_key *key = &flow->key;
	if (!proto || !number || !copy_field(key->proto, sizeof(key->proto), proto) ||
	    !copy_field(key->number, sizeof(key->number), number))
		return false;
	memcpy(key->family, family, sizeof(key->family));

	/* Offloaded flows may omit the timeout. Locate both tuples by src=. */
	int dir = -1;
	char *field;
	while ((field = token(&line))) {
		char *value = strchr(field, '=');
		if (!value) {
			if (!flow->state[0]) {
				if (!strcmp(field, "[UNREPLIED]"))
					strcpy(flow->state, "UNREPLIED");
				else if (!strcmp(field, "[ASSURED]"))
					strcpy(flow->state, "ASSURED");
				else if (dir < 0 && isupper((unsigned char)*field))
					copy_field(flow->state, sizeof(flow->state), field);
			}
			continue;
		}
		*value++ = '\0';
		if (!strcmp(field, "src") && ++dir > 1)
			return false;
		if (dir < 0)
			continue;
		struct ct_tuple *t = &key->tuple[dir];
		if (!strcmp(field, "bytes")) {
			flow->accounted[dir] = parse_counter(value, &flow->bytes[dir]);
			continue;
		}
		if (!strcmp(field, "packets"))
			continue;

		/* Never truncate identity fields and accidentally combine two flows. */
#define FIELD(name, target) \
		if (!strcmp(field, name)) { \
			if (!copy_field(target, sizeof(target), value)) \
				return false; \
			continue; \
		}
		FIELD("src", t->src)
		FIELD("dst", t->dst)
		FIELD("sport", t->sport)
		FIELD("dport", t->dport)
		FIELD("type", t->type)
		FIELD("code", t->code)
		FIELD("id", t->id)
		FIELD("srckey", t->srckey)
		FIELD("dstkey", t->dstkey)
		FIELD("zone", key->zone)
		FIELD("zone-orig", key->zone_orig)
		FIELD("zone-reply", key->zone_reply)
#undef FIELD
	}
	if (!flow->state[0])
		strcpy(flow->state, "-");
	return dir == 1 && key->tuple[0].dst[0] && key->tuple[1].dst[0];
}

static uint32_t hash_text(uint32_t hash, const char *s)
{
	while (*s)
		hash = (hash ^ (unsigned char)*s++) * 16777619u;
	return hash;
}

static unsigned bucket(const struct ct_key *key)
{
	const struct ct_tuple *t = &key->tuple[0];
	uint32_t hash = hash_text(2166136261u, t->src);
	hash = hash_text(hash, t->dst);
	hash = hash_text(hash, t->sport);
	hash = hash_text(hash, t->dport);
	return hash_text(hash, t->id) % FLOW_BUCKETS;
}

/* One-based indices keep the lookup tables small. Compare the entire key on collision. */
struct history {
	uint16_t head[FLOW_BUCKETS], next[CT_MAX_FLOWS];
};

static void calculate_rates(struct ct_sample *sample, const struct ct_sample *old,
                            struct history *index)
{
	for (unsigned i = 0; i < old->count; i++) {
		unsigned b = bucket(&old->flows[i].key);
		index->next[i] = index->head[b];
		index->head[b] = i + 1;
	}
	sample->interval = sample->at - old->at;
	for (unsigned i = 0; i < sample->count; i++) {
		struct ct_flow *f = &sample->flows[i];
		unsigned pos = index->head[bucket(&f->key)];
		for (; pos; pos = index->next[pos - 1]) {
			const struct ct_flow *prev = &old->flows[pos - 1];
			if (memcmp(&prev->key, &f->key, sizeof(f->key)))
				continue;
			for (int d = 0; d < 2; d++) {
				if (prev->accounted[d] && f->accounted[d] && f->bytes[d] >= prev->bytes[d])
					f->rate[d] = (f->bytes[d] - prev->bytes[d]) / sample->interval;
			}
			break;
		}
	}
}

static bool read_line(FILE *fp, char *line, int size)
{
	while (fgets(line, size, fp)) {
		if (strchr(line, '\n') || feof(fp))
			return true;
		/* Discard a whole oversized line, including its trailing fragments. */
		int c;
		do {
			c = fgetc(fp);
		} while (c != '\n' && c != EOF);
	}
	return false;
}

static void read_hosts(struct ct_sample *sample, const char *path)
{
	FILE *fp = fopen(path, "r");
	if (!fp)
		return;
	char line[1024];
	unsigned capacity = 0;
	while (sample->num_hosts < MAX_HOSTS && read_line(fp, line, sizeof(line))) {
		char *cursor = line;
		if (!token(&cursor) || !token(&cursor))
			continue;
		char *ip = token(&cursor);
		char *name = token(&cursor);
		if (!ip || !name || !strcmp(name, "*"))
			continue;
		if (capacity == sample->num_hosts) {
			capacity = capacity ? capacity * 2 : 32;
			struct host *hosts = realloc(sample->hosts, capacity * sizeof(*hosts));
			if (!hosts)
				break;
			sample->hosts = hosts;
		}
		struct host *h = &sample->hosts[sample->num_hosts];
		if (!copy_field(h->ip, sizeof(h->ip), ip) || !copy_field(h->name, sizeof(h->name), name))
			continue;
		unsigned b = hash_text(2166136261u, ip) % HOST_BUCKETS;
		h->next = sample->host_index[b];
		sample->host_index[b] = ++sample->num_hosts;
	}
	fclose(fp);
}

static const char *hostname(const struct ct_sample *sample, const char *ip)
{
	unsigned b = hash_text(2166136261u, ip) % HOST_BUCKETS;
	unsigned pos = sample->host_index[b];
	while (pos) {
		const struct host *h = &sample->hosts[pos - 1];
		if (!strcmp(h->ip, ip))
			return h->name;
		pos = h->next;
	}
	return "";
}

static bool collect(struct ct_sample *sample, const char *path)
{
	FILE *fp = fopen(path, "r");
	if (!fp)
		return false;
	char line[2048];
	unsigned capacity = 0;
	bool ok = true;
	while (read_line(fp, line, sizeof(line))) {
		struct ct_flow f = { .rate = { -1, -1 } };
		if (!parse_flow(line, &f))
			continue;
		if (sample->count == CT_MAX_FLOWS) {
			sample->truncated = true;
			break;
		}
		if (capacity == sample->count) {
			capacity = capacity ? capacity * 2 : 128;
			struct ct_flow *flows = realloc(sample->flows, capacity * sizeof(*flows));
			if (!flows) {
				ok = false;
				break;
			}
			sample->flows = flows;
		}
		sample->flows[sample->count++] = f;
		if (!f.accounted[0] || !f.accounted[1])
			sample->missing++;
	}
	ok = ok && !ferror(fp);
	fclose(fp);
	return ok;
}

static bool local_ip(const char *ip)
{
	if (strchr(ip, ':')) {
		if (!strcmp(ip, "::") || !strcmp(ip, "::1"))
			return true;
		if (tolower((unsigned char)ip[0]) != 'f')
			return false;
		int second = tolower((unsigned char)ip[1]);
		return second == 'c' || second == 'd' ||
		       (second == 'e' && strchr("89abAB", ip[2]) != NULL);
	}
	if (!strncmp(ip, "172.", 4)) {
		char *end;
		long subnet = strtol(ip + 4, &end, 10);
		return *end == '.' && subnet >= 16 && subnet <= 31;
	}
	return !strncmp(ip, "10.", 3) || !strncmp(ip, "127.", 4) ||
	       !strncmp(ip, "192.168.", 8) || !strncmp(ip, "169.254.", 8) ||
	       !strcmp(ip, "0.0.0.0");
}

static bool matches(const char *filter, const char *ip, const char *name, const char *port)
{
	if (!*filter)
		return true;
	char text[CT_ADDR_LEN + 256 + 6 + 2];
	snprintf(text, sizeof(text), "%s %s %s", ip, name, port);
	size_t len = strlen(filter);
	for (char *p = text; *p; p++)
		if (!strncasecmp(p, filter, len))
			return true;
	return false;
}

/* A stable tie break also keeps idle flows from jumping on cache hits. */
static bool better(const struct ct_row *a, const struct ct_row *b, bool by_bytes)
{
	const struct ct_flow *fa = a->flow, *fb = b->flow;
	int da = a->dir, db = b->dir;
	if (by_bytes) {
		if (fa->accounted[da] != fb->accounted[db])
			return fa->accounted[da];
		if (fa->accounted[da] && fa->bytes[da] != fb->bytes[db])
			return fa->bytes[da] > fb->bytes[db];
	} else if (fa->rate[da] != fb->rate[db]) {
		return fa->rate[da] > fb->rate[db];
	}
	return fa == fb ? da < db : fa < fb;
}

/* The worst of the N retained rows is always at the root. */
static void sift_down(struct ct_row *rows, unsigned size, bool by_bytes)
{
	struct ct_row item = rows[0];
	unsigned pos = 0;
	while (2 * pos + 1 < size) {
		unsigned child = 2 * pos + 1;
		if (child + 1 < size && better(&rows[child], &rows[child + 1], by_bytes))
			child++;
		if (!better(&item, &rows[child], by_bytes))
			break;
		rows[pos] = rows[child];
		pos = child;
	}
	rows[pos] = item;
}

static void offer(struct ct_result *out, struct ct_row item, unsigned limit, bool by_bytes)
{
	out->matched++;
	struct ct_row *rows = out->rows;
	if (out->length == limit) {
		if (better(&item, rows, by_bytes)) {
			rows[0] = item;
			sift_down(rows, limit, by_bytes);
		}
		return;
	}
	unsigned pos = out->length++;
	while (pos && better(&rows[(pos - 1) / 2], &item, by_bytes)) {
		rows[pos] = rows[(pos - 1) / 2];
		pos = (pos - 1) / 2;
	}
	rows[pos] = item;
}

static void select_rows(const struct ct_sample *sample, const struct ct_query *q,
                        struct ct_result *out)
{
	unsigned limit = q->rows < 1 ? 1 : q->rows > CT_MAX_ROWS ? CT_MAX_ROWS : q->rows;
	out->count = sample->count;
	out->missing = sample->missing;
	out->truncated = sample->truncated;
	out->interval = sample->interval;
	out->matched = out->length = 0;
	for (unsigned i = 0; i < sample->count; i++) {
		const struct ct_flow *f = &sample->flows[i];
		const struct ct_tuple *t = &f->key.tuple[0];
		if (q->hide_local && local_ip(t->src) && local_ip(t->dst))
			continue;
		const char *src = hostname(sample, t->src);
		const char *dst = hostname(sample, t->dst);
		if (matches(q->src, t->src, src, t->sport) && matches(q->dst, t->dst, dst, t->dport))
			offer(out, (struct ct_row){ f, src, dst, 0 }, limit, q->by_bytes);
		if (matches(q->src, t->dst, dst, t->dport) && matches(q->dst, t->src, src, t->sport))
			offer(out, (struct ct_row){ f, dst, src, 1 }, limit, q->by_bytes);
	}
	for (unsigned n = out->length; n > 1; n--) {
		struct ct_row worst = out->rows[0];
		out->rows[0] = out->rows[n - 1];
		out->rows[n - 1] = worst;
		sift_down(out->rows, n - 1, q->by_bytes);
	}
}

bool ct_snapshot(struct ct_sample **cache, const char *table, const char *leases,
                 double now, const struct ct_query *query, struct ct_result *result)
{
	struct ct_sample *old = *cache;
	double elapsed = old ? now - old->at : 0;
	if (old && elapsed >= 0 && elapsed < 0.80) {
		select_rows(old, query, result);
		return true;
	}

	struct ct_sample *next = calloc(1, sizeof(*next));
	if (!next || !collect(next, table)) {
		ct_free(next);
		return false;
	}
	next->at = now;
	if (old && elapsed > 0 && elapsed <= CT_MAX_AGE) {
		struct history *index = calloc(1, sizeof(*index));
		if (!index) {
			ct_free(next);
			return false;
		}
		calculate_rates(next, old, index);
		free(index);
	}
	ct_free(old);
	read_hosts(next, leases);
	*cache = next;
	select_rows(next, query, result);
	return true;
}
